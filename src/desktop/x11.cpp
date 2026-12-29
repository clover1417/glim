#include "x11.h"
#include "desktop.h"
#include "keysym.h"
#include <QElapsedTimer>
#include <QHash>
#include <xcb/xcb.h>
#include <xcb/xcb_keysyms.h>
#include <xcb/xinput.h>
#include <xcb/xtest.h>
namespace glim {
namespace {
template <typename T> auto take(T* reply) {
    return std::unique_ptr<T, decltype(&std::free)>(reply, &std::free);
}
int modifiers(const QString& s) {
    int flags = 0;
    if (s.contains("Alt"))
        flags |= XCB_MOD_MASK_1;
    if (s.contains("Ctrl"))
        flags |= XCB_MOD_MASK_CONTROL;
    if (s.contains("Shift"))
        flags |= XCB_MOD_MASK_SHIFT;
    if (s.contains("Meta"))
        flags |= XCB_MOD_MASK_4;
    return flags;
}
xcb_keycode_t code(xcb_connection_t* c, const QString& key) {
    if (key.isEmpty())
        return 0;
    auto symbols = xcb_key_symbols_alloc(c);
    if (!symbols)
        return 0;
    auto codes = take(xcb_key_symbols_get_keycode(symbols, keysym(key)));
    xcb_key_symbols_free(symbols);
    return codes ? *codes : 0;
}
constexpr int locks[] = {0, XCB_MOD_MASK_LOCK, XCB_MOD_MASK_2, XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2};
} // namespace
struct X11::Connection {
    xcb_connection_t* c = xcb_connect(nullptr, nullptr);
    xcb_window_t root = 0;
    xcb_atom_t focus = 0, list = 0, state = 0, compositor = 0;
    int xi = -1;
    quint32 armed = 0, lastPress = 0;
    xcb_window_t grabbed = 0; // Where the keys are taken.
    bool keyboard = false;    // Whether all keys come here.
    int mod = 0;
    xcb_keycode_t key = 0, copy = 0, print = 0;
    bool right = false;
    struct Known {
        Target target;
        QElapsedTimer since;
    };
    QHash<quint32, Known> known;
    quint32 visited = 0, home = 0; // The window under the pointer, and the one with the keyboard then.
    QString chord;
    xcb_keycode_t trigger = 0;
    xcb_atom_t atom(const char* s) {
        auto r = take(xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(s), s), nullptr));
        return r ? r->atom : 0;
    }
    QByteArray prop(quint32 id, xcb_atom_t a) const {
        auto r = take(
            xcb_get_property_reply(c, xcb_get_property(c, 0, id, a, XCB_ATOM_ANY, 0, 1024), nullptr));
        if (!r)
            return {};
        return {static_cast<const char*>(xcb_get_property_value(r.get())),
                xcb_get_property_value_length(r.get())};
    }
    QString name(quint32 id) const {
        auto pair = prop(id, XCB_ATOM_WM_CLASS).split('\0');
        return QString::fromUtf8(pair.value(1, pair.value(0)));
    }
    // The window manager puts windows into frames of its own and marks the ones of applications.
    xcb_window_t windowAt(xcb_window_t child) const {
        while (child) {
            if (!prop(child, state).isEmpty())
                return child;
            auto at = take(xcb_query_pointer_reply(c, xcb_query_pointer(c, child), nullptr));
            child = at ? at->child : 0;
        }
        return 0;
    }
    // Where other windows are in front of this one. Without a compositor a picture of the window
    // shows them.
    QVector<QRect> covers(quint32 id) const {
        const auto owner =
            take(xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, compositor), nullptr));
        if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || (owner && owner->owner))
            return {};
        const auto origin = take(
            xcb_translate_coordinates_reply(c, xcb_translate_coordinates(c, id, root, 0, 0), nullptr));
        auto tree = take(xcb_query_tree_reply(c, xcb_query_tree(c, id), nullptr));
        auto frame = id;
        while (tree && tree->parent && tree->parent != root) {
            frame = tree->parent;
            tree = take(xcb_query_tree_reply(c, xcb_query_tree(c, frame), nullptr));
        }
        tree = take(xcb_query_tree_reply(c, xcb_query_tree(c, root), nullptr));
        if (!origin || !tree)
            return {};
        const auto* first = xcb_query_tree_children(tree.get());
        const auto* last = first + xcb_query_tree_children_length(tree.get());
        struct Above {
            xcb_window_t id;
            xcb_get_window_attributes_cookie_t attributes;
            xcb_get_geometry_cookie_t geometry;
        };
        QVector<Above> above;
        for (auto window = std::find(first, last, frame); window != last && ++window != last;)
            above.append(
                {*window, xcb_get_window_attributes(c, *window), xcb_get_geometry(c, *window)});
        QVector<QRect> result;
        for (const auto& window : above) {
            const auto attributes =
                take(xcb_get_window_attributes_reply(c, window.attributes, nullptr));
            const auto place = take(xcb_get_geometry_reply(c, window.geometry, nullptr));
            if (attributes && place && attributes->map_state == XCB_MAP_STATE_VIEWABLE &&
                attributes->_class == XCB_WINDOW_CLASS_INPUT_OUTPUT &&
                name(window.id).compare("glim", Qt::CaseInsensitive))
                result << QRect(place->x - origin->dst_x, place->y - origin->dst_y,
                                place->width + 2 * place->border_width,
                                place->height + 2 * place->border_width);
        }
        return result;
    }
    // Gives the keyboard back together with a key that was meant for someone else.
    void pass(xcb_keycode_t key) {
        keyboard = false;
        xcb_ungrab_keyboard(c, XCB_CURRENT_TIME);
        for (const int kind : {XCB_KEY_RELEASE, XCB_KEY_PRESS})
            xcb_test_fake_input(c, kind, key, XCB_CURRENT_TIME, root, 0, 0, 0);
        xcb_flush(c);
    }
    void raw(bool on) {
        if (xi < 0)
            return;
        struct {
            xcb_input_event_mask_t header;
            uint32_t value;
        } data{{XCB_INPUT_DEVICE_ALL_MASTER, 1},
               on ? uint32_t(XCB_INPUT_XI_EVENT_MASK_RAW_BUTTON_PRESS) : 0u};
        xcb_input_xi_select_events(c, root, 1, &data.header);
    }
    Connection() {
        if (xcb_connection_has_error(c))
            return;
        root = xcb_setup_roots_iterator(xcb_get_setup(c)).data->root;
        state = atom("WM_STATE");
        compositor = atom("_NET_WM_CM_S0");
        focus = atom("_NET_ACTIVE_WINDOW");
        list = atom("_NET_CLIENT_LIST");
        auto ext = xcb_get_extension_data(c, &xcb_input_id);
        if (ext && ext->present) {
            auto v =
                take(xcb_input_xi_query_version_reply(c, xcb_input_xi_query_version(c, 2, 1), nullptr));
            if (v && v->major_version >= 2 && v->minor_version >= 1)
                xi = ext->major_opcode;
        }
    }
    ~Connection() {
        xcb_disconnect(c);
    }
};
X11::X11() : x(std::make_unique<Connection>()) {}
X11::~X11() = default;
QStringList X11::apps() const {
    QStringList result;
    if (!x->root)
        return result;
    auto data = x->prop(x->root, x->list);
    for (int i = 0; i + 4 <= data.size(); i += 4) {
        quint32 id;
        memcpy(&id, data.data() + i, 4);
        auto name = x->name(id);
        if (!name.isEmpty() && !result.contains(name))
            result << name;
    }
    return result;
}
std::optional<Target> X11::focused(const Config& cfg) {
    auto data = x->root ? x->prop(x->root, x->focus) : QByteArray{};
    quint32 id = 0;
    if (data.size() >= 4)
        memcpy(&id, data.data(), 4);
    return id ? describe(id, cfg) : std::nullopt;
}
std::optional<Target> X11::pointed(const Config& cfg) {
    constexpr int keys = XCB_MOD_MASK_1 | XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_4;
    const auto own = focused(cfg);
    // A game keeps the pointer to itself.
    if (!x->root || (own && own->game))
        return own;
    const quint32 home = own ? own->id : 0;
    auto at = take(xcb_query_pointer_reply(x->c, xcb_query_pointer(x->c, x->root), nullptr));
    const bool down = at && at->mask & keys;
    // The window that was read last stays ready for the next look.
    if (down || x->home != home || (own && own->keys.prefetch))
        x->visited = 0;
    x->home = home;
    if (down)
        x->visited = x->windowAt(at->child);
    if (!x->visited || x->visited == home)
        return own;
    auto other = describe(x->visited, cfg);
    if (!down && (!other || !own || other->keys.hold != own->keys.hold))
        return own;
    if (other)
        other->surface.focused = false;
    return other;
}
std::optional<Target> X11::describe(quint32 id, const Config& cfg) {
    if (x->known.size() > 32)
        x->known.clear();
    auto& known = x->known[id];
    Target t;
    if (known.since.isValid() && known.since.elapsed() < 120)
        t = known.target;
    else {
        t.id = id;
        t.name = x->name(id);
        if (t.name.isEmpty())
            return {};
        auto geo = take(xcb_get_geometry_reply(x->c, xcb_get_geometry(x->c, id), nullptr));
        if (!geo)
            return Target{};
        t.size = QSize(geo->width, geo->height);
        known.target = t;
        known.since.start();
    }
    t.keys = cfg.profile(t.name);
    if (!t.keys.enabled || !eligibleApp(t.name))
        return Target{};
    t.game = t.keys.game();
    return t;
}
Camera X11::camera(quint32 id) const {
    return [c = x->c, id, covers = x->covers(id)](QRect r) -> QImage {
        if (r.isEmpty())
            return {};
        auto raw = take(xcb_get_image_reply(
            c,
            xcb_get_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, id, r.x(), r.y(), r.width(), r.height(), ~0u),
            nullptr));
        if (!raw || xcb_get_image_data_length(raw.get()) != r.width() * r.height() * 4)
            return {};
        auto image =
            QImage(xcb_get_image_data(raw.get()), r.width(), r.height(), QImage::Format_RGB32).copy();
        hide(covers, r, image);
        return image;
    };
}
Pointer X11::poll(const Target& t, Desktop* desktop) {
    Pointer result;
    if (desktop)
        result.shot = desktop->takeShot();
    auto p = take(xcb_query_pointer_reply(x->c, xcb_query_pointer(x->c, t.id), nullptr));
    if (!p)
        return {};
    result.pos = {p->win_x, p->win_y};
    result.known = p->same_screen && QRect(QPoint(), t.size).contains(result.pos);
    const int down =
        p->mask & (XCB_MOD_MASK_1 | XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_4);
    const int wanted = modifiers(t.keys.hold);
    const bool composing = desktop && x->armed == t.id && wanted == XCB_MOD_MASK_1 &&
                           (down & ~(XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_4)) == wanted;
    // XWayland can report the pre-press pointer mask until the next motion.
    const bool nativeHold =
        !down && desktop && triggerOf(t.keys.hold).isEmpty() && desktop->modifiersDown(t.keys.hold);
    result.held = (down == wanted || composing || nativeHold) && result.known;
    if (result.held && !triggerOf(t.keys.hold).isEmpty()) {
        if (x->chord != t.keys.hold) {
            x->chord = t.keys.hold;
            x->trigger = code(x->c, triggerOf(x->chord));
        }
        auto state = take(xcb_query_keymap_reply(x->c, xcb_query_keymap(x->c), nullptr));
        result.held = state && x->trigger && (state->keys[x->trigger / 8] & (1u << (x->trigger % 8)));
    }
    // The pointer can be on another window, which only KWin knows.
    if (result.held && desktop && desktop->seeking()) {
        result.held = false;
        result.waiting = true;
    }
    if (result.known && !result.held && t.keys.prefetch && !t.game) {
        // A point inside this window's bounds may belong to a window on top of it.
        const auto root =
            take(xcb_query_pointer_reply(x->c, xcb_query_pointer(x->c, x->root), nullptr));
        result.known = root && x->windowAt(root->child) == t.id;
    }
    if (result.held && desktop)
        desktop->reports(&t);
    if (result.held && !desktop && !x->armed)
        arm(t, nullptr);
    while (auto* ev = xcb_poll_for_event(x->c)) {
        int type = ev->response_type & 127;
        quint32 when = 0;
        if (type == XCB_BUTTON_PRESS) {
            auto* b = reinterpret_cast<xcb_button_press_event_t*>(ev);
            if (b->detail == 3)
                when = b->time;
        } else if (type == XCB_GE_GENERIC) {
            auto* b = reinterpret_cast<xcb_input_raw_button_press_event_t*>(ev);
            if (b->extension == x->xi && b->event_type == XCB_INPUT_RAW_BUTTON_PRESS && b->detail == 3)
                when = b->time;
        } else if (type == XCB_KEY_PRESS) {
            auto* key = reinterpret_cast<xcb_key_press_event_t*>(ev);
            if (x->armed == t.id && (key->detail == x->copy || key->detail == x->print))
                result.shot = Shot::Screen;
            else if (key->detail == x->key && x->armed == t.id)
                result.toggle = true;
            else if (x->keyboard)
                x->pass(key->detail);
        }
        if (x->right && when && when != x->lastPress && x->armed == t.id) {
            result.toggle = true;
            x->lastPress = when;
        }
        free(ev);
    }
    return result;
}
void X11::arm(const Target& t, Desktop* desktop) {
    if (t.id == x->armed)
        return;
    release();
    x->mod = modifiers(t.keys.hold);
    x->right = t.keys.right;
    x->armed = t.id;
    x->key = code(x->c, t.keys.expand);
    if (desktop)
        desktop->reports(&t);
    else {
        x->copy = code(x->c, t.keys.screenshot);
        x->print = code(x->c, "Print");
    }
    if (x->right)
        x->raw(true);
    // A window manager reacts before the window does, so its keys are taken where it looks for them.
    x->grabbed = desktop ? t.id : x->root;
    QVector<xcb_void_cookie_t> requests;
    for (int extra : locks) {
        for (auto key : {x->key, x->copy, x->print})
            if (key)
                requests << xcb_grab_key_checked(x->c, 0, x->grabbed, x->mod | extra, key,
                                                 XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
        if (x->right)
            xcb_grab_button(x->c, 0, t.id, XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE,
                            XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE, 3,
                            x->mod | extra);
    }
    bool taken = false;
    for (const auto& request : requests)
        taken |= bool(take(xcb_request_check(x->c, request)));
    // Some window managers do not share a key. Glim then listens to the whole keyboard and
    // passes on what is not for it.
    if (taken && !desktop) {
        const auto grab =
            take(xcb_grab_keyboard_reply(x->c,
                                         xcb_grab_keyboard(x->c, 0, x->root, XCB_CURRENT_TIME,
                                                           XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC),
                                         nullptr));
        x->keyboard = grab && grab->status == XCB_GRAB_STATUS_SUCCESS;
    }
    xcb_flush(x->c);
}
void X11::release() {
    if (!x->armed)
        return;
    if (x->right)
        x->raw(false);
    for (int extra : locks) {
        for (auto key : {x->key, x->copy, x->print})
            if (key)
                xcb_ungrab_key(x->c, key, x->grabbed, x->mod | extra);
        if (x->right)
            xcb_ungrab_button(x->c, 3, x->armed, x->mod | extra);
    }
    if (std::exchange(x->keyboard, false))
        xcb_ungrab_keyboard(x->c, XCB_CURRENT_TIME);
    x->armed = 0;
    x->key = x->copy = x->print = 0;
    x->right = false;
    xcb_flush(x->c);
}
} // namespace glim
