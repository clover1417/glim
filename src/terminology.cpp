#include "terminology.h"
#include "config.h"
#include "phrases.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>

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
Dictionary dictionary(const QString& domain) {
    auto root = QCoreApplication::applicationDirPath();
    if (!QFile::exists(root + "/terminology.conf"))
        root += "/../share/glim";
    Dictionary terms;
    load(terms, root + "/terminology.conf", domain);
    load(terms, QFileInfo(configPath()).dir().filePath("terminology.conf"), domain);
    return terms;
}
QString spelling(QString s) {
    static const QRegularExpression ends(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    return s.remove(ends);
}
void substitute(QString& text, const QString& src, const QString& target) {
    if (src.isEmpty() || src.compare(target, Qt::CaseInsensitive) == 0)
        return;
    QRegularExpression token(
        QStringLiteral(R"((?<![\p{L}\p{N}])%1(?![\p{L}\p{N}]))").arg(QRegularExpression::escape(src)),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(token, target);
}
} // namespace
QString Terminology::expanded(const Block& b, int first, int last) const {
    QStringList result;
    for (int i = first; i <= last; i++) {
        auto word = b.words[i].text;
        if (auto it = matches.constFind(i); it != matches.cend())
            word.replace(word.indexOf(it->spelling), it->spelling.size(), it->expansion);
        result.append(word);
    }
    return result.join(' ');
}
Terminology::Terminology(const Block& b) {
    const QString domain = b.game ? "game" : "document";
    const auto lexicon = dictionary(domain);
    for (int i = 0; i < b.words.size(); i++) {
        auto it = lexicon.constFind(spelling(b.words[i].text));
        if (it == lexicon.cend())
            continue;
        matches.insert(i, *it);
    }
    if (matches.isEmpty()) {
        body = b.text;
        keys = terms(b);
        return;
    }
    body = expanded(b, 0, int(b.words.size()) - 1);
    auto add = [&](const QString& key, QString request) {
        request = spelling(request).toCaseFolded().replace(QChar(0x2019), '\'');
        if (request.isEmpty())
            return;
        if (request != key)
            aliases.insert(key, request);
        if (!keys.contains(request))
            keys << request;
    };
    for (int i = 0; i < b.words.size(); i++)
        add(b.words[i].key(), expanded(b, i, i));
    for (const auto& cue : phrases(b))
        if (cue.first != cue.last)
            add(cue.key(), expanded(b, cue.first, cue.last));
}
Page Terminology::resolve(const Block& b, QString translated,
                          const QHash<QString, QString>& raw) const {
    if (matches.isEmpty())
        return interpret(b, translated, raw);
    auto bases = raw;
    for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
        bases.insert(it.key(), raw.value(it.value()));
    const auto cues = phrases(b);
    for (auto it = matches.cbegin(); it != matches.cend(); ++it) {
        const auto& term = *it;
        auto plain = raw.value(term.expansion.toCaseFolded());
        auto apply = [&](QString& line, bool allowSense) {
            substitute(line, term.spelling, term.meaning);
            if (allowSense && !line.contains(term.meaning, Qt::CaseInsensitive)) {
                substitute(line, term.expansion, term.meaning);
                if (!line.contains(term.meaning, Qt::CaseInsensitive))
                    substitute(line, plain, term.meaning);
            }
        };
        // Do not overwrite a distinct use of the expanded word in this sentence.
        apply(translated, !b.text.contains(term.expansion, Qt::CaseInsensitive));
        bases[b.words[it.key()].key()] = term.meaning;
        for (const auto& cue : cues) {
            if (cue.first == cue.last || it.key() < cue.first || it.key() > cue.last)
                continue;
            auto& usage = bases[cue.key()];
            apply(usage, true);
        }
    }
    auto page = interpret(b, translated, bases);
    for (auto it = matches.cbegin(); it != matches.cend(); ++it) {
        auto& g = page.glosses[it.key()];
        g.expansion = it->expansion;
        g.original = g.contextual = it->meaning;
        if (!g.usage.contains(g.contextual, Qt::CaseInsensitive) ||
            g.usage.compare(g.contextual, Qt::CaseInsensitive) == 0)
            g.usage.clear();
    }
    return page;
}
} // namespace glim
