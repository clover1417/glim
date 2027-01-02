#include "preferences.h"
#include "card.h"
#include "commands.h"
#include "lookups.h"
#include "startup.h"
#include <QApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QJsonArray>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QOperatingSystemVersion>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QTimer>
#include <QUrl>
#include <QtConcurrentRun>
#include <utility>
namespace glim {
#ifdef Q_OS_MACOS
void installSettingsToolbar(QQuickWindow* window);
#endif
namespace {
class Preview : public QQuickImageProvider {
  public:
    Preview() : QQuickImageProvider(Image) {}
    QPointer<QQuickWindow> window;
    Style style;
    QVector<Lookup> samples{sample()};
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override {
        const auto [gloss, entry] = samples.value(id.section('/', 0, 0).toInt());
        const auto ratio = window ? window->effectiveDevicePixelRatio() : qApp->devicePixelRatio();
        const auto image = Card::render(style, gloss, id.section('/', 1, 1) == "details", entry, ratio,
                                        qRound(requested.width() / ratio));
        if (size)
            *size = image.size();
        return image;
    }
};

// The sentence with the word underlined, shortened around it to fit one line.
QString excerpt(const Gloss& g) {
    constexpr int side = 28;
    auto before = g.before, after = g.after;
    if (before.size() > side)
        before = u'…' + before.right(side).section(' ', 1);
    if (after.size() > side)
        after = after.left(side).section(' ', 0, -2) + u'…';
    return before.toHtmlEscaped() + "<u>" + g.word.toHtmlEscaped() + "</u>" + after.toHtmlEscaped();
}
} // namespace

// Every change is validated and written at once. The running reader follows the file.
class Editor final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QVariantMap specs READ specs CONSTANT)
    Q_PROPERTY(bool editable READ editable NOTIFY changed)
    Q_PROPERTY(bool canImport READ canImport NOTIFY changed)
    Q_PROPERTY(QStringList profiles READ sections NOTIFY changed)
    Q_PROPERTY(QStringList overrides READ overrides NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY previewChanged)
    Q_PROPERTY(QStringList samples READ samples NOTIFY samplesChanged)
    Q_PROPERTY(QStringList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QString credits READ credits CONSTANT)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)
    Q_PROPERTY(QVariantMap runtime READ runtime NOTIFY runtimeChanged)
    Q_PROPERTY(bool switching READ switching NOTIFY runtimeChanged)
    Q_PROPERTY(bool wayland READ wayland CONSTANT)
    Q_PROPERTY(bool example READ example NOTIFY samplesChanged)
    Q_PROPERTY(bool startup READ startup NOTIFY startupChanged)
    Q_PROPERTY(QString startupError READ startupError NOTIFY startupChanged)
    Startup registration = startupState();
    QString loginError;
    Preview* preview;
    Config cfg;
    QString text, problem, readerError, queued;
    QStringList names;
    QJsonObject state;
    QVariantMap currentValues;
    bool writable = false;
    QFileSystemWatcher file;
    int number = 0, seen = -1;
    bool pending = false, toggling = false, showingExample = true;

    void request(QString verb, bool startup = false) {
        if (pending) {
            if (verb != "status") {
                queued = verb;
                toggling = true;
                emit runtimeChanged();
            }
            return;
        }
        pending = true;
        toggling = startup || verb != "status";
        if (toggling)
            emit runtimeChanged();
        // Serialize polling and commands. Starting a reader or waiting on a busy one may take seconds.
        QtConcurrent::run([verb, startup, count = seen, pid = state.value("pid").toInteger()] {
            auto next = command(verb);
            if (startup && !next.value("running").toBool(true))
                next = command("on");
            if (!next.contains("error") &&
                (next.value("lookups").toInt() != count || next.value("pid").toInteger() != pid)) {
                if (next.value("lookups").toInt() == 0)
                    next["recent"] = QJsonArray{};
                else if (auto recent = command("recent"); recent.contains("recent"))
                    next = recent;
            }
            return next;
        }).then(this, [this](QJsonObject next) {
            pending = false;
            if (next.contains("recent")) {
                QVector<Lookup> recent;
                for (const auto item : next.take("recent").toArray())
                    recent.append(lookupFrom(item.toObject()));
                seen = next.value("lookups").toInt();
                showingExample = recent.isEmpty();
                if (showingExample)
                    recent.append(sample());
                preview->samples = recent;
                ++number;
                emit previewChanged();
                emit samplesChanged();
            }
            const auto oldError = readerError;
            if (next.contains("error")) {
                readerError = next["error"].toString();
                next = state;
            } else if (next.value("running").toBool(true))
                readerError.clear();
            if (!queued.isEmpty()) {
                request(std::exchange(queued, {}));
                return;
            }
            if (toggling || state != next || oldError != readerError) {
                toggling = false;
                state = next;
                emit runtimeChanged();
            }
        });
    }
    void updateValues() {
        currentValues.clear();
        auto groups = sections();
        groups << "widget" << "general";
        for (const auto& section : groups)
            for (const auto& setting : cfg.settings(section))
                currentValues[section + "/" + setting.key] =
                    setting.color() ? QVariant(setting.text()) : setting.value;
        if (preview->style != cfg.style) {
            preview->style = cfg.style;
            ++number;
            emit previewChanged();
        }
        emit changed();
    }
    bool apply(const QString& candidate) {
        if (!writable)
            return false;
        problem.clear();
        if (commit(text, candidate, problem, &cfg)) {
            text = candidate;
            updateValues();
            return true;
        }
        problem.remove(QRegularExpression("^glim\\.conf:\\d+: "));
        emit changed();
        return false;
    }
    void load() {
        if (!file.files().contains(configPath()) && QFileInfo::exists(configPath()))
            file.addPath(configPath());
        QString current, error;
        auto parsed = readConfig(error, &current);
        if (parsed && writable && current == text)
            return;
        writable = parsed.has_value();
        problem = error;
        if (parsed) {
            cfg = std::move(*parsed);
            text = current;
        }
        updateValues();
    }

  public:
    explicit Editor(Preview* provider) : preview(provider) {
        connect(qApp, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
                    if (state != Qt::ApplicationActive)
                        return;
                    const auto current = startupState();
                    if (registration != current) {
                        registration = current;
                        loginError.clear();
                        emit startupChanged();
                    }
                });
        load();
        request("status", problem.isEmpty());
        file.addPath(QFileInfo(configPath()).absolutePath());
        connect(&file, &QFileSystemWatcher::fileChanged, this, &Editor::load);
        connect(&file, &QFileSystemWatcher::directoryChanged, this, &Editor::load);
    }
    bool startup() const {
        return registration == Startup::On || registration == Startup::Pending;
    }
    QString startupError() const {
        if (!loginError.isEmpty())
            return loginError;
        if (registration == Startup::Pending)
            return "Waiting for approval in System Settings > General > Login Items.";
        if (registration == Startup::Unavailable)
            return "Open the installed Glim app to manage login items.";
        return {};
    }
    Q_INVOKABLE void setStartup(bool enabled) {
        loginError = setStartAtLogin(enabled);
        registration = startupState();
        emit startupChanged();
    }
    QStringList sections() const {
        return glim::profiles(cfg);
    }
    QStringList samples() const {
        QStringList sentences;
        for (const auto& lookup : preview->samples)
            sentences << excerpt(lookup.gloss);
        return sentences;
    }
    QStringList apps() const {
        return names;
    }
    QString credits() const {
        QFile file(":/assets/credits.txt");
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString{};
    }
    QStringList fonts() const {
        auto families = QFontDatabase::families(QFontDatabase::Vietnamese);
        if (families.isEmpty())
            families = QFontDatabase::families();
        return families;
    }
    QVariantMap runtime() const {
        auto result = state.toVariantMap();
        result["error"] = readerError;
        result["warning"] = readerWarning(state);
        return result;
    }
    bool switching() const {
        return toggling;
    }
    bool wayland() const {
#ifdef Q_OS_LINUX
        return !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
#else
        return false;
#endif
    }
    bool example() const {
        return showingExample;
    }
    QString error() const {
        return problem;
    }
    int revision() const {
        return number;
    }
    bool editable() const {
        return writable;
    }
    bool canImport() const {
        return cfg.unassigned.has_value();
    }
    QVariantMap values() const {
        return currentValues;
    }
    QVariantMap specs() const {
        QVariantMap result;
        for (const auto& section : QStringList{"widget", "default", "general"})
            for (const auto& setting : cfg.settings(section))
                result.insert(setting.key, QVariantMap{{"label", setting.label},
                                                       {"minimum", setting.minimum},
                                                       {"maximum", setting.maximum},
                                                       {"factor", setting.factor},
                                                       {"unit", setting.unit},
                                                       {"step", setting.step},
                                                       {"choices", setting.choices}});
        return result;
    }
    Q_INVOKABLE QString description(int index, bool expanded) const {
        const auto [g, entry] = preview->samples.value(index);
        QStringList parts{g.word, g.contextual, g.usage, g.original, g.expansion};
        if (expanded)
            parts << partLabel(g, entry) << g.about << g.note << entry.meaning << entry.alternatives
                  << g.others << g.sentence;
        parts.removeAll(QString{});
        parts.removeDuplicates();
        return parts.join(". ");
    }
    Q_INVOKABLE QString label(const QString& id) const {
        return id.mid(4);
    }
    Q_INVOKABLE bool set(const QString& key, const QString& value) {
        return currentValues.contains(key) && !value.contains('\n') && !value.contains('\r') &&
               apply(replaceFields(text, {{key, value}}));
    }
    Q_INVOKABLE bool setColor(const QString& role, const QColor& color) {
        if (role != "background")
            return set("widget/" + role, color.name());
        // Commit a readable palette in one write when changing from dark to light or back.
        const auto& s = cfg.style;
        QHash<QString, QString> fields{{"widget/background", color.name()}};
        const QColor ink =
            contrast(color, Qt::black) > contrast(color, Qt::white) ? Qt::black : Qt::white;
        auto adjust = [&](const QString& key, QColor text) {
            if (contrast(text, color) >= minimumTextContrast)
                return;
            for (int i = 1; i <= 100; ++i) {
                const auto adjusted =
                    QColor::fromRgbF(text.redF() + (ink.redF() - text.redF()) * i / 100,
                                     text.greenF() + (ink.greenF() - text.greenF()) * i / 100,
                                     text.blueF() + (ink.blueF() - text.blueF()) * i / 100);
                if (contrast(QColor(adjusted.name()), color) >= 7 || i == 100) {
                    fields["widget/" + key] = adjusted.name();
                    return;
                }
            }
        };
        adjust("foreground", s.foreground);
        adjust("muted", s.muted);
        adjust("accent", s.accent);
        return apply(replaceFields(text, fields));
    }
    Q_INVOKABLE void resetColors() {
        QHash<QString, QString> fields;
        for (const auto& field : Config{}.settings("widget"))
            if (field.color())
                fields["widget/" + field.key] = field.text();
        apply(replaceFields(text, fields));
    }
    Q_INVOKABLE bool validApp(const QString& name) const {
        return eligibleApp(name) && cfg.appName(name).isEmpty();
    }
    Q_INVOKABLE bool add(const QString& name, bool transfer) {
        if (!validApp(name))
            return false;
        if (transfer) {
            if (!cfg.unassigned)
                return false;
            auto profile = *cfg.unassigned;
            profile.enabled &= cfg.standard.enabled;
            return apply(assignProfile(text, name, profile));
        }
        return apply(replaceFields(
            text, {{"app:" + name + "/enabled", cfg.standard.enabled ? "true" : "false"}}));
    }
    QStringList overrides() const {
        QStringList ids;
        auto excluded = cfg.standard;
        excluded.enabled = false;
        for (auto it = cfg.apps.cbegin(); it != cfg.apps.cend(); ++it)
            if (!excludedByDefault(it.key()) || it.value() != excluded)
                ids << "app:" + it.key();
        return ids;
    }
    Q_INVOKABLE bool excluded(const QString& id) const {
        return excludedByDefault(id.mid(4));
    }
    Q_INVOKABLE bool remove(const QString& id) {
        return id.startsWith("app:") && cfg.apps.contains(id.mid(4)) &&
               !cfg.inheritedApps.contains(id.mid(4)) && apply(removeSection(text, id));
    }
    void refresh() {
        request("status");
    }
    Q_INVOKABLE void listApps() {
        QtConcurrent::run(applications).then(this, [this](const QStringList& apps) {
            names = apps;
            emit appsChanged();
        });
    }
    Q_INVOKABLE void toggle() {
        request(state.value("enabled").toBool() ? "off" : "on");
    }
    Q_INVOKABLE void openConfig() {
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(configPath()))) {
            problem = "Could not open " + configPath();
            emit changed();
        }
    }
  signals:
    void startupChanged();
    void changed();
    void samplesChanged();
    void previewChanged();
    void appsChanged();
    void runtimeChanged();
};

int preferences() {
    const auto address = runtimeDirectory() + "/glim-settings.sock";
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
    auto* provider = new Preview;
    Editor editor(provider);
    QQmlApplicationEngine engine;
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE") &&
        qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_CONF")) {
#ifdef Q_OS_LINUX
        engine.addImportPath("qrc:/ui");
        QQuickStyle::setStyle("Glim");
        QQuickStyle::setFallbackStyle("Fusion");
#elif defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11)
            QQuickStyle::setStyle("FluentWinUI3");
#endif
    }
    engine.addImageProvider("card", provider);
    engine.rootContext()->setContextProperty("editor", &editor);
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window)
        return 1;
    provider->window = window;
#ifdef Q_OS_MACOS
    installSettingsToolbar(window);
#endif
    // A screen's work area includes the title bar and borders of the settings window.
    const auto area = window->screen()->availableGeometry().marginsRemoved(window->frameMargins());
    window->resize(window->size().boundedTo(area.size()));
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
