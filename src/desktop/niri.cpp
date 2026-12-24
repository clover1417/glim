#include "niri.h"
#include "keysym.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
namespace glim {
struct Keystroke {
    uint symbol, modifiers;
};
static QDBusArgument& operator<<(QDBusArgument& argument, const Keystroke& stroke) {
    argument.beginStructure();
    argument << stroke.symbol << stroke.modifiers;
    argument.endStructure();
    return argument;
}
static const QDBusArgument& operator>>(const QDBusArgument& argument, Keystroke& stroke) {
    argument.beginStructure();
    argument >> stroke.symbol >> stroke.modifiers;
    argument.endStructure();
    return argument;
}
} // namespace glim
Q_DECLARE_METATYPE(glim::Keystroke)
namespace glim {
namespace {
const QString service = "org.freedesktop.a11y.Manager", path = "/org/freedesktop/a11y/Manager",
              api = "org.freedesktop.a11y.KeyboardMonitor";
enum Mask : uint {
    ShiftMask = 1,
    LockMask = 2,
    ControlMask = 4,
    AltMask = 8,
    NumMask = 16,
    MetaMask = 64
};
bool call(const QString& method, const QVariantList& arguments = {}) {
    auto message = QDBusMessage::createMethodCall(service, path, api, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, 500).type() ==
           QDBusMessage::ReplyMessage;
}
uint maskOf(uint symbol) {
    switch (symbol) {
    case XK_Alt_L:
    case XK_Alt_R:
    case XK_Meta_L:
    case XK_Meta_R:
        return AltMask;
    case XK_Control_L:
    case XK_Control_R:
        return ControlMask;
    case XK_Shift_L:
    case XK_Shift_R:
        return ShiftMask;
    case XK_Super_L:
    case XK_Super_R:
        return MetaMask;
    }
    return 0;
}
QRect boxOf(const QJsonValue& corner, const QJsonValue& offset, const QJsonValue& size) {
    return {qRound(corner[0].toDouble() + offset[0].toDouble()),
            qRound(corner[1].toDouble() + offset[1].toDouble()), size[0].toInt(), size[1].toInt()};
}
} // namespace
QVector<Window> Niri::visible(const QJsonArray& windows, const QJsonArray& workspaces,
                              const QJsonObject& outputs) {
    QVector<Window> tiled, floating;
    for (const auto& item : workspaces) {
        const auto workspace = item.toObject();
        if (!workspace["is_active"].toBool())
            continue;
        const auto logical = outputs[workspace["output"].toString()]["logical"];
        const QRect screen(logical["x"].toInt(), logical["y"].toInt(), logical["width"].toInt(),
                           logical["height"].toInt());
        const double scale = logical["scale"].toDouble(1);
        Window together;
        for (const auto& entry : windows) {
            const auto window = entry.toObject();
            if (window["workspace_id"] != workspace["id"])
                continue;
            const auto layout = window["layout"], corner = layout["tile_pos_in_workspace_view"];
            Window found{QString::number(window["id"].toInteger()),
                         window["app_id"].toString(),
                         window["title"].toString(),
                         screen,
                         {},
                         {},
                         {}};
            found.surface.focused = window["is_focused"].toBool();
            found.surface.scale = scale;
            if (corner.isArray()) {
                found.rect = boxOf(corner, layout["window_offset_in_tile"], layout["window_size"])
                                 .translated(screen.topLeft());
                found.surface = {window["pid"].toInt(), found.rect, found.rect, found.rect, scale,
                                 found.surface.focused};
                (window["is_floating"].toBool() ? floating : tiled).append(found);
                continue;
            }
            const auto others = together.others + QStringList{found.name};
            if (together.id.isEmpty() || window["id"] == workspace["active_window_id"] ||
                found.surface.focused)
                together = found;
            together.others = others;
        }
        if (!together.id.isEmpty()) {
            together.surface.frame = together.surface.client = together.surface.buffer = screen;
            tiled.prepend(together);
        }
    }
    return tiled + floating;
}
Niri::Niri(std::function<void()> changed) : Overlay(std::move(changed)) {
    qDBusRegisterMetaType<Keystroke>();
    qDBusRegisterMetaType<QList<Keystroke>>();
    connect(&events, &QLocalSocket::readyRead, this, [this] {
        while (events.canReadLine())
            hear(events.readLine());
    });
    connect(&events, &QLocalSocket::disconnected, this, [this] {
        running = false;
        focus({});
    });
    connect(&events, &QLocalSocket::connected, this, [this] {
        events.write("\"EventStream\"\n");
        running = true;
        survey();
    });
    settle.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, &Niri::survey);
    events.call();
    if (!events.waitForConnected(500))
        return;
    QDBusConnection::sessionBus().connect(service, path, api, "KeyEvent", this,
                                          SLOT(key(bool, uint, uint, uint, ushort)));
    keyboard = call("WatchKeyboard");
    if (!keyboard)
        fail("Glim needs niri 25.08 or newer, started as a session");
}
Niri::~Niri() {
    events.disconnect(this);
    close();
    if (keyboard)
        call("UnwatchKeyboard");
}
QString Niri::name() const {
    return "niri";
}
bool Niri::available() const {
    return running && keyboard;
}
bool Niri::reportsKeys() const {
    return keyboard;
}
QJsonValue Niri::request(const QByteArray& name) const {
    QLocalSocket socket;
    socket.connectToServer(qEnvironmentVariable("NIRI_SOCKET"));
    if (!socket.waitForConnected(200))
        return {};
    socket.write('"' + name + "\"\n");
    const QDeadlineTimer deadline(400);
    while (!socket.canReadLine() && !deadline.hasExpired())
        socket.waitForReadyRead(int(deadline.remainingTime()));
    return QJsonDocument::fromJson(socket.readLine())
        .object()["Ok"]
        .toObject()[QString::fromLatin1(name)];
}
void Niri::hear(const QByteArray& event) {
    const auto keys = QJsonDocument::fromJson(event).object().keys();
    const auto kind = keys.value(0);
    if (kind == "WindowFocusChanged")
        settle.start(0);
    else if (kind.startsWith("Window") || kind.startsWith("Workspace"))
        settle.start(20);
}
void Niri::survey() {
    const auto list = request("Windows"), workspaces = request("Workspaces"),
               outputs = request("Outputs");
    if (!list.isArray() || !workspaces.isArray() || !outputs.isObject()) {
        if (running)
            settle.start(busy);
        return;
    }
    const auto windows = list.toArray();
    apps.clear();
    for (const auto& window : windows)
        if (const auto name = window.toObject()["app_id"].toString();
            validName(name) && !apps.contains(name))
            apps << name;
    place(visible(windows, workspaces.toArray(), outputs.toObject()));
}
// niri tells about every key. Only the modifiers and the keys of Glim are looked at.
void Niri::key(bool released, uint state, uint symbol, uint, ushort) {
    if (const uint own = maskOf(symbol)) {
        const uint mask = released ? state & ~own : state | own;
        Qt::KeyboardModifiers now;
        now.setFlag(Qt::AltModifier, mask & AltMask);
        now.setFlag(Qt::ControlModifier, mask & ControlMask);
        now.setFlag(Qt::ShiftModifier, mask & ShiftMask);
        now.setFlag(Qt::MetaModifier, mask & MetaMask);
        if (std::exchange(modifiers, now) != now)
            changed();
        return;
    }
    for (int chord = 0; chord < Chords; ++chord)
        if (const auto& stroke = strokes[chord];
            stroke.symbol && stroke.symbol == symbol &&
            (released || stroke.modifiers == (state & ~(LockMask | NumMask))))
            return fired(Chord(chord), !released);
}
bool Niri::claim() const {
    QList<Keystroke> list;
    for (const auto& stroke : strokes)
        if (stroke.symbol)
            for (const uint locks : {0u, uint(LockMask), uint(NumMask), LockMask | NumMask})
                list.append({stroke.symbol, stroke.modifiers | locks});
    return call("SetKeyGrabs", {QVariant::fromValue(QList<uint>{}), QVariant::fromValue(list)});
}
bool Niri::grab(Chord chord, const QString& keys) {
    if (chord == Region || !keyboard)
        return false;
    auto parts = keys.split('+');
    const auto last = parts.takeLast();
    Stroke stroke{keysym(last), 0};
    for (const auto& part : parts)
        stroke.modifiers |= part == "Alt"     ? AltMask
                            : part == "Ctrl"  ? ControlMask
                            : part == "Shift" ? ShiftMask
                                              : MetaMask;
    strokes[chord] = stroke;
    return claim();
}
void Niri::drop(Chord chord) {
    strokes[chord] = {};
    claim();
}
} // namespace glim
