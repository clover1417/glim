#include "screen.h"
#include "plasma.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QScreen>
#include <X11/keysym.h>
#include <xcb/xcb.h>
#include <xcb/xcb_keysyms.h>
#include <xcb/xinput.h>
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
    xcb_keysym_t sym = key == "Print"    ? XK_Print
                       : key == "Space"  ? XK_space
                       : key.size() == 1 ? key.toLower().front().unicode()
                                         : XK_F1 + key.mid(1).toInt() - 1;
    auto codes = take(xcb_key_symbols_get_keycode(symbols, sym));
    xcb_key_symbols_free(symbols);
    return codes ? *codes : 0;
}
constexpr int locks[] = {0, XCB_MOD_MASK_LOCK, XCB_MOD_MASK_2, XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2};
} // namespace
struct Screen::Connection {
    xcb_connection_t* c = xcb_connect(nullptr, nullptr);
    xcb_window_t root = 0;
    xcb_atom_t focus = 0, list = 0, title = 0;
    int xi = -1;
    quint32 armed = 0, lastPress = 0;
    int mod = 0;
    xcb_keycode_t key = 0, copy = 0, print = 0;
    bool right = false;
    QElapsedTimer refreshed;
    Target cached;
    std::unique_ptr<Plasma> native;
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
Screen::Screen() : x(std::make_unique<Connection>()) {}
Screen::~Screen() = default;
QStringList Screen::apps() const {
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
    result.sort();
    return result;
}
Target Screen::active(const Config& cfg) {
    auto app = resolve(cfg);
    if (plasma) {
        x->native->reportProfile(app);
        if (const auto trouble = x->native->trouble(); !trouble.isEmpty())
            warning = trouble;
    }
    return app;
}
Target Screen::resolve(const Config& cfg) {
    if (!cfg.native && x->native)
        suspend();
    if (cfg.native && !x->native && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        x->native = std::make_unique<Plasma>([this] {
            if (changed)
                changed();
        });
    plasma = x->native && x->native->available();
    if (x->native)
        nativeApps = x->native->apps;
    auto data = x->root ? x->prop(x->root, x->focus) : QByteArray{};
    quint32 id = 0;
    if (data.size() >= 4)
        memcpy(&id, data.data(), 4);
    const bool cached =
        id && x->cached.id == id && x->refreshed.isValid() && x->refreshed.elapsed() < 120;
    const auto name = cached ? x->cached.name : id ? x->name(id) : QString{};
    const auto own = name.isEmpty() ? Target{} : focused(cfg, id, name);
    if (!name.isEmpty())
        warning.clear();
    if (!x->native)
        return own;
    // A game keeps the pointer to itself, so KWin has nothing to add.
    if (own.game) {
        x->native->suspend();
        return own;
    }
    const auto native = x->native->target(cfg, !name.isEmpty());
    if (name.isEmpty())
        warning = x->native->trouble();
    return native.id || x->native->elsewhere() ? native : own;
}
// The X11 window that has the keyboard.
Target Screen::focused(const Config& cfg, quint32 id, const QString& name) {
    if (!validName(name) || name.compare("glim", Qt::CaseInsensitive) == 0)
        return {};
    Target t;
    t.id = id;
    t.name = name;
    if (x->cached.id == id && x->refreshed.isValid() && x->refreshed.elapsed() < 120)
        t = x->cached;
    else {
        auto title = x->prop(t.id, x->title);
        if (title.isEmpty())
            title = x->prop(t.id, XCB_ATOM_WM_NAME);
        static const QRegularExpression game(R"(^Silver\s*Palace(?:\s*\(.*\))?$)",
                                             QRegularExpression::CaseInsensitiveOption);
        t.silver = game.match(QString::fromUtf8(title).trimmed()).hasMatch() &&
                   (t.name.startsWith("steam_app_") || t.name.contains("Silver", Qt::CaseInsensitive));
        t.game =
            t.silver || t.name.startsWith("steam_app_") ||
            QString::fromUtf8(title).remove(' ').compare("ZenlessZoneZero", Qt::CaseInsensitive) == 0;
        auto geo = take(xcb_get_geometry_reply(x->c, xcb_get_geometry(x->c, t.id), nullptr));
        if (!geo)
            return {};
        t.size = QSize(geo->width, geo->height);
        x->cached = t;
        x->refreshed.start();
    }
    t.keys = cfg.profile(t.name, t.silver);
    if (!t.keys.enabled)
        return {};
    if (t.keys.mode != "auto")
        t.game = t.keys.mode == "game";
    return t;
}
Camera Screen::camera(const Target& t) const {
    if (!t.id)
        return [](QRect) { return QImage{}; };
    if (t.wayland)
        return x->native ? x->native->camera() : [](QRect) { return QImage{}; };
    return [c = x->c, id = t.id](QRect r) -> QImage {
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
bool Screen::eventful() const {
    return plasma && x->native->reportsKeys();
}
void Screen::rebind() {
    if (x->native) {
        x->native->reportProfile({});
        x->native->suspend();
    }
}
QImage Screen::screenshot(QPoint anchor, QString& error) {
    if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        return Plasma::screenshot(error);
    auto output = QGuiApplication::screenAt(anchor);
    return output ? output->grabWindow(0).toImage() : QImage{};
}
Pointer Screen::poll(const Target& t) {
    Pointer result;
    if (t.wayland)
        return x->native->pollNative(t);
    if (plasma)
        result.shot = x->native->takeShot();
    auto p = take(xcb_query_pointer_reply(x->c, xcb_query_pointer(x->c, t.id), nullptr));
    if (!p)
        return {};
    result.pos = {p->win_x, p->win_y};
    const int down =
        p->mask & (XCB_MOD_MASK_1 | XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_4);
    const int wanted = modifiers(t.keys.hold);
    const bool composing = plasma && x->armed == t.id && wanted == XCB_MOD_MASK_1 &&
                           (down & ~(XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_4)) == wanted;
    // XWayland can report the pre-press pointer mask until the next motion.
    const bool nativeHold =
        !down && plasma && triggerOf(t.keys.hold).isEmpty() && x->native->modifiersDown(t.keys.hold);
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
    if (result.held && plasma && x->native->seeking()) {
        result.held = false;
        result.waiting = true;
    }
    if (result.held && plasma)
        x->native->reports(&t);
    if (result.held && !plasma && !x->armed)
        arm(t);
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
            if (key->detail == x->key && x->armed == t.id)
                result.toggle = true;
        }
        if (x->right && when && when != x->lastPress && x->armed == t.id) {
            result.toggle = true;
            x->lastPress = when;
        }
        free(ev);
    }
    return result;
}
void Screen::arm(const Target& t) {
    if (t.wayland) {
        x->native->details(&t);
        x->native->reports(&t);
        return;
    }
    if (t.id == x->armed)
        return;
    release();
    x->mod = modifiers(t.keys.hold);
    x->right = t.keys.right;
    x->armed = t.id;
    x->key = code(x->c, t.keys.expand);
    if (plasma)
        x->native->reports(&t);
    else {
        x->copy = code(x->c, t.keys.screenshot);
        x->print = code(x->c, "Print");
    }
    if (x->right)
        x->raw(true);
    for (int extra : locks) {
        for (auto key : {x->key, x->copy, x->print})
            if (key)
                xcb_grab_key(x->c, 0, t.id, x->mod | extra, key, XCB_GRAB_MODE_ASYNC,
                             XCB_GRAB_MODE_ASYNC);
        if (x->right)
            xcb_grab_button(x->c, 0, t.id, XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE,
                            XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE, 3,
                            x->mod | extra);
    }
    xcb_flush(x->c);
}
void Screen::suspend() {
    x->native.reset();
    nativeApps.clear();
    plasma = false;
    warning.clear();
}
void Screen::release() {
    if (x->native) {
        x->native->reports(nullptr);
        x->native->details(nullptr);
    }
    if (!x->armed)
        return;
    if (x->right)
        x->raw(false);
    for (int extra : locks) {
        for (auto key : {x->key, x->copy, x->print})
            if (key)
                xcb_ungrab_key(x->c, key, x->armed, x->mod | extra);
        if (x->right)
            xcb_ungrab_button(x->c, 3, x->armed, x->mod | extra);
    }
    x->armed = 0;
    x->key = x->copy = x->print = 0;
    x->right = false;
    xcb_flush(x->c);
}
} // namespace glim
