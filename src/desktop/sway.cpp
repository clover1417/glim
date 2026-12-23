#include "sway.h"
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
namespace glim {
namespace {
constexpr char magic[] = "i3-ipc";
constexpr int header = 14;
enum Message : quint32 {
    Command = 0,
    Subscribe = 2,
    Tree = 4,
    WorkspaceEvent = 0x80000000u,
    BindingEvent = 0x80000005u
};
QByteArray packed(quint32 type, const QByteArray& text) {
    const quint32 head[] = {quint32(text.size()), type};
    return QByteArray(magic, 6) + QByteArray(reinterpret_cast<const char*>(head), 8) + text;
}
// Takes one complete message out of the buffer.
bool unpack(QByteArray& buffer, quint32& type, QByteArray& text) {
    if (buffer.size() < header)
        return false;
    quint32 head[2];
    memcpy(head, buffer.constData() + 6, 8);
    if (buffer.size() < qsizetype(header) + head[0])
        return false;
    type = head[1];
    text = buffer.mid(header, head[0]);
    buffer.remove(0, header + head[0]);
    return true;
}
QRect rectOf(const QJsonValue& value) {
    return {value["x"].toInt(), value["y"].toInt(), value["width"].toInt(), value["height"].toInt()};
}
QString spelled(const QString& keys) {
    auto parts = keys.split('+');
    for (auto& part : parts)
        part = part == "Meta"     ? "Mod4"
               : part == "Alt"    ? "Mod1"
               : part == "Space"  ? "space"
               : part.size() == 1 ? part.toLower()
                                  : part;
    return parts.join('+');
}
} // namespace
QVector<Window> Sway::visible(const QJsonObject& tree) {
    QVector<Window> tiled, floating;
    auto visit = [&](auto& self, const QJsonObject& node, double scale, bool above) -> void {
        if (node["type"].toString() == "output")
            scale = node["scale"].toDouble(1);
        if (node["pid"].toInt() && node["visible"].toBool()) {
            const auto frame = rectOf(node["rect"]), inside = rectOf(node["window_rect"]);
            const auto xwayland = node["window_properties"]["class"].toString();
            Window window{QString::number(node["id"].toInteger()),
                          node["app_id"].toString(xwayland),
                          node["name"].toString(),
                          inside.isEmpty() ? frame : inside.translated(frame.topLeft()),
                          {},
                          {}};
            window.surface = {node["pid"].toInt(), frame, window.rect,
                              window.rect,         scale, node["focused"].toBool()};
            (above ? floating : tiled).append(window);
        }
        for (const auto& child : node["nodes"].toArray())
            self(self, child.toObject(), scale, above);
        for (const auto& child : node["floating_nodes"].toArray())
            self(self, child.toObject(), scale, true);
    };
    visit(visit, tree, 1, false);
    return tiled + floating;
}
Sway::Sway(std::function<void()> changed) : Overlay(std::move(changed)) {
    connect(&events, &QLocalSocket::readyRead, this, [this] {
        buffer += events.readAll();
        quint32 type;
        QByteArray text;
        while (unpack(buffer, type, text))
            hear(type, text);
    });
    // Sway hangs up on a program that falls behind, which many title changes at once can cause.
    connect(&events, &QLocalSocket::disconnected, this, [this] {
        running = false;
        modifiers = {};
        focus({});
        retry.start();
    });
    connect(&events, &QLocalSocket::connected, this, [this] {
        buffer.clear();
        events.write(packed(Subscribe, R"(["window","workspace","output","binding"])"));
        running = true;
        survey();
    });
    retry.setInterval(500);
    connect(&retry, &QTimer::timeout, this, [this] {
        if (events.state() == QLocalSocket::UnconnectedState)
            events.connectToServer(qEnvironmentVariable("SWAYSOCK"));
        else
            retry.stop();
    });
    settle.setInterval(20);
    settle.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, [this] {
        if (!looking())
            survey();
    });
    // Sway stops reporting a key once another one is pressed. The clear surface asks for the
    // keyboard shortly before the card opens and then sees for itself.
    patience.setSingleShot(true);
    connect(&patience, &QTimer::timeout, this, [this] {
        takeKeyboard();
        pace.start();
    });
    pace.setInterval(8);
    connect(&pace, &QTimer::timeout, this, &Sway::check);
    // Sway looks at what is under the pointer before a new surface has its size, and again only
    // when the pointer moves. This is a move by nothing.
    nudge.setInterval(5);
    connect(&nudge, &QTimer::timeout, this, [this] {
        if (knowsPointer() || !run("seat - cursor move 0 0"))
            nudge.stop();
    });
    events.connectToServer(qEnvironmentVariable("SWAYSOCK"));
    events.waitForConnected(500);
}
Sway::~Sway() {
    events.disconnect(this);
    close();
    if (running)
        forget();
}
QString Sway::name() const {
    return "Sway";
}
bool Sway::available() const {
    return running;
}
bool Sway::reportsKeys() const {
    return running;
}
QByteArray Sway::request(quint32 type, const QByteArray& text) const {
    QLocalSocket socket;
    socket.connectToServer(qEnvironmentVariable("SWAYSOCK"));
    if (!socket.waitForConnected(200))
        return {};
    socket.write(packed(type, text));
    QByteArray data, answer;
    const QDeadlineTimer deadline(400);
    while (!unpack(data, type, answer) && !deadline.hasExpired())
        if (socket.waitForReadyRead(int(deadline.remainingTime())))
            data += socket.readAll();
    return answer;
}
bool Sway::run(const QString& command) const {
    const auto results = QJsonDocument::fromJson(request(Command, command.toUtf8())).array();
    return !results.isEmpty() && std::ranges::all_of(results, [](const QJsonValue& result) {
        return result["success"].toBool();
    });
}
void Sway::hear(quint32 type, const QByteArray& text) {
    if (type < WorkspaceEvent)
        return;
    const auto event = QJsonDocument::fromJson(text).object();
    const auto change = event["change"].toString();
    if (type == BindingEvent) {
        const auto words = event["binding"]["command"].toString().split(' ');
        if (words.size() != 4 || words[1] != "glim") {
            // A shortcut of the desktop itself.
            typed();
            return;
        }
        const bool down = words[3] == "down";
        if (listened.contains(words[2])) {
            modifiers = {};
            if (down)
                for (const auto& part : keys)
                    modifiers |= part == "Alt"     ? Qt::AltModifier
                                 : part == "Ctrl"  ? Qt::ControlModifier
                                 : part == "Shift" ? Qt::ShiftModifier
                                                   : Qt::MetaModifier;
            this->changed();
            return;
        }
        const auto chord = Chord(std::ranges::find(taken, words[2]) - taken.begin());
        // The key ends the reports about the modifiers.
        if (looking() && chord != Hold)
            patience.start(0);
        if (chord != Chords)
            fired(chord, down);
    } else if (type == WorkspaceEvent && change == "reload") {
        // The new configuration starts without anything Glim had added.
        listened.clear();
        releases.clear();
        keys.clear();
        close();
        survey();
    } else if (change != "title")
        settle.start(change == "focus" ? 0 : 20);
}
void Sway::survey() {
    const auto windows = visible(QJsonDocument::fromJson(request(Tree)).object());
    apps.clear();
    for (const auto& window : windows)
        if (validName(window.name) && !apps.contains(window.name))
            apps << window.name;
    place(windows);
}
void Sway::typed() {
    if (!modifiers)
        return;
    modifiers = {};
    changed();
}
void Sway::check() {
    if (!hasKeyboard())
        return;
    const auto now = QGuiApplication::queryKeyboardModifiers() &
                     (Qt::AltModifier | Qt::ControlModifier | Qt::ShiftModifier | Qt::MetaModifier);
    if (std::exchange(modifiers, now) != now)
        changed();
}
void Sway::watch(bool on) {
    patience.stop();
    pace.stop();
    nudge.stop();
    Overlay::watch(on);
    if (on && looking()) {
        patience.start(std::max(0, delay() - 30));
        nudge.start();
    } else if (!on)
        settle.start();
}
// Every way to press the modifiers is a shortcut of its own, because the last key is the one
// that counts.
void Sway::listen(const QString& chord) {
    const auto wanted = modifiersOf(chord).split('+', Qt::SkipEmptyParts);
    if (wanted == keys)
        return;
    forget();
    keys = wanted;
    for (const auto& last : keys) {
        auto combination = keys;
        combination.removeOne(last);
        combination << (last == "Ctrl" ? "Control" : last == "Meta" ? "Super" : last);
        for (const auto* side : {"_L", "_R"})
            listened << spelled(combination.join('+') + side);
    }
    for (const auto& combination : listened)
        bind(combination);
}
void Sway::forget() {
    for (const auto& combination : std::exchange(listened, {}))
        unbind(combination);
    keys.clear();
}
bool Sway::bind(const QString& combination) {
    const auto command = QStringLiteral("bindsym --no-warn %1 %2 nop glim %2 %3");
    // Sway crashes when the shortcut for letting a key go is removed or replaced while that key is
    // down. It does nothing by itself, so it stays.
    if (!releases.contains(combination) && run(command.arg("--release", combination, "up")))
        releases.insert(combination);
    return run(command.arg("--no-repeat", combination, "down"));
}
void Sway::unbind(const QString& combination) const {
    run("unbindsym --no-repeat " + combination);
}
bool Sway::grab(Chord chord, const QString& shortcut) {
    if (chord == Region)
        return false;
    listen(shortcut);
    taken[chord] = spelled(shortcut);
    return bind(taken[chord]);
}
void Sway::drop(Chord chord) {
    unbind(std::exchange(taken[chord], {}));
}
} // namespace glim
