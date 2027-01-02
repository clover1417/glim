#include "meaning.h"
#include "lexicon.h"
#include "phrases.h"
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <optional>

namespace glim {
namespace {
// These words often vanish or merge in Vietnamese. Marking them makes the service
// spread the marks over the wrong words, so they are matched afterwards.
const QHash<QString, QStringList>& particles() {
    static const QHash<QString, QStringList> forms{
        {"a", {"một"}},
        {"an", {"một"}},
        {"the", {"các", "những"}},
        {"this", {"này", "đây"}},
        {"these", {"này"}},
        {"that", {"rằng", "đó", "mà"}},
        {"those", {"đó", "kia"}},
        {"i", {"tôi", "mình"}},
        {"me", {"tôi", "mình"}},
        {"my", {"của tôi", "của mình", "tôi"}},
        {"we", {"chúng tôi", "chúng ta"}},
        {"us", {"chúng tôi", "chúng ta"}},
        {"our", {"của chúng tôi", "của chúng ta"}},
        {"you", {"bạn", "anh", "cô"}},
        {"your", {"của bạn", "bạn"}},
        {"he", {"anh ấy", "ông ấy", "anh ta", "anh"}},
        {"him", {"anh ấy", "ông ấy", "anh ta", "anh"}},
        {"his", {"của anh ấy", "của anh ta", "của ông", "của anh", "của mình"}},
        {"she", {"cô ấy", "bà ấy", "cô ta", "cô"}},
        {"her", {"của cô ấy", "của cô", "cô ấy", "của bà", "cô"}},
        {"it", {"nó", "đó"}},
        {"it's", {"nó"}},
        {"its", {"của nó", "nó"}},
        {"they", {"họ", "chúng"}},
        {"them", {"họ", "chúng"}},
        {"their", {"của họ", "của chúng"}},
        {"in", {"trong", "vào", "ở"}},
        {"at", {"ở", "tại", "vào"}},
        {"on", {"trên", "vào"}},
        {"to", {"để", "tới", "đến", "cho"}},
        {"of", {"của"}},
        {"with", {"với", "bằng"}},
        {"by", {"bởi", "bằng", "thêm"}},
        {"from", {"từ"}},
        {"for", {"cho", "để", "trong"}},
        {"as", {"như", "khi"}},
        {"and", {"và"}},
        {"or", {"hoặc", "hay", "nếu không"}},
        {"but", {"nhưng"}},
        {"if", {"nếu"}},
        {"not", {"không", "đừng"}},
        {"am", {"là", "đang"}},
        {"is", {"là", "đang"}},
        {"are", {"là", "đang"}},
        {"was", {"đã", "là", "đang"}},
        {"were", {"đã", "là", "đang"}},
        {"be", {"được", "là"}},
        {"been", {"đã", "được"}},
        {"do", {}},
        {"does", {}},
        {"did", {"đã"}},
        {"have", {"đã", "có"}},
        {"has", {"đã", "có"}},
        {"had", {"đã", "có"}},
        {"will", {"sẽ"}},
        {"would", {"sẽ"}},
        {"should", {"nên", "phải"}},
        {"must", {"phải"}},
        {"can", {"có thể"}},
        {"could", {"có thể"}},
        {"may", {"có thể"}},
        {"might", {"có thể"}}};
    return forms;
}
struct Span {
    int begin = -1, end = -1;
    bool valid() const {
        return begin >= 0 && end > begin;
    }
    int size() const {
        return end - begin;
    }
    bool has(int i) const {
        return i >= begin && i < end;
    }
    Span sharedWith(Span other) const {
        return {std::max(begin, other.begin), std::min(end, other.end)};
    }
    bool meets(Span other) const {
        return valid() && other.valid() && begin < other.end && other.begin < end;
    }
};
QString spanText(const QStringList& vi, Span range) {
    if (!range.valid())
        return {};
    static const QRegularExpression border(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}%]+$)");
    static const QRegularExpression boundary(R"([.!?,;:…]\s|["“”«»]|(?:^|\s)[|\x{2013}\x{2014}-]\s)");
    auto result = vi.mid(range.begin, range.size()).join(' ').remove(border);
    return boundary.match(result).hasMatch() ? QString{} : result;
}
class Alignment {
    const QVector<Token>& english;
    const Rendering& vi;
    const QHash<QString, QString>& bases;
    QStringList keys;
    QVector<int> line, sentence, owner; // Sentence of each English and Vietnamese word.
    QVector<Span> spans, sure;          // Where each word went, and the part a known sense confirms.

    QVector<Span> find(const QString& sense) const {
        QStringList parts;
        for (const auto& part : sense.simplified().split(' ', Qt::SkipEmptyParts))
            parts << wordKey(part);
        QVector<Span> found;
        if (parts.isEmpty() || parts.contains(QString{}))
            return found;
        for (int k = 0; k + parts.size() <= keys.size(); ++k)
            if (std::equal(parts.cbegin(), parts.cend(), keys.cbegin() + k))
                found.append({k, k + int(parts.size())});
        return found;
    }
    QStringList senses(int i, const QString& part) const {
        const auto key = english[i].key();
        QStringList result{bases.value(key)};
        if (part == "pron" || isParticle(key))
            return result + particles().value(key);
        static const QRegularExpression separator("[,;\n]"), aside(R"(\([^)]*\))");
        for (auto sense : localEntry(key, part).alternatives.remove(aside).split(separator))
            if (sense = sense.trimmed(); !sense.isEmpty() && !result.contains(sense))
                result << sense;
        return result;
    }
    bool free(Span range) const {
        return std::all_of(owner.cbegin() + range.begin, owner.cbegin() + range.end,
                           [](int i) { return i < 0; });
    }
    void claim(int i, Span range, Span confirmed) {
        std::replace(owner.begin(), owner.end(), i, -1);
        spans[i] = range;
        sure[i] = confirmed;
        std::fill(owner.begin() + range.begin, owner.begin() + range.end, i);
    }
    // The one English word that a place belongs to, wholly or in part.
    int holder(Span place) const {
        return *std::max_element(owner.cbegin() + place.begin, owner.cbegin() + place.end);
    }
    // A mark often swallows a small word next to it.
    bool spare(Span place) const {
        const int i = holder(place);
        if (i < 0)
            return true;
        const auto mark = spans[i], part = mark.sharedWith(place);
        return part.valid() && mark.size() > part.size() &&
               (mark.begin == part.begin || mark.end == part.end) && !part.meets(sure[i]) &&
               std::all_of(owner.cbegin() + place.begin, owner.cbegin() + place.end,
                           [i](int other) { return other < 0 || other == i; });
    }
    void take(int i, Span place) {
        if (const int other = holder(place); other >= 0) {
            auto& mark = spans[other];
            const auto part = mark.sharedWith(place);
            (mark.begin == part.begin ? mark.begin : mark.end) =
                mark.begin == part.begin ? part.end : part.begin;
        }
        claim(i, place, place);
    }
    // The marked words closest in English show where an unmarked one belongs.
    std::optional<Span> neighbour(int i) const {
        for (int step = 1; step < english.size(); ++step)
            for (int j : {i + step, i - step})
                if (j >= 0 && j < english.size() && line[j] == line[i] && spans[j].valid())
                    return spans[j];
        return {};
    }
    static int distance(const std::optional<Span>& near, Span place) {
        return near ? std::max(near->begin - place.end, place.begin - near->end) : 0;
    }
    template <class Allowed>
    std::optional<Span> nearest(int i, const QStringList& options, Allowed allowed) const {
        const auto near = neighbour(i);
        for (const auto& option : options) {
            auto places = find(option);
            places.removeIf([&](Span place) {
                return !allowed(place) || (near && sentence[place.begin] != sentence[near->begin]);
            });
            if (places.isEmpty() || (!near && places.size() > 1))
                continue;
            return *std::ranges::min_element(places, {},
                                             [&](Span place) { return distance(near, place); });
        }
        return {};
    }
    void readMarks() {
        for (int i = 0; i < spans.size(); ++i) {
            if (!sure[i].valid())
                spans[i] = {};
            for (int k = 0; k < owner.size(); ++k) {
                if (owner[k] != i || sure[i].valid())
                    continue;
                Span run{k, k + 1};
                while (run.end < owner.size() && owner[run.end] == i)
                    ++run.end;
                if (run.size() > spans[i].size())
                    spans[i] = run;
                k = run.end;
            }
        }
    }
    // Half of a compound means nothing by itself in Vietnamese.
    void completeCompounds() {
        const auto marked = spans;
        for (int i = 0; i < spans.size(); ++i) {
            if (!marked[i].valid())
                continue;
            for (auto [edge, inside] : {std::pair{marked[i].begin - 1, marked[i].begin},
                                        std::pair{marked[i].end, marked[i].end - 1}}) {
                if (edge < 0 || edge >= keys.size() || sentence[edge] != sentence[inside])
                    continue;
                const int other = owner[edge];
                if (sure[i].valid() ? other >= 0 || sure[i].has(inside)
                                    : other >= 0 && sure[other].size() > 1)
                    continue;
                if (!knownCompound(keys[std::min(edge, inside)] + ' ' + keys[std::max(edge, inside)]))
                    continue;
                spans[i].begin = std::min(spans[i].begin, edge);
                spans[i].end = std::max(spans[i].end, edge + 1);
                if (other < 0)
                    owner[edge] = i;
                break;
            }
        }
    }

  public:
    Alignment(const Block& block, const Rendering& rendering, const QVector<Cue>& cues,
              const QHash<QString, QString>& known)
        : english(block.words), vi(rendering), bases(known), owner(rendering.source),
          spans(block.words.size()), sure(block.words.size()) {
        int row = 0;
        for (const auto& word : english) {
            line << row;
            row += endsSentence(word.text);
        }
        row = 0;
        for (const auto& word : vi.words) {
            keys << wordKey(word);
            sentence << row;
            row += endsSentence(word);
        }
        readMarks();
        struct Match {
            int i;
            Span range;
        };
        QVector<Match> matches;
        QHash<int, QStringList> options;
        for (int i = 0; i < english.size(); ++i) {
            options[i] = senses(i, cues[i].part);
            for (const auto& sense : options[i])
                for (auto range : find(sense))
                    if (range.meets(spans[i]))
                        matches.append({i, range});
        }
        std::stable_sort(matches.begin(), matches.end(),
                         [](const auto& a, const auto& b) { return a.range.size() > b.range.size(); });
        for (const auto& [i, range] : matches) {
            const Span whole{std::min(range.begin, spans[i].begin), std::max(range.end, spans[i].end)};
            const bool taken = std::any_of(owner.cbegin() + whole.begin, owner.cbegin() + whole.end,
                                           [&](int j) { return j >= 0 && j != i && sure[j].valid(); });
            if (!sure[i].valid() && !taken)
                claim(i, whole, range);
        }
        readMarks();
        for (int i = 0; i < english.size(); ++i)
            if (!sure[i].valid() && !isParticle(english[i].key()))
                if (auto place = nearest(i, options[i], [&](Span at) { return free(at); })) {
                    const auto mark = spans[i];
                    const bool touching =
                        mark.valid() && (place->end == mark.begin || place->begin == mark.end);
                    claim(i,
                          touching
                              ? Span{std::min(place->begin, mark.begin), std::max(place->end, mark.end)}
                              : *place,
                          *place);
                }
        completeCompounds();
        // Words of one expression can share a meaning, like "right away".
        for (int i = 0; i < english.size(); ++i) {
            const int k = vi.source.indexOf(i);
            if (spans[i].valid() || k < 0 || owner[k] < cues[i].first || owner[k] > cues[i].last)
                continue;
            if (spans[owner[k]].size() > 1)
                spans[i] = spans[owner[k]];
        }
        // The longest first, so "of" cannot take a syllable of "của tôi". Then the closest, so
        // "your" cannot take the "bạn" of a "you" further on.
        for (int length : {3, 2, 1}) {
            auto place = [&](int i) {
                const auto open =
                    nearest(i, options[i], [&](Span at) { return at.size() == length && free(at); });
                return open ? open : nearest(i, options[i], [&](Span at) {
                    return at.size() == length && spare(at);
                });
            };
            QVector<std::pair<int, int>> waiting;
            for (int i = 0; i < english.size(); ++i)
                if (!spans[i].valid() && isParticle(english[i].key()))
                    if (const auto found = place(i))
                        waiting.append({distance(neighbour(i), *found), i});
            std::ranges::sort(waiting);
            for (const auto& [away, i] : waiting)
                if (const auto found = place(i))
                    take(i, *found);
        }
    }
    QString word(int i) const {
        return spanText(vi.words, spans[i]);
    }
    // Whether these words only do grammar in Vietnamese, like "sẽ" or "của".
    bool grammatical(Span range) const {
        static const auto forms = [] {
            QSet<QString> result;
            for (const auto& options : particles())
                for (const auto& option : options)
                    for (const auto& word : option.split(' '))
                        result << word;
            return result;
        }();
        return std::all_of(keys.cbegin() + range.begin, keys.cbegin() + range.end,
                           [](const QString& key) { return forms.contains(key); });
    }
    // The marks fit the words more tightly than the second opinion does, but they can slip to
    // a neighbour. A known sense decides between two places.
    QVector<int> correctedBy(const Alignment& second) const {
        auto source = vi.source;
        for (int i = 0; i < english.size(); ++i) {
            const auto mine = spans[i], other = second.spans[i];
            const bool known = second.sure[i].valid();
            if (isParticle(english[i].key()) || !other.valid() || other.meets(mine) ||
                (!known && (sure[i].valid() || second.grammatical(other))))
                continue;
            for (int k = 0; k < source.size(); ++k)
                if (source[k] == i)
                    source[k] = second.vi.source[k];
            std::fill(source.begin() + other.begin, source.begin() + other.end, i);
        }
        return source;
    }
    QString phrase(int first, int last) const {
        Span whole;
        for (int i = first; i <= last; ++i) {
            if (!spans[i].valid()) {
                if (isParticle(english[i].key()))
                    continue;
                return {};
            }
            whole = whole.valid()
                        ? Span{std::min(whole.begin, spans[i].begin), std::max(whole.end, spans[i].end)}
                        : spans[i];
        }
        for (int i = 0; i < spans.size(); ++i)
            if ((i < first || i > last) && spans[i].meets(whole))
                return {};
        return spanText(vi.words, whole);
    }
    QString sentenceAt(int row) const {
        QStringList words;
        for (int k = 0; k < vi.words.size(); ++k)
            if (sentence[k] == row)
                words << vi.words[k];
        return words.join(' ');
    }
    int sentences() const {
        return sentence.isEmpty() ? 0 : sentence.last() + 1;
    }
};
} // namespace

bool isParticle(const QString& key) {
    return particles().contains(key);
}
QStringList contentWords(const QString& text) {
    static const QRegularExpression word(R"(\p{L}[\p{L}'’+-]*)");
    QStringList result;
    for (auto it = word.globalMatch(text); it.hasNext();)
        if (const auto next = it.next().captured(); !isParticle(next.toLower()))
            result << next;
    return result;
}
bool endsSentence(const QString& word) {
    static const QRegularExpression end(R"([.?!…]["”')\]]*$)");
    if (!end.match(word).hasMatch())
        return false;
    // Honorifics, initials and dotted abbreviations continue into the following name or clause.
    static const QRegularExpression prefix(
        R"(^(?:(?:Mr|Mrs|Ms|Dr|Prof|Sr|Jr|Gen|Capt|Lt|Rev|St)|[A-Z]|(?:[A-Za-z]\.)+[A-Za-z])\.$)");
    return !prefix.match(word).hasMatch();
}
QString markup(const Block& block, const QHash<int, QString>& replacements) {
    static const QRegularExpression parts(R"(^(["'“‘(\[{]*)(.*?)([.,;:!?…"'”’)\]}]*)$)");
    static const QRegularExpression letter(R"([\p{L}\p{N}])");
    QStringList result;
    for (int i = 0; i < block.words.size(); ++i) {
        const auto word = replacements.value(i, block.words[i].text);
        const auto match = parts.match(word);
        const auto core = match.captured(2);
        if (isParticle(block.words[i].key()) || !core.contains(letter))
            result << word.toHtmlEscaped();
        else
            result << match.captured(1).toHtmlEscaped() +
                          QStringLiteral("<a i=%1>%2</a>").arg(i).arg(core.toHtmlEscaped()) +
                          match.captured(3).toHtmlEscaped();
    }
    return result.join(' ');
}
Rendering Rendering::read(const QString& markup) {
    static const QRegularExpression pieces(R"re(<a i="?(\d+)"?>|<[^>]*>|&(\w+|#\d+);|[^<&]+|.)re");
    static const QHash<QString, QString> entities{{"lt", "<"},    {"gt", ">"},  {"amp", "&"},
                                                  {"quot", "\""}, {"#39", "'"}, {"nbsp", " "}};
    QString text;
    QVector<int> marks;
    int current = -1;
    for (auto it = pieces.globalMatch(markup); it.hasNext();) {
        const auto piece = it.next();
        const auto raw = piece.captured();
        if (!piece.captured(1).isEmpty()) {
            current = piece.captured(1).toInt();
            continue;
        }
        if (raw.size() > 1 && raw.startsWith('<')) {
            current = -1;
            continue;
        }
        auto plain = piece.captured(2).isEmpty() ? raw : entities.value(piece.captured(2), raw);
        plain = plain.remove(QChar(0x200b)).normalized(QString::NormalizationForm_C);
        text += plain;
        marks.insert(marks.size(), plain.size(), current);
    }
    // The service puts spaces around every mark, including before punctuation.
    static const QString closing = ",.;:!?…)]}”’%", opening = "([{“‘";
    auto endsWord = [&](int i) {
        while (i < text.size() && closing.contains(text[i]))
            ++i;
        return i == text.size() || text[i].isSpace() || text[i] == '"';
    };
    Rendering result;
    QString word;
    int source = -1;
    bool quoted = false, attach = false;
    auto finish = [&] {
        if (word.isEmpty())
            return;
        result.words << word;
        result.source << source;
        word.clear();
        source = -1;
    };
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c.isSpace()) {
            if (!attach)
                finish();
            continue;
        }
        const bool closes = (c == '"' && quoted) || (closing.contains(c) && endsWord(i));
        if (closes && word.isEmpty() && !result.words.isEmpty()) {
            word = result.words.takeLast();
            source = result.source.takeLast();
        }
        if (c == '"')
            quoted = !quoted;
        word += c;
        if (source < 0 && c.isLetterOrNumber())
            source = marks[i];
        attach = (c == '"' && quoted) || opening.contains(c);
    }
    finish();
    result.text = result.words.join(' ');
    return result;
}
void Rendering::replace(int index, const QString& meaning, int count) {
    const int first = source.indexOf(index);
    if (first < 0)
        return;
    int last = first;
    while (last + 1 < source.size() && source[last + 1] == index &&
           (count < 0 || last + 1 - first < count))
        ++last;
    static const QRegularExpression before(R"(^[^\p{L}\p{N}]*)"), after(R"([^\p{L}\p{N}]*$)");
    const auto lead = before.match(words[first]).captured(), tail = after.match(words[last]).captured();
    const auto fresh = (lead + meaning + tail).split(' ', Qt::SkipEmptyParts);
    words = words.mid(0, first) + fresh + words.mid(last + 1);
    for (auto* sources : {&source, &located})
        if (sources->size() > last)
            *sources =
                sources->mid(0, first) + QVector<int>(fresh.size(), index) + sources->mid(last + 1);
    text = words.join(' ');
}
Page interpret(const Block& block, const Rendering& vi, const QHash<QString, QString>& bases,
               const QVector<Cue>& cues) {
    if (!vi.located.isEmpty() && vi.located.size() == vi.words.size()) {
        auto other = vi;
        other.source = other.located;
        other.located.clear();
        const Alignment marked(block, vi, cues, bases), located(block, other, cues, bases);
        other.source = marked.correctedBy(located);
        return interpret(block, other, bases, cues);
    }
    Page page;
    page.translated = vi.text;
    const auto& words = block.words;
    const Alignment aligned(block, vi, cues, bases);
    int rows = 0;
    for (int i = 0; i < words.size(); ++i)
        rows += endsSentence(words[i].text) || i + 1 == words.size();
    int row = 0;
    for (int begin = 0; begin < words.size(); ++row) {
        int end = begin;
        while (end + 1 < words.size() && !endsSentence(words[end].text))
            ++end;
        const auto sentence = aligned.sentences() == rows ? aligned.sentenceAt(row) : vi.text;
        for (int i = begin; i <= end; ++i) {
            const auto& word = words[i];
            const auto& cue = cues[i];
            Gloss g;
            g.before = block.text.mid(words[begin].start, word.start - words[begin].start);
            g.word = word.text;
            g.after = block.text.mid(word.end, words[end].end - word.end);
            g.sentence = sentence;
            g.original = bases.value(word.key());
            g.phrase = cue.text;
            g.focus = cue.start;
            g.length = cue.length;
            g.note = cue.note;
            g.part = cue.part;
            g.contextual = aligned.word(i);
            if (g.part == "pron" && g.original.isEmpty())
                g.original = particles().value(word.key()).value(0, g.contextual);
            // Only the start of a Vietnamese sentence is capitalised there. "VPN" stays.
            auto matchCase = [](QString& text, const QString& source) {
                if (!text.isEmpty() && source.front().isLower() &&
                    !(text.size() > 1 && text[1].isUpper()))
                    text.front() = text.front().toLower();
            };
            matchCase(g.contextual, word.text);
            if (cue.first != cue.last) {
                g.usage = aligned.phrase(cue.first, cue.last);
                matchCase(g.usage, cue.text);
                if (g.usage.isEmpty())
                    g.usage = bases.value(cue.key());
            }
            if (g.contextual.isEmpty())
                g.contextual = g.original;
            else if (!g.usage.contains(g.contextual, Qt::CaseInsensitive))
                g.usage.clear();
            if (g.usage.compare(g.contextual, Qt::CaseInsensitive) == 0)
                g.usage.clear();
            page.glosses.append(g);
        }
        begin = end + 1;
    }
    return page;
}
} // namespace glim
