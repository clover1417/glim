#include "terminology.h"
#include "config.h"
#include "phrases.h"
#include <QCoreApplication>
#include <QDateTime>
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
} // namespace
Terminology::Terminology(const Block& b) {
    const auto& lexicon = dictionary(b.game);
    QHash<int, QString> expanded;
    for (int i = 0; i < b.words.size(); i++) {
        auto word = b.words[i].text;
        if (auto it = lexicon.constFind(spelling(word)); it != lexicon.cend()) {
            matches.insert(i, *it);
            expanded.insert(i, word.replace(it->spelling, it->expansion));
        }
    }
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
    for (int i = 0; i < b.words.size(); i++)
        add(b.words[i].key(), i, i);
    for (const auto& cue : phrases(b))
        if (cue.first != cue.last)
            add(cue.key(), cue.first, cue.last);
}
Page Terminology::resolve(const Block& b, Rendering translated, QHash<QString, QString> bases) const {
    for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
        bases.insert(it.key(), bases.value(it.value()));
    for (auto it = matches.cbegin(); it != matches.cend(); ++it) {
        translated.replace(it.key(), it->meaning);
        bases[b.words[it.key()].key()] = it->meaning;
    }
    auto page = interpret(b, translated, bases);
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
