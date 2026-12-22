#include "commands.h"
#include "screen.h"
#include <QJsonArray>
#include <QTextStream>
#include <unistd.h>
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
int terminal() {
    QTextStream in(stdin), out(stdout);
    QString message;
    for (;;) {
        auto current = configText();
        QString error;
        auto cfg = parseConfig(current, error);
        if (!cfg) {
            out << error << Qt::endl;
            return 1;
        }
        auto state = command("status");
        if (isatty(STDOUT_FILENO))
            out << "\033[2J\033[H";
        out << "GLIM    English to Vietnamese     " << (state["enabled"].toBool() ? "ON" : "PAUSED")
            << "    " << state["backend"].toString() << "  " << state["app"].toString() << "\n\n";
        auto sections = profiles(*cfg);
        for (int i = 0; i < sections.size(); ++i)
            out << i + 1 << ". "
                << describe(sections[i], i == 0   ? cfg->standard
                                         : i == 1 ? cfg->silver
                                                  : cfg->apps.value(sections[i].mid(4)))
                << '\n';
        out << "\n[a] Add application   [w] Appearance   [v] Advanced\n[p] Pause/resume     [r] "
               "Refresh      [q] Close menu\n";
        if (!message.isEmpty())
            out << message << '\n';
        out << "> " << Qt::flush;
        auto pick = in.readLine().trimmed();
        if (pick.isNull() || pick == "q")
            return 0;
        message.clear();
        if (pick == "p") {
            message = command(state["enabled"].toBool() ? "off" : "on")["error"].toString();
            continue;
        }
        if (pick == "r")
            continue;
        auto section = sections.value(pick.toInt() - 1);
        QHash<QString, QString> fields;
        if (pick == "a") {
            auto apps = applications();
            for (int i = 0; i < apps.size(); ++i)
                out << i + 1 << ". " << apps[i] << '\n';
            out << "Application number or ID: " << Qt::flush;
            auto name = in.readLine().trimmed();
            name = apps.value(name.toInt() - 1, name);
            if (!validName(name) || cfg->apps.contains(name)) {
                message = "Choose a new application ID.";
                continue;
            }
            section = "app:" + name;
            fields = profileFields(cfg->standard, section);
        }
        if (pick == "w")
            section = "widget";
        if (pick == "v")
            section = "general";
        if (section.isEmpty())
            continue;
        QStringList options;
        if (section == "widget")
            options = {"font",     "size",   "scale",      "width",      "margin",
                       "position", "accent", "foreground", "background", "muted"};
        else if (section == "general")
            options = {"wayland"};
        else {
            options = {"hold", "expand", "screenshot", "enabled", "right_click", "mode", "delay_ms"};
            if (section == "silver")
                options << "prefetch" << "interval_ms";
        }
        out << "[" << section << "]   Enter keeps the current value.\n";
        auto effective = replaceFields(templateText(), fields);
        auto value = [](QString text, QString group, QString option) {
            bool active = false;
            for (auto line : text.split('\n')) {
                line = line.trimmed();
                if (line.startsWith('['))
                    active = line == "[" + group + "]";
                if (active && line.section('=', 0, 0).trimmed() == option)
                    return line.section('=', 1).trimmed();
            }
            return QString{};
        };
        bool remove = false;
        if (section.startsWith("app:") && fields.isEmpty()) {
            out << "Enter to edit or type remove: " << Qt::flush;
            remove = in.readLine().trimmed() == "remove";
        }
        if (!remove)
            for (const auto& option : options) {
                QString val = value(current, section, option);
                if (val.isEmpty())
                    val = value(effective, section, option);
                out << option << " [" << val << "]: " << Qt::flush;
                auto result = in.readLine();
                if (result.isNull())
                    return 0;
                if (!result.trimmed().isEmpty())
                    fields[section + "/" + option] = result.trimmed();
            }
        auto next = remove ? removeSection(current, section) : replaceFields(current, fields);
        message = commit(current, next, error) ? "Saved " + section : error;
    }
}
} // namespace
int cli(const QStringList& args) {
    if (args.value(1) == "tui")
        return terminal();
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
