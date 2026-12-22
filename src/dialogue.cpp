#include "dialogue.h"
#include "lexicon.h"
#include "phrases.h"
#include <QHash>
#include <QRegularExpression>
#include <cmath>
namespace glim {
namespace {
QString keyOf(QString s) {
    static const QRegularExpression border(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    return s.toCaseFolded().remove(border).replace(QChar(0x2019), '\'');
}
bool stop(const QString& s) {
    static const QRegularExpression end(R"([.?!…]["')]*$)");
    return end.match(s).hasMatch();
}
struct Span {
    int begin = -1, end = -1;
    bool valid() const {
        return begin >= 0 && end > begin;
    }
};
QStringList syllables(QString text) {
    QStringList out;
    for (const auto& w : text.simplified().split(' ', Qt::SkipEmptyParts))
        out << keyOf(w);
    return out;
}
// Closed-class words often disappear or change position between English and Vietnamese.
QStringList alternatives(const QString& key, const QString& base) {
    static const QHash<QString, QStringList> functions{{"in", {"trong", "vào", "ở"}},
                                                       {"at", {"ở", "tại"}},
                                                       {"with", {"với", "bằng"}},
                                                       {"by", {"bởi", "bằng"}},
                                                       {"to", {"để", "tới", "đến"}},
                                                       {"of", {"của"}},
                                                       {"on", {"trên", "vào"}},
                                                       {"from", {"từ"}},
                                                       {"for", {"cho", "để"}},
                                                       {"should", {"phải", "nên"}},
                                                       {"will", {"sẽ"}},
                                                       {"would", {"sẽ"}},
                                                       {"must", {"phải"}},
                                                       {"could", {"có thể"}},
                                                       {"can", {"có thể"}},
                                                       {"was", {"đã", "là"}},
                                                       {"is", {"là"}},
                                                       {"are", {"là"}},
                                                       {"be", {"là", "được"}},
                                                       {"i", {"tôi", "mình"}},
                                                       {"you", {"bạn", "anh", "cô"}},
                                                       {"it", {"nó"}},
                                                       {"a", {"một"}},
                                                       {"an", {"một"}},
                                                       {"the", {"các", "những"}},
                                                       {"all", {"đều", "mọi"}},
                                                       {"that", {"rằng", "đó"}},
                                                       {"not", {"không"}},
                                                       {"already", {"đã"}},
                                                       {"it's", {"nó"}},
                                                       {"this", {"này"}},
                                                       {"these", {"này"}},
                                                       {"those", {"đó", "kia"}},
                                                       {"and", {"và"}},
                                                       {"or", {"hoặc", "hay"}}};
    auto out = functions.value(key);
    if (!base.isEmpty())
        out.prepend(base);
    if (out.size() <= 1 && !functions.contains(key)) {
        const auto local = localEntry(key).original.section(',', 0, 0).trimmed();
        if (!local.isEmpty() && !out.contains(local))
            out << local;
    }
    return out;
}
QStringList otherSenses(const QString& key) {
    static const QRegularExpression separators("[,;]");
    auto labels = localEntry(key).alternatives.split(separators, Qt::SkipEmptyParts);
    labels.removeIf([](const auto& label) { return label.contains('(') || label.contains(')'); });
    return labels;
}
QVector<Span> anchors(const QVector<Token>& words, const QStringList& vi,
                      const QHash<QString, QString>& bases, QVector<Span> found = {}) {
    struct Match {
        int i;
        Span range;
        double rank;
    };
    QVector<Match> matches;
    const bool supplement = !found.empty();
    if (!supplement)
        found.resize(words.size());
    QVector<bool> used(vi.size());
    for (int i = 0; i < words.size(); ++i) {
        if (found[i].valid()) {
            std::fill(used.begin() + found[i].begin, used.begin() + found[i].end, true);
            continue;
        }
        QString key = words[i].key();
        const auto senses = supplement ? otherSenses(key) : alternatives(key, bases.value(key));
        for (const auto& phrase : senses) {
            auto parts = syllables(phrase);
            if (parts.empty() || parts.first().isEmpty())
                continue;
            for (int k = 0; k + parts.size() <= vi.size(); ++k) {
                if (!std::equal(parts.begin(), parts.end(), vi.begin() + k))
                    continue;
                const double drift =
                    std::abs((i + .5) / words.size() - (k + parts.size() * .5) / vi.size());
                if (drift > .43 && words.size() > 5)
                    continue;
                matches.push_back({i, {k, k + int(parts.size())}, parts.size() - drift});
            }
        }
    }
    std::stable_sort(matches.begin(), matches.end(),
                     [](const auto& a, const auto& b) { return a.rank > b.rank; });
    for (auto [index, range, score] : matches) {
        if (found[index].valid() ||
            std::any_of(used.begin() + range.begin, used.begin() + range.end, [](bool x) { return x; }))
            continue;
        found[index] = range;
        std::fill(used.begin() + range.begin, used.begin() + range.end, true);
    }
    return found;
}
// Only attribute an unaligned gap to one word when adjoining anchors isolate it.
// Ambiguous spans are left for the phrase matcher.
Span alignGap(const QVector<Span>& known, const QVector<Token>& words, int index, int count) {
    if (known[index].valid())
        return known[index];
    int first = index, last = index;
    while (first > 0 && !known[first - 1].valid())
        --first;
    while (last + 1 < known.size() && !known[last + 1].valid())
        ++last;
    static const QStringList weak{"the",  "a",   "an", "be",   "is",   "was", "are",  "to",  "of",
                                  "been", "did", "do", "does", "that", "it",  "have", "has", "had"};
    for (int j = first; j <= last; ++j)
        if (j != index && !weak.contains(words[j].key()))
            return {};
    int l = 0, r = count;
    for (int j = 0; j < first; ++j)
        l = std::max(l, known[j].end);
    for (int j = last + 1; j < known.size(); ++j)
        if (known[j].valid())
            r = std::min(r, known[j].begin);
    if (r > l && r - l < count && !weak.contains(words[index].key()))
        return {l, r};
    // English modifiers may follow their nouns in Vietnamese. Only use the
    // remaining span if there is one unmatched content word and one gap.
    if (weak.contains(words[index].key()))
        return {};
    QVector<bool> occupied(count);
    for (int j = 0; j < words.size(); ++j) {
        if (known[j].valid())
            std::fill(occupied.begin() + known[j].begin, occupied.begin() + known[j].end, true);
        else if (j != index && !weak.contains(words[j].key()))
            return {};
    }
    int start = occupied.indexOf(false), end = occupied.lastIndexOf(false) + 1;
    if (start < 0 || end - start == count || occupied.count(false) != end - start)
        return {};
    return {start, end};
}
QStringList sentences(const QString& vi) {
    static const QRegularExpression delimiter(R"((?<=[.!?…])\s+)");
    return vi.simplified().split(delimiter, Qt::SkipEmptyParts);
}
} // namespace
QString Token::key() const {
    return keyOf(text);
}
void Block::append(const QString& word, const QRect& box) {
    if (!text.isEmpty())
        text += ' ';
    int start = text.size();
    text += word;
    words.append({word, box, start, int(text.size()), {}});
    bounds |= box;
}
void Block::append(const Token& token) {
    append(token.text, token.box);
    words.back().confidence = token.confidence;
    words.back().obscured = token.obscured;
    words.back().continuation = token.continuation;
    bounds |= token.continuation;
}
int Block::indexAt(QPoint pos) const {
    int idx = -1, score = INT_MAX;
    for (int i = 0; i < words.size(); ++i) {
        auto box = words[i].box;
        auto tail = words[i].continuation;
        const int margin = std::clamp(box.height() / 4, 4, 6);
        if (!tail.isEmpty() && tail.adjusted(-margin, -margin, margin, margin).contains(pos))
            box = tail;
        if (box.adjusted(-margin, -margin, margin, margin).contains(pos)) {
            int d = std::max({box.left() - pos.x(), 0, pos.x() - box.right()}) +
                    2 * std::max({box.top() - pos.y(), 0, pos.y() - box.bottom()});
            if (box.contains(pos))
                return i;
            if (d < score) {
                idx = i;
                score = d;
            }
        }
    }
    if (idx >= 0)
        return idx;
    // Cross ordinary word spaces without dropping the card or bridging columns.
    for (int i = 1; i < words.size(); ++i) {
        const auto& prev = words[i - 1];
        const auto& left = prev.continuation.isEmpty() ? prev.box : prev.continuation;
        const auto& right = words[i].box;
        int gap = right.left() - left.right() - 1;
        if (gap <= 0 || gap > std::min(left.height(), right.height()) / 2 ||
            pos.y() < std::max(left.top(), right.top()) ||
            pos.y() > std::min(left.bottom(), right.bottom()) || pos.x() <= left.right() ||
            pos.x() >= right.left())
            continue;
        return pos.x() - left.right() <= right.left() - pos.x() ? i - 1 : i;
    }
    return -1;
}
bool Block::isWeakReadOf(const Block& previous) const {
    if (words.empty() || words.size() > previous.words.size())
        return false;
    int start = previous.indexAt(words.first().box.center());
    if (start < 0 || start + words.size() > previous.words.size())
        return false;
    bool weaker = words.size() < previous.words.size();
    for (int j = 0; j < words.size(); ++j) {
        const auto& prior = previous.words[start + j];
        const auto& word = words[j];
        if (!word.box.intersects(prior.box))
            return false;
        const auto current = word.key(), original = prior.key();
        if (current == original)
            continue;
        // Confidence in the hovered word must not certify another word
        // that OCR changed at the other end of the same line.
        const bool cropped = !current.isEmpty() && word.box.width() < prior.box.width() &&
                             (original.startsWith(current) || original.endsWith(current));
        if (!cropped && word.confidence >= 78)
            return false;
        weaker = true;
    }
    return weaker;
}
Block Block::confirmedBy(const Block& previous, QPoint pos) const {
    const int i = indexAt(pos), j = previous.indexAt(pos);
    if (i < 0 || j < 0)
        return {};
    auto agrees = [&](int offset) {
        if (i + offset < 0 || j + offset < 0 || i + offset >= words.size() ||
            j + offset >= previous.words.size())
            return false;
        const auto& a = words[i + offset];
        const auto& b = previous.words[j + offset];
        return std::min(a.confidence, b.confidence) >= 75 && a.key() == b.key() &&
               (a.box.intersects(b.box) || a.continuation.intersects(b.continuation));
    };
    if (!agrees(0))
        return {};
    int first = 0, last = 0;
    while (agrees(first - 1))
        --first;
    while (agrees(last + 1))
        ++last;
    Block result;
    result.game = game;
    result.partial = true;
    for (int k = first; k <= last; k++) {
        result.append(words[i + k]);
        result.quality = std::min(result.quality, words[i + k].confidence);
    }
    return result;
}
QStringList terms(const Block& b) {
    QStringList list;
    for (const auto& word : b.words)
        if (!word.key().isEmpty() && !list.contains(word.key()))
            list << word.key();
    for (const auto& cue : phrases(b))
        if (cue.first != cue.last && !list.contains(cue.key()))
            list << cue.key();
    return list;
}
namespace {
QString spanText(const QStringList& vi, Span range) {
    if (!range.valid())
        return {};
    static const QRegularExpression border(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    auto result = vi.mid(range.begin, range.end - range.begin).join(' ').remove(border);
    static const QRegularExpression boundary(R"([.!?,;:…]\s|["“”«»]|(?:^|\s)[|\x{2013}\x{2014}-]\s)");
    return boundary.match(result).hasMatch() ? QString{} : result;
}

// Prefer a phrase attested in the sentence. An independent translation can change
// sense, e.g. a physical property instead of a conclusion's reliability.
QString phraseMeaning(const QVector<Span>& aligned, int l, int r, const QStringList& vi,
                      const QString& isolated) {
    if (l == r)
        return {};
    auto line = vi.join(' ');
    const bool entire = l == 0 && r == aligned.size() - 1;
    const bool leaked =
        !entire && !isolated.isEmpty() && !line.isEmpty() && keyOf(isolated) == keyOf(line);
    if (!leaked && !isolated.isEmpty() && line.contains(isolated, Qt::CaseInsensitive))
        return isolated;
    Span unionSpan;
    for (int k = l; k <= r; ++k) {
        auto part = aligned[k];
        if (!part.valid())
            continue;
        if (!unionSpan.valid())
            unionSpan = part;
        unionSpan.begin = std::min(unionSpan.begin, part.begin);
        unionSpan.end = std::max(unionSpan.end, part.end);
    }
    if (unionSpan.valid() &&
        (unionSpan.begin > 0 || unionSpan.end < vi.size() || (l == 0 && r == aligned.size() - 1))) {
        bool overlaps = false;
        for (int k = 0; k < aligned.size(); ++k)
            if ((k < l || k > r) && aligned[k].valid() && aligned[k].begin < unionSpan.end &&
                aligned[k].end > unionSpan.begin)
                overlaps = true;
        if (!overlaps && aligned[l].valid() && aligned[r].valid()) {
            auto label = spanText(vi, unionSpan);
            if (!label.isEmpty())
                return label;
        }
    }
    // An idiom may have no word-level matches at all.
    int left = l == 0 ? 0 : aligned[l - 1].end;
    int right = r + 1 == aligned.size() ? int(vi.size()) : aligned[r + 1].begin;
    if (left >= 0 && right > left && (left > 0 || right < vi.size()) &&
        (!unionSpan.valid() || (unionSpan.begin >= left && unionSpan.end <= right))) {
        auto label = spanText(vi, {left, right});
        if (!label.isEmpty())
            return label;
    }
    return leaked ? QString{} : isolated;
}
QVector<Span> align(const QVector<Token>& words, const QString& meaning,
                    const QHash<QString, QString>& bases) {
    if (meaning.isEmpty())
        return QVector<Span>(words.size());
    auto vi = syllables(meaning);
    auto known = anchors(words, vi, bases);
    auto result = known;
    for (int j = 0; j < words.size(); ++j)
        result[j] = alignGap(known, words, j, vi.size());
    // Consult secondary senses only for unresolved spans. A short synonym
    // must never take a syllable out of an already aligned compound.
    if (std::any_of(result.begin(), result.end(), [](Span span) { return !span.valid(); })) {
        known = anchors(words, vi, bases, result);
        for (int j = 0; j < words.size(); ++j)
            if (!result[j].valid())
                result[j] = alignGap(known, words, j, vi.size());
    }
    return result;
}
} // namespace

Page interpret(const Block& block, const QString& translated, const QHash<QString, QString>& bases) {
    Page page;
    page.translated = translated;
    const auto& words = block.words;
    auto cues = phrases(block);
    auto parts = sentences(translated);
    int n = 0;
    for (int i = 0; i < words.size(); ++i)
        if (stop(words[i].text) || i == words.size() - 1)
            ++n;
    int row = 0;
    for (int begin = 0; begin < words.size();) {
        int end = begin;
        while (end + 1 < words.size() && !stop(words[end].text))
            ++end;
        const auto source = words.mid(begin, end - begin + 1);
        QString meaning = parts.size() == n ? parts.value(row) : QString{};
        const auto vi = meaning.simplified().split(' ', Qt::SkipEmptyParts);
        const auto aligned = align(source, meaning, bases);
        for (int i = begin; i <= end; ++i) {
            const auto& word = words[i];
            const auto& cue = cues[i];
            Gloss g;
            g.before = block.text.mid(words[begin].start, word.start - words[begin].start);
            g.word = word.text;
            g.after = block.text.mid(word.end, words[end].end - word.end);
            g.sentence = meaning.isEmpty() ? translated : meaning;
            const auto key = word.key();
            g.original = bases.value(key);
            g.phrase = cue.text;
            g.focus = cue.start;
            g.length = cue.length;
            g.note = cue.note;
            g.part = cue.part;
            g.contextual = spanText(vi, aligned[i - begin]);
            if (cue.first >= begin && cue.last <= end && cue.first != cue.last) {
                auto chunk = words.mid(cue.first, cue.last - cue.first + 1);
                g.usage = phraseMeaning(aligned, cue.first - begin, cue.last - begin, vi,
                                        bases.value(cue.key()));
                if (!g.usage.isEmpty()) {
                    auto local = align(chunk, g.usage, bases);
                    auto localSense = spanText(g.usage.split(' '), local[i - cue.first]);
                    if (!localSense.isEmpty() && (g.contextual.isEmpty() ||
                                                  !g.usage.contains(g.contextual, Qt::CaseInsensitive)))
                        g.contextual = localSense;
                    if (!g.usage.contains(g.contextual, Qt::CaseInsensitive) &&
                        !g.contextual.isEmpty()) {
                        if (meaning.contains(g.contextual, Qt::CaseInsensitive))
                            g.usage.clear();
                        else
                            g.contextual.clear();
                    }
                }
                if (i == cue.first && !g.original.isEmpty() &&
                    (key == "this" || key == "these" || key == "those" || key == "that" ||
                     (g.contextual.isEmpty() && (key == "the" || key == "a" || key == "an"))))
                    g.contextual = g.original;
                if (g.usage.startsWith("một ", Qt::CaseInsensitive) && i != cue.first &&
                    (chunk[0].key() == "a" || chunk[0].key() == "an"))
                    g.usage.remove(0, 4);
                if (cue.predicate && i == cue.last && !g.contextual.isEmpty())
                    g.usage.clear();
                if (g.contextual.startsWith("được ") && key.endsWith("ed") && !g.usage.isEmpty())
                    g.contextual.remove(0, QStringLiteral("được ").size());
            }
            const bool unit = cue.start == 0 && cue.length == cue.text.size();
            if (begin != end && !unit && !meaning.isEmpty() && keyOf(g.contextual) == keyOf(meaning))
                g.contextual.clear();
            if (g.contextual.isEmpty()) {
                // An unaligned word must not inherit the translation of every other word.
                if (unit && !g.usage.isEmpty())
                    g.contextual = g.usage;
                else
                    g.contextual = g.original;
            }
            if (g.usage.compare(g.contextual, Qt::CaseInsensitive) == 0)
                g.usage.clear();
            page.glosses.push_back(g);
        }
        ++row;
        begin = end + 1;
    }
    return page;
}
} // namespace glim
