#include "lookups.h"
#include <QHash>
#include <array>
#include <utility>

namespace glim {
namespace {
constexpr std::array glossFields{
    std::pair{"before", &Gloss::before},       std::pair{"word", &Gloss::word},
    std::pair{"after", &Gloss::after},         std::pair{"contextual", &Gloss::contextual},
    std::pair{"original", &Gloss::original},   std::pair{"sentence", &Gloss::sentence},
    std::pair{"phrase", &Gloss::phrase},       std::pair{"usage", &Gloss::usage},
    std::pair{"note", &Gloss::note},           std::pair{"part", &Gloss::part},
    std::pair{"expansion", &Gloss::expansion}, std::pair{"about", &Gloss::about},
    std::pair{"others", &Gloss::others}};
constexpr std::array entryFields{
    std::pair{"head", &Definition::head},       std::pair{"sound", &Definition::sound},
    std::pair{"type", &Definition::type},       std::pair{"meaning", &Definition::meaning},
    std::pair{"example", &Definition::example}, std::pair{"alternatives", &Definition::alternatives},
    std::pair{"base", &Definition::original}};
} // namespace

QString partLabel(const Gloss& gloss, const Definition& entry) {
    if (!gloss.expansion.isEmpty())
        return {};
    // Service definitions can use full or localized names. Local entries use short tags.
    static const QHash<QString, QString> labels{{"noun", "n"},           {"verb", "v"},
                                                {"adjective", "adj"},    {"adverb", "adv"},
                                                {"pronoun", "pron"},     {"preposition", "prep"},
                                                {"conjunction", "conj"}, {"interjection", "interj"},
                                                {"determiner", "det"}};
    auto part = entry.type.trimmed();
    if (part.startsWith('(') && part.endsWith(')'))
        part = part.mid(1, part.size() - 2).trimmed();
    const bool serviceLabel = entry.head.isEmpty() && labels.key(part).isEmpty();
    if (part.isEmpty() || (serviceLabel && !gloss.part.isEmpty()))
        part = gloss.part;
    return part.isEmpty() ? QString{} : '(' + labels.value(part.toLower(), part) + ')';
}

QJsonObject toJson(const Lookup& lookup) {
    QJsonObject object{{"focus", lookup.gloss.focus},
                       {"length", lookup.gloss.length},
                       {"draft", lookup.gloss.draft},
                       {"provisional", lookup.gloss.provisional}};
    for (const auto& [name, field] : glossFields)
        object[QLatin1String(name)] = lookup.gloss.*field;
    for (const auto& [name, field] : entryFields)
        object[QLatin1String(name)] = lookup.entry.*field;
    return object;
}

Lookup lookupFrom(const QJsonObject& object) {
    Lookup lookup;
    lookup.gloss.draft = object["draft"].toBool();
    lookup.gloss.provisional = object["provisional"].toBool();
    lookup.gloss.focus = object["focus"].toInt();
    lookup.gloss.length = object["length"].toInt();
    for (const auto& [name, field] : glossFields)
        lookup.gloss.*field = object[QLatin1String(name)].toString();
    for (const auto& [name, field] : entryFields)
        lookup.entry.*field = object[QLatin1String(name)].toString();
    return lookup;
}
} // namespace glim
