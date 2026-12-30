#include "explanation.h"
#include "lexicon.h"
#include "meaning.h"
#include "offline.h"
#include <QRegularExpression>
#include <QSet>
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
    for (const auto& option : QString(line).remove(aside).split(separator)) {
        const auto terms = syllables(option);
        if (!terms.isEmpty() && !std::ranges::search(spoken, terms).empty())
            return 1.;
        best = std::max(best, overlap(spoken, terms));
    }
    return best;
}
QStringList context(const Gloss& gloss) {
    static const QRegularExpression boundary("[,:;!?]");
    return contentWords(gloss.before.section(boundary, -1) + ' ' + gloss.after.section(boundary, 0, 0));
}
QString replacement(const Gloss& gloss, const QSet<QString>& content) {
    if (!gloss.expansion.isEmpty() || gloss.part != "n" || gloss.contextual.isEmpty())
        return {};
    const auto entries = entriesOf(wordKey(gloss.word), gloss.part);
    if (entries.isEmpty())
        return {};
    const auto& noun = entries.first();
    if (noun.cues.size() < 2 || noun.cues.size() != noun.vietnamese.size())
        return {};
    auto nearby = context(gloss);
    nearby.removeIf([&](const QString& word) { return !content.contains(word.toLower()); });
    static const QRegularExpression separator("[,;]"), aside(R"(\([^)]*\))");
    int candidate = -1;
    bool recognised = false;
    for (int i = 0; i < noun.cues.size(); ++i) {
        const auto& line = noun.vietnamese[i];
        const auto fits = agreement(gloss.contextual, line);
        for (const auto& term : QString(line).remove(aside).split(separator))
            recognised |= (wordKey(term) + ' ').startsWith(wordKey(gloss.contextual) + ' ');
        if (noun.cues[i].isEmpty())
            continue;
        const auto words = noun.cues[i].split(' ');
        const QSet<QString> clues(words.begin(), words.end());
        QSet<QString> evidence;
        for (const auto& word : nearby)
            if (clues.contains(word.toLower()))
                evidence.insert(word.toLower());
        if (evidence.isEmpty())
            continue;
        // Require corroboration, either another clue or a shared term in a nearby definition.
        if (evidence.size() == 1)
            for (const auto& word : nearby) {
                const auto definition = localEntry(word.toLower()).meaning;
                if (evidence.contains(word.toLower()) &&
                    !definition.contains(noun.head, Qt::CaseInsensitive))
                    continue;
                for (const auto& related : contentWords(definition))
                    if (clues.contains(related.toLower()))
                        evidence.insert(related.toLower());
                if (evidence.size() > 1)
                    break;
            }
        if (evidence.size() < 2)
            continue;
        if (candidate >= 0 || fits > 0)
            return {};
        candidate = i;
    }
    if (!recognised || candidate < 0)
        return {};
    const auto& line = noun.vietnamese[candidate];
    if (line.contains('('))
        return {};
    return line.section(separator, 0, 0).trimmed();
}
QVector<Entry> candidates(const Gloss& gloss) {
    if (gloss.part == "pron")
        return {};
    if (const auto expression = wordKey(gloss.phrase.mid(gloss.focus, gloss.length));
        expression.contains(' '))
        if (const auto entries = entriesOf(expression); !entries.isEmpty())
            return entries;
    const auto key = wordKey(gloss.word);
    if (gloss.part == "n" && !gloss.before.trimmed().isEmpty()) {
        const auto compound = wordKey(gloss.before.trimmed().section(' ', -1)) + ' ' + key;
        if (auto entries = entriesOf(compound, "n"); !entries.isEmpty() && entries.first().paired)
            return entries;
    }
    // The dictionary knows these only as symbols and names, like "as" for ångström.
    return isParticle(key) ? QVector<Entry>{} : entriesOf(key, gloss.part);
}
} // namespace

bool refineSenses(Rendering& rendering, const Page& page) {
    // The alignment filter retains some prepositions. Only tagged content words can
    // supply independent evidence for changing a noun's meaning.
    QSet<QString> content;
    for (const auto& word : page.glosses)
        if (!word.part.isEmpty() && word.part != "pron")
            content.insert(wordKey(word.word));

    bool changed = false;
    for (int i = 0; i < page.glosses.size(); ++i) {
        const auto& gloss = page.glosses[i];
        auto meaning = replacement(gloss, content);
        if (meaning.isEmpty())
            continue;
        const int first = rendering.source.indexOf(i);
        const int count = gloss.contextual.count(' ') + 1;
        if (first < 0 || first + count > rendering.source.size() ||
            !std::all_of(rendering.source.cbegin() + first, rendering.source.cbegin() + first + count,
                         [i](int at) { return at == i; }) ||
            wordKey(rendering.words.mid(first, count).join(' ')) != wordKey(gloss.contextual))
            continue;
        if (rendering.words[first].front().isUpper())
            meaning.front() = meaning.front().toUpper();
        rendering.replace(i, meaning, count);
        changed = true;
    }
    return changed;
}

Definition explain(const Gloss& gloss) {
    if (!gloss.expansion.isEmpty())
        return localEntry(gloss.expansion, gloss.part);
    constexpr double translated = 2.4, related = 4.5, role = 1.3, usual = .2;
    struct Meaning {
        double fit;
        const Entry* entry;
        int line;
        bool specific;
        double support;
    };
    const auto entries = candidates(gloss);
    const auto& model = Offline::shared();
    const auto surrounding = context(gloss);
    const auto topic = model.topic(surrounding);
    const auto saidInRole = [&](const Entry& entry) {
        return entry.part == gloss.part && std::ranges::any_of(entry.vietnamese, [&](const auto& line) {
                   return agreement(gloss.contextual, line) > 0;
               });
    };
    const bool supportedRole = std::ranges::any_of(entries, saidInRole);
    if (!entries.isEmpty() && entries.first().part == gloss.part && gloss.contextual.contains(' ') &&
        !supportedRole) {
        // Word alignment can include a tense marker before a dictionary phrase.
        const auto parts = syllables(gloss.contextual);
        for (const auto& other : entriesOf(entries.first().head)) {
            if (other.part == gloss.part)
                continue;
            const auto labels = other.vietnamese.join(';');
            for (qsizetype start = 0; start + 1 < parts.size(); ++start) {
                const auto phrase = parts.mid(start).join(' ');
                if (!labels.contains(phrase))
                    continue;
                const auto alias = pairedDefinition(phrase, gloss.part);
                if (!alias.isEmpty()) {
                    auto result = definitionOf(entries.first());
                    result.meaning = alias;
                    return result;
                }
            }
        }
    }
    QVector<Meaning> meanings;
    for (const auto& entry : entries) {
        if (!entry.paired && supportedRole && entry.part != gloss.part)
            continue;
        for (int i = 0; i < entry.english.size(); ++i) {
            const auto lines = entry.paired ? entry.vietnamese.mid(i, 1) : entry.vietnamese;
            double said = 0;
            bool example = false;
            for (const auto& line : lines) {
                said = std::max(said, agreement(gloss.contextual, line));
                // Paired adjective entries can name the nouns they modify in parentheses.
                if (entry.paired && entry.part == "adj" && gloss.part == "adj") {
                    static const QRegularExpression examples(R"(\(([^()]*)\))");
                    const auto& phrase = gloss.usage.isEmpty() ? gloss.contextual : gloss.usage;
                    auto matches = examples.globalMatch(line);
                    while (matches.hasNext())
                        example |= agreement(phrase, matches.next().captured(1)) == 1.;
                }
            }
            const auto terms = contentWords(entry.english[i]);
            const double near = likeness(topic, model.topic(terms));
            const bool specific = std::ranges::any_of(terms, [&](const auto& term) {
                return surrounding.contains(term, Qt::CaseInsensitive);
            });
            meanings.append({translated * (said + example) + related * near +
                                 role * (entry.part == gloss.part) +
                                 (!i ? (entry.paired ? usual : 1.) : 0.) + specific,
                             &entry, i, specific, said});
        }
    }
    if (meanings.isEmpty())
        return {};
    const auto& best = *std::ranges::max_element(meanings, {}, &Meaning::fit);
    const auto& entry = *best.entry;
    auto result = definitionOf(entry, best.line);
    if (entry.paired || entry.english.size() == 1)
        return result;
    if (!gloss.contextual.isEmpty() && !best.support) {
        result.meaning.clear();
        return result;
    }
    if (best.specific)
        return result;

    // Unpaired lists can describe entirely different senses in the two languages.
    // Keep the pronunciation and alternatives when no term supports the selected reading.
    const auto terms = contentWords(result.meaning.toLower());
    if (entry.cues.size() == entry.vietnamese.size() && entry.cues.size() > 1) {
        for (int i = 0; i < entry.cues.size(); ++i)
            if (best.support > 0 && agreement(gloss.contextual, entry.vietnamese[i]) == best.support) {
                const auto clues = entry.cues[i].split(' ', Qt::SkipEmptyParts);
                if (std::ranges::any_of(terms, [&](const auto& term) { return clues.contains(term); }))
                    return result;
            }
        result.meaning.clear();
    } else if (entry.vietnamese.size() == 1 && entries.size() > 1) {
        const bool shared = std::ranges::any_of(terms, [&](const auto& term) {
            return surrounding.contains(localEntry(term).head, Qt::CaseInsensitive);
        });
        if (!shared)
            result.meaning.clear();
    }
    return result;
}
} // namespace glim
