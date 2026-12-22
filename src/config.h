#pragma once
#include <QColor>
#include <QHash>
#include <optional>
namespace glim {
struct Style {
    QString font = "Noto Sans";
    int size = 16, width = 360, margin = 18;
    double scale = 1;
    QColor background{"#17212A"}, foreground{"#F5F3EE"}, accent{"#96E4C6"}, muted{"#B7C4CC"};
    QString position = "auto";
    bool operator==(const Style&) const = default;
};
struct Profile {
    QString hold = "Alt";
    QString expand = "F6";
    bool right = true;
    bool enabled = true;
    QString mode = "auto";
    QString screenshot = "F8";
    // Milliseconds the keys must stay down before anything is read.
    int delay = 0;
    bool operator==(const Profile&) const = default;
};
struct Config {
    Style style;
    Profile silver;
    Profile standard{.right = false, .delay = 150};
    bool native = true;
    QHash<QString, Profile> apps;
    bool prefetch = true;
    int interval = 320;
    // Window classes differ in case between X11 and Wayland.
    Profile profile(const QString& app, bool silver = false) const;
    bool operator==(const Config&) const = default;
};
bool validName(const QString& name);
bool validHold(const QString& text);
QString modifiersOf(const QString& text);
QString triggerOf(const QString& text);
QString removeSection(const QString& text, const QString& section);
QString configPath();
QString templateText();
QString configText();
bool saveText(const QString& text, QString& error);
std::optional<Config> parseConfig(QString text, QString& error);
QString replaceFields(QString text, const QHash<QString, QString>& fields);
double contrast(QColor a, QColor b);
} // namespace glim
