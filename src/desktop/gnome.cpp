#include "gnome.h"
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
namespace glim {
namespace {
const QString shell = "org.gnome.Shell", path = "/org/glim/Desktop", api = "org.glim.Desktop",
              service = "org.glim.Reader", identity = "glim@clover1417.github.io";
constexpr int version = 1, oldest = 46;
constexpr const char* names[] = {"hold", "expand", "copy", "print", "region"};
QDBusMessage call(const QString& method, const QVariantList& arguments = {}, int limit = 1000) {
    auto message = QDBusMessage::createMethodCall(shell, path, api, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, limit);
}
int shellRelease() {
    auto message = QDBusMessage::createMethodCall(shell, "/org/gnome/Shell",
                                                  "org.freedesktop.DBus.Properties", "Get");
    message.setArguments({shell, "ShellVersion"});
    const auto answer = QDBusConnection::sessionBus().call(message, QDBus::Block, 1000);
    const auto text = answer.arguments().value(0).value<QDBusVariant>().variant().toString();
    return text.section('.', 0, 0).toInt();
}
QImage picture(const QDBusMessage& answer, QString& error) {
    const auto image = QImage::fromData(answer.arguments().value(0).toByteArray(), "PNG");
    if (image.isNull())
        error = answer.type() == QDBusMessage::ErrorMessage ? answer.errorMessage()
                                                            : "GNOME did not share its picture";
    return image.convertToFormat(QImage::Format_RGB32);
}
QRect rectOf(const QJsonValue& value) {
    const auto list = value.toArray();
    return {list[0].toInt(), list[1].toInt(), list[2].toInt(), list[3].toInt()};
}
QByteArray settings(const QStringList& arguments) {
    QProcess process;
    process.start("gsettings", arguments);
    process.waitForFinished(2000);
    return process.readAllStandardOutput().trimmed();
}
} // namespace
bool Gnome::running() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':').contains("GNOME") &&
           QDBusConnection::sessionBus().interface()->isServiceRegistered(shell);
}
bool Gnome::install() {
    const QDir folder(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                      "/gnome-shell/extensions/" + identity);
    if (!folder.mkpath("."))
        return false;
    for (const auto* name : {"metadata.json", "extension.js"}) {
        QFile source(QString(":/assets/gnome/") + name), copy(folder.filePath(name));
        if (!source.open(QIODevice::ReadOnly))
            return false;
        auto text = source.readAll();
        if (name == QLatin1String("metadata.json")) {
            // GNOME refuses an extension that does not name its release, also after an update.
            auto about = QJsonDocument::fromJson(text).object();
            auto releases = about["shell-version"].toArray();
            const auto current = QString::number(shellRelease());
            if (!releases.contains(current))
                releases.append(current);
            about["shell-version"] = releases;
            text = QJsonDocument(about).toJson();
        }
        if (copy.open(QIODevice::ReadOnly) && copy.readAll() == text)
            continue;
        copy.close();
        if (!copy.open(QIODevice::WriteOnly) || copy.write(text) != text.size())
            return false;
    }
    auto enabled = settings({"get", "org.gnome.shell", "enabled-extensions"});
    if (enabled.contains(identity.toUtf8()))
        return true;
    if (!enabled.endsWith(']'))
        return false;
    enabled = enabled.endsWith("[]") ? "['" + identity.toUtf8() + "']"
                                     : enabled.chopped(1) + ", '" + identity.toUtf8() + "']";
    settings({"set", "org.gnome.shell", "enabled-extensions", QString::fromUtf8(enabled)});
    return settings({"get", "org.gnome.shell", "enabled-extensions"}).contains(identity.toUtf8());
}
Gnome::Gnome(std::function<void()> changed) : Desktop(std::move(changed)) {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerService(service)) {
        fail("Another Glim is running");
        return;
    }
    bus.connect(shell, path, api, "Ready", this, SLOT(greeted()));
    bus.connect(shell, path, api, "Keys", this, SLOT(keys(int, int, int)));
    bus.connect(shell, path, api, "Windows", this, SLOT(windows(QString)));
    bus.connect(shell, path, api, "Pressed", this, SLOT(pressed(QString, bool)));
    connectShell();
}
void Gnome::connectShell() {
    const auto answer = call("Open");
    ready =
        answer.type() == QDBusMessage::ReplyMessage && answer.arguments().value(0).toInt() == version;
    // The extension greets as soon as it knows this program's name.
    if (ready || answer.errorName() == "org.freedesktop.DBus.Error.AccessDenied")
        return fail({});
    if (const int found = shellRelease(); found && found < oldest)
        return fail(
            QString("Glim reads Wayland windows from GNOME %1 on. With GNOME %2, choose the Xorg "
                    "session when you log in.")
                .arg(oldest)
                .arg(found));
    fail(install() ? "Log out and in once. Glim can then read windows on GNOME."
                   : "Glim could not add its extension to GNOME");
}
// GNOME starts its extensions late at login, and again after every unlock of the screen.
void Gnome::greeted() {
    close();
    connectShell();
}
Gnome::~Gnome() {
    auto bus = QDBusConnection::sessionBus();
    close();
    bus.disconnect(shell, path, api, "Ready", this, SLOT(greeted()));
    bus.disconnect(shell, path, api, "Keys", this, SLOT(keys(int, int, int)));
    bus.disconnect(shell, path, api, "Windows", this, SLOT(windows(QString)));
    bus.disconnect(shell, path, api, "Pressed", this, SLOT(pressed(QString, bool)));
    bus.unregisterService(service);
}
QString Gnome::name() const {
    return "GNOME Wayland";
}
bool Gnome::available() const {
    return ready;
}
bool Gnome::reportsKeys() const {
    return ready;
}
void Gnome::keys(int held, int x, int y) {
    place = {x, y};
    look(held, place);
}
void Gnome::windows(const QString& text) {
    const auto state = QJsonDocument::fromJson(text.toUtf8()).object();
    area = rectOf(state["area"]);
    apps.clear();
    QVector<Window> list;
    for (const auto& item : state["windows"].toArray()) {
        const auto entry = item.toObject();
        Window window{entry["id"].toString(),
                      entry["name"].toString(),
                      entry["title"].toString(),
                      rectOf(entry["frame"]),
                      {},
                      {}};
        window.surface = {entry["pid"].toInt(),
                          window.rect,
                          window.rect,
                          rectOf(entry["buffer"]),
                          entry["scale"].toDouble(1),
                          entry["focused"].toBool()};
        if (validName(window.name) && !apps.contains(window.name))
            apps << window.name;
        list.append(window);
    }
    arrange(std::move(list));
}
void Gnome::pressed(const QString& name, bool down) {
    for (int chord = 0; chord < Chords; ++chord)
        if (name == QLatin1String(names[chord]))
            fired(Chord(chord), down);
}
// The extension reports the pointer only when a modifier key is pressed and when it moves.
void Gnome::watch(bool on) {
    if (on)
        find(place);
}
bool Gnome::grab(Chord chord, const QString& keys) {
    if (chord == Region)
        return false;
    auto parts = keys.split('+');
    const auto key = parts.takeLast();
    QString accelerator;
    for (const auto& part : parts)
        accelerator += part == "Ctrl" ? "<Control>" : part == "Meta" ? "<Super>" : "<" + part + ">";
    return call("Grab", {QLatin1String(names[chord]), accelerator + (key == "Space" ? "space" : key)})
        .arguments()
        .value(0)
        .toBool();
}
void Gnome::drop(Chord chord) {
    call("Drop", {QLatin1String(names[chord])});
}
Capture Gnome::capture(const Window& window) const {
    return [id = window.id](QRect region, QString& error) {
        const auto image = picture(call("Window", {id, region}), error);
        return image.isNull()
                   ? image
                   : image.scaled(region.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
}
QImage Gnome::screenshot(const QString& output, QString& error) const {
    return picture(call("Screen", {output}, screenshotLimit), error);
}
} // namespace glim
