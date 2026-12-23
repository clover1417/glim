#include "config.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <cmath>
namespace glim {
bool validName(const QString& name) {
    static const QRegularExpression unsafe(R"([\x00-\x1f\x7F\[\]/*])");
    return !name.isEmpty() && name.size() <= 200 && name == name.trimmed() &&
           !unsafe.match(name).hasMatch();
}
static bool validTrigger(const QString& key) {
    static const QRegularExpression expr("^(F([1-9]|1[0-2])|[A-Z0-9]|Space)$");
    return expr.match(key).hasMatch();
}
QString triggerOf(const QString& text) {
    auto last = text.section('+', -1);
    return validTrigger(last) ? last : QString{};
}
QString modifiersOf(const QString& text) {
    return triggerOf(text).isEmpty() ? text : text.section('+', 0, -2);
}
bool validHold(const QString& text) {
    auto parts = text.split('+');
    bool key = validTrigger(parts.last());
    if (key)
        parts.removeLast();
    if (parts.isEmpty())
        return false;
    const QStringList allowed{"Ctrl", "Alt", "Shift", "Meta"};
    for (const auto& name : parts)
        if (!allowed.contains(name) || parts.count(name) != 1)
            return false;
    return parts.size() > 1 || parts.first() == "Alt" || key;
}
QString removeSection(const QString& text, const QString& section) {
    QStringList out;
    bool skip = false;
    for (auto line : text.split('\n')) {
        auto trimmed = line.trimmed();
        if (trimmed.startsWith('[') && trimmed.endsWith(']'))
            skip = trimmed.mid(1, trimmed.size() - 2).trimmed() == section;
        if (!skip || trimmed.startsWith('#'))
            out << line;
    }
    return out.join('\n').trimmed() + "\n";
}
QString configPath() {
    // Qt looks at this variable on Linux only.
    const auto chosen = qEnvironmentVariable("XDG_CONFIG_HOME");
    return (QDir::isAbsolutePath(chosen)
                ? chosen
                : QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)) +
           "/glim/glim.conf";
}
QString templateText() {
    QFile f(":/assets/glim.conf");
    if (!f.open(QFile::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}
QString configText() {
    QFile f(configPath());
    if (!f.exists())
        return templateText();
    if (!f.open(QFile::ReadOnly))
        return "! unreadable file";
    return QString::fromUtf8(f.readAll());
}
bool saveText(const QString& text, QString& error) {
    if (!parseConfig(text, error))
        return false;
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    QSaveFile file(configPath());
    auto raw = text.toUtf8();
    if (!file.open(QFile::WriteOnly) || file.write(raw) != raw.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}
double contrast(QColor a, QColor b) {
    auto channel = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    auto lum = [&](QColor c) {
        return .2126 * channel(c.redF()) + .7152 * channel(c.greenF()) + .0722 * channel(c.blueF()) +
               .05;
    };
    double x = lum(a), y = lum(b);
    return std::max(x, y) / std::min(x, y);
}
std::optional<Config> parseConfig(QString text, QString& error) {
    Config c;
    QString section;
    int row = 0;
    QSet<QString> seen;
    auto fail = [&](QString msg) -> std::optional<Config> {
        error = QString("glim.conf:%1: %2").arg(row).arg(msg);
        return {};
    };
    for (auto line : text.split('\n')) {
        ++row;
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            section = line.mid(1, line.size() - 2).trimmed();
            if (section.startsWith("app:") && validName(section.mid(4))) {
                auto name = section.mid(4);
                if (!c.apps.contains(name))
                    c.apps.insert(name, Profile{});
            } else if (section != "silver" && section != "widget" && section != "default" &&
                       section != "general")
                return fail("unknown section");
            continue;
        }
        auto equals = line.indexOf('=');
        if (section.isEmpty() || equals < 1)
            return fail("expected section and key = value");
        QString k = line.left(equals).trimmed(), v = line.mid(equals + 1).trimmed(),
                path = section + "/" + k;
        if (seen.contains(path) || v.isEmpty())
            return fail("duplicate or empty " + k);
        seen.insert(path);
        bool valid = true;
        auto boolean = [&] {
            valid = v == "true" || v == "false";
            return v == "true";
        };
        auto integer = [&](int lo, int hi) {
            int n = v.toInt(&valid);
            valid = valid && n >= lo && n <= hi;
            return n;
        };
        auto color = [&] {
            QColor result(v);
            valid = result.isValid() && result.alpha() == 255;
            return result;
        };
        auto& s = c.style;
        if (section == "widget") {
            if (k == "font")
                s.font = v;
            else if (k == "size")
                s.size = integer(12, 26);
            else if (k == "width")
                s.width = integer(260, 640);
            else if (k == "scale") {
                s.scale = v.toDouble(&valid);
                valid = valid && s.scale >= .75 && s.scale <= 2;
            } else if (k == "margin")
                s.margin = integer(8, 80);
            else if (k == "background")
                s.background = color();
            else if (k == "foreground")
                s.foreground = color();
            else if (k == "accent")
                s.accent = color();
            else if (k == "muted")
                s.muted = color();
            else if (k == "position") {
                s.position = v;
                valid = v == "above" || v == "below" || v == "auto";
            } else
                valid = false;
        } else if (path == "general/motion")
            boolean(); // Written by versions before 0.3.
        else if (path == "general/wayland")
            c.native = boolean();
        else if (section == "general")
            return fail("unknown general setting " + k);
        else if (path == "silver/prefetch")
            c.prefetch = boolean();
        else if (path == "silver/interval_ms")
            c.interval = integer(200, 3000);
        else {
            Profile& p = section == "silver"    ? c.silver
                         : section == "default" ? c.standard
                                                : c.apps[section.mid(4)];
            if (k == "right_click")
                p.right = boolean();
            else if (k == "enabled")
                p.enabled = boolean();
            else if (k == "mode") {
                valid = QStringList{"auto", "game", "document"}.contains(v);
                p.mode = v;
            } else if (k == "expand") {
                valid = validTrigger(v);
                p.expand = v;
            } else if (k == "screenshot") {
                valid = validTrigger(v);
                p.screenshot = v;
            } else if (k == "hold") {
                valid = validHold(v);
                p.hold = v;
            } else if (k == "delay_ms")
                p.delay = integer(0, 1000);
            else
                valid = false;
        }
        if (!valid)
            return fail("invalid setting " + path + " = " + v);
    }
    for (auto it = c.apps.begin(); it != c.apps.end(); ++it) {
        const auto prefix = "app:" + it.key() + "/";
        auto& profile = it.value();
        if (!seen.contains(prefix + "hold"))
            profile.hold = c.standard.hold;
        if (!seen.contains(prefix + "expand"))
            profile.expand = c.standard.expand;
        if (!seen.contains(prefix + "screenshot"))
            profile.screenshot = c.standard.screenshot;
        if (!seen.contains(prefix + "enabled"))
            profile.enabled = c.standard.enabled;
        if (!seen.contains(prefix + "mode"))
            profile.mode = c.standard.mode;
        if (!seen.contains(prefix + "right_click"))
            profile.right = c.standard.right;
        if (!seen.contains(prefix + "delay_ms"))
            profile.delay = c.standard.delay;
    }
    auto verify = [&](Profile& p, const QString& section) {
        auto trigger = triggerOf(p.hold);
        if (trigger == p.expand)
            return false;
        auto free = [&](const QString& key) { return key != trigger && key != p.expand; };
        if (free(p.screenshot))
            return true;
        if (seen.contains(section + "/screenshot"))
            return false;
        // Preserve existing bindings when upgrading profiles without a screenshot key.
        for (auto key : {"P", "K", "B"})
            if (free(key)) {
                p.screenshot = key;
                return true;
            }
        return false;
    };
    if (!verify(c.standard, "default") || !verify(c.silver, "silver"))
        return fail("Lookup, details and screenshot need different keys.");
    for (auto it = c.apps.begin(); it != c.apps.end(); ++it)
        if (!verify(it.value(), "app:" + it.key()))
            return fail("duplicate shortcut for " + it.key());
    for (auto color : {c.style.foreground, c.style.muted, c.style.accent})
        if (contrast(color, c.style.background) < 4.5)
            return fail(
                "Text is too hard to read on this background. Contrast must be at least 4.5:1.");
    return c;
}
Profile Config::profile(const QString& app, bool isSilver) const {
    for (auto it = apps.cbegin(); it != apps.cend(); ++it)
        if (it.key().compare(app, Qt::CaseInsensitive) == 0)
            return it.value();
    return isSilver ? silver : standard;
}
QString replaceFields(QString text, const QHash<QString, QString>& fields) {
    QString section;
    auto remain = fields;
    QStringList out;
    auto finish = [&] {
        for (auto key : remain.keys())
            if (key.startsWith(section + "/"))
                out.append(key.section('/', 1) + " = " + remain.take(key));
    };
    for (auto line : text.split('\n')) {
        auto l = line.trimmed();
        if (l.startsWith('[')) {
            finish();
            section = l.mid(1, l.size() - 2).trimmed();
        } else if (!l.startsWith('#') && l.contains('=')) {
            auto key = l.section('=', 0, 0).trimmed();
            auto name = section + "/" + key;
            if (remain.contains(name))
                line = key + " = " + remain.take(name);
        }
        out << line;
    }
    finish();
    while (!remain.isEmpty()) {
        section = remain.constBegin().key().section('/', 0, 0);
        out << "[" + section + "]";
        finish();
    }
    return out.join('\n').trimmed() + "\n";
}
} // namespace glim
