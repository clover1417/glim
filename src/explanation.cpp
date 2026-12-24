#include "explanation.h"
#include "lexicon.h"
#include "meaning.h"
#include "offline.h"
#include <QRegularExpression>
#include <algorithm>

namespace glim {
namespace {
QStringList syllables(const QString& text) {
    static const QRegularExpression separator(R"([^\p{L}\p{N}]+)");
    return text.toLower().split(separator, Qt::SkipEmptyParts);
}
// How much two texts share, from 0 to 1.
double overlap(const QStringList& a, QStringList b) {
    const auto total = a.size() + b.size();
    const auto shared =
        std::ranges::count_if(a, [&](const QString& word) { return b.removeOne(word); });
    return total ? 2. * shared / total : 0;
}
// How closely a translation follows a line like "bờ (sông, hồ); mé".
double agreement(const QString& said, const QString& line) {
    static const QRegularExpression separator("[,;]"), aside(R"(\([^)]*\))");
    const auto spoken = syllables(said);
    double best = 0;
    for (const auto& option : QString(line).remove(aside).split(separator))
        best = std::max(best, overlap(spoken, syllables(option)));
    return best;
}
QVector<Entry> candidates(const Gloss& gloss) {
    if (const auto expression = wordKey(gloss.phrase.mid(gloss.focus, gloss.length));
        expression.contains(' '))
        if (const auto entries = entriesOf(expression); !entries.isEmpty())
            return entries;
    const auto key = wordKey(gloss.word);
    // The dictionary knows these only as symbols and names, like "as" for ångström.
    return isParticle(key) ? QVector<Entry>{} : entriesOf(key, gloss.part);
}
} // namespace

Definition explain(const Gloss& gloss) {
    if (!gloss.expansion.isEmpty())
        return localEntry(gloss.expansion, gloss.part);
    // The weights come from a fit on ninety sentences with words of several meanings.
    constexpr double translated = 2.4, related = 4.5, role = 1.3, usual = .2, close = .4;
    struct Meaning {
        double fit;
        const Entry* entry;
        int line;
    };
    const auto entries = candidates(gloss);
    const auto& model = Offline::shared();
    const auto topic = model.topic(contentWords(gloss.before + ' ' + gloss.after));
    QVector<Meaning> meanings;
    for (const auto& entry : entries)
        for (int i = 0; i < entry.english.size(); ++i) {
            const auto lines = entry.paired ? entry.vietnamese.mid(i, 1) : entry.vietnamese;
            double said = 0;
            for (const auto& line : lines)
                said = std::max(said, agreement(gloss.contextual, line));
            const double near = likeness(topic, model.topic(contentWords(entry.english[i])));
            meanings.append(
                {translated * said + related * near + role * (entry.part == gloss.part) + usual * !i,
                 &entry, i});
        }
    if (meanings.isEmpty())
        return {};
    std::ranges::stable_sort(meanings, std::greater{}, &Meaning::fit);
    const auto& best = meanings.first();
    auto result = definitionOf(*best.entry, best.line);
    // Vietnamese can have one word for both, like "biết" for knowing a fact and knowing how.
    if (const auto next = meanings.value(1, best);
        next.line != best.line && next.entry == best.entry && best.fit - next.fit < close)
        result.meaning += " / " + next.entry->english[next.line];
    return result;
}
} // namespace glim
