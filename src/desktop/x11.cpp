#include "x11.h"
#include "desktop.h"
#include "keysym.h"
#include <QElapsedTimer>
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
    xcb_atom_t focus = 0, list = 0, title = 0;
    int xi = -1;
    quint32 armed = 0, lastPress = 0;
    xcb_window_t grabbed = 0; // Where the keys are taken.
    bool keyboard = false;    // Whether all keys come here.
    int mod = 0;
    xcb_keycode_t key = 0, copy = 0, print = 0;
    bool right = false;
    QElapsedTimer refreshed;
    Target cached;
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
        focus = atom("_NET_ACTIVE_WINDOW");
        list = atom("_NET_CLIENT_LIST");
        title = atom("_NET_WM_NAME");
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
    if (!id)
        return {};
    const bool fresh = x->cached.id == id && x->refreshed.isValid() && x->refreshed.elapsed() < 120;
    Target t;
    if (fresh)
        t = x->cached;
    else {
        t.id = id;
        t.name = x->name(id);
        if (t.name.isEmpty())
            return {};
        auto title = x->prop(id, x->title);
        if (title.isEmpty())
            title = x->prop(id, XCB_ATOM_WM_NAME);
        t.silver = isSilver(t.name, QString::fromUtf8(title));
        t.game = isGame(t.name, QString::fromUtf8(title));
        auto geo = take(xcb_get_geometry_reply(x->c, xcb_get_geometry(x->c, id), nullptr));
        if (!geo)
            return Target{};
        t.size = QSize(geo->width, geo->height);
        x->cached = t;
        x->refreshed.start();
    }
    t.keys = cfg.profile(t.name, t.silver);
    if (!t.keys.enabled || !validName(t.name) || t.name.compare("glim", Qt::CaseInsensitive) == 0)
        return Target{};
    if (t.keys.mode != "auto")
        t.game = t.keys.mode == "game";
    return t;
}
Camera X11::camera(quint32 id) const {
    return [c = x->c, id](QRect r) -> QImage {
        if (r.isEmpty())
            return {};
        auto raw = take(xcb_get_image_reply(
            c,
            xcb_get_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, id, r.x(), r.y(), r.width(), r.height(), ~0u),
            nullptr));
        if (!raw || xcb_get_image_data_length(raw.get()) != r.width() * r.height() * 4)
            return {};
        return QImage(xcb_get_image_data(raw.get()), r.width(), r.height(), QImage::Format_RGB32)
            .copy();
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
    const int down =
        p->mask & (XCB_MOD_MASK_1 | XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_4);
    const int wanted = modifiers(t.keys.hold);
    const bool composing = desktop && x->armed == t.id && wanted == XCB_MOD_MASK_1 &&
                           (down & ~(XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_4)) == wanted;
    // XWayland can report the pre-press pointer mask until the next motion.
    const bool nativeHold =
        !down && desktop && triggerOf(t.keys.hold).isEmpty() && desktop->modifiersDown(t.keys.hold);
    result.held =
        (down == wanted || composing || nativeHold) && QRect(QPoint(), t.size).contains(result.pos);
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
