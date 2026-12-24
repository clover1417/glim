// A keyboard and a pointer for private test sessions, driven by words on the standard input:
// move X Y, down CODE, up CODE, click BUTTON, wait MS, sync. The codes are those of
// linux/input-event-codes.h.
#include "fake-input.h"
#include "virtual-input.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QSize>
#include <iostream>
#include <memory>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xcb/xtest.h>
#include <xkbcommon/xkbcommon.h>
struct Device {
    virtual ~Device() = default;
    virtual bool ready() const = 0;
    virtual void move(int x, int y) = 0;
    virtual void key(uint32_t code, bool down) = 0;
    virtual void click(int) {}
    virtual void sync() = 0;
};
const QSize screen = [] {
    const auto size = qgetenv("INPUT_SIZE").split('x');
    return QSize(size.value(0).toInt(), size.value(1).toInt());
}();
class X11 : public Device {
    xcb_connection_t* c = xcb_connect(nullptr, nullptr);
    void send(uint8_t type, uint8_t detail, int x = 0, int y = 0) {
        const auto root = xcb_setup_roots_iterator(xcb_get_setup(c)).data->root;
        xcb_test_fake_input(c, type, detail, 0, root, int16_t(x), int16_t(y), 0);
        xcb_flush(c);
    }

  public:
    bool ready() const override {
        return !xcb_connection_has_error(c);
    }
    void move(int x, int y) override {
        send(XCB_MOTION_NOTIFY, 0, x, y);
    }
    void key(uint32_t code, bool down) override {
        send(down ? XCB_KEY_PRESS : XCB_KEY_RELEASE, uint8_t(code + 8));
    }
    void click(int button) override {
        send(XCB_BUTTON_PRESS, uint8_t(button));
        send(XCB_BUTTON_RELEASE, uint8_t(button));
    }
    void sync() override {
        free(xcb_get_input_focus_reply(c, xcb_get_input_focus(c), nullptr));
    }
};
class Wayland : public Device {
    wl_display* display = wl_display_connect(
        qgetenv("INPUT_DISPLAY").isEmpty() ? nullptr : qgetenv("INPUT_DISPLAY").constData());
    wl_seat* seat = nullptr;
    org_kde_kwin_fake_input* kwin = nullptr;
    zwp_virtual_keyboard_manager_v1* keyboards = nullptr;
    zwlr_virtual_pointer_manager_v1* pointers = nullptr;
    zwp_virtual_keyboard_v1* keyboard = nullptr;
    zwlr_virtual_pointer_v1* pointer = nullptr;
    xkb_state* state = nullptr;
    uint32_t now = 0;
    static void add(void* data, wl_registry* registry, uint32_t id, const char* name,
                    uint32_t version) {
        auto& self = *static_cast<Wayland*>(data);
        const auto take = [&]<typename T>(T*& slot, const wl_interface& type, uint32_t most) {
            if (!strcmp(name, type.name))
                slot = static_cast<T*>(wl_registry_bind(registry, id, &type, std::min(version, most)));
        };
        take(self.seat, wl_seat_interface, 1);
        take(self.kwin, org_kde_kwin_fake_input_interface, 4);
        take(self.keyboards, zwp_virtual_keyboard_manager_v1_interface, 1);
        take(self.pointers, zwlr_virtual_pointer_manager_v1_interface, 1);
    }

  public:
    Wayland() {
        if (!display)
            return;
        static constexpr wl_registry_listener listener{add, [](void*, wl_registry*, uint32_t) {}};
        wl_registry_add_listener(wl_display_get_registry(display), &listener, this);
        wl_display_roundtrip(display);
        if (kwin)
            org_kde_kwin_fake_input_authenticate(kwin, "glim", "test");
        else if (keyboards && pointers) {
            pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(pointers, seat);
            keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(keyboards, seat);
            auto* keymap = xkb_keymap_new_from_names(xkb_context_new(XKB_CONTEXT_NO_FLAGS), nullptr,
                                                     XKB_KEYMAP_COMPILE_NO_FLAGS);
            state = xkb_state_new(keymap);
            const QByteArray text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
            const int fd = memfd_create("keymap", 0);
            if (write(fd, text.constData(), text.size() + 1) == text.size() + 1)
                zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd,
                                               uint32_t(text.size() + 1));
            close(fd);
        }
        wl_display_roundtrip(display);
    }
    bool ready() const override {
        return display && (kwin || keyboard);
    }
    void move(int x, int y) override {
        if (kwin)
            org_kde_kwin_fake_input_pointer_motion_absolute(kwin, wl_fixed_from_int(x),
                                                            wl_fixed_from_int(y));
        else {
            zwlr_virtual_pointer_v1_motion_absolute(pointer, ++now, x, y, screen.width(),
                                                    screen.height());
            zwlr_virtual_pointer_v1_frame(pointer);
        }
        wl_display_flush(display);
    }
    void key(uint32_t code, bool down) override {
        if (kwin)
            org_kde_kwin_fake_input_keyboard_key(kwin, code, down);
        else {
            zwp_virtual_keyboard_v1_key(keyboard, ++now, code, down);
            xkb_state_update_key(state, code + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP);
            zwp_virtual_keyboard_v1_modifiers(
                keyboard, xkb_state_serialize_mods(state, XKB_STATE_MODS_DEPRESSED), 0, 0, 0);
        }
        wl_display_flush(display);
    }
    void sync() override {
        wl_display_roundtrip(display);
    }
};
class Gnome : public Device {
    QString session;
    bool call(const char* method, const QVariantList& arguments = {}) {
        auto message = QDBusMessage::createMethodCall("org.gnome.Mutter.RemoteDesktop", session,
                                                      "org.gnome.Mutter.RemoteDesktop.Session", method);
        message.setArguments(arguments);
        const auto answer = QDBusConnection::sessionBus().call(message);
        if (answer.type() == QDBusMessage::ReplyMessage)
            return true;
        std::cerr << method << ": " << answer.errorMessage().toStdString() << std::endl;
        return false;
    }

  public:
    Gnome() {
        const auto answer = QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(
            "org.gnome.Mutter.RemoteDesktop", "/org/gnome/Mutter/RemoteDesktop",
            "org.gnome.Mutter.RemoteDesktop", "CreateSession"));
        session = answer.arguments().value(0).value<QDBusObjectPath>().path();
        if (!session.isEmpty() && !call("Start"))
            session.clear();
    }
    bool ready() const override {
        return !session.isEmpty();
    }
    void move(int x, int y) override {
        // The corner at the top left would open the overview.
        call("NotifyPointerMotionRelative", {10000., 10000.});
        call("NotifyPointerMotionRelative",
             {double(x + 1 - screen.width()), double(y + 1 - screen.height())});
    }
    void key(uint32_t code, bool down) override {
        call("NotifyKeyboardKeycode", {code, down});
    }
    void click(int) override {
        constexpr int left = 0x110;
        call("NotifyPointerButton", {left, true});
        call("NotifyPointerButton", {left, false});
    }
    void sync() override {}
};
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    std::unique_ptr<Device> device;
    const auto kind = app.arguments().value(1);
    if (kind == "gnome")
        device = std::make_unique<Gnome>();
    else if (kind == "x11")
        device = std::make_unique<X11>();
    else
        device = std::make_unique<Wayland>();
    if (!device->ready())
        return 1;
    std::cout << "ready" << std::endl;
    for (std::string word; std::cin >> word;) {
        int x = 0, y = 0;
        std::cin >> x;
        if (word == "move") {
            std::cin >> y;
            device->move(x, y);
        } else if (word == "click")
            device->click(x);
        else if (word == "wait")
            usleep(x * 1000);
        else if (word == "sync") {
            device->sync();
            std::cout << x << std::endl;
        } else
            device->key(uint32_t(x), word == "down");
    }
}
