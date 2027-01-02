// A panel that was running before Glim was installed can't find the icon by its name, so the tray has
// to send the picture. Asks for it over D-Bus, the way a panel does.
#include "tray.h"
#include "engine.h"
#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QTextStream>
#include <QtConcurrentRun>
using namespace glim;
struct Shown {
    QString name;
    QStringList sizes;
    QByteArray pixels;
};
static QVariant ask(const QString& bus, const QString& property) {
    auto call = QDBusMessage::createMethodCall(bus, "/StatusNotifierItem",
                                               "org.freedesktop.DBus.Properties", "Get");
    call << "org.kde.StatusNotifierItem" << property;
    const QDBusReply<QDBusVariant> reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 2000);
    return reply.isValid() ? reply.value().variant() : QVariant();
}
static Shown shown() {
    for (const QString& bus :
         QDBusConnection::sessionBus().interface()->registeredServiceNames().value()) {
        if (ask(bus, "Id").toString().isEmpty())
            continue;
        Shown result{ask(bus, "IconName").toString(), {}, {}};
        const auto pictures = ask(bus, "IconPixmap").value<QDBusArgument>();
        pictures.beginArray();
        while (!pictures.atEnd()) {
            int width = 0, height = 0;
            QByteArray pixels;
            pictures.beginStructure();
            pictures >> width >> height >> pixels;
            pictures.endStructure();
            result.sizes << QString("%1x%2").arg(width).arg(height);
            result.pixels += pixels;
        }
        pictures.endArray();
        return result;
    }
    return {};
}
int main(int argc, char** argv) {
    // The reader must never register or clear shortcuts on the user's desktop.
    qunsetenv("DISPLAY");
    qunsetenv("WAYLAND_DISPLAY");
    qunsetenv("WAYLAND_SOCKET");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTextStream out(stdout);
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        out << (ok ? "ok    " : "FAIL  ") << what << Qt::endl;
        failed += !ok;
    };
    Engine reader{Config{}};
    Tray tray(reader);
    const auto look = [&] {
        auto answer = QtConcurrent::run(shown);
        while (!answer.isFinished())
            app.processEvents(QEventLoop::AllEvents, 20);
        return answer.result();
    };
    reader.setEnabled(true);
    tray.sync();
    const auto on = look();
    reader.setEnabled(false);
    tray.sync();
    const auto paused = look();
    check(on.name.isEmpty() && paused.name.isEmpty(), "The icon doesn't depend on its name");
    check(on.sizes.contains("22x22") && on.sizes.contains("64x64"),
          "The picture comes in small and large");
    check(on.pixels.count('\0') < on.pixels.size(), "The picture isn't blank");
    check(on.pixels != paused.pixels, "Paused looks different");
    return failed;
}
