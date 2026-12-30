#include "plasma.h"
#include "keystate.h"
#include <KGlobalAccel>
#include <QAction>
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <wayland-client.h>

namespace glim {
namespace {
const QString compositor = "org.kde.KWin";
const QString service = "org.glim.Reader";
const QString scripting = "org.kde.kwin.Scripting";
QDBusMessage scriptCall(const QString& method, const QVariantList& args) {
    auto msg = QDBusMessage::createMethodCall(compositor, "/Scripting", scripting, method);
    msg.setArguments(args);
    return QDBusConnection::sessionBus().call(msg, QDBus::Block, 500);
}
bool runScript(int number) {
    return QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(
        compositor, "/Scripting/Script" + QString::number(number), "org.kde.kwin.Script", "run"));
}
struct KeyState {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    org_kde_kwin_keystate* keys = nullptr;
    std::unique_ptr<QSocketNotifier> events;
    Qt::KeyboardModifiers pressed;
    std::function<void()> notify;
    static void changed(void* data, org_kde_kwin_keystate*, uint32_t key, uint32_t state) {
        static constexpr Qt::KeyboardModifier mods[] = {Qt::AltModifier, Qt::ControlModifier,
                                                        Qt::ShiftModifier, Qt::MetaModifier};
        if (key < 3 || key > 6)
            return;
        auto& self = *static_cast<KeyState*>(data);
        self.pressed.setFlag(mods[key - 3], state == ORG_KDE_KWIN_KEYSTATE_STATE_PRESSED);
        self.notify();
    }
    static void add(void* data, wl_registry* r, uint32_t id, const char* name, uint32_t version) {
        if (strcmp(name, org_kde_kwin_keystate_interface.name) || version < 5)
            return;
        auto& m = *static_cast<KeyState*>(data);
        m.keys = static_cast<org_kde_kwin_keystate*>(
            wl_registry_bind(r, id, &org_kde_kwin_keystate_interface, 5));
        static constexpr org_kde_kwin_keystate_listener listener{changed};
        org_kde_kwin_keystate_add_listener(m.keys, &listener, &m);
        org_kde_kwin_keystate_fetchStates(m.keys);
    }
    void init() {
        display = wl_display_connect(nullptr);
        if (!display)
            return;
        registry = wl_display_get_registry(display);
        static constexpr wl_registry_listener listener{add, [](void*, wl_registry*, uint32_t) {}};
        wl_registry_add_listener(registry, &listener, this);
        wl_display_roundtrip(display);
        wl_display_flush(display);
        events = std::make_unique<QSocketNotifier>(wl_display_get_fd(display), QSocketNotifier::Read);
        QObject::connect(events.get(), &QSocketNotifier::activated, events.get(), [this] {
            if (wl_display_dispatch(display) < 0) {
                events->setEnabled(false);
                pressed = {};
                notify();
            }
        });
    }
    ~KeyState() {
        events.reset();
        if (keys)
            org_kde_kwin_keystate_destroy(keys);
        if (registry)
            wl_registry_destroy(registry);
        if (display)
            wl_display_disconnect(display);
    }
};
Window windowFrom(const QJsonObject& object) {
    auto area = [](const QJsonValue& value) {
        const auto sides = value.toArray();
        return QRect(qRound(sides.at(0).toDouble()), qRound(sides.at(1).toDouble()),
                     qRound(sides.at(2).toDouble()), qRound(sides.at(3).toDouble()));
    };
    Window w{object["id"].toString(), object["app"].toString(), area(object["rect"]), {}, {}};
    w.surface = {object["pid"].toInt(), w.rect, area(object["client"]), area(object["buffer"]),
                 object["scale"].toDouble(1)};
    return w;
}
} // namespace
struct Plasma::State {
    QTemporaryDir scripts;
    KeyState keys;
    std::array<QAction, Chords> actions;
    QString owner;
    bool registered = false, active = false, following = false, switching = false;
};
Plasma::Plasma(std::function<void()> changed)
    : Desktop(std::move(changed)), d(std::make_unique<State>()) {
    d->keys.notify = [this] {
        modifiers = d->keys.pressed;
        this->changed();
    };
    if (qEnvironmentVariableIntValue("KDE_SESSION_VERSION") == 5) {
        fail("Glim reads Wayland windows from Plasma 6 on. With Plasma 5, choose the X11 session when "
             "you log in.");
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    d->owner = bus.interface()->serviceOwner(compositor).value();
    if (d->owner.isEmpty() || !bus.registerService(service))
        return;
    d->registered = true;
    if (!bus.registerObject("/Glim", this, QDBusConnection::ExportAllSlots))
        return;
    for (const QString& name : {QStringLiteral("focus.js"), QStringLiteral("pointer.js")}) {
        if (!d->scripts.isValid() || !QFile::copy(":/assets/" + name, d->scripts.filePath(name))) {
            fail("Could not prepare the KWin scripts");
            return;
        }
    }
    d->keys.init();
    static constexpr std::pair<const char*, const char*> names[Chords] = {
        {"glim_lookup", "Look up text under pointer"},
        {"glim_detail", "Expand the current entry"},
        {"glim_copy_screen", "Copy screen with lookup card"},
        {"glim_print", "Print Screen during lookup"},
        {"glim_region", "Select a screenshot region during lookup"}};
    for (int chord = 0; chord < Chords; ++chord) {
        d->actions[chord].setObjectName(names[chord].first);
        d->actions[chord].setText(names[chord].second);
    }
    connect(KGlobalAccel::self(), &KGlobalAccel::globalShortcutActiveChanged, this,
            [this](QAction* action, bool on) {
                for (int chord = 0; chord < Chords; ++chord)
                    if (action == &d->actions[chord])
                        fired(Chord(chord), on);
            });
    script("pointer", false);
    script("focus", false);
    d->active = script("focus", true);
    if (!d->active)
        fail("KWin window detection unavailable");
}
Plasma::~Plasma() {
    close();
    if (d->registered) {
        if (d->following || d->switching)
            script("pointer", false);
        if (d->active)
            script("focus", false);
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject("/Glim");
        bus.unregisterService(service);
    }
}
bool Plasma::trusted() const {
    return calledFromDBus() && !d->owner.isEmpty() && message().service() == d->owner;
}
bool Plasma::running() {
    const auto bus = QDBusConnection::sessionBus();
    return bus.isConnected() && bus.interface()->isServiceRegistered(compositor).value();
}
QString Plasma::name() const {
    return "KWin Wayland";
}
bool Plasma::available() const {
    return d->active;
}
bool Plasma::reportsKeys() const {
    return d->keys.keys;
}
bool Plasma::script(QString name, bool start) {
    const auto id = "glim-" + name;
    if (!start)
        return QDBusReply<bool>(scriptCall("unloadScript", {id})).value();
    QDBusReply<int> rc = scriptCall("loadScript", {d->scripts.filePath(name + ".js"), id});
    return rc.isValid() && rc.value() >= 0 && runScript(rc.value());
}
void Plasma::Focus(const QString& payload) {
    if (!trusted())
        return;
    auto obj = QJsonDocument::fromJson(payload.toUtf8()).object();
    area = QRect(0, 0, obj["width"].toInt(), obj["height"].toInt());
    apps.clear();
    for (auto item : obj["apps"].toArray())
        if (validName(item.toString()))
            apps << item.toString();
    focus(windowFrom(obj));
}
void Plasma::Point(const QString& payload) {
    if (!trusted())
        return;
    const auto obj = QJsonDocument::fromJson(payload.toUtf8()).object();
    point({obj["x"].toInt(), obj["y"].toInt()},
          obj.contains("window") ? std::optional(windowFrom(obj["window"].toObject())) : std::nullopt);
}
bool Plasma::grab(Chord chord, const QString& keys) {
    auto& action = d->actions[chord];
    auto seq = QKeySequence::fromString(keys, QKeySequence::PortableText);
    auto accel = KGlobalAccel::self();
    // KDE reserves saved shortcuts even when the previous process is gone.
    // Only the exact same component and action may reclaim a reservation.
    const auto component = QCoreApplication::applicationName();
    const auto saved = accel->globalShortcut(component, action.objectName());
    return !seq.isEmpty() &&
           (saved.contains(seq) || KGlobalAccel::isGlobalShortcutAvailable(seq, component)) &&
           accel->setShortcut(&action, {seq}, KGlobalAccel::NoAutoloading) &&
           accel->shortcut(&action).contains(seq);
}
void Plasma::drop(Chord chord) {
    KGlobalAccel::self()->removeAllShortcuts(&d->actions[chord]);
}
// Loads or removes the pointer script without waiting for KWin. A change of mind
// while a request is on its way is handled when the reply arrives.
void Plasma::watch(bool) {
    if (d->switching || d->following == looking())
        return;
    const bool start = looking();
    const QString id = "glim-pointer";
    auto msg = QDBusMessage::createMethodCall(compositor, "/Scripting", scripting,
                                              start ? "loadScript" : "unloadScript");
    msg.setArguments(start ? QVariantList{d->scripts.filePath("pointer.js"), id} : QVariantList{id});
    d->switching = true;
    auto* reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 2000), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, start, reply] {
        reply->deleteLater();
        d->switching = false;
        const QDBusPendingReply<int> loaded = *reply;
        if (start && (loaded.isError() || loaded.value() < 0 || !runScript(loaded.value()))) {
            fail("Could not read the KWin pointer");
            return;
        }
        d->following = start;
        watch(looking());
    });
}
namespace {
QImage capturePixels(QString& issue, const Window* window = nullptr, QRect region = {}) {
    const bool whole = !window;
    if (window && (window->id.isEmpty() || !QRect({}, window->rect.size()).contains(region)))
        return {};
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0)
        return {};
    QDBusUnixFileDescriptor readEnd, writeEnd;
    readEnd.giveFileDescriptor(fds[0]);
    writeEnd.giveFileDescriptor(fds[1]);
    const QString api = "org.kde.KWin.ScreenShot2";
    auto msg = QDBusMessage::createMethodCall(api, "/org/kde/KWin/ScreenShot2", api,
                                              whole ? "CaptureActiveScreen" : "CaptureWindow");
    QVariantMap options{{"include-cursor", whole}, {"native-resolution", true}};
    QVariantList args;
    if (window) {
        // Match frameGeometry and keep occluding applications out of OCR, even during a focus change.
        args << window->id;
        options.insert("include-decoration", true);
        options.insert("include-shadow", false);
    } else
        options.insert("hide-caller-windows", false);
    args << options << QVariant::fromValue(writeEnd);
    msg.setArguments(args);
    QDBusReply<QVariantMap> r =
        QDBusConnection::sessionBus().call(msg, QDBus::Block, whole ? screenshotLimit : 550);
    if (!r.isValid()) {
        issue = "KWin capture: " + r.error().message();
        return {};
    }
    auto info = r.value();
    int w = info.value("width").toInt(), h = info.value("height").toInt(),
        stride = info.value("stride").toInt();
    int fmt = info.value("format").toInt();
    if (w <= 0 || h <= 0 || w > 32768 || h > 8192 || stride < w ||
        qint64(stride) * h > 128 * 1024 * 1024 || fmt <= 0 || fmt >= QImage::NImageFormats)
        return {};
    QByteArray bytes(stride * h, Qt::Uninitialized);
    pollfd fd{fds[0], POLLIN, 0};
    QElapsedTimer deadline;
    deadline.start();
    for (int n = 0; n < bytes.size();) {
        int remaining = (whole ? screenshotLimit : 350) - int(deadline.elapsed());
        if (remaining <= 0 || ::poll(&fd, 1, remaining) <= 0)
            return {};
        auto count = ::read(fd.fd, bytes.data() + n, bytes.size() - n);
        if (count <= 0)
            return {};
        n += count;
    }
    auto image =
        QImage(reinterpret_cast<const uchar*>(bytes.constData()), w, h, stride, QImage::Format(fmt));
    if (image.isNull())
        return {};
    if (whole)
        return image.format() == QImage::Format_RGB32 ? image.copy()
                                                      : image.convertToFormat(QImage::Format_RGB32);
    const auto sx = double(w) / window->rect.width(), sy = double(h) / window->rect.height();
    QImage crop(region.size(), QImage::Format_RGB32);
    QPainter painter(&crop);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(
        QRectF(crop.rect()), image,
        QRectF(region.x() * sx, region.y() * sy, region.width() * sx, region.height() * sy));
    return crop;
}
} // namespace
Capture Plasma::capture(const Window& window) const {
    return [window](QRect region, QString& error) { return capturePixels(error, &window, region); };
}
QImage Plasma::screenshot(const QString&, QString& error) const {
    return capturePixels(error);
}
} // namespace glim
