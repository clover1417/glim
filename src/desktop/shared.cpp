#include "shared.h"
#include "ext-foreign-toplevel-list-v1.h"
#include "ext-image-capture-source-v1.h"
#include "ext-image-copy-capture-v1.h"
#include "ext-workspace-v1.h"
#include "keysym.h"
#include "toplevels.h"
#include <QFile>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QScreen>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <unistd.h>
#include <wayland-client.h>
#include <xcb/xcb_keysyms.h>
#include <xcb/xinput.h>
namespace glim {
namespace {
enum State : uint32_t { Minimized = 1, Activated = 2, Sticky = 4 };
QString cosmicSettings() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           "/cosmic/com.system76.CosmicComp/v1";
}
bool cosmicAllows() {
    QFile setting(cosmicSettings() + "/xwayland_eavesdropping");
    return setting.open(QFile::ReadOnly) && Shared::allows(setting.readAll());
}
} // namespace
// The keyboard as an X11 program hears it.
class Shared::Keys {
    xcb_connection_t* c = xcb_connect(nullptr, nullptr);
    xcb_key_symbols_t* symbols = nullptr;
    std::unique_ptr<QSocketNotifier> notifier;
    std::function<void(uint)> tell;
    uint mask = 0;
    void read() {
        while (auto* event = xcb_poll_for_event(c)) {
            const auto* key = reinterpret_cast<xcb_input_raw_key_press_event_t*>(event);
            const bool down = key->event_type == XCB_INPUT_RAW_KEY_PRESS;
            if ((event->response_type & 127) == XCB_GE_GENERIC &&
                (down || key->event_type == XCB_INPUT_RAW_KEY_RELEASE)) {
                const uint own =
                    maskOf(xcb_key_symbols_get_keysym(symbols, xcb_keycode_t(key->detail), 0));
                const uint now = down ? mask | own : mask & ~own;
                // The release goes to the clear surface alone when an X11 window had the keyboard.
                if (std::exchange(mask, now) != now || (down && own))
                    tell(now);
            } else if ((event->response_type & 127) == XCB_MAPPING_NOTIFY)
                xcb_refresh_keyboard_mapping(
                    symbols, reinterpret_cast<xcb_mapping_notify_event_t*>(event));
            free(event);
        }
        if (xcb_connection_has_error(c))
            notifier->setEnabled(false);
    }

  public:
    explicit Keys(std::function<void(uint)> tell) : tell(std::move(tell)) {
        if (xcb_connection_has_error(c))
            return;
        symbols = xcb_key_symbols_alloc(c);
        // The answer enables the extension for this connection.
        std::free(xcb_input_xi_query_version_reply(c, xcb_input_xi_query_version(c, 2, 1), nullptr));
        struct {
            xcb_input_event_mask_t header;
            uint32_t value;
        } wanted{{XCB_INPUT_DEVICE_ALL_MASTER, 1},
                 XCB_INPUT_XI_EVENT_MASK_RAW_KEY_PRESS | XCB_INPUT_XI_EVENT_MASK_RAW_KEY_RELEASE};
        const auto root = xcb_setup_roots_iterator(xcb_get_setup(c)).data->root;
        xcb_input_xi_select_events(c, root, 1, &wanted.header);
        xcb_flush(c);
        notifier = std::make_unique<QSocketNotifier>(xcb_get_file_descriptor(c), QSocketNotifier::Read);
        QObject::connect(notifier.get(), &QSocketNotifier::activated, notifier.get(), [this] { read(); });
    }
    ~Keys() {
        notifier.reset();
        if (symbols)
            xcb_key_symbols_free(symbols);
        xcb_disconnect(c);
    }
    bool works() const {
        return notifier && notifier->isEnabled();
    }
};
// The windows, the workspaces and, on labwc, the modifier keys.
struct Shared::Connection {
    struct Output {
        uint32_t global;
        wl_output* handle = nullptr;
        QString name{};
        QSize size{};
        uint32_t transform = 0;
    };
    // Asks where the pointer is on a screen. COSMIC tells a new surface only once it moves.
    struct Probe {
        Connection* link;
        Output* output;
        ext_image_capture_source_v1* source;
        ext_image_copy_capture_cursor_session_v1* session;
    };
    struct Space {
        ext_workspace_handle_v1* handle;
        bool active = false;
    };
    struct Entry {
        Connection* link;
        zwlr_foreign_toplevel_handle_v1* common = nullptr;
        ext_foreign_toplevel_handle_v1* listed = nullptr;
        zcosmic_toplevel_handle_v1* cosmic = nullptr;
        Toplevel window{};
        QVector<wl_output*> outputs{};
        QVector<ext_workspace_handle_v1*> spaces{};
        wl_output* on = nullptr; // Where the place is measured from.
        uint32_t state = 0;
    };
    Shared& desktop;
    wl_display* display = wl_display_connect(nullptr);
    wl_registry* registry = nullptr;
    wl_seat* seat = nullptr;
    wl_keyboard* keyboard = nullptr;
    wl_pointer* pointer = nullptr;
    ext_image_copy_capture_manager_v1* copier = nullptr;
    ext_output_image_capture_source_manager_v1* sources = nullptr;
    zwlr_foreign_toplevel_manager_v1* common = nullptr;
    ext_foreign_toplevel_list_v1* list = nullptr;
    zcosmic_toplevel_info_v1* info = nullptr;
    ext_workspace_manager_v1* workspaces = nullptr;
    std::vector<std::unique_ptr<Output>> outputs;
    std::vector<std::unique_ptr<Space>> spaces;
    std::vector<std::unique_ptr<Entry>> entries;
    std::vector<std::unique_ptr<Probe>> probes;
    std::unique_ptr<QSocketNotifier> notifier;
    quint64 clock = 0;

    template <typename T> void take(T*& slot, uint32_t id, const wl_interface& type, uint32_t version) {
        slot = static_cast<T*>(wl_registry_bind(registry, id, &type, version));
    }
    void changed() {
        desktop.settle.start(20);
    }
    Entry* enter() {
        auto& entry = entries.emplace_back(std::make_unique<Entry>(this));
        entry->window.id = QString::number(++clock);
        return entry.get();
    }
    static void apply(Entry& entry, wl_array* states) {
        entry.state = 0;
        const auto* first = static_cast<const uint32_t*>(states->data);
        for (const auto* state = first; state != first + states->size / sizeof(uint32_t); ++state)
            entry.state |= 1u << *state;
        const bool focused = entry.state & 1u << Activated;
        if (focused && !entry.window.focused)
            entry.window.used = ++entry.link->clock;
        entry.window.focused = focused;
        entry.link->changed();
    }
    static void leave(Entry* entry) {
        auto& link = *entry->link;
        if (entry->common)
            zwlr_foreign_toplevel_handle_v1_destroy(entry->common);
        if (entry->cosmic)
            zcosmic_toplevel_handle_v1_destroy(entry->cosmic);
        if (entry->listed)
            ext_foreign_toplevel_handle_v1_destroy(entry->listed);
        std::erase_if(link.entries, [entry](const auto& known) { return known.get() == entry; });
        link.changed();
    }
    static void rename(void* data, auto*, const char* text) {
        static_cast<Entry*>(data)->window.title = QString::fromUtf8(text);
    }
    static void identify(void* data, auto*, const char* text) {
        auto& entry = *static_cast<Entry*>(data);
        entry.window.name = QString::fromUtf8(text);
        entry.link->changed();
    }
    static void reach(void* data, auto*, wl_output* output) {
        auto& entry = *static_cast<Entry*>(data);
        entry.outputs << output;
        entry.link->changed();
    }
    static void part(void* data, auto*, wl_output* output) {
        auto& entry = *static_cast<Entry*>(data);
        entry.outputs.removeAll(output);
        entry.link->changed();
    }
    static constexpr zwlr_foreign_toplevel_handle_v1_listener commonEvents{
        rename,
        identify,
        reach,
        part,
        [](void* d, auto*, wl_array* states) { apply(*static_cast<Entry*>(d), states); },
        [](void*, auto*) {},
        [](void* d, auto*) { leave(static_cast<Entry*>(d)); }};
    static constexpr ext_foreign_toplevel_handle_v1_listener listedEvents{
        [](void* d, auto*) { leave(static_cast<Entry*>(d)); }, [](void*, auto*) {}, rename, identify,
        [](void*, auto*, const char*) {}};
    static constexpr zcosmic_toplevel_handle_v1_listener cosmicEvents{
        [](void*, auto*) {},
        [](void*, auto*) {},
        [](void*, auto*, const char*) {},
        [](void*, auto*, const char*) {},
        reach,
        part,
        [](void*, auto*, void*) {},
        [](void*, auto*, void*) {},
        [](void* d, auto*, wl_array* states) { apply(*static_cast<Entry*>(d), states); },
        [](void* d, auto*, wl_output* output, int32_t x, int32_t y, int32_t w, int32_t h) {
            auto& entry = *static_cast<Entry*>(d);
            entry.on = output;
            entry.window.place = QRect(x, y, w, h);
            entry.link->changed();
        },
        [](void* d, auto*, ext_workspace_handle_v1* space) {
            auto& entry = *static_cast<Entry*>(d);
            entry.spaces << space;
            entry.link->changed();
        },
        [](void* d, auto*, ext_workspace_handle_v1* space) {
            auto& entry = *static_cast<Entry*>(d);
            entry.spaces.removeAll(space);
            entry.link->changed();
        }};
    static void add(void* data, wl_registry*, uint32_t id, const char* type, uint32_t version) {
        auto& self = *static_cast<Connection*>(data);
        const QByteArrayView name(type);
        if (name == wl_output_interface.name && version >= 4) {
            auto& output = self.outputs.emplace_back(std::make_unique<Output>(id));
            self.take(output->handle, id, wl_output_interface, 4);
            static constexpr wl_output_listener listener{
                [](void* d, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*,
                   const char*,
                   int32_t transform) { static_cast<Output*>(d)->transform = uint32_t(transform); },
                [](void* d, wl_output*, uint32_t flags, int32_t w, int32_t h, int32_t) {
                    if (flags & WL_OUTPUT_MODE_CURRENT)
                        static_cast<Output*>(d)->size = QSize(w, h);
                },
                [](void*, wl_output*) {},
                [](void*, wl_output*, int32_t) {},
                [](void* d, wl_output*, const char* text) {
                    static_cast<Output*>(d)->name = QString::fromUtf8(text);
                },
                [](void*, wl_output*, const char*) {}};
            wl_output_add_listener(output->handle, &listener, output.get());
        } else if (self.desktop.cosmic) {
            if (name == ext_foreign_toplevel_list_v1_interface.name)
                self.take(self.list, id, ext_foreign_toplevel_list_v1_interface, 1);
            else if (name == zcosmic_toplevel_info_v1_interface.name && version >= 3)
                self.take(self.info, id, zcosmic_toplevel_info_v1_interface, 3);
            else if (name == ext_workspace_manager_v1_interface.name)
                self.take(self.workspaces, id, ext_workspace_manager_v1_interface, 1);
            else if (name == ext_image_copy_capture_manager_v1_interface.name)
                self.take(self.copier, id, ext_image_copy_capture_manager_v1_interface, 1);
            else if (name == ext_output_image_capture_source_manager_v1_interface.name)
                self.take(self.sources, id, ext_output_image_capture_source_manager_v1_interface, 1);
        } else if (name == zwlr_foreign_toplevel_manager_v1_interface.name)
            self.take(self.common, id, zwlr_foreign_toplevel_manager_v1_interface, 1);
        if (name == wl_seat_interface.name && !self.seat)
            self.take(self.seat, id, wl_seat_interface, 1);
    }
    static void remove(void* data, wl_registry*, uint32_t id) {
        auto& self = *static_cast<Connection*>(data);
        self.rest();
        std::erase_if(self.outputs, [&](const auto& output) {
            if (output->global != id)
                return false;
            for (const auto& entry : self.entries) {
                entry->outputs.removeAll(output->handle);
                if (entry->on == output->handle)
                    entry->on = nullptr;
            }
            wl_output_release(output->handle);
            return true;
        });
    }
    void listen() {
        if (seat) {
            static constexpr wl_seat_listener listener{
                [](void* d, wl_seat* seat, uint32_t kinds) {
                    auto& self = *static_cast<Connection*>(d);
                    if (kinds & WL_SEAT_CAPABILITY_POINTER && !self.pointer)
                        self.pointer = wl_seat_get_pointer(seat);
                    if (!(kinds & WL_SEAT_CAPABILITY_KEYBOARD) || self.keyboard || self.desktop.cosmic)
                        return;
                    self.keyboard = wl_seat_get_keyboard(seat);
                    static constexpr wl_keyboard_listener keys{
                        [](void*, wl_keyboard*, uint32_t, int32_t map, uint32_t) { ::close(map); },
                        [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {},
                        [](void*, wl_keyboard*, uint32_t, wl_surface*) {},
                        [](void*, wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t) {},
                        [](void* d, wl_keyboard*, uint32_t, uint32_t down, uint32_t, uint32_t,
                           uint32_t) { static_cast<Connection*>(d)->desktop.hold(down); },
                        [](void*, wl_keyboard*, int32_t, int32_t) {}};
                    wl_keyboard_add_listener(self.keyboard, &keys, d);
                },
                [](void*, wl_seat*, const char*) {}};
            wl_seat_add_listener(seat, &listener, this);
        }
        if (common) {
            static constexpr zwlr_foreign_toplevel_manager_v1_listener listener{
                [](void* d, auto*, zwlr_foreign_toplevel_handle_v1* handle) {
                    auto* entry = static_cast<Connection*>(d)->enter();
                    entry->common = handle;
                    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &commonEvents, entry);
                },
                [](void*, auto*) {}};
            zwlr_foreign_toplevel_manager_v1_add_listener(common, &listener, this);
        }
        if (workspaces) {
            static constexpr ext_workspace_handle_v1_listener events{
                [](void*, auto*, const char*) {},
                [](void*, auto*, const char*) {},
                [](void*, auto*, wl_array*) {},
                [](void* d, auto*, uint32_t state) {
                    static_cast<Space*>(d)->active = state & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
                },
                [](void*, auto*, uint32_t) {},
                [](void* d, auto*) { static_cast<Space*>(d)->active = false; }};
            static constexpr ext_workspace_manager_v1_listener listener{
                [](void*, auto*, ext_workspace_group_handle_v1* group) {
                    static constexpr ext_workspace_group_handle_v1_listener ignored{
                        [](void*, auto*, uint32_t) {},
                        [](void*, auto*, wl_output*) {},
                        [](void*, auto*, wl_output*) {},
                        [](void*, auto*, ext_workspace_handle_v1*) {},
                        [](void*, auto*, ext_workspace_handle_v1*) {},
                        [](void*, auto*) {}};
                    ext_workspace_group_handle_v1_add_listener(group, &ignored, nullptr);
                },
                [](void* d, auto*, ext_workspace_handle_v1* handle) {
                    auto& space = static_cast<Connection*>(d)->spaces.emplace_back(
                        std::make_unique<Space>(handle));
                    ext_workspace_handle_v1_add_listener(handle, &events, space.get());
                },
                [](void* d, auto*) { static_cast<Connection*>(d)->changed(); },
                [](void*, auto*) {}};
            ext_workspace_manager_v1_add_listener(workspaces, &listener, this);
        }
        if (list && info) {
            static constexpr zcosmic_toplevel_info_v1_listener ignored{
                [](void*, auto*, zcosmic_toplevel_handle_v1*) {}, [](void*, auto*) {},
                [](void*, auto*) {}};
            zcosmic_toplevel_info_v1_add_listener(info, &ignored, this);
            static constexpr ext_foreign_toplevel_list_v1_listener listener{
                [](void* d, auto*, ext_foreign_toplevel_handle_v1* handle) {
                    auto& self = *static_cast<Connection*>(d);
                    auto* entry = self.enter();
                    entry->listed = handle;
                    entry->cosmic = zcosmic_toplevel_info_v1_get_cosmic_toplevel(self.info, handle);
                    ext_foreign_toplevel_handle_v1_add_listener(handle, &listedEvents, entry);
                    zcosmic_toplevel_handle_v1_add_listener(entry->cosmic, &cosmicEvents, entry);
                },
                [](void*, auto*) {}};
            ext_foreign_toplevel_list_v1_add_listener(list, &listener, this);
        }
    }
    void find(const Output& output, QPoint position) {
        const auto screens = QGuiApplication::screens();
        const auto screen = std::ranges::find(screens, output.name, &QScreen::name);
        if (screen == screens.end() || output.size.isEmpty() || desktop.knowsPointer())
            return;
        const auto turn =
            QImage::trueMatrix(upright(output.transform), output.size.width(), output.size.height());
        const auto whole = turn.mapRect(QRectF(QPointF(), output.size)).size();
        const auto place = turn.map(QPointF(position));
        const auto area = (*screen)->geometry();
        desktop.find(area.topLeft() + QPointF(place.x() * area.width() / whole.width(),
                                              place.y() * area.height() / whole.height())
                                          .toPoint());
    }
    void locate() {
        rest();
        if (!pointer || !copier || !sources)
            return;
        for (const auto& output : outputs) {
            auto* source =
                ext_output_image_capture_source_manager_v1_create_source(sources, output->handle);
            auto& probe = probes.emplace_back(std::make_unique<Probe>(
                this, output.get(), source,
                ext_image_copy_capture_manager_v1_create_pointer_cursor_session(copier, source,
                                                                                pointer)));
            static constexpr ext_image_copy_capture_cursor_session_v1_listener listener{
                [](void*, auto*) {}, [](void*, auto*) {},
                [](void* d, auto*, int32_t x, int32_t y) {
                    const auto& probe = *static_cast<Probe*>(d);
                    probe.link->find(*probe.output, {x, y});
                },
                [](void*, auto*, int32_t, int32_t) {}};
            ext_image_copy_capture_cursor_session_v1_add_listener(probe->session, &listener,
                                                                  probe.get());
        }
        wl_display_flush(display);
    }
    void rest() {
        for (const auto& probe : probes) {
            ext_image_copy_capture_cursor_session_v1_destroy(probe->session);
            ext_image_capture_source_v1_destroy(probe->source);
        }
        probes.clear();
        wl_display_flush(display);
    }
    explicit Connection(Shared& desktop) : desktop(desktop) {
        if (!display)
            return;
        registry = wl_display_get_registry(display);
        static constexpr wl_registry_listener listener{add, remove};
        wl_registry_add_listener(registry, &listener, this);
        wl_display_roundtrip(display);
        listen();
        // The windows, and then what is known about each.
        for (int i = 0; i < 3; ++i)
            wl_display_roundtrip(display);
        notifier = std::make_unique<QSocketNotifier>(wl_display_get_fd(display), QSocketNotifier::Read);
        QObject::connect(notifier.get(), &QSocketNotifier::activated, notifier.get(), [this] {
            if (wl_display_dispatch(display) < 0) {
                notifier->setEnabled(false);
                this->desktop.focus({});
            } else
                wl_display_flush(display);
        });
    }
    ~Connection() {
        notifier.reset();
        if (display)
            wl_display_disconnect(display);
    }
    bool works() const {
        return notifier && notifier->isEnabled() && (common || (list && info));
    }
    QVector<Toplevel> windows() const {
        auto named = [this](const wl_output* handle) {
            const auto output = std::ranges::find(outputs, handle, &Output::handle);
            return output == outputs.end() ? QString{} : (*output)->name;
        };
        QVector<Toplevel> result;
        for (const auto& entry : entries) {
            auto window = entry->window;
            for (const auto* output : entry->outputs)
                window.outputs << named(output);
            if (entry->on)
                window.outputs.prepend(named(entry->on));
            window.shown =
                !(entry->state & 1u << Minimized) &&
                (entry->spaces.isEmpty() || entry->state & 1u << Sticky ||
                 std::ranges::any_of(spaces, [&](const auto& space) {
                     return space->active && entry->spaces.contains(space->handle);
                 }));
            result << window;
        }
        return result;
    }
};
bool Shared::running() {
    return !qEnvironmentVariableIsEmpty("LABWC_PID") ||
           qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("COSMIC");
}
bool Shared::allows(const QByteArray& setting) {
    static const QRegularExpression keyboard(R"(\bkeyboard\s*:\s*(\w+))");
    const auto match = keyboard.match(QString::fromUtf8(setting));
    return match.hasMatch() && match.captured(1) != "None";
}
QVector<Window> Shared::visible(QVector<Toplevel> windows, const QVector<Monitor>& monitors) {
    std::ranges::stable_sort(windows, {}, [](const auto& window) {
        return std::pair(window.focused, window.used);
    });
    QVector<Window> placed;
    for (const auto& monitor : monitors) {
        Window together;
        for (const auto& window : windows) {
            if (!window.shown || !window.outputs.contains(monitor.name) ||
                (!window.place.isEmpty() && window.outputs.first() != monitor.name))
                continue;
            const auto rect =
                window.place.isEmpty() ? monitor.area : window.place.translated(monitor.area.topLeft());
            Window found{window.id, window.name, window.title, rect,
                         {0, rect, rect, rect, monitor.scale, window.focused}, {}, {}};
            if (!window.place.isEmpty()) {
                placed << found;
                continue;
            }
            const auto others = together.others + QStringList{found.name};
            together = found;
            together.others = others;
        }
        if (!together.id.isEmpty())
            placed.prepend(together);
    }
    // A window can be above the one with the focus, so an app that must not be read counts for
    // every window it touches.
    for (auto& window : placed)
        for (const auto& other : std::as_const(placed))
            if (other.id != window.id && other.rect.intersects(window.rect))
                window.others << other.name;
    return placed;
}
Shared::Shared(bool cosmic, std::function<void()> changed) : Overlay(std::move(changed)), cosmic(cosmic) {
    settle.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, &Shared::survey);
    grace.setSingleShot(true);
    connect(&grace, &QTimer::timeout, this, [this] {
        if (!hasKeyboard())
            obey();
    });
    link = std::make_unique<Connection>(*this);
    if (!link->works() || (!cosmic && !reportsKeys())) {
        fail(cosmic ? "Glim needs COSMIC 1.0 or newer" : "Glim needs labwc 0.8.2 or newer");
        return;
    }
    if (cosmic) {
        auto* watcher = new QFileSystemWatcher({cosmicSettings()}, this);
        auto check = [this] {
            const bool allowed = cosmicAllows();
            if (!allowed)
                keys.reset();
            else if (!keys)
                keys = std::make_unique<Keys>([this](uint mask) { hold(mask); });
            fail(allowed ? QString{}
                         : "COSMIC keeps the Alt key from Glim. In Settings, Applications, X11 "
                           "applications compatibility, set Global shortcuts to Modifiers.");
            this->changed();
        };
        connect(watcher, &QFileSystemWatcher::directoryChanged, this, check);
        check();
    }
    survey();
}
Shared::~Shared() {
    close();
}
QString Shared::name() const {
    return cosmic ? "COSMIC" : "labwc";
}
bool Shared::available() const {
    return link->works() && reportsKeys();
}
bool Shared::reportsKeys() const {
    // The version came to the environment in the same release that announces the modifier keys.
    return cosmic ? keys && keys->works()
                  : link->keyboard && !qEnvironmentVariableIsEmpty("LABWC_VER");
}
void Shared::survey() {
    const auto windows = link->windows();
    // The clear surface has the keyboard. The window gets it back with the end of the lookup.
    if (looking() && hasKeyboard() && std::ranges::none_of(windows, &Toplevel::focused))
        return;
    apps.clear();
    for (const auto& window : windows)
        if (validName(window.name) && !apps.contains(window.name))
            apps << window.name;
    QVector<Monitor> monitors;
    for (const auto* screen : QGuiApplication::screens())
        monitors.append({screen->name(), screen->geometry(), screen->devicePixelRatio()});
    place(visible(windows, monitors), false);
}
void Shared::hold(uint mask) {
    heard = mask;
    if (!wantsKeyboard())
        obey();
    else if (!hasKeyboard())
        // An application that loses the keyboard is told that all keys are up.
        grace.start(300);
}
void Shared::obey() {
    const auto now = modifiersIn(heard);
    if (std::exchange(modifiers, now) != now)
        changed();
}
void Shared::typed() {
    if (std::exchange(modifiers, {}))
        changed();
}
void Shared::pressed(QKeyCombination stroke, bool down) {
    const auto chord = std::ranges::find(strokes, QKeySequence(stroke));
    if (chord != strokes.end())
        fired(Chord(chord - strokes.begin()), down);
    else if (down)
        typed();
}
void Shared::watch(bool on) {
    grace.stop();
    Overlay::watch(on);
    if (on && looking()) {
        link->locate();
        // The keys of the card arrive at the clear surface.
        takeKeyboard(std::max(0, delay() - 30));
    } else if (!on) {
        link->rest();
        settle.start(20);
    }
}
// Nothing is taken from the desktop, because the clear surface hears the keys. It is only there
// during a lookup, so a letter cannot start one.
bool Shared::grab(Chord chord, const QString& shortcut) {
    if (chord == Hold)
        return false;
    strokes[chord] = QKeySequence::fromString(shortcut, QKeySequence::PortableText);
    return true;
}
void Shared::drop(Chord chord) {
    strokes[chord] = {};
}
} // namespace glim
