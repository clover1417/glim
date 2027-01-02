#include "config.h"
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <type_traits>
namespace glim {
bool validName(const QString& name) {
    static const QRegularExpression unsafe(R"([\x00-\x1f\x7F\[\]/*])");
    return !name.isEmpty() && name.size() <= 200 && name == name.trimmed() &&
           !unsafe.match(name).hasMatch();
}
bool eligibleApp(const QString& name) {
    return validName(name) && name.compare("glim", Qt::CaseInsensitive) != 0;
}
QStringList eligibleApps(QStringList names) {
    names.removeIf([](const auto& name) { return !eligibleApp(name); });
    names.sort(Qt::CaseInsensitive);
    const auto equal = [](const auto& a, const auto& b) {
        return a.compare(b, Qt::CaseInsensitive) == 0;
    };
    names.erase(std::unique(names.begin(), names.end(), equal), names.end());
    return names;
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
    bool skip = false, retained = false;
    for (auto line : text.split('\n')) {
        auto trimmed = line.trimmed();
        if (trimmed.startsWith('[') && trimmed.endsWith(']'))
            skip = trimmed.mid(1, trimmed.size() - 2).trimmed() == section;
        if (!skip || trimmed.isEmpty() || trimmed.startsWith('#'))
            out << line;
        if (!skip && !trimmed.startsWith('#') && !trimmed.startsWith('[') && trimmed.contains('='))
            retained = true;
    }
    auto result = out.join('\n');
    if (!retained && section.startsWith("app:"))
        return replaceFields(result, {{"default/enabled", QVariant(Profile{}.enabled).toString()}});
    return result;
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
    auto text = QString::fromUtf8(f.readAll());
    Config defaults;
    for (const auto& section : QStringList{"widget", "default", "general"}) {
        const auto header = "[" + section + "]";
        QStringList rows{header};
        for (const auto& setting : defaults.settings(section))
            rows << setting.key + " = " + setting.text();
        text.replace(header, rows.join('\n'));
    }
    return text;
}
std::optional<QString> configText(QString& error) {
    QFile file(configPath());
    if (!file.open(QFile::ReadOnly)) {
        error = file.fileName() + ": " + file.errorString();
        return {};
    }
    const auto text = QString::fromUtf8(file.readAll());
    if (file.error() != QFile::NoError) {
        error = file.fileName() + ": " + file.errorString();
        return {};
    }
    return text;
}
std::optional<Config> readConfig(QString& error, QString* source) {
    auto text = configText(error);
    if (!text)
        return {};
    if (source)
        *source = *text;
    return parseConfig(*text, error);
}
bool ensureConfig(QString& error) {
    if (QFile::exists(configPath()))
        return true;
    return commit({}, templateText(), error);
}
bool commit(const QString& before, const QString& next, QString& error, Config* saved) {
    auto parsed = parseConfig(next, error);
    if (!parsed)
        return false;
    const auto path = configPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QLockFile lock(path + ".lock");
    if (!lock.tryLock(250)) {
        error = lock.error() == QLockFile::LockFailedError ? "Another process is saving glim.conf."
                                                           : "Cannot lock " + path;
        return false;
    }
    if (before.isNull() ? QFile::exists(path) : configText(error) != before) {
        error = "Configuration changed on disk. Reload before saving.";
        return false;
    }
    QSaveFile file(path);
    auto raw = next.toUtf8();
    if (!file.open(QFile::WriteOnly) || file.write(raw) != raw.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    if (saved)
        *saved = std::move(*parsed);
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
const QList<FieldSpec>& cardFields() {
    using enum CardField;
    static const QList<FieldSpec> fields{{Meaning, "meaning", "Meaning in context", true, true},
                                         {Usage, "usage", "Usage", true, true},
                                         {Expansion, "expansion", "Acronym expansion", true, true},
                                         {About, "about", "Background", true, true},
                                         {Original, "original", "Literal meaning", true, true},
                                         {Phrase, "phrase", "Word or phrase", true, true},
                                         {Translation, "translation", "Full translation", false, true},
                                         {Source, "source", "Original passage", false, true},
                                         {Headword, "headword", "Dictionary word", false, true},
                                         {Grammar, "grammar", "Part of speech", false, true},
                                         {Pronunciation, "pronunciation", "Pronunciation", false, true},
                                         {Note, "note", "Usage note", false, true},
                                         {Definition, "definition", "Definition", false, true},
                                         {Example, "example", "Example", false, true},
                                         {Alternatives, "alternatives", "Other meanings", false, true},
                                         {Word, "word", "Word under pointer", false, false}};
    return fields;
}
CardLayout CardLayout::defaults(bool expanded) {
    CardLayout layout;
    for (const auto& spec : cardFields())
        if (expanded ? spec.details : spec.compact)
            layout.fields.append(spec.field);
    return layout;
}
std::optional<CardLayout> CardLayout::parse(const QString& value) {
    CardLayout layout;
    const auto& specs = cardFields();
    for (const auto& part : value.split(',')) {
        const auto key = part.trimmed();
        const auto it = std::find_if(specs.cbegin(), specs.cend(),
                                     [&](const auto& spec) { return spec.key == key; });
        if (it == specs.cend() || layout.fields.contains(it->field))
            return {};
        layout.fields.append(it->field);
    }
    return layout;
}
QString CardLayout::text() const {
    QStringList keys;
    for (const auto field : fields)
        for (const auto& spec : cardFields())
            if (spec.field == field)
                keys.append(spec.key);
    return keys.join(',');
}
bool CardLayout::needsEntry() const {
    using enum CardField;
    return fields.contains(Headword) || fields.contains(Grammar) || fields.contains(Pronunciation) ||
           fields.contains(Definition) || fields.contains(Example) || fields.contains(Alternatives);
}
bool CardLayout::needsPassage() const {
    return fields.contains(CardField::Translation) || fields.contains(CardField::Source);
}
namespace {
template <typename T, typename F> void widgetFields(T& style, F field) {
    field(style.font, {"font", "Font", "Font family for the lookup card"});
    field(style.size, {"size", "Text size", {}, {}, 12, 26, 1, "px"});
    field(style.scale, {"scale", "Scale", {}, {}, 75, 200, 5, "%", 100});
    field(style.width, {"width", "Maximum width", {}, {}, 260, 640, 20, "px"});
    field(style.margin, {"margin", "Pointer distance", {}, {}, 8, 80, 2, "px"});
    field(style.position,
          {"position", "Position", "Relative to the pointer", {"auto", "above", "below"}});
    field(style.accent, {"accent", "Meaning"});
    field(style.foreground, {"foreground", "Text"});
    field(style.background, {"background", "Background"});
    field(style.muted, {"muted", "Source text"});
    field(style.compact,
          {"compact", "Quick lookup", "Card fields in display order, separated by commas"});
    field(style.details, {"details", "Details", "Card fields in display order, separated by commas"});
}
template <typename T, typename F> void generalFields(T& config, F field) {
    field(config.native, {"wayland", "Native Wayland", "Read windows that do not use X11"});
    field(config.online, {"online", "Google Translate", "Off: local translation only"});
}
template <typename T, typename F> void profileFields(T& profile, bool perApp, F field) {
    field(profile.enabled, {"enabled", "Lookup", "Allow lookups in this profile"});
    field(profile.hold, {"hold", "Hold", "Alt or a chord like Ctrl+Shift+K"});
    field(profile.expand, {"expand", "Details", "F1 to F12, A to Z, 0 to 9 or Space"});
    field(profile.screenshot, {"screenshot", "Screenshot", "Copy screen with the card"});
    field(profile.delay, {"delay_ms", "Hold delay", {}, {}, 0, 1000, 50, "ms"});
    field(profile.mode, {"mode", "Reading mode", "Text recognition", {"auto", "document", "game"}});
    field(profile.right, {"right_click", "Right-click", "Show details on right-click"});
    if (perApp)
        field(profile.prefetch, {"prefetch", "Read in advance", "Read before holding the shortcut"});
    field(profile.interval, {"interval_ms", "Scan interval", {}, {}, 200, 3000, 20, "ms"});
}
constexpr auto legacy = "silver";
struct Input {
    QString value;
    int line = 0;
};
using Section = QMap<QString, Input>;
bool verify(Profile& p, bool explicitScreenshot) {
    const auto trigger = triggerOf(p.hold);
    if (trigger == p.expand)
        return false;
    auto free = [&](const QString& key) { return key != trigger && key != p.expand; };
    if (free(p.screenshot))
        return true;
    if (explicitScreenshot)
        return false;
    // Preserve existing bindings when upgrading profiles without a screenshot key.
    for (auto key : {"P", "K", "B"})
        if (free(key)) {
            p.screenshot = key;
            return true;
        }
    return false;
}
std::optional<Config> parse(QString text, QString& error, const QStringList& exclusions) {
    error.clear();
    Config c;
    QString section;
    int row = 0;
    QMap<QString, Section> groups;
    auto fail = [&](QString msg) -> std::optional<Config> {
        error = QString("glim.conf:%1: %2").arg(row).arg(msg);
        return {};
    };
    bool any = false;
    for (auto line : text.split('\n')) {
        ++row;
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            section = line.mid(1, line.size() - 2).trimmed();
            if (section.startsWith("app:") && eligibleApp(section.mid(4))) {
                const auto name = section.mid(4);
                if (const auto other = c.appName(name); !other.isEmpty() && name != other)
                    return fail("duplicate application ID: " + name + " matches " + other);
                c.apps.insert(name, Profile{});
            } else if (section != legacy && section != "widget" && section != "default" &&
                       section != "general")
                return fail("unknown section");
            groups[section];
            continue;
        }
        const auto equals = line.indexOf('=');
        if (section.isEmpty() || equals < 1)
            return fail("expected section and key = value");
        const auto key = line.left(equals).trimmed(), value = line.mid(equals + 1).trimmed();
        if (groups[section].contains(key) || value.isEmpty())
            return fail("duplicate or empty " + key);
        groups[section][key] = {value, row};
        any = true;
    }
    if (!any)
        return fail("No settings found.");
    auto assign = [&](const QString& section, Profile* p = nullptr) {
        auto entries = groups.value(section);
        const bool explicitScreenshot = entries.contains("screenshot");
        auto field = [&](auto& dest, const Setting& spec) {
            if (!error.isEmpty() || !entries.contains(spec.key))
                return;
            const auto input = entries.take(spec.key);
            row = input.line;
            const auto& value = input.value;
            bool valid = true;
            using T = std::remove_reference_t<decltype(dest)>;
            if constexpr (std::is_same_v<T, bool>) {
                valid = value == "true" || value == "false";
                dest = value == "true";
            } else if constexpr (std::is_same_v<T, CardLayout>) {
                const auto layout = CardLayout::parse(value);
                valid = layout.has_value();
                if (valid)
                    dest = *layout;
            } else if constexpr (std::is_same_v<T, QColor>) {
                dest = QColor(value);
                valid = dest.isValid() && dest.alpha() == 255;
            } else if constexpr (std::is_arithmetic_v<T>) {
                if constexpr (std::is_integral_v<T>)
                    dest = value.toInt(&valid);
                else
                    dest = value.toDouble(&valid);
                valid = valid && dest >= double(spec.minimum) / spec.factor &&
                        dest <= double(spec.maximum) / spec.factor;
            } else {
                dest = value;
                if (!spec.choices.isEmpty())
                    valid = spec.choices.contains(value);
                else if (spec.key == "hold")
                    valid = validHold(value);
                else if (spec.key == "expand" || spec.key == "screenshot")
                    valid = validTrigger(value);
            }
            if (!valid)
                fail("invalid setting " + section + "/" + spec.key + " = " + value);
        };
        if (p)
            profileFields(*p, section != "default", field);
        else if (section == "widget")
            widgetFields(c.style, field);
        else {
            generalFields(c, field);
            bool retired = false;
            field(retired, {"motion", "Motion"}); // Written by versions before 0.3.
        }
        if (!error.isEmpty())
            return false;
        if (!entries.isEmpty()) {
            row = entries.first().line;
            fail("unknown setting " + section + "/" + entries.firstKey());
            return false;
        }
        if (p && !verify(*p, explicitScreenshot)) {
            fail(section + ": Lookup, details and screenshot need different keys.");
            return false;
        }
        return true;
    };
    if (!assign("general") || !assign("widget") || !assign("default", &c.standard))
        return {};
    if (groups.contains(legacy)) {
        auto& unassigned = c.unassigned.emplace();
        unassigned.right = true;
        unassigned.delay = 0;
        if (!assign(legacy, &unassigned))
            return {};
        unassigned.prefetch = false;
    }
    for (const auto& name : exclusions)
        if (c.appName(name).isEmpty()) {
            c.inheritedApps.insert(name);
            c.apps.insert(name, Profile{});
        }
    for (auto it = c.apps.begin(); it != c.apps.end(); ++it) {
        auto& profile = it.value();
        profile = c.standard;
        if (exclusions.contains(it.key(), Qt::CaseInsensitive))
            profile.enabled = false;
        if (!assign("app:" + it.key(), &profile))
            return {};
    }
    for (auto color : {c.style.foreground, c.style.muted, c.style.accent})
        if (contrast(color, c.style.background) < minimumTextContrast)
            return fail(
                QString("Text is too hard to read on this background. Contrast must be at least %1:1.")
                    .arg(minimumTextContrast));
    return c;
}
} // namespace
Profile Config::sectionProfile(const QString& section) const {
    return section.startsWith("app:") ? apps.value(section.mid(4), standard) : standard;
}
QList<Setting> Config::settings(const QString& section) const {
    QList<Setting> result;
    const auto collect = [&](const auto& value, Setting spec) {
        if constexpr (std::is_same_v<std::decay_t<decltype(value)>, CardLayout>)
            spec.value = value.text();
        else
            spec.value = QVariant::fromValue(value);
        if (spec.value.metaType().id() == QMetaType::Bool)
            spec.choices = {"true", "false"};
        result.append(std::move(spec));
    };
    if (section == "general") {
        generalFields(*this, collect);
#ifndef Q_OS_LINUX
        result.removeIf([](const auto& item) { return item.key == "wayland"; });
#endif
    } else if (section == "widget")
        widgetFields(style, collect);
    else {
        const auto current = sectionProfile(section);
        profileFields(current, section.startsWith("app:"), collect);
    }
    return result;
}
QString assignProfile(const QString& text, const QString& name, const Profile& profile) {
    QHash<QString, QString> fields;
    profileFields(profile, true, [&](const auto& value, Setting spec) {
        spec.value = QVariant::fromValue(value);
        fields["app:" + name + "/" + spec.key] = spec.text();
    });
    return replaceFields(removeSection(text, legacy), fields);
}
static const QStringList& defaultExclusions() {
    // Upgrade old files in memory; the shipped profiles are the only list of exclusions.
    static const QStringList names = [] {
        QStringList result;
        QString error;
        if (const auto defaults = parse(templateText(), error, {}))
            for (auto it = defaults->apps.cbegin(); it != defaults->apps.cend(); ++it)
                if (!it->enabled)
                    result.append(it.key());
        return result;
    }();
    return names;
}
bool excludedByDefault(const QString& name) {
    return defaultExclusions().contains(name, Qt::CaseInsensitive);
}
std::optional<Config> parseConfig(QString text, QString& error) {
    return parse(std::move(text), error, defaultExclusions());
}
QString Config::appName(const QString& app) const {
    for (auto it = apps.cbegin(); it != apps.cend(); ++it)
        if (it.key().compare(app, Qt::CaseInsensitive) == 0)
            return it.key();
    return {};
}
Profile Config::profile(const QString& app) const {
    const auto name = appName(app);
    return name.isEmpty() ? standard : apps.value(name);
}
QString replaceFields(QString text, const QHash<QString, QString>& fields) {
    auto lines = text.split('\n');
    const QString ending = lines.first().endsWith('\r') ? "\r" : "";
    if (lines.last().isEmpty())
        lines.removeLast();
    QString section;
    auto remain = fields;
    QHash<QString, qsizetype> last;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        auto& line = lines[i];
        const auto l = line.trimmed();
        if (l.isEmpty() || l.startsWith('#'))
            continue;
        if (l.startsWith('[') && l.endsWith(']')) {
            section = l.mid(1, l.size() - 2).trimmed();
        } else if (l.contains('=')) {
            auto key = l.section('=', 0, 0).trimmed();
            auto name = section + "/" + key;
            if (remain.contains(name)) {
                const auto start = line.indexOf('=') + 1;
                const auto old = line.mid(start).trimmed();
                line.replace(line.indexOf(old, start), old.size(), remain.take(name));
            }
        }
        last[section] = i;
    }
    auto keys = remain.keys();
    keys.sort();
    for (const auto& key : keys) {
        section = key.section('/', 0, 0);
        if (!last.contains(section)) {
            last[section] = lines.size();
            lines << "[" + section + "]" + ending;
        }
        lines[last.value(section)] += "\n" + key.section('/', 1) + " = " + remain.value(key) + ending;
    }
    return lines.join('\n') + '\n';
}
} // namespace glim
