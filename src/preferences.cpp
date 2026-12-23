#include "preferences.h"
#include "card.h"
#include "commands.h"
#include "lexicon.h"
#include "lookups.h"
#include <QApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QJsonArray>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
namespace glim {
namespace {
class Preview : public QQuickImageProvider {
  public:
    Preview() : QQuickImageProvider(Image) {}
    Style style;
    QVector<Lookup> samples;
    // The address is index/short/revision or index/details/revision.
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        const auto [gloss, entry] = samples.value(id.section('/', 0, 0).toInt());
        auto image = Card::render(style, gloss, id.section('/', 1, 1) == "details", entry, 2);
        image.setDevicePixelRatio(1);
        *size = image.size();
        return image;
    }
};

Lookup completed(Lookup lookup) {
    if (lookup.entry.meaning.isEmpty()) {
        auto key = lookup.gloss.word.toCaseFolded();
        while (!key.isEmpty() && !key.back().isLetterOrNumber())
            key.chop(1);
        const auto local = localEntry(key, lookup.gloss.part);
        if (!local.meaning.isEmpty())
            lookup.entry = local;
    }
    return lookup;
}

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
    Q_PROPERTY(QStringList profiles READ sections NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QStringList samples READ samples NOTIFY samplesChanged)
    Q_PROPERTY(QStringList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)
    Q_PROPERTY(QVariantMap runtime READ runtime NOTIFY runtimeChanged)
    Preview* preview;
    Config cfg;
    QString text, problem;
    QStringList names;
    QJsonObject state;
    QFileSystemWatcher file;
    int number = 0, seen = -1;
    // Shows the user's own recent words. The fixed example stands in until there are some.
    void updateSamples() {
        const int count = state["lookups"].toInt();
        if (count == seen)
            return;
        seen = count;
        QVector<Lookup> recent;
        for (const auto item : command("recent")["recent"].toArray())
            recent.append(lookupFrom(item.toObject()));
        recent = varied(recent, 5);
        if (recent.isEmpty())
            recent.append({sample(), {}});
        std::transform(recent.begin(), recent.end(), recent.begin(), completed);
        preview->samples = recent;
        ++number;
        emit changed();
        emit samplesChanged();
    }
    bool apply(const QString& candidate) {
        problem.clear();
        if (auto parsed = parseConfig(candidate, problem); parsed && commit(text, candidate, problem)) {
            cfg = *parsed;
            text = candidate;
            preview->style = cfg.style;
        }
        problem.remove(QRegularExpression("^glim\\.conf:\\d+: "));
        ++number;
        emit changed();
        return problem.isEmpty();
    }
    void load() {
        if (!file.files().contains(configPath()))
            file.addPath(configPath());
        const auto current = configText();
        if (current == text)
            return;
        problem.clear();
        if (auto parsed = parseConfig(current, problem)) {
            cfg = *parsed;
            preview->style = cfg.style;
        }
        text = current;
        ++number;
        emit changed();
    }

  public:
    explicit Editor(Preview* provider) : preview(provider) {
        load();
        refresh();
        connect(&file, &QFileSystemWatcher::fileChanged, this, &Editor::load);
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
    QStringList fonts() const {
        return QFontDatabase::families(QFontDatabase::Vietnamese);
    }
    QVariantMap runtime() const {
        return state.toVariantMap();
    }
    QString error() const {
        return problem;
    }
    int revision() const {
        return number;
    }
    QVariantMap values() const {
        const auto& s = cfg.style;
        QVariantMap map{{"widget/font", s.font},
                        {"widget/size", s.size},
                        {"widget/width", s.width},
                        {"widget/margin", s.margin},
                        {"widget/position", s.position},
                        {"widget/foreground", s.foreground.name()},
                        {"widget/background", s.background.name()},
                        {"widget/accent", s.accent.name()},
                        {"widget/muted", s.muted.name()},
                        {"silver/prefetch", cfg.prefetch}};
        for (const auto& id : sections()) {
            const auto p = id == "default"  ? cfg.standard
                           : id == "silver" ? cfg.silver
                                            : cfg.apps.value(id.mid(4));
            map[id + "/enabled"] = p.enabled;
            map[id + "/mode"] = p.mode;
            map[id + "/right_click"] = p.right;
            map[id + "/hold"] = p.hold;
            map[id + "/expand"] = p.expand;
            map[id + "/screenshot"] = p.screenshot;
            map[id + "/delay_ms"] = p.delay;
        }
        return map;
    }
    Q_INVOKABLE QString label(const QString& id) const {
        return id == "silver" ? QStringLiteral("Silver Palace") : id.mid(4);
    }
    Q_INVOKABLE bool set(const QString& key, const QString& value) {
        return values().contains(key) && !value.contains('\n') && !value.contains('\r') &&
               apply(replaceFields(text, {{key, value}}));
    }
    Q_INVOKABLE bool add(const QString& name) {
        return validName(name) && !cfg.apps.contains(name) &&
               apply(replaceFields(text, profileFields(cfg.standard, "app:" + name)));
    }
    Q_INVOKABLE void remove(const QString& id) {
        if (id.startsWith("app:") && cfg.apps.contains(id.mid(4)))
            apply(removeSection(text, id));
    }
    Q_INVOKABLE void refresh() {
        if (auto next = command("status"); state != next) {
            state = next;
            emit runtimeChanged();
        }
        updateSamples();
    }
    Q_INVOKABLE void listApps() {
        names = applications();
        emit appsChanged();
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
    void samplesChanged();
    void appsChanged();
    void runtimeChanged();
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
    // Outside Plasma this style is often not installed.
    if (std::ranges::any_of(QQmlEngine().importPathList(), [](const QString& folder) {
            return QFile::exists(folder + "/org/kde/desktop/qmldir");
        }))
        QQuickStyle::setStyle("org.kde.desktop");
    QApplication::setWindowIcon(QIcon(":/assets/glim.svg"));
    auto* provider = new Preview;
    Editor editor(provider);
    QQmlApplicationEngine engine;
    engine.addImageProvider("card", provider);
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
