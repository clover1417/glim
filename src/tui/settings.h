#pragma once
#include "commands.h"
#include <algorithm>

namespace glim::tui {
struct Field {
    Setting spec;
    QString value;
    explicit Field(Setting setting) : spec(std::move(setting)), value(spec.text()) {}
    bool changed() const {
        return value != spec.text();
    }
    QString hint() const {
        if (spec.color())
            return "#RRGGBB or a color name";
        if (!spec.step)
            return spec.hint;
        return QString("%1 to %2 %3")
            .arg(spec.minimum / double(spec.factor))
            .arg(spec.maximum / double(spec.factor))
            .arg(spec.factor == 1 ? spec.unit : "")
            .trimmed();
    }
    void cycle(int delta) {
        const auto& choices = spec.choices;
        if (!choices.isEmpty()) {
            auto index = (choices.indexOf(value) + delta + choices.size()) % choices.size();
            value = choices[index];
        } else if (spec.step) {
            bool ok;
            const auto n = value.toDouble(&ok);
            if (ok) {
                const auto next = std::clamp(n * spec.factor + spec.step * delta, double(spec.minimum),
                                             double(spec.maximum));
                value = QString::number(next / spec.factor);
            }
        }
    }
};
inline QString label(const QString& id) {
    return id == "default" ? "Default" : id.mid(4);
}

struct Settings {
    Config config;
    QString text, error, section;
    QVector<Field> fields;
    bool creating = false;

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
        for (auto spec : config.settings(id)) {
            if (spec.key == "prefetch")
                spec.hint = config.online ? "Sends text before lookup to Google Translate"
                                          : "Prepare text locally before lookup";
            fields.emplaceBack(std::move(spec));
        }
    }
    void load() {
        if (text.isNull() && !initializeConfig(error)) {
            fields.clear();
            return;
        }
        const auto current = configText(error);
        if (!current) {
            fields.clear();
            return;
        }
        if (!text.isNull() && *current == text && error.isEmpty())
            return;
        text = *current;
        error.clear();
        if (auto parsed = parseConfig(text, error))
            config = *parsed;
        open(section);
    }
    bool enablingProtectedApp() const {
        return section.startsWith("app:") && excludedByDefault(section.mid(4)) &&
               std::any_of(fields.begin(), fields.end(), [](const Field& f) {
                   return f.spec.key == "enabled" && f.changed() && f.value == "true";
               });
    }
    QString candidate() const {
        QHash<QString, QString> updates;
        for (const auto& f : fields)
            if (f.changed() || (creating && f.spec.key == "enabled"))
                updates.insert(section + "/" + f.spec.key, f.value);
        return replaceFields(text, updates);
    }
    bool apply(const QString& next, QString& problem) {
        if (!commit(text, next, problem, &config))
            return false;
        text = next;
        open(section);
        return true;
    }
};
} // namespace glim::tui
