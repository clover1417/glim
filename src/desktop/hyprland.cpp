#include "hyprland.h"
#include <QDeadlineTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
namespace glim {
namespace {
constexpr const char* names[] = {"hold", "expand", "copy", "print", "region"};
QString spelled(const QString& keys) {
    auto parts = keys.split('+');
    for (auto& part : parts)
        part = part == "Meta" ? "SUPER" : part == "Space" ? "space" : part;
    return parts.join(" + ");
}
QRect areaOf(const QJsonObject& monitor) {
    QSizeF size(monitor["width"].toInt(), monitor["height"].toInt());
    if (monitor["transform"].toInt() % 2)
        size.transpose();
    const double scale = std::max(.1, monitor["scale"].toDouble(1));
    return {QPoint(monitor["x"].toInt(), monitor["y"].toInt()), (size / scale).toSize()};
}
// Special workspaces have no number since Hyprland 0.57.
QString placeOf(const QJsonValue& workspace) {
    const auto address = workspace["address"].toString();
    const int number = workspace["id"].toInt();
    return address.isEmpty() && number ? QString::number(number) : address;
}
} // namespace
QVector<Window> Hyprland::visible(const QJsonArray& clients, const QJsonArray& monitors) {
    struct Placed {
        int height;
        Window window;
    };
    QVector<Placed> placed;
    for (const auto& item : monitors) {
        const auto monitor = item.toObject();
        const auto normal = placeOf(monitor["activeWorkspace"]),
                   special = placeOf(monitor["specialWorkspace"]);
        for (const auto& entry : clients) {
            const auto client = entry.toObject();
            const auto workspace = placeOf(client["workspace"]);
            const bool pinned = client["pinned"].toBool(),
                       above = !special.isEmpty() && workspace == special;
            if (client["monitor"].toInt() != monitor["id"].toInt() || client["hidden"].toBool() ||
                !client["mapped"].toBool() || !(workspace == normal || above || pinned))
                continue;
            const bool full = client["fullscreen"].toInt(), floating = client["floating"].toBool();
            // A full screen window hides the others of its workspace, except those placed on it.
            const int height = (above ? 10 : 0) + (pinned                                        ? 4
                                                   : full                                        ? 2
                                                   : floating && client["allowedOverFullscreen"]
                                                                     .toBool()                   ? 3
                                                   : floating                                    ? 1
                                                                                                 : 0);
            const auto at = client["at"].toArray(), size = client["size"].toArray();
            Window window{client["stableId"].toString(), client["class"].toString(),
                          client["title"].toString(),
                          QRect(at.at(0).toInt(), at.at(1).toInt(), size.at(0).toInt(), size.at(1).toInt()),
                          {}, {}};
            window.surface = {client["pid"].toInt(), window.rect, window.rect, window.rect,
                              monitor["scale"].toDouble(1), client["focusHistoryID"].toInt() == 0};
            placed.append({height, window});
        }
    }
    std::ranges::stable_sort(placed, {}, &Placed::height);
    QVector<Window> result;
    for (auto& [height, window] : placed)
        result.append(std::move(window));
    return result;
}
Hyprland::Hyprland(std::function<void()> changed)
    : Desktop(std::move(changed)),
      folder(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/" +
             qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + "/"),
      pixels(std::make_shared<WaylandCapture>()) {
    connect(&events, &QLocalSocket::readyRead, this, [this] {
        while (events.canReadLine())
            hear(events.readLine().trimmed());
    });
    connect(&events, &QLocalSocket::disconnected, this, [this] {
        running = false;
        modifiers = {};
        focus({});
    });
    pace.setInterval(8);
    pace.setTimerType(Qt::PreciseTimer);
    connect(&pace, &QTimer::timeout, this, &Hyprland::look);
    // Closing or moving a window announces several changes at once.
    settle.setInterval(20);
    settle.setSingleShot(true);
    connect(&settle, &QTimer::timeout, this, &Hyprland::survey);
    events.connectToServer(folder + ".socket2.sock", QIODevice::ReadOnly);
    running = events.waitForConnected(500) && install();
    if (running)
        survey();
}
Hyprland::~Hyprland() {
    events.disconnect(this);
    close();
    if (running)
        ask("eval glim.clear()");
}
QString Hyprland::name() const {
    return "Hyprland";
}
bool Hyprland::available() const {
    return running;
}
bool Hyprland::reportsKeys() const {
    return running;
}
QByteArray Hyprland::ask(const QByteArray& request) const {
    QLocalSocket socket;
    socket.connectToServer(folder + ".socket.sock");
    if (!socket.waitForConnected(200))
        return {};
    socket.write(request);
    QByteArray answer;
    const QDeadlineTimer deadline(400);
    while (socket.state() == QLocalSocket::ConnectedState && !deadline.hasExpired())
        if (socket.waitForReadyRead(int(deadline.remainingTime())))
            answer += socket.readAll();
    return answer + socket.readAll();
}
bool Hyprland::install() {
    QFile script(":/assets/hyprland.lua");
    if (!script.open(QIODevice::ReadOnly))
        return false;
    const auto answer = ask("repl " + script.readAll()).trimmed();
    if (answer.split(' ').size() == 3)
        return true;
    fail("Glim needs Hyprland 0.56 or newer with a Lua configuration");
    return false;
}
void Hyprland::hear(const QByteArray& event) {
    const auto split = event.indexOf(">>");
    const auto kind = event.left(split), text = event.mid(split + 2);
    if (kind == "custom") {
        const auto words = text.split(' ');
        if (words.size() != 3 || words.at(0) != "glim")
            return;
        for (int chord = 0; chord < Chords; ++chord)
            if (words.at(1) == names[chord])
                return fired(Chord(chord), words.at(2) == "down");
        look();
    } else if (kind == "configreloaded") {
        // The new configuration starts without anything Glim had added.
        running = install();
        close();
        survey();
    } else if (kind == "activewindowv2")
        survey();
    else if (!kind.startsWith("windowtitle") && kind != "activewindow" && kind != "activelayout" &&
             kind != "submap" && kind != "screencast" && kind != "screencastv2")
        settle.start();
}
void Hyprland::survey() {
    const auto clients = QJsonDocument::fromJson(ask("j/clients")).array(),
               monitors = QJsonDocument::fromJson(ask("j/monitors")).array();
    area = {};
    for (const auto& monitor : monitors)
        area |= areaOf(monitor.toObject());
    apps.clear();
    for (const auto& client : clients)
        if (const auto name = client.toObject()["class"].toString();
            validName(name) && !apps.contains(name))
            apps << name;
    stack = visible(clients, monitors);
    const auto active = std::ranges::find_if(stack, [](const auto& w) { return w.surface.focused; });
    focus(active == stack.end() ? Window{} : *active);
}
void Hyprland::look() {
    const auto words = ask("repl return glim.look()").trimmed().split(' ');
    if (words.size() != 3)
        return;
    const int held = words[0].toInt();
    Qt::KeyboardModifiers now;
    now.setFlag(Qt::AltModifier, held & 1);
    now.setFlag(Qt::ControlModifier, held & 2);
    now.setFlag(Qt::ShiftModifier, held & 4);
    now.setFlag(Qt::MetaModifier, held & 8);
    const bool other = now != modifiers;
    modifiers = now;
    if (!looking()) {
        if (other)
            changed();
        return;
    }
    const QPoint at(words[1].toInt(), words[2].toInt());
    const auto top = std::find_if(stack.crbegin(), stack.crend(),
                                  [at](const auto& window) { return window.rect.contains(at); });
    point(at, top == stack.crend() ? Window{} : *top);
}
void Hyprland::watch(bool on) {
    if (!on) {
        pace.stop();
        return;
    }
    survey();
    // The window can have changed its size without an announcement.
    if (!looking())
        return;
    pace.start();
    QMetaObject::invokeMethod(this, &Hyprland::look, Qt::QueuedConnection);
}
bool Hyprland::grab(Chord chord, const QString& keys) {
    // The desktop has no region screenshot of its own that Glim could extend.
    if (chord == Region)
        return false;
    const auto request = QString(R"(repl return glim.grab("%1", "%2") or "ready")")
                             .arg(QLatin1String(names[chord]), spelled(keys));
    return ask(request.toUtf8()).trimmed() == "ready";
}
void Hyprland::drop(Chord chord) {
    ask(QByteArray("eval glim.drop(\"") + names[chord] + "\")");
}
Capture Hyprland::capture(const Window& window) const {
    return [pixels = pixels, id = window.id, size = window.rect.size()](QRect region, QString& error) {
        const auto image = pixels->window(id, error);
        if (image.isNull())
            return QImage{};
        const double x = double(image.width()) / size.width(), y = double(image.height()) / size.height();
        const QRect part(qRound(region.x() * x), qRound(region.y() * y), qRound(region.width() * x),
                         qRound(region.height() * y));
        return image.copy(part).scaled(region.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
}
QImage Hyprland::screenshot(const QString& output, QString& error) const {
    return pixels->output(output, error);
}
} // namespace glim
