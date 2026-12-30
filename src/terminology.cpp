#include "terminology.h"
#include "config.h"
#include "explanation.h"
#include "lexicon.h"
#include "offline.h"
#include "phrases.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <utility>

namespace glim {
namespace {
using Dictionary = QHash<QString, Term>;
void load(Dictionary& entries, const QString& path, QString domain) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    bool use = false;
    while (!file.atEnd()) {
        auto line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith('[')) {
            use = line == "[" + domain + "]";
            continue;
        }
        if (!use || line.startsWith('#') || !line.contains('='))
            continue;
        auto key = line.section('=', 0, 0).trimmed();
        auto value = line.section('=', 1).trimmed();
        if (value == "-") {
            entries.remove(key);
            continue;
        }
        auto parts = value.split('|');
        if (!key.isEmpty() && parts.size() == 2 && !parts[0].trimmed().isEmpty() &&
            !parts[1].trimmed().isEmpty())
            entries.insert(key, {key, parts[0].trimmed(), parts[1].trimmed()});
    }
}
const Dictionary& dictionary(bool game) {
    const QString domain = game ? "game" : "document";
    struct Cached {
        QDateTime shipped, custom;
        Dictionary terms;
    };
    static QHash<QString, Cached> loaded;
    auto root = QCoreApplication::applicationDirPath();
    if (!QFile::exists(root + "/terminology.conf"))
        root += "/../share/glim";
    const QFileInfo shipped(root + "/terminology.conf");
    const QFileInfo custom(QFileInfo(configPath()).dir().filePath("terminology.conf"));
    auto& entry = loaded[domain];
    if (entry.shipped != shipped.lastModified() || entry.custom != custom.lastModified()) {
        entry = {shipped.lastModified(), custom.lastModified(), {}};
        load(entry.terms, shipped.filePath(), domain);
        load(entry.terms, custom.filePath(), domain);
    }
    return entry.terms;
}
QString spelling(QString s) {
    static const QRegularExpression ends(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    return s.remove(ends);
}
// A paired adjective sense can name the nouns it describes in parentheses.
// Require an exact noun example and a literal translation owned by this occurrence.
void qualify(const Block& block, QVector<Cue>& cues, int i, Rendering& body) {
    int noun = -1;
    const auto& cue = std::as_const(cues)[i];
    if (i + 1 == cue.last && std::as_const(cues)[i + 1].part == "n")
        noun = i + 1;
    else if (i >= 2 && cue.first == i - 1 && std::as_const(cues)[i - 2].part == "n") {
        const auto verb = block.words[i - 1].key();
        if (verb == "is" || verb == "are" || verb == "was" || verb == "were")
            noun = i - 2;
    }
    if (noun < 0 || block.words[std::min(i, noun)].text.isEmpty() ||
        !block.words[std::min(i, noun)].text.back().isLetter())
        return;
    const auto entries = entriesOf(block.words[i].key(), cue.part);
    if (entries.size() != 1 || entries.first().part != "adj" || !entries.first().paired)
        return;
    const auto& lines = entries.first().vietnamese;
    if (lines.size() < 2 || lines.first().contains('('))
        return;
    const auto first = body.source.indexOf(i), last = body.source.lastIndexOf(i);
    if (first < 0 || !std::all_of(
                         body.source.cbegin() + first, body.source.cbegin() + last + 1,
                         [i](int owner) { return owner == i; }))
        return;
    const auto literal = wordKey(body.words.mid(first, last - first + 1).join(' '));
    if (literal.isEmpty() || !lines.first().split("; ").contains(literal))
        return;
    QString choice;
    for (const auto& line : lines) {
        if (!line.endsWith(')') || line.count('(') != 1)
            continue;
        const auto head = localEntry(block.words[noun].key(), "n");
        const auto examples = line.section('(', 1).chopped(1).split(", ");
        if (head.type != "n" || !examples.contains(head.original))
            continue;
        if (!choice.isEmpty())
            return;
        choice = line.section('(', 0, 0).section(';', 0, 0).trimmed();
    }
    if (!choice.isEmpty() && !choice.contains(',')) {
        if (body.words[first].front().isUpper())
            choice.front() = choice.front().toUpper();
        body.replace(i, choice);
        // An unfamiliar modifier can be tagged as a compound noun or verb.
        if (cue.part != "adj") {
            auto& selected = cues[i];
            selected.part = "adj";
            selected.note.clear();
            selected.length = spelling(block.words[i].text).size();
        }
    }
}
} // namespace
Terminology::Terminology(const Block& b) : cues(phrases(b)) {
    const auto& lexicon = dictionary(b.game);
    QHash<int, QString> expanded;
    for (int i = 0; i < b.words.size(); i++) {
        auto word = b.words[i].text;
        if (auto it = lexicon.constFind(spelling(word)); it != lexicon.cend()) {
            matches.insert(i, *it);
            expanded.insert(i, word.replace(it->spelling, it->expansion));
        }
    }
    letters = acronyms(b);
    for (const int i : matches.keys())
        letters.remove(i);
    body = markup(b, expanded);
    auto add = [&](const QString& key, int first, int last) {
        QStringList words;
        for (int i = first; i <= last; ++i)
            words << expanded.value(i, b.words[i].text);
        const auto request = matches.isEmpty() ? key : wordKey(words.join(' '));
        if (request.isEmpty())
            return;
        if (request != key)
            aliases.insert(key, request);
        if (!keys.contains(request))
            keys << request;
    };
    for (int i = 0; i < b.words.size(); i++) {
        const auto acronym = letters.constFind(i);
        if (acronym == letters.cend()) {
            add(b.words[i].key(), i, i);
            continue;
        }
        // The letters alone say nothing to the service. What they stand for does.
        for (const auto& text : acronym->untranslated())
            if (!keys.contains(text))
                keys << text;
    }
    for (const auto& cue : cues)
        if (cue.first != cue.last)
            add(cue.key(), cue.first, cue.last);
}
Page Terminology::offline(const Block& b, const QHash<QString, QString>& bases) const {
    auto rendering = Offline::shared().translate(b);
    auto local = resolve(b, rendering, bases);
    if (refineSenses(rendering, local))
        local = resolve(b, rendering, bases);
    // A spelling can have several roles in the same sentence. Fill only the
    // occurrences that terminology and cached service answers left open.
    for (auto& gloss : local.glosses) {
        if (!gloss.original.isEmpty() || !gloss.expansion.isEmpty() || gloss.part == "pron")
            continue;
        const auto key = wordKey(gloss.word);
        if (gloss.part.isEmpty() && isParticle(key))
            continue;
        gloss.original = localEntry(key, gloss.part).original;
        if (gloss.contextual.isEmpty())
            gloss.contextual = gloss.original;
    }
    return local;
}
Page Terminology::resolve(const Block& b, Rendering translated, QHash<QString, QString> bases) const {
    for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
        bases.insert(it.key(), bases.value(it.value()));
    for (auto it = matches.cbegin(); it != matches.cend(); ++it) {
        translated.replace(it.key(), it->meaning);
        bases[b.words[it.key()].key()] = it->meaning;
    }
    for (auto it = letters.cbegin(); it != letters.cend(); ++it)
        bases.remove(b.words[it.key()].key());
    auto adjusted = cues;
    for (int i = 0; i < cues.size(); ++i)
        if (!matches.contains(i) && !letters.contains(i))
            qualify(b, adjusted, i, translated);
    auto page = interpret(b, translated, bases, adjusted);
    QHash<int, QString> said;
    for (auto it = letters.cbegin(); it != letters.cend(); ++it)
        said.insert(it.key(), page.glosses[it.key()].contextual);
    // This translation can know the sense better than the one the request was made with.
    const auto chosen = letters.isEmpty() ? letters : acronyms(b, said);
    auto vietnamese = [&](const QString& english) {
        const auto known = bases.value(english);
        return known.isEmpty() ? Offline::shared().translate(english) : known;
    };
    for (auto it = chosen.cbegin(); it != chosen.cend(); ++it) {
        if (!letters.contains(it.key()))
            continue;
        auto& g = page.glosses[it.key()];
        const auto meaning = it->meaning.isEmpty() ? vietnamese(it->full) : it->meaning;
        g.original = meaning.isEmpty() ? it->spelling : meaning;
        g.contextual = it->said.isEmpty() ? g.original : it->said;
        g.expansion = it->full.isEmpty() ? it->spelling : it->full;
        g.about = it->note.isEmpty() ? vietnamese(it->about) : it->note;
        g.others = it->others.join(", ");
        if (g.usage.compare(g.phrase, Qt::CaseInsensitive) == 0)
            g.usage.clear();
    }
    for (auto it = matches.cbegin(); it != matches.cend(); ++it) {
        auto& g = page.glosses[it.key()];
        g.expansion = it->expansion;
        g.original = g.contextual = it->meaning;
        if (!g.usage.contains(g.contextual, Qt::CaseInsensitive))
            g.usage.clear();
    }
    return page;
}
} // namespace glim
