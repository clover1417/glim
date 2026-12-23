#pragma once
#include "commands.h"

namespace glim::tui {
struct Field {
    QString key, label, value, initial, hint;
    QStringList choices;
    double step;
    bool isColor;

    bool changed() const {
        return value != initial;
    }
    void cycle(int delta) {
        if (!choices.isEmpty()) {
            auto index = (choices.indexOf(value) + delta + choices.size()) % choices.size();
            value = choices[index];
        } else if (step) {
            bool ok;
            const double n = value.toDouble(&ok);
            if (ok)
                value = QString::number(n + step * delta);
        }
    }
};
inline QString label(const QString& id) {
    return id == "default" ? "Default" : id == "silver" ? "Silver Palace" : id.mid(4);
}

struct Settings {
    Config config;
    QString text, error, section;
    QVector<Field> fields;
    bool creating = false;

    Profile profile(const QString& id) const {
        if (id == "silver")
            return config.silver;
        return id == "default" ? config.standard : config.apps.value(id.mid(4), config.standard);
    }
    bool dirty() const {
        return creating ||
               std::any_of(fields.begin(), fields.end(), [](auto& f) { return f.changed(); });
    }
    void open(const QString& id, bool add = false) {
        section = id;
        creating = add;
        fields.clear();
        if (id.isEmpty() || !error.isEmpty())
            return;
        auto field = [&](QString key, QString name, QString value, QString hint,
                         QStringList choices = {}, double step = 0, bool swatch = false) {
            fields.append({key, name, value, value, hint, choices, step, swatch});
        };
        auto toggle = [&](QString key, QString name, bool enabled, QString hint) {
            field(key, name, enabled ? "true" : "false", hint, {"true", "false"});
        };
        if (id == "general") {
            toggle("wayland", "Native Wayland", config.native, "Read native windows on KDE Plasma");
        } else if (id == "widget") {
            const auto& s = config.style;
            field("font", "Font", s.font, "Font family for the lookup card");
            field("size", "Text size", QString::number(s.size), "12 to 26 px", {}, 1);
            field("scale", "Scale", QString::number(s.scale), "0.75 to 2", {}, .05);
            field("width", "Card width", QString::number(s.width), "260 to 640 px", {}, 10);
            field("margin", "Margin", QString::number(s.margin), "8 to 80 px", {}, 1);
            field("position", "Position", s.position, "Relative to the pointer",
                  {"auto", "above", "below"});
            auto swatch = [&](QString key, QString name, QColor color) {
                field(key, name, color.name(), "#RRGGBB or a color name", {}, 0, true);
            };
            swatch("accent", "Meaning", s.accent);
            swatch("foreground", "Text", s.foreground);
            swatch("background", "Background", s.background);
            swatch("muted", "Source text", s.muted);
        } else {
            const auto p = profile(id);
            toggle("enabled", "Lookup", p.enabled, "Allow lookups in this profile");
            field("hold", "Hold", p.hold, "Alt or a chord like Ctrl+Shift+K");
            field("expand", "Details", p.expand, "F1 to F12, A to Z, 0 to 9 or Space");
            field("screenshot", "Screenshot", p.screenshot, "Copy screen with the card");
            field("delay_ms", "Hold delay", QString::number(p.delay), "0 to 1000 ms", {}, 10);
            field("mode", "Reading mode", p.mode, "Text recognition", {"auto", "document", "game"});
            toggle("right_click", "Right-click", p.right, "Show details on right-click");
            if (id == "silver") {
                toggle("prefetch", "Prefetch", config.prefetch, "Prepare subtitles and log entries");
                field("interval_ms", "Scan interval", QString::number(config.interval),
                      "200 to 3000 ms", {}, 20);
            }
        }
    }
    void load() {
        const auto current = configText();
        if (!text.isNull() && current == text)
            return;
        text = current;
        error.clear();
        if (auto parsed = parseConfig(text, error))
            config = *parsed;
        open(section);
    }
    QString candidate() const {
        QHash<QString, QString> updates;
        for (const auto& f : fields)
            if (creating || f.changed())
                updates.insert(section + "/" + f.key, f.value);
        return replaceFields(text, updates);
    }
    bool apply(const QString& next, QString& problem) {
        if (!commit(text, next, problem))
            return false;
        load();
        return true;
    }
};
} // namespace glim::tui
