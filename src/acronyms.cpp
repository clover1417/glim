#include "acronyms.h"
#include "lexicon.h"
#include "meaning.h"
#include "offline.h"
#include "phrases.h"
#include <QCache>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>
#include <ranges>

namespace glim {
namespace {
struct Candidate {
    QString text;
    bool counted = false; // Follows a number, like a unit.
    bool plain = false;   // Written like an ordinary word.
};
QString letters(const QString& text) {
    QString result;
    for (const auto c : text.normalized(QString::NormalizationForm_D))
        if (c.isLetterOrNumber())
            result += c.toLower();
    return result.replace(QChar(0x111), 'd');
}
int capitals(const QString& text) {
    return std::ranges::count_if(text, [](QChar c) { return c.isUpper(); });
}
// A text in capitals says nothing about which of its words are acronyms.
bool shouted(const Block& block) {
    int large = 0, small = 0;
    for (const auto& word : block.words)
        for (const auto c : word.text) {
            large += c.isUpper();
            small += c.isLower();
        }
    return large > small;
}
Candidate candidate(const Block& block, int index, bool loud) {
    static const QRegularExpression shape(
        R"(^[^\p{L}\p{N}]*(?<number>\d[\d.,]*)?(?<text>[\p{L}\p{N}µ°Ω][\p{L}\p{N}&/.+°²³-]*?)(?:['’]s|(?<=\p{Lu})s)?[^\p{L}\p{N}²³]*$)");
    static const QRegularExpression number(R"(^[^\p{L}\p{N}]*\d[\d.,]*$)");
    const auto match = shape.match(block.words[index].text);
    Candidate result{match.captured("text"),
                     match.hasCaptured("number") ||
                         (index && number.match(block.words[index - 1].text).hasMatch())};
    const auto key = result.text.toLower();
    if (std::ranges::none_of(result.text, [](QChar c) { return c.isLetter(); }))
        return {};
    if (result.counted && !commonWord(key))
        return result;
    if (result.text.size() < 2)
        return {};
    // Small letters only count for a word that English does not have.
    result.plain = capitals(result.text) < 2;
    return (result.plain || loud) && knownWord(key) ? Candidate{} : result;
}
// The words that spell the acronym, next to brackets: "Optical character recognition (OCR)".
QString definedNearby(const Block& block, const QString& acronym) {
    static const QRegularExpression edge(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    const auto wanted = letters(acronym);
    auto spells = [&](int first, int last) {
        int at = 0;
        QStringList words;
        for (int i = first; i <= last; ++i) {
            const auto word = QString(block.words[i].text).remove(edge);
            if (i < last && endsSentence(block.words[i].text))
                return QString{};
            words << word;
            for (const auto& part : word.split('-', Qt::SkipEmptyParts))
                if (at < wanted.size() && part.front().toLower() == wanted[at])
                    ++at;
                else if (!isParticle(part.toLower()))
                    return QString{};
        }
        return at == wanted.size() ? words.join(' ') : QString{};
    };
    if (wanted.size() < 2)
        return {};
    const int longest = 2 * wanted.size() + 1;
    for (int i = 0; i < block.words.size(); ++i) {
        const auto& word = block.words[i].text;
        if (letters(word) != wanted)
            continue;
        if (word.startsWith('('))
            for (int first = i - 1; first >= std::max(0, i - longest); --first)
                if (const auto full = spells(first, i - 1); !full.isEmpty())
                    return full;
        if (i + 1 < block.words.size() && block.words[i + 1].text.startsWith('('))
            for (int last = i + 1; last < std::min<int>(block.words.size(), i + 1 + longest); ++last)
                if (block.words[last].text.contains(')'))
                    return spells(i + 1, last);
    }
    return {};
}
QStringList words(const QString& text) {
    static const QRegularExpression word(R"(\p{L}[\p{L}'’+-]*)");
    QStringList result;
    for (auto it = word.globalMatch(text); it.hasNext();)
        if (const auto next = it.next().captured(); !isParticle(next.toLower()))
            result << next;
    return result;
}
using Direction = std::vector<float>;
double likeness(const Direction& a, const Direction& b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
}
void normalise(Direction& a) {
    if (const double length = std::sqrt(likeness(a, a)); length > 0)
        for (auto& value : a)
            value /= length;
}
// Fields of knowledge as directions, measured from the middle of all fields.
class Fields {
    QHash<QString, Direction> directions;

  public:
    Fields() {
        const auto vocabulary = fieldWords();
        Direction middle(Network::width);
        for (auto it = vocabulary.begin(); it != vocabulary.end(); ++it) {
            const auto direction = Offline::shared().topic(QStringList{it.key()} + it.value());
            for (int i = 0; i < Network::width; ++i)
                middle[i] += direction[i] / vocabulary.size();
            directions.insert(it.key(), direction);
        }
        for (auto& direction : directions) {
            for (int i = 0; i < Network::width; ++i)
                direction[i] -= middle[i];
            normalise(direction);
        }
    }
    // The field of a sense. Without a known field, the nearest three say it.
    Direction of(const AcronymSense& sense) const {
        QVector<std::pair<double, const Direction*>> parts;
        for (const auto& name : sense.field.split(',', Qt::SkipEmptyParts))
            if (const auto known = directions.constFind(name); known != directions.cend())
                parts.append({1., &*known});
        const bool listed = !parts.isEmpty();
        if (!listed) {
            const auto topic = Offline::shared().topic(words(sense.full + ' ' + sense.about));
            for (const auto& direction : directions)
                parts.append({likeness(topic, direction), &direction});
            const auto nearest = parts.begin() + std::min<qsizetype>(3, parts.size());
            std::ranges::partial_sort(parts, nearest, std::greater{},
                                      [](const auto& part) { return part.first; });
            parts.erase(nearest, parts.end());
        }
        Direction sum(Network::width);
        for (const auto& [weight, direction] : parts)
            for (int i = 0; i < Network::width; ++i)
                sum[i] += std::max(weight, 0.) * (*direction)[i] / (listed ? parts.size() : 1);
        if (!listed)
            normalise(sum);
        return sum;
    }
};
// What a translation says instead of the letters. Many keep them, which tells nothing.
QString spoken(const QString& translated, const QString& spelling) {
    static const QRegularExpression edge(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    const auto text = QString(translated).remove(edge);
    const bool kept = std::ranges::any_of(text.split(' '), [&](const QString& word) {
        return sameLetters(word, spelling) || (capitals(word) == word.size() && word.size() > 1);
    });
    return kept ? QString{} : text;
}
// The share of a Vietnamese text that also occurs in another one.
double agreement(const QString& said, const QString& meaning) {
    static const QRegularExpression separator(R"([^\p{L}\p{N}]+)");
    const auto spoken = said.toLower().split(separator, Qt::SkipEmptyParts),
               known = meaning.toLower().split(separator, Qt::SkipEmptyParts);
    const auto shared =
        std::ranges::count_if(spoken, [&](const QString& word) { return known.contains(word); });
    return spoken.isEmpty() ? 0 : double(shared) / spoken.size();
}
double agreement(const QString& said, const AcronymSense& sense) {
    return agreement(said,
                     sense.meaning.isEmpty() ? Offline::shared().translate(sense.full) : sense.meaning);
}
const Fields& knownFields() {
    static const Fields fields;
    return fields;
}
// A sense with what it is about, which takes longer to work out than to compare.
struct Sense {
    AcronymSense entry;
    Direction topic, field;
};
using Senses = QVector<std::shared_ptr<const Sense>>;
Senses sensesOf(const QString& spelling) {
    static QMutex lock;
    static QCache<QString, Senses> known(1024);
    {
        const QMutexLocker guard(&lock);
        if (const auto* found = known.object(spelling))
            return *found;
    }
    Senses result;
    for (const auto& entry : acronymSenses(spelling))
        result << std::make_shared<const Sense>(
            entry, Offline::shared().topic(words(entry.full + ' ' + entry.about + ' ' + entry.field)),
            knownFields().of(entry));
    const QMutexLocker guard(&lock);
    known.insert(spelling, new Senses(result), std::max<qsizetype>(1, result.size()));
    return result;
}
// What the sentence says about an acronym.
struct Context {
    Direction topic;
    QString said;
    bool counted = false;
    bool single = false; // "a PR", "your PM": one of many, which is no name.
    bool aside = false;  // Stands apart from the sentence, like "IMO it was good" or "Reply ASAP."
};
Context contextOf(const Block& block, int index, const Candidate& found, const QString& full,
                  const QString& translated) {
    static const QSet<QString> articles{"a",  "an",  "every", "each", "another", "your",
                                        "my", "his", "her",   "our",  "their"};
    Context context;
    context.counted = found.counted;
    context.said = spoken(translated, found.text);
    auto around = words(full);
    for (const auto& word : block.words)
        if (!sameLetters(word.text, found.text))
            around += words(word.text);
    context.topic = Offline::shared().topic(around);
    const bool first = !index || endsSentence(block.words[index - 1].text);
    const auto before = first ? QString{} : block.words[index - 1].key();
    const auto after = index + 1 < block.words.size() ? block.words[index + 1].key() : QString{};
    context.single = articles.contains(before);
    const bool last = after.isEmpty() || !block.words[index].text.back().isLetterOrNumber();
    context.aside = (first && isParticle(after)) || (last && !isParticle(before));
    return context;
}
// What the words of the translation can add to a sense at most.
constexpr double persuasion = 4;
// How well a sense fits, as the logarithm of its odds. The weights of the context come from a fit
// on the example sentences of Wiktionary, the others from one on sentences of everyday use.
double fitness(const Sense& known, const Context& context) {
    const AcronymSense& sense = known.entry;
    double score = 4.39 * likeness(context.topic, known.topic) +
                   5.14 * likeness(context.topic, known.field) + .92 * std::log1p(sense.spread);
    if (!sense.spread)
        score += 1.83;
    if (sense.evidence & Listed)
        score += 1.45;
    if (sense.evidence & Defined)
        score += 1.63;
    if (sense.evidence & Main)
        score += .86;
    if (sense.unit)
        score += 4.47;
    if (sense.full.isEmpty())
        score -= 1.71;
    if (context.single)
        score += !sense.full.isEmpty() && sense.full.front().isLower() ? 1.15 : -1.15;
    // A whole remark, like "as soon as possible".
    if (isParticle(sense.full.section(' ', 0, 0).toLower()))
        score += context.aside ? 3.66 : -3.66;
    return score;
}
// The senses of an acronym in one place, compared with each other.
class Choice {
    QString spelling;
    Context context;
    Senses senses;
    QVector<std::pair<double, const AcronymSense*>> ranked;

    // The translation can only decide between the senses that are close enough.
    double close() const {
        return std::ranges::max(ranked | std::views::keys) - persuasion;
    }

  public:
    Choice(const QString& letters, const Context& place)
        : spelling(letters), context(place), senses(sensesOf(letters)) {
        // Chats and command lines often leave out the capitals.
        if (!capitals(spelling))
            senses += sensesOf(spelling.toUpper());
        for (const auto& sense : std::as_const(senses))
            if (!sense->entry.unit || context.counted)
                ranked.append({fitness(*sense, context), &sense->entry});
    }
    // The names to translate before the best sense is known.
    QStringList untranslated() const {
        QStringList names;
        for (const auto& [score, sense] : ranked)
            if (score > close() && sense->meaning.isEmpty())
                names << sense->full;
        return names;
    }
    Acronym best();
};
Acronym Choice::best() {
    if (ranked.isEmpty())
        return {};
    const double limit = close();
    for (auto& [score, sense] : ranked)
        if (score > limit)
            score += persuasion * agreement(context.said, *sense);
    std::ranges::stable_sort(ranked, std::greater{}, [](const auto& entry) { return entry.first; });
    const auto& best = *ranked.first().second;
    Acronym chosen{spelling, best.full, best.meaning, best.note, best.about, {}, {}};
    if (agreement(context.said, best) > 0)
        chosen.said = context.said;
    // A sense that is a hundred times less likely is no help.
    constexpr double unlikely = 4.6;
    constexpr int most = 3;
    for (const auto& [score, sense] : ranked) {
        const auto& full = sense->full;
        if (chosen.others.size() == most || ranked.first().first - score > unlikely)
            break;
        if (!full.isEmpty() && !sameLetters(full, best.full) &&
            std::ranges::none_of(chosen.others,
                                 [&](const QString& other) { return sameLetters(full, other); }))
            chosen.others << full;
    }
    return chosen;
}
} // namespace

QStringList Acronym::untranslated() const {
    QStringList texts{meaning.isEmpty() ? full : QString{}, note.isEmpty() ? about : QString{}};
    texts.removeAll(QString{});
    return texts;
}
void prepareAcronyms() {
    knownFields();
}
bool sameLetters(const QString& a, const QString& b) {
    return letters(a) == letters(b);
}
QHash<int, Acronym> acronyms(const Block& block, const QHash<int, QString>& said) {
    struct Place {
        int index;
        Candidate found;
        QString full, said;
        Choice choice;
    };
    QVector<Place> places;
    QStringList names;
    const bool loud = shouted(block);
    for (int i = 0; i < block.words.size(); ++i) {
        const auto found = candidate(block, i, loud);
        if (found.text.isEmpty())
            continue;
        const auto full = definedNearby(block, found.text);
        const auto context = contextOf(block, i, found, full, said.value(i));
        places.append({i, found, full, context.said, {found.text, context}});
        names += places.last().choice.untranslated();
    }
    Offline::shared().prepare(names);
    QHash<int, Acronym> result;
    for (auto& [i, found, full, translated, choice] : places) {
        auto acronym = choice.best();
        // "app" is translated like a word, with nothing in common with any sense of APP.
        if (found.plain && !translated.isEmpty() && acronym.said.isEmpty())
            continue;
        if (!full.isEmpty() && !sameLetters(full, acronym.full))
            acronym = {found.text, full, {}, {}, {}, {}, {}};
        // The text itself has settled it.
        if (!full.isEmpty())
            acronym.others.clear();
        if (acronym.spelling.isEmpty())
            continue;
        // A name that only repeats the English explains nothing.
        if (sameLetters(acronym.meaning, acronym.spelling) ||
            sameLetters(acronym.meaning, acronym.full))
            acronym.meaning.clear();
        // A literal translation of a name such as Secure Shell misleads. The explanation helps.
        if (acronym.meaning.isEmpty() && !acronym.full.isEmpty() && acronym.full.front().isUpper() &&
            !(acronym.note + acronym.about).isEmpty())
            acronym.meaning = acronym.full;
        // Vietnamese names start with a capital in the data. "ADN" and "Internet" keep theirs.
        if (!acronym.full.isEmpty() && acronym.full.front().isLower() &&
            capitals(acronym.meaning.section(' ', 0, 0)) == 1 && acronym.meaning.contains(' '))
            acronym.meaning.front() = acronym.meaning.front().toLower();
        result.insert(i, acronym);
    }
    return result;
}
QHash<int, Acronym> acronyms(const Block& block) {
    // The reader looks first, on its own thread. The card then asks for the same text.
    static QMutex lock;
    static QCache<QString, QHash<int, Acronym>> known(64);
    {
        const QMutexLocker guard(&lock);
        if (const auto* found = known.object(block.text))
            return *found;
    }
    QHash<int, QString> said;
    const auto translated = Offline::shared().translate(block);
    for (int i = 0; i < translated.source.size(); ++i)
        if (auto& words = said[translated.source[i]]; words.isEmpty())
            words = translated.words[i];
        else
            words += ' ' + translated.words[i];
    const auto result = acronyms(block, said);
    const QMutexLocker guard(&lock);
    known.insert(block.text, new QHash<int, Acronym>(result));
    return result;
}
} // namespace glim
