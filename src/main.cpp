#include "commands.h"
#include "engine.h"
#include "preferences.h"
#include "startup.h"
#include "tray.h"
#include "tui/console.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
namespace glim {
QString runtimeDirectory() {
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    const auto path = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (QDir::isAbsolutePath(path))
        return path;
#endif
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
}
static QString endpoint() {
    return runtimeDirectory() + "/glim.sock";
}
bool readerActive() {
    QLockFile lock(endpoint() + ".lock");
    return !lock.tryLock() && lock.error() == QLockFile::LockFailedError;
}
static int serve(Config cfg, bool replace) {
    QLockFile lock(endpoint() + ".lock");
    QVector<Lookup> recent;
    int count = 0;
    bool enabled = true;
    if (!lock.tryLock()) {
        if (!replace)
            return 1;
        // Transfer the session directly over the user's local socket, never via a file.
        const auto previous = command("recent");
        if (!previous.contains("recent") || previous.value("visible").toBool())
            return 1;
        enabled = previous["enabled"].toBool();
        count = previous["lookups"].toInt();
        for (const auto& item : previous["recent"].toArray())
            recent.append(lookupFrom(item.toObject()));
        if (command("quit").contains("error") || !lock.tryLock(5000))
            return 1;
    }
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(endpoint());
    if (!server.listen(endpoint()))
        return 1;
    Engine engine(std::move(cfg), std::move(recent), count);
    engine.setEnabled(enabled);
    Tray tray(engine);
    engine.shareText([&](const QString& message) { tray.tell(message); });
    auto accept = [&] {
        auto* socket = server.nextPendingConnection();
        if (!socket)
            return;
        socket->setReadBufferSize(64);
        QTimer::singleShot(1800, Qt::CoarseTimer, socket, &QObject::deleteLater);
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        auto answer = [socket, &engine, &tray, &server] {
            if (!server.isListening() || !socket->canReadLine())
                return;
            auto verb = socket->readLine().trimmed();
            QString error;
            if (verb == "on" || verb == "off") {
                error = tray.setEnabled(verb == "on");
            } else if (verb == "reload")
                error = engine.reload();
            else if (verb == "quit") {
                server.close();
                QObject::connect(socket, &QLocalSocket::disconnected, qApp, &QCoreApplication::quit);
            }
            auto response = engine.status();
            if (verb == "apps")
                response["apps"] = QJsonArray::fromStringList(engine.apps());
            if (verb == "recent") {
                QJsonArray list;
                for (const auto& lookup : engine.recent())
                    list.append(toJson(lookup));
                response["recent"] = list;
            }
            if (!error.isEmpty())
                response["error"] = error;
            socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + "\n");
            socket->disconnectFromServer();
        };
        QObject::connect(socket, &QLocalSocket::readyRead, socket, answer);
        answer();
    };
    QObject::connect(&server, &QLocalServer::newConnection, &server, accept);
    // Windows can deliver a request while the tray icon is being added. Left there, it would
    // hold up every request after it.
    QTimer::singleShot(0, &server, [&] {
        while (server.hasPendingConnections())
            accept();
    });
    return QCoreApplication::exec();
}
QJsonObject command(const QString& verb) {
    bool started = false;
    for (int attempt = 0; attempt < 80; ++attempt) {
        QLocalSocket s;
        s.connectToServer(endpoint());
        if (s.waitForConnected(160)) {
            s.write(verb.toUtf8() + "\n");
            s.flush();
            // A reader that has just been started needs a while on a busy computer.
            while (!s.canReadLine() && s.waitForReadyRead(attempt ? 10000 : 1200))
                ;
            auto obj = QJsonDocument::fromJson(s.readAll()).object();
            if (obj.isEmpty())
                return {{"error", "Reader did not respond"}};
            return obj;
        }
        if (verb != "on")
            return {{"enabled", false}, {"running", false}};
        // The previous reader may still be releasing desktop shortcuts after closing its socket.
        if (!started && !readerActive()) {
            QProcess child;
            child.setProgram(QCoreApplication::applicationFilePath());
            child.setArguments({"serve"});
            child.setStandardOutputFile(QProcess::nullDevice());
            child.setStandardErrorFile(QProcess::nullDevice());
            child.setStandardInputFile(QProcess::nullDevice());
            if (!child.startDetached())
                break;
            started = true;
        }
        QThread::msleep(40);
    }
    return {{"error", "Cannot start reader. Run glim serve to see details."}};
}
static const char help[] = R"(Glim   English to Vietnamese screen lookup

  %1 on | off           Enable or pause the reader
  %1 [tui]              Live lookups, profiles and settings in a terminal
  %1 gui                Open graphical settings
  %1 startup [on|off]   Check or change whether Glim starts at login
  %1 profiles           Show default and application shortcuts
  %1 set SECTION k=v    Edit default, widget, general or app:ID
  %1 remove ID          Remove a per-application override
  %1 status [--json]    Inspect active profile, cache and timings
  %1 recent [--json]    Words looked up since the reader started
  %1 apps               List active desktop application IDs
  %1 allow CLASS        Create a separate application profile
  %1 config             Show the configuration path
  %1 config init        Create a commented configuration
  %1 config check       Validate settings without starting the reader
  %1 config edit        Open the configuration in your editor
  %1 reload             Reapply glim.conf
  %1 serve --replace    Run an updated reader with the current session
  %1 quit               Exit the background reader

  Space toggles the reader. Tab switches pages. Enter opens a row.
  E edits glim.conf. Press ? for keys or Q to leave the terminal view.
)";
} // namespace glim
int main(int argc, char** argv) {
    using namespace glim;
    Q_INIT_RESOURCE(defaults);
    QString verb = argc > 1 ? QString::fromLocal8Bit(argv[1]) : "help";
#ifdef Q_OS_MACOS
    if (argc == 1 && !tui::Console::attached())
        verb = "gui";
#endif
    bool ui = verb == "serve" || verb == "gui";
#ifdef Q_OS_LINUX
    if (verb == "serve") {
        if (Desktop::layered())
            qputenv("QT_QPA_PLATFORM", "wayland");
        else if (!qEnvironmentVariableIsEmpty("DISPLAY"))
            qputenv("QT_QPA_PLATFORM", "xcb");
    }
#elif defined(Q_OS_MACOS)
    QCoreApplication::setAttribute(Qt::AA_MacDontSwapCtrlAndMeta);
#endif
    QCoreApplication::setApplicationName("glim");
    QCoreApplication::setOrganizationName("glim");
    std::unique_ptr<QCoreApplication> app;
    if (ui) {
#ifdef Q_OS_LINUX
        // The portable build ships the portal plugin instead of the host's platform themes.
        const auto theme = qgetenv("QT_QPA_PLATFORMTHEME");
        const bool portable =
            verb == "gui" && QFileInfo::exists(QFileInfo("/proc/self/exe").canonicalPath() +
                                               "/../plugins/platformthemes/libqxdgdesktopportal.so");
        if (portable)
            qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
#endif
        app = std::make_unique<QApplication>(argc, argv);
#ifdef Q_OS_LINUX
        if (portable) {
            if (theme.isNull())
                qunsetenv("QT_QPA_PLATFORMTHEME");
            else
                qputenv("QT_QPA_PLATFORMTHEME", theme);
        }
#endif
        QGuiApplication::setApplicationDisplayName("Glim");
        QGuiApplication::setDesktopFileName("glim");
        QApplication::setWindowIcon(QIcon(":/assets/glim.svg"));
    } else
        app = std::make_unique<QCoreApplication>(argc, argv);
    auto args = app->arguments();
    QTextStream out(stdout);
    auto fail = [](const QString& msg) {
        QTextStream(stderr) << msg << Qt::endl;
        return 1;
    };
#ifdef Q_OS_MACOS
    // Launch a separate reader so unregistering the agent cannot terminate a live session.
    if (verb == "login")
        return readerActive() || QProcess::startDetached(app->applicationFilePath(), {"serve"}) ? 0 : 1;
#endif
    if (verb == "startup") {
        if (args.size() > 2) {
            if (args.size() != 3 || (args[2] != "on" && args[2] != "off"))
                return fail("Usage: glim startup [on|off]");
            if (auto error = setStartAtLogin(args[2] == "on"); !error.isEmpty())
                return fail(error);
        }
        const auto state = startupState();
        if (state == Startup::Unavailable)
            return fail("Open the installed Glim app to manage login items.");
        out << (state == Startup::Pending ? "pending"
                : state == Startup::On    ? "on"
                                          : "off")
            << Qt::endl;
        return 0;
    }
    if (verb == "tui" || (argc == 1 && tui::Console::attached()))
        return terminal();
    if (verb == "help" || verb == "--help" || verb == "-h") {
        out << QString::fromUtf8(help).arg(QFileInfo(args.first()).fileName());
        return 0;
    }
    if (QStringList{"set", "remove", "profiles"}.contains(verb))
        return cli(args);
    if (verb == "apps") {
        out << applications().join('\n') << Qt::endl;
        return 0;
    }
    QString error;
    if (verb == "allow") {
        const auto name = args.value(2);
        if (args.size() != 3 || !eligibleApp(name))
            return fail("Usage: glim allow CLASS");
        if (!applications().contains(name, Qt::CaseInsensitive))
            return fail("Choose an application ID listed by glim apps");
        if (!initializeConfig(error))
            return fail(error);
        QString source;
        auto cfg = readConfig(error, &source);
        if (!cfg)
            return fail(error);
        if (cfg->inheritedApps.contains(cfg->appName(name)))
            return fail("This application is excluded by default.");
        if (!cfg->appName(name).isEmpty())
            return fail("Class already configured in " + configPath());
        auto text = replaceFields(source, {{"app:" + name + "/enabled", "true"}});
        if (!commit(source, text, error))
            return fail(error);
        out << name << " enabled with " << cfg->standard.hold << ". Settings: " << configPath()
            << Qt::endl;
        return 0;
    }
    if (verb == "config") {
        auto action = args.value(2);
        if (action == "init" || action == "edit") {
            if (!initializeConfig(error))
                return fail(error);
            if (action == "edit") {
#ifdef Q_OS_WIN
                const QString usual = "notepad";
#else
                const QString usual = "vi";
#endif
                auto editor = QProcess::splitCommand(
                    qEnvironmentVariable("VISUAL", qEnvironmentVariable("EDITOR", usual)));
                if (editor.empty())
                    return fail("Set VISUAL or EDITOR");
                auto program = editor.takeFirst();
                editor << configPath();
                QProcess proc;
                proc.setProcessChannelMode(QProcess::ForwardedChannels);
                proc.setInputChannelMode(QProcess::ForwardedInputChannel);
                proc.start(program, editor);
                if (!proc.waitForStarted() || !proc.waitForFinished(-1))
                    return fail("Could not open editor");
                return proc.exitCode();
            }
        } else if (action == "check") {
            if (!readConfig(error))
                return fail(error);
            out << "Valid: ";
        } else if (!action.isEmpty())
            return fail("Unknown config command");
        out << configPath() << Qt::endl;
        return 0;
    }
    if (ui || verb == "on" || verb == "reload") {
        if (verb != "reload" && !initializeConfig(error))
            return fail(error);
        auto cfg = readConfig(error);
        if (!cfg && verb != "gui")
            return fail(error);
        if (verb == "serve") {
#ifdef Q_OS_WIN
            // The reader outlives the terminal it was started from.
            FreeConsole();
#endif
            QApplication::setQuitOnLastWindowClosed(false);
            return serve(*cfg, args.contains("--replace"));
        }
        if (verb == "gui")
            return preferences();
    }
    if (!QStringList{"on", "off", "quit", "reload", "status", "recent"}.contains(verb))
        return fail("Unknown command. See glim --help");
    auto response = command(verb);
    if (response.contains("error"))
        return fail(response["error"].toString());
    if (args.contains("--json"))
        out << QJsonDocument(response).toJson(QJsonDocument::Compact) << Qt::endl;
    else if (verb == "quit")
        out << "Glim closed\n";
    else if (verb == "recent") {
        for (const auto& item : response["recent"].toArray()) {
            const auto entry = item.toObject();
            out << entry["phrase"].toString() << "   " << entry["contextual"].toString() << Qt::endl;
        }
    } else {
        out << "Glim  " << (response["enabled"].toBool() ? "enabled" : "inactive") << "   "
            << (response["app"].toString().isEmpty() ? "No enabled app in focus"
                                                     : response["app"].toString())
            << "   " << response["blocks"].toInt() << " blocks cached\n";
        if (!response["app"].toString().isEmpty())
            out << response["backend"].toString() << "   " << response["hold"].toString() << "   + "
                << response["expand"].toString() << Qt::endl;
        if (const auto warning = readerWarning(response); !warning.isEmpty())
            out << warning << Qt::endl;
        if (!response["notice"].toString().isEmpty())
            out << response["notice"].toString() << Qt::endl;
    }
    return 0;
}
