#include "plasma.h"
#include "keystate.h"
#include <KGlobalAccel>
#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegion>
#include <QScreen>
#include <QSocketNotifier>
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
QString scriptPath(const QString& name) {
    return QCoreApplication::applicationDirPath() + "/../share/glim/" + name + ".js";
}
bool runScript(int number) {
    return QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(
        compositor, "/Scripting/Script" + QString::number(number), "org.kde.kwin.Script", "run"));
}
struct Modifiers {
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
        auto& self = *static_cast<Modifiers*>(data);
        self.pressed.setFlag(mods[key - 3], state == ORG_KDE_KWIN_KEYSTATE_STATE_PRESSED);
        self.notify();
    }
    static void add(void* data, wl_registry* r, uint32_t id, const char* name, uint32_t version) {
        if (strcmp(name, org_kde_kwin_keystate_interface.name) || version < 5)
            return;
        auto& m = *static_cast<Modifiers*>(data);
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
            }
        });
    }
    ~Modifiers() {
        events.reset();
        if (keys)
            org_kde_kwin_keystate_destroy(keys);
        if (registry)
            wl_registry_destroy(registry);
        if (display)
            wl_display_disconnect(display);
    }
};
void unbind(QAction& action) {
    if (action.data().isValid()) {
        KGlobalAccel::self()->removeAllShortcuts(&action);
        action.setData({});
    }
}
struct Window {
    QString id, name;
    QRect rect;
    Surface surface;
    QVector<QRect> covers; // Where other windows hide this one, measured from its corner.
    bool sameAs(const Window& other) const {
        return id == other.id && name == other.name && rect == other.rect;
    }
    static Window from(const QJsonObject& object) {
        auto area = [](const QJsonValue& value) {
            const auto sides = value.toArray();
            return QRect(qRound(sides.at(0).toDouble()), qRound(sides.at(1).toDouble()),
                         qRound(sides.at(2).toDouble()), qRound(sides.at(3).toDouble()));
        };
        Window w{object["id"].toString(), object["app"].toString(), area(object["rect"]), {}, {}};
        w.surface = {object["pid"].toInt(), w.rect, area(object["client"]), area(object["buffer"]),
                     object["scale"].toDouble(1)};
        for (const auto& cover : object["covers"].toArray())
            w.covers << area(cover).translated(-w.rect.topLeft());
        return w;
    }
};
bool readable(const Window& window, const Profile& profile) {
    return !window.id.isEmpty() && validName(window.name) && !window.rect.isEmpty() &&
           profile.enabled && window.name.compare("glim", Qt::CaseInsensitive) != 0;
}
bool plays(const Profile& profile, const QString& app) {
    return profile.mode == "game" || (profile.mode == "auto" && app.startsWith("steam_app_"));
}
} // namespace
struct Plasma::State {
    std::function<void()> changed;
    Modifiers modifiers;
    QAction lookup, expand, copy, print, region;
    Shot pending = Shot::NoneRequested;
    QString owner, hold, reportChord, profileChord;
    Window focused, window; // The window with the keyboard, and the one that is looked at.
    quint32 reportTarget = 0;
    QPoint pointer;
    QElapsedTimer positionWait, retryCopy;
    QString copyError;
    std::shared_ptr<QString> captureError = std::make_shared<QString>();
    QSize desktop;
    quint32 serial = 0x80000000u;
    bool registered = false, active = false, tracking = false, held = false, positioned = false,
         toggle = false, following = false, switching = false, lost = false;
};
Plasma::Plasma(std::function<void()> changed) : d(std::make_unique<State>()) {
    d->changed = std::move(changed);
    d->modifiers.notify = d->changed;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        return;
    d->owner = bus.interface()->serviceOwner(compositor).value();
    if (d->owner.isEmpty() || !bus.registerService(service))
        return;
    d->registered = true;
    if (!bus.registerObject("/Glim", this, QDBusConnection::ExportAllSlots))
        return;
    d->modifiers.init();
    d->lookup.setObjectName("glim_lookup");
    d->lookup.setText("Look up text under pointer");
    d->expand.setObjectName("glim_detail");
    d->expand.setText("Expand the current entry");
    d->copy.setObjectName("glim_copy_screen");
    d->copy.setText("Copy screen with lookup card");
    d->print.setObjectName("glim_print");
    d->print.setText("Print Screen during lookup");
    d->region.setObjectName("glim_region");
    d->region.setText("Select a screenshot region during lookup");
    connect(KGlobalAccel::self(), &KGlobalAccel::globalShortcutActiveChanged, this,
            [this](QAction* action, bool on) {
                if (action == &d->lookup)
                    d->held = on;
                if (on && action && action->data().isValid()) {
                    if (action == &d->copy || action == &d->print)
                        d->pending = Shot::Screen;
                    if (action == &d->region)
                        d->pending = Shot::Region;
                }
                if (action == &d->expand && on)
                    d->toggle = true;
                d->changed();
            });
    script("pointer", false);
    script("focus", false);
    d->active = script("focus", true);
    if (!d->active)
        issue = "KWin window detection unavailable";
}
Plasma::~Plasma() {
    reportProfile({});
    reports(nullptr);
    suspend();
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
bool Plasma::available() const {
    return d->active;
}
bool Plasma::script(QString name, bool start) {
    const auto id = "glim-" + name;
    if (!start)
        return QDBusReply<bool>(scriptCall("unloadScript", {id})).value();
    QDBusReply<int> rc = scriptCall("loadScript", {scriptPath(name), id});
    return rc.isValid() && rc.value() >= 0 && runScript(rc.value());
}
void Plasma::Focus(const QString& payload) {
    if (!trusted())
        return;
    auto obj = QJsonDocument::fromJson(payload.toUtf8()).object();
    d->desktop = QSize(obj["width"].toInt(), obj["height"].toInt());
    apps.clear();
    for (auto item : obj["apps"].toArray())
        if (validName(item.toString()))
            apps << item.toString();
    const auto next = Window::from(obj);
    if (!next.sameAs(d->focused)) {
        d->focused = d->window = next;
        ++d->serial;
        d->held = false;
        track(false);
    }
    d->changed();
}
void Plasma::Point(const QString& payload) {
    if (!trusted() || !d->tracking)
        return;
    const auto obj = QJsonDocument::fromJson(payload.toUtf8()).object();
    d->pointer = {obj["x"].toInt(), obj["y"].toInt()};
    if (obj.contains("window")) {
        auto next = Window::from(obj["window"].toObject());
        next.surface.focused = next.id == d->focused.id;
        if (!next.sameAs(d->window))
            ++d->serial;
        d->window = next;
    }
    d->positioned = true;
    d->lost = false;
    d->changed();
}
bool Plasma::bind(QAction& action, const QString& shortcut, bool optional) {
    if (action.data().toString() == shortcut)
        return true;
    unbind(action);
    auto seq = QKeySequence::fromString(shortcut, QKeySequence::PortableText);
    auto accel = KGlobalAccel::self();
    // KDE reserves saved shortcuts even when the previous process is gone.
    // Only the exact same component and action may reclaim a reservation.
    const auto component = QCoreApplication::applicationName();
    const auto saved = accel->globalShortcut(component, action.objectName());
    const bool available =
        saved.contains(seq) || KGlobalAccel::isGlobalShortcutAvailable(seq, component);
    if (seq.isEmpty() || !available ||
        !accel->setShortcut(&action, {seq}, KGlobalAccel::NoAutoloading) ||
        !accel->shortcut(&action).contains(seq)) {
        if (!optional) {
            issue = shortcut + " is unavailable. Choose a different shortcut.";
            if (&action == &d->copy) {
                d->copyError = issue;
                d->retryCopy.start();
            }
        }
        return false;
    }
    if (&action == &d->copy) {
        if (issue == d->copyError)
            issue.clear();
        d->copyError.clear();
        d->retryCopy.invalidate();
    }
    action.setData(shortcut);
    return true;
}
void Plasma::track(bool active) {
    if (d->tracking == active)
        return;
    d->positioned = false;
    d->tracking = active;
    if (active) {
        d->positionWait.start();
        d->captureError->clear();
    } else
        details(nullptr);
    syncPointer();
}
// Loads or removes the pointer script without waiting for KWin. A change of mind
// while a request is on its way is handled when the reply arrives.
void Plasma::syncPointer() {
    if (d->switching || d->following == d->tracking)
        return;
    const bool start = d->tracking;
    const QString id = "glim-pointer";
    auto msg = QDBusMessage::createMethodCall(compositor, "/Scripting", scripting,
                                              start ? "loadScript" : "unloadScript");
    msg.setArguments(start ? QVariantList{scriptPath("pointer"), id} : QVariantList{id});
    d->switching = true;
    auto* reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 2000), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, start, reply] {
        reply->deleteLater();
        d->switching = false;
        const QDBusPendingReply<int> loaded = *reply;
        if (start && (loaded.isError() || loaded.value() < 0 || !runScript(loaded.value()))) {
            issue = "Could not read the KWin pointer";
            return;
        }
        d->following = start;
        syncPointer();
    });
}
void Plasma::release() {
    unbind(d->lookup);
    unbind(d->expand);
    d->held = false;
    d->hold.clear();
}
void Plasma::suspend() {
    track(false);
    release();
    d->window = d->focused;
}
bool Plasma::pressing(const Config& cfg) const {
    if (d->held)
        return true;
    auto down = [this](const Profile& profile) {
        return profile.enabled && triggerOf(profile.hold).isEmpty() && modifiersDown(profile.hold);
    };
    return d->modifiers.pressed &&
           (down(cfg.standard) || std::any_of(cfg.apps.cbegin(), cfg.apps.cend(), down));
}
bool Plasma::elsewhere() const {
    return d->window.id != d->focused.id;
}
bool Plasma::seeking() const {
    return d->tracking && !d->positioned && !d->lost;
}
void Plasma::follow(const Config& cfg) {
    const bool pressed = pressing(cfg);
    if (pressed && d->tracking && !d->positioned && d->positionWait.elapsed() > 250) {
        d->lost = true;
        track(false);
    }
    track(pressed);
    if (pressed)
        return;
    d->lost = false;
    // The window that was read last stays ready for the next look. A game prepares its text
    // while it has the focus, and a window with other keys must not take over the keyboard.
    const auto mine = cfg.profile(d->focused.name), other = cfg.profile(d->window.name);
    if (elsewhere() &&
        (!readable(d->window, other) || plays(mine, d->focused.name) || mine.hold != other.hold)) {
        d->window = d->focused;
        ++d->serial;
    }
}
Target Plasma::target(const Config& cfg, bool foreign) {
    if (!d->active || !cfg.native) {
        suspend();
        return {};
    }
    follow(cfg);
    const auto& w = d->window;
    const auto profile = cfg.profile(w.name);
    if ((foreign && !elsewhere()) || !readable(w, profile)) {
        release();
        return {};
    }
    if (d->hold != profile.hold) {
        release();
        issue.clear();
        d->hold = profile.hold;
        if (!triggerOf(d->hold).isEmpty())
            bind(d->lookup, d->hold);
        else if (!d->modifiers.keys)
            issue = "Choose a shortcut with a letter on this desktop";
    }
    return {.id = d->serial,
            .name = w.name,
            .size = w.rect.size(),
            .keys = profile,
            .wayland = true,
            .game = plays(profile, w.name),
            .surface = w.surface};
}
bool Plasma::modifiersDown(const QString& hold) const {
    if (!d->modifiers.keys || !d->modifiers.pressed)
        return false;
    const auto seq = QKeySequence::fromString(hold + "+A", QKeySequence::PortableText);
    if (seq.isEmpty())
        return false;
    const auto mods = seq[0].keyboardModifiers();
    const auto pressed = d->modifiers.pressed;
    const auto extra = pressed & ~mods;
    const bool composing =
        d->region.data().isValid() && !(extra & ~(Qt::ShiftModifier | Qt::MetaModifier));
    return mods && (pressed == mods || (composing && (pressed & mods) == mods));
}
Pointer Plasma::pollNative(const Target& t) {
    const bool held = triggerOf(t.keys.hold).isEmpty() ? modifiersDown(t.keys.hold) : d->held;
    // Bind on the modifier edge, before pointer delivery, OCR or translation.
    if (held)
        reports(&t);
    auto pos = d->pointer - d->window.rect.topLeft();
    auto absolute = d->pointer;
    auto screen = QGuiApplication::primaryScreen();
    if (screen && !d->desktop.isEmpty()) {
        auto area = screen->virtualGeometry();
        absolute = area.topLeft() +
                   QPoint(qRound(double(d->pointer.x()) * area.width() / d->desktop.width()),
                          qRound(double(d->pointer.y()) * area.height() / d->desktop.height()));
    }
    const bool ready = d->positioned && d->window.rect.contains(d->pointer);
    auto shot = ready || !held ? takeShot() : Shot::NoneRequested;
    if (!held && !d->reportChord.isEmpty())
        reports(nullptr);
    return {pos,      held && ready, std::exchange(d->toggle, false),
            absolute, shot,          held && !d->positioned};
}
void Plasma::details(const Target* app) {
    if (!app) {
        unbind(d->expand);
        d->toggle = false;
    } else
        bind(d->expand, modifiersOf(app->keys.hold) + "+" + app->keys.expand);
}
void Plasma::reportProfile(const Target& app) {
    if (app.id == d->reportTarget) {
        if (!d->profileChord.isEmpty() && d->retryCopy.isValid() && d->retryCopy.elapsed() >= 2000)
            bind(d->copy, d->profileChord);
        return;
    }
    d->reportTarget = app.id;
    d->pending = Shot::NoneRequested;
    // With a modifier-only hold the report chord already includes the entire
    // trigger. Register it once for the focused profile, before the first press.
    QString chord;
    if (app.id && triggerOf(app.keys.hold).isEmpty())
        chord = modifiersOf(app.keys.hold) + "+" + app.keys.screenshot;
    if (chord == d->profileChord)
        return;
    d->profileChord = chord;
    if (chord.isEmpty()) {
        unbind(d->copy);
        if (issue == d->copyError)
            issue.clear();
        d->copyError.clear();
        d->retryCopy.invalidate();
    } else
        bind(d->copy, chord);
}
void Plasma::reports(const Target* app) {
    if (!app) {
        d->reportChord.clear();
        if (d->profileChord.isEmpty())
            unbind(d->copy);
        unbind(d->print);
        unbind(d->region);
        return;
    }
    const auto chord = app->keys.hold + "+" + app->keys.screenshot;
    if (chord == d->reportChord)
        return;
    d->reportChord = chord;
    const auto mods = modifiersOf(app->keys.hold);
    if (d->profileChord.isEmpty())
        bind(d->copy, mods + "+" + app->keys.screenshot);
    // Leave KDE's normal shortcuts in place. Only add free chords with the extra Alt.
    if (mods == "Alt") {
        bind(d->print, "Alt+Print", true);
        bind(d->region, "Meta+Alt+Shift+S", true);
    }
}
Shot Plasma::takeShot() {
    return std::exchange(d->pending, Shot::NoneRequested);
}
namespace {
QImage capturePixels(QRect region, QString& issue) {
    bool whole = region.isEmpty();
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0)
        return {};
    QDBusUnixFileDescriptor readEnd, writeEnd;
    readEnd.giveFileDescriptor(fds[0]);
    writeEnd.giveFileDescriptor(fds[1]);
    const QString api = "org.kde.KWin.ScreenShot2";
    auto msg = QDBusMessage::createMethodCall(api, "/org/kde/KWin/ScreenShot2", api,
                                              whole ? "CaptureActiveScreen" : "CaptureArea");
    const QVariantMap options{
        {"include-cursor", whole}, {"native-resolution", true}, {"hide-caller-windows", !whole}};
    QVariantList args;
    if (!whole)
        args = {region.x(), region.y(), uint(region.width()), uint(region.height())};
    args << options << QVariant::fromValue(writeEnd);
    msg.setArguments(args);
    QDBusReply<QVariantMap> r = QDBusConnection::sessionBus().call(msg, QDBus::Block, 550);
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
        int remaining = 350 - int(deadline.elapsed());
        if (remaining <= 0 || ::poll(&fd, 1, remaining) <= 0)
            return {};
        auto count = ::read(fd.fd, bytes.data() + n, bytes.size() - n);
        if (count <= 0)
            return {};
        n += count;
    }
    auto image =
        QImage(reinterpret_cast<const uchar*>(bytes.constData()), w, h, stride, QImage::Format(fmt));
    auto copy = image.convertToFormat(QImage::Format_RGB32);
    if (copy.constBits() == image.constBits())
        copy = copy.copy();
    return whole ? copy : copy.scaled(region.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
// Text of a window on top does not belong to the one under the pointer. It gives way to the
// commonest colour around it, so that it reads as empty space.
void hide(const QVector<QRect>& covers, QRect region, QImage& image) {
    QRegion covered;
    for (const auto& cover : covers)
        covered += cover.intersected(region).translated(-region.topLeft());
    if (covered.isEmpty() || image.isNull())
        return;
    QHash<QRgb, int> colours;
    constexpr int step = 5;
    for (const auto& part : QRegion(image.rect()) - covered)
        for (int y = part.top(); y <= part.bottom(); y += step)
            for (int x = part.left(); x <= part.right(); x += step)
                ++colours[image.pixel(x, y)];
    const auto common = std::ranges::max_element(colours);
    if (common == colours.end())
        return;
    QPainter painter(&image);
    for (const auto& part : covered)
        painter.fillRect(part, QColor(common.key()));
}
} // namespace
Camera Plasma::camera() const {
    return [origin = d->window.rect.topLeft(), covers = d->window.covers,
            error = d->captureError](QRect region) -> QImage {
        if (region.isEmpty())
            return {};
        QString problem;
        auto image = capturePixels(region.translated(origin), problem);
        if (!problem.isEmpty())
            QMetaObject::invokeMethod(
                qApp, [error, problem] { *error = problem; }, Qt::QueuedConnection);
        else
            hide(covers, region, image);
        return image;
    };
}
bool Plasma::reportsKeys() const {
    return d->modifiers.keys;
}
QString Plasma::trouble() const {
    return issue.isEmpty() ? *d->captureError : issue;
}
QImage Plasma::screenshot(QString& error) {
    return capturePixels({}, error);
}
} // namespace glim
