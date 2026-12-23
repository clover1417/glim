#include "commands.h"
#include "screen.h"
#include <QJsonArray>
#include <QTextStream>
namespace glim {
QStringList applications() {
    QStringList list;
    auto result = command("apps");
    for (auto name : result["apps"].toArray())
        list << name.toString();
    if (!result.contains("apps")) {
        Screen screen;
        list = screen.apps();
    }
    list.removeIf([](const QString& n) { return !validName(n); });
    list.removeDuplicates();
    list.sort(Qt::CaseInsensitive);
    return list;
}
QStringList profiles(const Config& cfg) {
    QStringList result{"default", "silver"};
    auto names = cfg.apps.keys();
    names.sort(Qt::CaseInsensitive);
    for (const auto& n : names)
        result << "app:" + n;
    return result;
}
QHash<QString, QString> profileFields(const Profile& p, const QString& section) {
    return {{section + "/hold", p.hold},
            {section + "/expand", p.expand},
            {section + "/screenshot", p.screenshot},
            {section + "/right_click", p.right ? "true" : "false"},
            {section + "/enabled", p.enabled ? "true" : "false"},
            {section + "/mode", p.mode},
            {section + "/delay_ms", QString::number(p.delay)}};
}
bool commit(const QString& before, const QString& next, QString& error) {
    if (configText() != before) {
        error = "Configuration changed on disk. Reload before saving.";
        return false;
    }
    return saveText(next, error);
}
namespace {
QString describe(const QString& id, const Profile& p) {
    if (!p.enabled)
        return id + "   disabled";
    return id + "   " + p.hold + "   + " + p.expand + (p.right ? " or right-click" : "") +
           "   screenshot: " + p.screenshot + "   " + p.mode;
}
} // namespace
int cli(const QStringList& args) {
    QTextStream out(stdout);
    auto fail = [](QString msg) {
        QTextStream(stderr) << msg << Qt::endl;
        return 1;
    };
    auto original = configText();
    QString error;
    auto cfg = parseConfig(original, error);
    if (!cfg)
        return fail(error);
    QString verb = args.value(1), section = args.value(2);
    if (verb == "profiles") {
        out << describe("default", cfg->standard) << '\n' << describe("silver", cfg->silver) << '\n';
        for (const auto& id : profiles(*cfg).mid(2))
            out << describe(id, cfg->apps.value(id.mid(4))) << '\n';
        return 0;
    }
    if (verb == "remove") {
        if (args.size() != 3 || !cfg->apps.contains(section))
            return fail("Expected an existing application ID");
        if (!commit(original, removeSection(original, "app:" + section), error))
            return fail(error);
        out << "Removed override: " << section << Qt::endl;
        return 0;
    }
    if (!QStringList{"default", "silver", "widget", "general"}.contains(section) &&
        !(section.startsWith("app:") && validName(section.mid(4))))
        return fail("Expected default, silver, widget, general or app:ID");
    if (args.size() < 4)
        return fail("Usage: glim set SECTION key=value ...");
    QHash<QString, QString> fields;
    if (section.startsWith("app:") && !cfg->apps.contains(section.mid(4)))
        fields = profileFields(cfg->standard, section);
    for (const auto& pair : args.mid(3)) {
        auto key = pair.section('=', 0, 0);
        auto value = pair.section('=', 1);
        if (key.isEmpty() || key != key.trimmed() || key.startsWith('#') || !validName(key) ||
            pair.contains('\n') || pair.contains('\r') || value.isEmpty())
            return fail("Expected key=value");
        fields[section + "/" + key] = value;
    }
    if (!commit(original, replaceFields(original, fields), error))
        return fail(error);
    out << "Saved " << section << Qt::endl;
    return 0;
}
} // namespace glim
