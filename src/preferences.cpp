#include "preferences.h"
#include "card.h"
#include "commands.h"
#include <QApplication>
#include <QColorDialog>
#include <QDesktopServices>
#include <QFontDatabase>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
namespace glim {
class Preview : public QQuickImageProvider {
  public:
    Preview() : QQuickImageProvider(Image) {}
    Style style;
    QImage requestImage(const QString&, QSize* size, const QSize&) override {
        static const auto example = sample();
        auto image = Card::render(style, example, false, {}, 2);
        image.setDevicePixelRatio(1);
        *size = image.size();
        return image;
    }
};

class Editor final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QStringList profiles READ sections NOTIFY changed)
    Q_PROPERTY(QStringList apps READ apps NOTIFY refreshed)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)
    Q_PROPERTY(QVariantMap runtime READ runtime NOTIFY refreshed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Preview* preview;
    Config cfg;
    QString saved, working, problem;
    QStringList names;
    QJsonObject state;
    int number = 0;
    bool update(const QString& candidate) {
        problem.clear();
        auto parsed = parseConfig(candidate, problem);
        if (!parsed) {
            emit changed();
            return false;
        }
        cfg = *parsed;
        working = candidate;
        preview->style = cfg.style;
        ++number;
        emit changed();
        return true;
    }

  public:
    explicit Editor(Preview* provider) : preview(provider) {
        reset();
        refresh();
    }
    QStringList sections() const {
        return profiles(cfg);
    }
    QStringList apps() const {
        return names;
    }
    QStringList fonts() const {
        return QFontDatabase::families(QFontDatabase::Vietnamese);
    }
    QVariantMap runtime() const {
        return state.toVariantMap();
    }
    QString error() const {
        return problem;
    }
    bool dirty() const {
        return working != saved;
    }
    int revision() const {
        return number;
    }
    QVariantMap values() const {
        auto& s = cfg.style;
        QVariantMap map{{"widget/font", s.font},
                        {"widget/size", s.size},
                        {"widget/scale", s.scale},
                        {"widget/width", s.width},
                        {"widget/margin", s.margin},
                        {"widget/position", s.position},
                        {"widget/foreground", s.foreground.name()},
                        {"widget/background", s.background.name()},
                        {"widget/accent", s.accent.name()},
                        {"widget/muted", s.muted.name()},
                        {"silver/prefetch", cfg.prefetch},
                        {"silver/interval_ms", cfg.interval},
                        {"general/motion", cfg.motion},
                        {"general/wayland", cfg.native}};
        for (const auto& id : sections()) {
            auto p = id == "default"  ? cfg.standard
                     : id == "silver" ? cfg.silver
                                      : cfg.apps.value(id.mid(4));
            map[id + "/enabled"] = p.enabled;
            map[id + "/mode"] = p.mode;
            map[id + "/right_click"] = p.right;
            map[id + "/hold"] = p.hold;
            map[id + "/expand"] = p.expand;
            map[id + "/screenshot"] = p.screenshot;
        }
        return map;
    }
    Q_INVOKABLE bool edit(QString key, QString value) {
        if (!values().contains(key) || value.contains('\n') || value.contains('\r'))
            return false;
        return update(replaceFields(working, {{key, value}}));
    }
    Q_INVOKABLE bool add(QString name) {
        if (!validName(name) || cfg.apps.contains(name)) {
            problem = "Choose a new application ID.";
            emit changed();
            return false;
        }
        return update(replaceFields(working, profileFields(cfg.standard, "app:" + name)));
    }
    Q_INVOKABLE void remove(QString id) {
        if (id.startsWith("app:") && cfg.apps.contains(id.mid(4)))
            update(removeSection(working, id));
    }
    Q_INVOKABLE void color(QString name) {
        auto key = "widget/" + name;
        auto dlg = new QColorDialog(QColor(values()[key].toString()));
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setOption(QColorDialog::DontUseNativeDialog);
        dlg->setWindowTitle("Glim  /  " + name);
        connect(dlg, &QColorDialog::colorSelected, this,
                [this, key](QColor c) { edit(key, c.name()); });
        dlg->open();
    }
    Q_INVOKABLE void reset() {
        saved = configText();
        update(saved);
    }
    Q_INVOKABLE bool save() {
        problem.clear();
        if (!commit(saved, working, problem)) {
            emit changed();
            return false;
        }
        saved = working;
        emit changed();
        return true;
    }
    Q_INVOKABLE void refresh() {
        auto next = command("status");
        if (state != next) {
            state = next;
            emit refreshed();
        }
    }
    Q_INVOKABLE void listApps() {
        names = applications();
        emit refreshed();
    }
    Q_INVOKABLE void toggle() {
        command(state["enabled"].toBool() ? "off" : "on");
        refresh();
    }
    Q_INVOKABLE void openConfig() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(configPath()));
    }
  signals:
    void changed();
    void refreshed();
};

int preferences() {
    const auto address =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/glim-settings.sock";
    QLockFile lock(address + ".lock");
    if (!lock.tryLock()) {
        QLocalSocket other;
        other.connectToServer(address);
        if (other.waitForConnected(300))
            return 0;
        return 1;
    }
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(address);
    if (!server.listen(address))
        return 1;
    QQuickStyle::setStyle("Basic");
    QApplication::setWindowIcon(QIcon(":/assets/glim.svg"));
    auto* provider = new Preview;
    Editor editor(provider);
    QQmlApplicationEngine engine;
    engine.addImageProvider("glim", provider);
    engine.rootContext()->setContextProperty("editor", &editor);
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window)
        return 1;
    QObject::connect(&server, &QLocalServer::newConnection, window, [&] {
        auto connection = server.nextPendingConnection();
        if (connection)
            connection->deleteLater();
        window->showNormal();
        window->raise();
        window->requestActivate();
    });
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &editor, &Editor::refresh);
    timer.start(1800);
    return QApplication::exec();
}
} // namespace glim
#include "preferences.moc"
