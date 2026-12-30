#include "phrases.h"
#include "lexicon.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
namespace glim {
namespace {
QJsonObject model(const QString& part) {
    auto root = QCoreApplication::applicationDirPath();
    const auto name =
        "/averaged_perceptron_tagger_eng/averaged_perceptron_tagger_eng." + part + ".json";
    QFile file(root + name);
    if (!file.exists())
        file.setFileName(root + "/../share/glim" + name);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

// The feature names and boundary symbols are part of the NLTK English model format.
struct Tagger {
    QJsonObject weights = model("weights"), dictionary = model("tagdict");
    QString predict(const QString& token, const QStringList& ctx, int i, const QString& prev,
                    const QString& older) const {
        if (const auto tag = dictionary.value(token).toString(); !tag.isEmpty())
            return tag;
        QStringList features{"bias",
                             "i suffix " + token.right(3),
                             "i pref1 " + token.left(1),
                             "i word " + ctx[i],
                             "i-1 tag " + prev,
                             "i-2 tag " + older,
                             "i tag+i-2 tag " + prev + " " + older,
                             "i-1 tag+i word " + prev + " " + ctx[i],
                             "i-1 word " + ctx[i - 1],
                             "i-1 suffix " + ctx[i - 1].right(3),
                             "i-2 word " + ctx[i - 2],
                             "i+1 word " + ctx[i + 1],
                             "i+1 suffix " + ctx[i + 1].right(3),
                             "i+2 word " + ctx[i + 2]};
        QHash<QString, double> scores;
        for (const auto& f : features) {
            const auto row = weights.value(f).toObject();
            for (auto it = row.begin(); it != row.end(); ++it)
                scores[it.key()] += it.value().toDouble();
        }
        QString best;
        double high = -std::numeric_limits<double>::infinity();
        for (auto it = scores.cbegin(); it != scores.cend(); ++it) {
            if (it.value() > high || (it.value() == high && it.key() > best)) {
                high = it.value();
                best = it.key();
            }
        }
        return best;
    }
    QStringList tags(const Block& b) const {
        QStringList tokens, context{"-START-", "-START2-"}, tags;
        QVector<int> indices;
        static const QRegularExpression pieces(R"([\p{L}\p{N}]+(?:[-'][\p{L}\p{N}]+)*|[.,;:!?])");
        static const QRegularExpression contraction(R"((n't|'s|'re|'ve|'d|'ll|'m)$)",
                                                    QRegularExpression::CaseInsensitiveOption);
        for (const auto& word : b.words) {
            indices.append(tokens.size());
            auto it = pieces.globalMatch(QString(word.text).replace(QChar(0x2019), '\''));
            while (it.hasNext()) {
                auto token = it.next().captured();
                auto split = contraction.match(token);
                if (split.hasMatch() && split.capturedStart() > 0)
                    tokens << token.left(split.capturedStart()) << split.captured();
                else
                    tokens << token;
            }
            if (indices.last() == tokens.size())
                tokens << word.text;
        }
        for (auto t : tokens) {
            if (t.contains('-'))
                t = "!HYPHEN";
            else if (!t.isEmpty() && t.front().isDigit())
                t = t.size() == 4 ? "!YEAR" : "!DIGITS";
            else
                t = t.toLower();
            context << t;
        }
        context << "-END-" << "-END2-";
        QString prev = context[0], older = context[1];
        for (int i = 0; i < tokens.size(); ++i) {
            auto tag = predict(tokens[i], context, i + 2, prev, older);
            // A modifier can bias a clause-final verb towards a plural compound.
            // Ask the same model about the subject without its adjective.
            const auto n = tags.size();
            if (tag == "NNS" && prev == "NN" && older.startsWith("JJ") && n >= 3 &&
                tags[n - 3] == "DT" && (n == 3 || tags[n - 4] == "IN" || tags[n - 4] == "WRB") &&
                (i + 1 == tokens.size() ||
                 (tokens[i + 1].size() == 1 && tokens[i + 1].front().isPunct())) &&
                localEntry(context[i + 2], "v").type == "v") {
                auto plain = context;
                plain.removeAt(i);
                if (predict(tokens[i], plain, i + 1, prev, "DT") == "VBZ")
                    tag = "VBZ";
            }
            if (tags.size() < indices.size() && indices[tags.size()] == i)
                tags << tag;
            older = prev;
            prev = tag;
        }
        return tags;
    }
};
const Tagger& english() {
    static const Tagger tagger;
    return tagger;
}

struct Chunk {
    int first, last;
    bool predicate = false;
};
bool demonstrative(const QString& word) {
    return word == "this" || word == "that" || word == "these" || word == "those";
}
const QSet<QString> possessives{"mine", "yours", "his", "hers", "ours", "theirs"};
const QSet<QString> days{"yesterday", "today", "tonight", "tomorrow"};
class Groups {
    const Block& block;
    QStringList tags, keys;
    QHash<int, Chunk> complements;
    bool title = false;
    int actionEnd = -1;
    bool noun(int i) const {
        return tags.value(i).startsWith("NN");
    }
    bool adj(int i) const {
        return tags.value(i).startsWith("JJ");
    }
    bool adv(int i) const {
        return tags.value(i).startsWith("RB");
    }
    bool verb(int i) const {
        return tags.value(i).startsWith("VB");
    }
    bool det(int i) const {
        return tags.value(i) == "DT" || tags.value(i) == "PRP$";
    }
    bool aux(int i) const {
        static const QSet<QString> forms{"am",    "is",   "are", "was", "were", "be",  "been",
                                         "being", "have", "has", "had", "do",   "did", "does"};
        return tags.value(i) == "MD" || (verb(i) && forms.contains(keys.value(i)));
    }
    bool adjacent(int i) const {
        if (i < 0 || i + 1 >= keys.size())
            return false;
        static const QRegularExpression boundary(
            R"((?:[.,;:!?…]|[\x{2013}\x{2014}]|\s[-|/])[”’"')\]]*$|[”"\)\]]$)");
        static const QRegularExpression opening(R"(^["“‘'(\[])");
        return !keys[i].isEmpty() && !keys[i + 1].isEmpty() &&
               !boundary.match(block.words[i].text).hasMatch() &&
               !opening.match(block.words[i + 1].text).hasMatch();
    }
    bool modifier(int i) const {
        return adj(i) || noun(i) || tags.value(i) == "CD" || tags.value(i) == "VBG" ||
               (tags.value(i) == "VBN" && !aux(i - 1));
    }
    bool particle(int i) const {
        return tags.value(i) == "RP" ||
               (adv(i) && !keys.value(i).endsWith("ly") && keys.value(i) != "not");
    }
    // Resolve both halves once, so hovering the determiner, head, preposition
    // or object always returns the same source span.
    void groupComplements() {
        for (int i = 1; i + 1 < keys.size(); ++i) {
            if (keys[i] != "of" || !adjacent(i - 1) || !adjacent(i))
                continue;
            int l = i - 1, r = i + 1;
            if (possessives.contains(keys[r]))
                continue;
            if (!noun(l) && !adj(l) && !adv(l) && tags[l] != "CD")
                continue;
            while (adjacent(l - 1) && (adj(l - 1) || noun(l - 1)))
                --l;
            if (adjacent(l - 1) && det(l - 1))
                --l;
            if (det(r) && adjacent(r))
                ++r;
            if (!modifier(r))
                continue;
            while (adjacent(r) && modifier(r + 1) && !(noun(r) && !noun(r + 1)))
                ++r;
            if (!noun(r))
                continue;
            if (complements.contains(l))
                l = complements.value(l).first;
            for (int j = l; j <= r; ++j)
                complements.insert(j, {l, r});
        }
    }
    Chunk around(int i) const {
        if (title)
            return {0, int(keys.size()) - 1};
        if (i <= actionEnd)
            return {0, actionEnd};
        if (auto match = complements.constFind(i); match != complements.cend())
            return match.value();
        int l = i, r = i;
        if (verb(i) && adjacent(i) && complements.contains(i + 1) &&
            complements.value(i + 1).first == i + 1)
            return {i, i};
        if ((noun(i) || tags[i] == "VBN") && adjacent(i - 1) && verb(i - 1) && adjacent(i) &&
            tags[i + 1] == "IN" &&
            (keys[i - 1] == "have" || keys[i - 1] == "has" || keys[i - 1] == "had"))
            return {i - 1, i + 1};
        if (det(i) || modifier(i)) {
            while (adjacent(l - 1) && modifier(l - 1) && !det(i) && !(noun(l - 1) && !noun(l)))
                --l;
            if (adjacent(l - 1) && det(l - 1))
                --l;
            while (adjacent(r) && modifier(r + 1) && !(noun(r) && !noun(r + 1)))
                ++r;
            if (noun(r)) {
                if (l < i && demonstrative(keys[l]) && r > l + 1)
                    ++l;
                if (l == r && adjacent(l - 1) && verb(l - 1) && adjacent(r) && tags[r + 1] == "IN")
                    return {l - 1, r + 1};
                if (l == r && adjacent(l - 1) && tags[l - 1] == "IN")
                    return {l - 1, r};
                if (l == r && adjacent(l - 1) && verb(l - 1))
                    return {l - 1, r};
                return {l, r};
            }
        }
        if (adv(i) && ((adjacent(i - 1) && adv(i - 1)) || (adjacent(i) && adv(i + 1)))) {
            while (adjacent(l - 1) && adv(l - 1))
                --l;
            while (adjacent(r) && adv(r + 1))
                ++r;
            return {l, r};
        }
        if (verb(i) || adj(i) || adv(i) || tags[i] == "MD" || tags[i] == "RP") {
            l = r = i;
            if (particle(i) && adjacent(i - 1) && verb(i - 1))
                return {i - 1, i};
            if (verb(i) && adjacent(i) && particle(i + 1))
                return {i, i + 1};
            while (adjacent(l - 1) && (aux(l - 1) || adv(l - 1)))
                --l;
            while (adjacent(r) && (aux(r) || adv(r)) && (verb(r + 1) || adv(r + 1) || adj(r + 1)))
                ++r;
            if (l != r) {
                if (verb(r) && adjacent(r) && particle(r + 1))
                    ++r;
                return {l, r, aux(l) && (adj(r) || (keys[r - 1] == "be" && !keys[r].endsWith("ed")))};
            }
            if (adjacent(i) && tags[i + 1] == "IN")
                return {i, i + 1};
            if (adjacent(i) && noun(i + 1)) {
                if (adjacent(i + 1) && tags[i + 2] == "IN")
                    return {i, i + 2};
                return {i, i + 1};
            }
        }
        if ((tags[i] == "IN" || tags[i] == "TO") && adjacent(i)) {
            if (adjacent(i - 1) && (verb(i - 1) || adj(i - 1)))
                return {i - 1, i};
            r = i + 1;
            while (adjacent(r) && (det(r) || modifier(r)) && modifier(r + 1))
                ++r;
            return {i, r};
        }
        return {i, i};
    }

  public:
    explicit Groups(const Block& b) : block(b), tags(english().tags(b)) {
        for (const auto& w : b.words)
            keys << w.key();
        // Independent possessives often look like adjectives to the tagger.
        // Keep noun and verb readings supported by the dictionary.
        for (int i = 0; i < keys.size(); ++i) {
            if (!possessives.contains(keys[i]) || det(i))
                continue;
            const bool bareSubject = !adjacent(i - 1) && adjacent(i) && aux(i + 1);
            if (!bareSubject && ((noun(i) && localEntry(keys[i], "n").type == "n") ||
                                 (verb(i) && localEntry(keys[i], "v").type == "v")))
                continue;
            tags[i] = "PRP";
        }
        // "At the bank yesterday" says when. The day is no part of the noun before it.
        for (int i = 1; i < keys.size(); ++i)
            if (tags[i] == "NN" && days.contains(keys[i]) && adjacent(i - 1) && noun(i - 1) &&
                !(adjacent(i) && noun(i + 1)))
                tags[i] = "RB";
        groupComplements();
        // Short instructions often start with an imperative that the POS tagger
        // treats as a proper name. Require a determiner and a complete object.
        if (keys.size() >= 3 && adjacent(0) && adjacent(1) && tags[1] == "DT" &&
            !demonstrative(keys[1]) && !complements.contains(1) &&
            (tags[0] == "VB" || (noun(0) && localEntry(keys[0], "v").type == "v"))) {
            int end = 2;
            while (adjacent(end) && modifier(end) && modifier(end + 1) &&
                   !(noun(end) && !noun(end + 1)))
                ++end;
            if (noun(end)) {
                tags[0] = "VB";
                actionEnd = end;
            }
        }
        // In a standalone label, a conjunction or rank number is part of the name.
        bool coordinated = false, nominal = !keys.empty();
        for (int i = 0; i < keys.size(); ++i) {
            bool conjunction = tags[i] == "CC" && noun(i - 1) && noun(i + 1);
            bool rank = tags[i] == "CD" && i + 1 == keys.size() && noun(i - 1);
            if ((i > 0 && !adjacent(i - 1)) || !(noun(i) || adj(i) || det(i) || conjunction || rank))
                nominal = false;
            coordinated |= conjunction || rank;
        }
        title = nominal && coordinated;
    }
    Cue cue(int i) const {
        auto [l, r, predicate] = around(i);
        int first = i, last = i;
        QString note;
        if (title) {
            // Each noun keeps its own underline.
            first = last = i;
        } else if (complements.contains(i)) {
            if (keys[i] == "of")
                note = "Trong cụm danh từ này, of nối phần đứng trước với phần giải thích ở phía sau.";
        } else if (noun(r) && i < r && !(tags[l] == "IN" && l == i)) {
            if (tags[i] == "NN" || tags[i] == "NNS") {
                while (last < r && noun(last + 1))
                    ++last;
                note = QString("Ở đây, danh từ %1 bổ nghĩa cho %2.").arg(keys[i], keys[r]);
            } else if (adj(i))
                note =
                    QString("Tính từ %1 miêu tả %2. Trong tiếng Việt, tính từ thường đứng sau danh từ.")
                        .arg(keys[i], keys[r]);
            else if (demonstrative(keys[i]))
                note = QString("%1 đứng trước %2 để chỉ đối tượng đang được nói đến. Trong tiếng Việt, "
                               "từ chỉ định thường đứng sau danh từ.")
                           .arg(keys[i], keys[r]);
        } else if (predicate && i == r)
            note = QString("Tính từ %1 đứng sau động từ liên kết để miêu tả chủ ngữ.").arg(keys[i]);
        else if (l != r && verb(l) && particle(r)) {
            first = l;
            last = r;
            note = QString("Hãy đọc %1 và %2 cùng nhau để hiểu nghĩa của cụm động từ.")
                       .arg(keys[l], keys[r]);
        } else if (l != r && adv(l) && adv(r)) {
            first = l;
            last = r;
        } else if (l != r && adv(l) && (verb(r) || adj(r)))
            note = QString("Trong cụm này, trạng từ %1 bổ nghĩa cho %2.").arg(keys[l], keys[r]);
        const auto& words = block.words;
        auto start = words[l].start, end = words[r].end;
        while (start < end && !block.text[start].isLetterOrNumber())
            ++start;
        while (end > start && !block.text[end - 1].isLetterOrNumber())
            --end;
        auto a = std::max(start, words[first].start), b = std::min(end, words[last].end);
        QString part;
        if (adj(i) || (predicate && i == r))
            part = "adj";
        else if (verb(i))
            part = "v";
        else if (noun(i))
            part = "n";
        else if (adv(i))
            part = "adv";
        else if (tags[i].startsWith("PRP") || tags[i].startsWith("WP"))
            part = "pron";
        return {
            l,        r, block.text.mid(start, end - start), note, part, a - start, std::max(0, b - a),
            predicate};
    }
};
} // namespace
bool taggerReady() {
    return !english().weights.isEmpty() && !english().dictionary.isEmpty();
}
bool commonWord(const QString& key) {
    return english().dictionary.contains(key);
}
QString Cue::key() const {
    return text.toCaseFolded().replace(QChar(0x2019), '\'');
}
QVector<Cue> phrases(const Block& b) {
    Groups groups(b);
    QVector<Cue> result;
    for (int i = 0; i < b.words.size(); ++i)
        result << groups.cue(i);
    return result;
}
} // namespace glim
