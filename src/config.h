#pragma once
#include <QColor>
#include <QHash>
#include <QSet>
#include <QVariant>
#include <optional>
namespace glim {
inline constexpr double minimumTextContrast = 4.5;
enum class CardField {
    Meaning,
    Usage,
    Expansion,
    About,
    Original,
    Phrase,
    Translation,
    Source,
    Headword,
    Grammar,
    Pronunciation,
    Note,
    Definition,
    Example,
    Alternatives,
    Word
};
struct FieldSpec {
    CardField field;
    QString key, label;
    bool compact, details;
};
const QList<FieldSpec>& cardFields();
struct CardLayout {
    QList<CardField> fields;
    static CardLayout defaults(bool expanded);
    static std::optional<CardLayout> parse(const QString& value);
    QString text() const;
    bool needsEntry() const;
    bool needsPassage() const;
    bool operator==(const CardLayout&) const = default;
};
struct Style {
    QString font = "Noto Sans";
    int size = 16, width = 360, margin = 18;
    double scale = 1;
    QColor background{"#17212A"}, foreground{"#F5F3EE"}, accent{"#96E4C6"}, muted{"#B7C4CC"};
    QString position = "auto";
    CardLayout compact = CardLayout::defaults(false), details = CardLayout::defaults(true);
    const CardLayout& layout(bool expanded) const {
        return expanded ? details : compact;
    }
    bool operator==(const Style&) const = default;
};
struct Profile {
    QString hold = "Alt";
    QString expand = "F6";
    bool right = false;
    bool enabled = true;
    QString mode = "auto";
    QString screenshot = "F8";
    int delay = 150;
    bool prefetch = false;
    int interval = 320;
    bool game() const {
        return mode == "game";
    }
    bool automatic() const {
        return mode == "auto";
    }
    bool operator==(const Profile&) const = default;
};
struct Setting {
    QString key, label;
    QString hint{};
    QStringList choices{};
    int minimum = 0, maximum = 0, step = 0;
    QString unit{};
    int factor = 1;
    QVariant value{};
    bool color() const {
        return value.metaType().id() == QMetaType::QColor;
    }
    QString text() const {
        return color() ? value.value<QColor>().name() : value.toString();
    }
};
struct Config {
    Style style;
    Profile standard;
    bool native = true;
    bool online = true;
    QHash<QString, Profile> apps;
    QSet<QString> inheritedApps;
    std::optional<Profile> unassigned;
    // Window classes differ in case between X11 and Wayland.
    QString appName(const QString& app) const;
    Profile profile(const QString& app) const;
    Profile sectionProfile(const QString& section) const;
    QList<Setting> settings(const QString& section) const;
    bool operator==(const Config&) const = default;
};
bool validName(const QString& name);
bool eligibleApp(const QString& name);
QStringList eligibleApps(QStringList names);
bool excludedByDefault(const QString& name);
bool validHold(const QString& text);
QString modifiersOf(const QString& text);
QString triggerOf(const QString& text);
QString removeSection(const QString& text, const QString& section);
QString configPath();
QString templateText();
std::optional<QString> configText(QString& error);
bool ensureConfig(QString& error);
bool commit(const QString& before, const QString& next, QString& error, Config* saved = nullptr);
std::optional<Config> parseConfig(QString text, QString& error);
std::optional<Config> readConfig(QString& error, QString* source = nullptr);
QString replaceFields(QString text, const QHash<QString, QString>& fields);
QString assignProfile(const QString& text, const QString& name, const Profile& profile);
double contrast(QColor a, QColor b);
} // namespace glim
