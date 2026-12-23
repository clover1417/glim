#include "lookups.h"
#include <algorithm>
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
constexpr std::array entryFields{std::pair{"sound", &Definition::sound},
                                 std::pair{"type", &Definition::type},
                                 std::pair{"meaning", &Definition::meaning},
                                 std::pair{"example", &Definition::example},
                                 std::pair{"alternatives", &Definition::alternatives},
                                 std::pair{"base", &Definition::original}};

// The rows a card shows and how much they wrap decide what it looks like.
int shape(const Gloss& g) {
    const bool original =
        !g.original.isEmpty() && g.original.compare(g.contextual, Qt::CaseInsensitive) != 0;
    const bool usage = !g.usage.isEmpty() && g.usage.compare(g.contextual, Qt::CaseInsensitive) != 0;
    const int length = std::max({g.contextual.size(), g.usage.size(), g.phrase.size()}) / 24;
    return original | usage << 1 | !g.expansion.isEmpty() << 2 | std::min(length, 3) << 3;
}
} // namespace

QJsonObject toJson(const Lookup& lookup) {
    QJsonObject object{{"focus", lookup.gloss.focus}, {"length", lookup.gloss.length}};
    for (const auto& [name, field] : glossFields)
        object[QLatin1String(name)] = lookup.gloss.*field;
    for (const auto& [name, field] : entryFields)
        object[QLatin1String(name)] = lookup.entry.*field;
    return object;
}

Lookup lookupFrom(const QJsonObject& object) {
    Lookup lookup;
    lookup.gloss.focus = object["focus"].toInt();
    lookup.gloss.length = object["length"].toInt();
    for (const auto& [name, field] : glossFields)
        lookup.gloss.*field = object[QLatin1String(name)].toString();
    for (const auto& [name, field] : entryFields)
        lookup.entry.*field = object[QLatin1String(name)].toString();
    return lookup;
}

QVector<Lookup> varied(const QVector<Lookup>& newestFirst, int limit) {
    QVector<Lookup> chosen, others;
    QVector<int> shapes;
    for (const auto& lookup : newestFirst) {
        const int form = shape(lookup.gloss);
        if (shapes.contains(form))
            others.append(lookup);
        else {
            shapes.append(form);
            chosen.append(lookup);
        }
    }
    chosen += others;
    if (chosen.size() > limit)
        chosen.resize(limit);
    return chosen;
}
} // namespace glim
