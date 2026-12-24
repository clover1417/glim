#include "commands.h"
#include "engine.h"
#include "preferences.h"
#include "tray.h"
#include "tui/console.h"
#include <QApplication>
#include <QFile>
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
static QString endpoint() {
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/glim.sock";
}
static int serve(Config cfg) {
    QLockFile lock(endpoint() + ".lock");
    if (!lock.tryLock())
        return 1;
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(endpoint());
    if (!server.listen(endpoint()))
        return 1;
    Engine engine(std::move(cfg));
    Tray tray(engine);
    engine.shareText([&](const QString& message) { tray.tell(message); });
    QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
        auto* socket = server.nextPendingConnection();
        if (!socket)
            return;
        socket->setReadBufferSize(64);
        QTimer::singleShot(1800, socket, &QObject::deleteLater);
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        auto answer = [socket, &engine, &tray] {
            if (!socket->canReadLine())
                return;
            auto verb = socket->readLine().trimmed();
            QString error;
            if (verb == "on" || verb == "off") {
                engine.setEnabled(verb == "on");
                tray.sync();
            } else if (verb == "reload")
                error = engine.reload();
            else if (verb == "quit")
                QTimer::singleShot(60, qApp, &QCoreApplication::quit);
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
    });
    return QCoreApplication::exec();
}
QJsonObject command(const QString& verb) {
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
        if (!attempt) {
            QProcess child;
            child.setProgram(QCoreApplication::applicationFilePath());
            child.setArguments({"serve"});
            child.setStandardOutputFile(QProcess::nullDevice());
            child.setStandardErrorFile(QProcess::nullDevice());
            child.setStandardInputFile(QProcess::nullDevice());
            if (!child.startDetached())
                break;
        }
        QThread::msleep(40);
    }
    return {{"error", "Cannot start reader. Run glim serve to see details."}};
}
static const char help[] = R"(Glim   English to Vietnamese screen lookup

  glim on | off           Enable or pause the reader
  glim [tui]              Live lookups, profiles and settings in a terminal
  glim gui                Open graphical settings
  glim profiles           Show default, game and application shortcuts
  glim set SECTION k=v    Edit default, silver, widget, general or app:ID
  glim remove ID          Remove a per-application override
  glim status [--json]    Inspect active profile, cache and timings
  glim recent [--json]    Words looked up since the reader started
  glim apps               List active desktop application IDs
  glim allow CLASS        Create a separate application profile
  glim config             Show the configuration path
  glim config init        Create a commented configuration
  glim config check       Validate settings without starting the reader
  glim config edit        Open the configuration in your editor
  glim reload             Reapply glim.conf
  glim quit               Exit the background reader

  Space toggles the reader. Tab switches pages. Enter opens a row.
  E edits glim.conf. Press ? for keys or Q to leave the terminal view.
)";
} // namespace glim
int main(int argc, char** argv) {
    using namespace glim;
    Q_INIT_RESOURCE(defaults);
    QString verb = argc > 1 ? QString::fromLocal8Bit(argv[1]) : "help";
    bool ui = verb == "serve" || verb == "gui";
    if (verb == "serve") {
        if (Desktop::layered())
            qputenv("QT_QPA_PLATFORM", "wayland");
        else if (!qEnvironmentVariableIsEmpty("DISPLAY"))
            qputenv("QT_QPA_PLATFORM", "xcb");
    }
    QCoreApplication::setApplicationName("glim");
    QCoreApplication::setOrganizationName("glim");
    std::unique_ptr<QCoreApplication> app;
    if (ui)
        app = std::make_unique<QApplication>(argc, argv);
    else
        app = std::make_unique<QCoreApplication>(argc, argv);
    auto args = app->arguments();
    QTextStream out(stdout);
    auto fail = [](const QString& msg) {
        QTextStream(stderr) << msg << Qt::endl;
        return 1;
    };
    if (verb == "tui" || (argc == 1 && tui::Console::attached()))
        return terminal();
    if (verb == "help" || verb == "--help" || verb == "-h") {
        out << help;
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
        if (args.size() != 3 || !validName(name))
            return fail("Usage: glim allow CLASS");
        if (!applications().contains(name))
            return fail("Choose an application ID listed by glim apps");
        auto source = configText();
        auto cfg = parseConfig(source, error);
        if (!cfg)
            return fail(error);
        if (cfg->apps.contains(name))
            return fail("Class already configured in " + configPath());
        auto profile = cfg->standard;
        profile.enabled = true;
        auto text = replaceFields(source, profileFields(profile, "app:" + name));
        if (!commit(source, text, error))
            return fail(error);
        out << name << " enabled with " << profile.hold << ". Settings: " << configPath() << Qt::endl;
        return 0;
    }
    if (verb == "config") {
        auto action = args.value(2);
        if (action == "init" || action == "edit") {
            if (!QFile::exists(configPath()) && !saveText(templateText(), error))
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
            if (!parseConfig(configText(), error))
                return fail(error);
            out << "Valid: ";
        } else if (!action.isEmpty())
            return fail("Unknown config command");
        out << configPath() << Qt::endl;
        return 0;
    }
    if (ui || verb == "on" || verb == "reload") {
        if (!QFile::exists(configPath()) && !saveText(templateText(), error))
            return fail(error);
        auto cfg = parseConfig(configText(), error);
        if (!cfg && verb != "gui")
            return fail(error);
        if (verb == "serve") {
#ifdef Q_OS_WIN
            // The reader outlives the terminal it was started from.
            FreeConsole();
#endif
            QApplication::setQuitOnLastWindowClosed(false);
            return serve(*cfg);
        }
        if (verb == "gui") {
            if (command("status").value("running").toBool(true) == false)
                command("on");
            return preferences();
        }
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
        if (!response["warning"].toString().isEmpty())
            out << response["warning"].toString() << Qt::endl;
        if (!response["notice"].toString().isEmpty())
            out << response["notice"].toString() << Qt::endl;
    }
    return 0;
}
