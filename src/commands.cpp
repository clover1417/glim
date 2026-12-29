#include "commands.h"
#include "screen.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QTextStream>
namespace glim {
bool initializeConfig(QString& error) {
    if (QFileInfo::exists(configPath()))
        return true;
    if (readerActive()) {
        error = "Configuration missing while the reader is running. Restore " + configPath();
        return false;
    }
    return ensureConfig(error);
}
QString readerWarning(const QJsonObject& state) {
    if (state.contains("enabled") && state.value("running").toBool(true) && !state.contains("online"))
        return "An older reader is running. Restart Glim to apply privacy settings.";
    return state.value("warning").toString();
}
QStringList applications() {
    QStringList list;
    const auto result = command("apps");
    for (auto name : result["apps"].toArray())
        list << name.toString();
    if (!result.contains("apps")) {
        Screen screen;
        return screen.apps();
    }
    return eligibleApps(std::move(list));
}
QStringList profiles(const Config& cfg) {
    QStringList result{"default"};
    auto names = cfg.apps.keys();
    names.sort(Qt::CaseInsensitive);
    for (const auto& n : names)
        result << "app:" + n;
    return result;
}
namespace {
QString describe(const QString& id, const Profile& p) {
    if (!p.enabled)
        return id + "   disabled";
    return id + "   " + p.hold + "   + " + p.expand + (p.right ? " or right-click" : "") +
           "   screenshot: " + p.screenshot + "   " + p.mode +
           (p.prefetch ? "   advance reading: " + QString::number(p.interval) + " ms" : "");
}
} // namespace
int cli(const QStringList& args) {
    QTextStream out(stdout);
    auto fail = [](QString msg) {
        QTextStream(stderr) << msg << Qt::endl;
        return 1;
    };
    QString error, original;
    if (!initializeConfig(error))
        return fail(error);
    auto cfg = readConfig(error, &original);
    if (!cfg)
        return fail(error);
    QString verb = args.value(1), section = args.value(2);
    if (verb == "profiles") {
        for (const auto& id : profiles(*cfg))
            out << describe(id, cfg->sectionProfile(id)) << '\n';
        return 0;
    }
    if (verb == "remove") {
        section = cfg->appName(section);
        if (args.size() != 3 || section.isEmpty())
            return fail("Expected an existing application ID");
        if (cfg->inheritedApps.contains(section))
            return fail(section + " is excluded by default and has no override to remove.");
        if (!commit(original, removeSection(original, "app:" + section), error))
            return fail(error);
        out << "Removed override: " << section;
        if (excludedByDefault(section))
            out << " (disabled by default)";
        out << Qt::endl;
        return 0;
    }
    if (!QStringList{"default", "widget", "general"}.contains(section) &&
        !(section.startsWith("app:") && eligibleApp(section.mid(4))))
        return fail("Expected default, widget, general or app:ID");
    if (args.size() < 4)
        return fail("Usage: glim set SECTION key=value ...");
    QHash<QString, QString> fields;
    if (section.startsWith("app:")) {
        const auto existing = cfg->appName(section.mid(4));
        if (!existing.isEmpty())
            section = "app:" + existing;
        else
            fields[section + "/enabled"] = cfg->standard.enabled ? "true" : "false";
    }
    QSet<QString> specified;
    for (const auto& pair : args.mid(3)) {
        auto key = pair.section('=', 0, 0);
        auto value = pair.section('=', 1);
        if (key.isEmpty() || key != key.trimmed() || key.startsWith('#') || !validName(key) ||
            pair.contains('\n') || pair.contains('\r') || value.isEmpty())
            return fail("Expected key=value");
        if (specified.contains(key))
            return fail("Duplicate setting: " + key);
        specified.insert(key);
        fields[section + "/" + key] = value;
    }
    if (!commit(original, replaceFields(original, fields), error))
        return fail(error);
    out << "Saved " << section << Qt::endl;
    if (specified.contains("online") || specified.contains("prefetch")) {
        const auto warning = readerWarning(command("status"));
        if (!warning.isEmpty())
            QTextStream(stderr) << warning << Qt::endl;
    }
    return 0;
}
} // namespace glim
