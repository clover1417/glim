#include "lexicon.h"
#include <QCache>
#include <QCoreApplication>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <algorithm>
namespace glim {
namespace {
QSqlDatabase lexicon() {
    const auto name = QStringLiteral("glim-dictionary");
    if (QSqlDatabase::contains(name))
        return QSqlDatabase::database(name, false);
    auto db = QSqlDatabase::addDatabase("QSQLITE", name);
    auto dir = QCoreApplication::applicationDirPath();
    if (!QFile::exists(dir + "/english-vi.sqlite"))
        dir += "/../share/glim";
    db.setConnectOptions("QSQLITE_OPEN_READONLY");
    db.setDatabaseName(dir + "/english-vi.sqlite");
    db.open();
    return db;
}
} // namespace
bool dictionaryReady() {
    return lexicon().isOpen();
}
ReadRisk readRisk(const Block& block, int index) {
    if (index < 0 || index >= block.words.size())
        return ReadRisk::Normal;
    const auto& token = block.words[index];
    const auto key = token.key();
    if (key.size() < 3 || token.text != key || !token.continuation.isEmpty() ||
        !std::all_of(key.cbegin(), key.cend(), [](QChar c) { return c.isLower(); }) ||
        !dictionaryReady())
        return ReadRisk::Normal;
    // Tesseract's dictionary accepts some incomplete prefixes as words.
    // A single indexed seek distinguishes an exact form from a longer word.
    QSqlQuery row(lexicon());
    row.prepare("SELECT word FROM forms WHERE word >= ? ORDER BY word LIMIT 1");
    row.addBindValue(key);
    if (!row.exec() || !row.next())
        return ReadRisk::Normal;
    auto match = row.value(0).toString();
    if (match == key)
        return ReadRisk::Normal;
    if (match.startsWith(key)) {
        if (index + 1 == block.words.size() || block.partial)
            return ReadRisk::Clipped;
        const auto& next = block.words[index + 1];
        if (next.box.top() > token.box.center().y() ||
            next.box.left() - token.box.right() > token.box.height() / 2 ||
            (!next.text.isEmpty() && !next.text.front().isLetter()))
            return ReadRisk::Clipped;
    }
    return ReadRisk::Uncertain;
}
bool repairObstruction(Block& current, const Block& previous, QPoint point) {
    const int i = current.indexAt(point), j = previous.indexAt(point);
    if (i < 0 || j < 0 || readRisk(current, i) == ReadRisk::Normal)
        return false;
    auto& token = current.words[i];
    const auto& prior = previous.words[j];
    if (token.obscured < 0 || prior.obscured < 0 || token.obscured >= token.text.size() ||
        prior.obscured >= prior.text.size() || !token.box.intersects(prior.box) ||
        token.text.size() != prior.text.size() || std::abs(token.obscured - prior.obscured) > 1)
        return false;
    int at = token.obscured;
    if (at != prior.obscured) {
        // The I-beam can fall on opposite sides of a glyph boundary at
        // different scales. Require the disputed letter to locate it.
        if (token.text == prior.text)
            return false;
        if (token.text[at] == prior.text[at])
            at = prior.obscured;
    }
    if (at < 2 || at + 3 > token.text.size())
        return false;
    // Two independent scales must agree on every visible letter. Never
    // complete a bare prefix or choose among competing dictionary matches.
    auto pattern = token.text;
    pattern[at] = '?';
    if (QString(prior.text).replace(at, 1, "?") != pattern)
        return false;
    QSqlQuery query(lexicon());
    query.prepare("SELECT DISTINCT word FROM forms WHERE word GLOB ? LIMIT 2");
    query.addBindValue(pattern);
    if (!query.exec() || !query.next())
        return false;
    const auto match = query.value(0).toString();
    if (query.next() || match.size() != pattern.size() || !match[at].isLower())
        return false;
    token.text = match;
    current.text.replace(token.start, match.size(), match);
    return true;
}
Definition localEntry(const QString& key, const QString& part) {
    static QCache<QString, Definition> entries(2048);
    const QString cacheKey = key + '\n' + part;
    if (const auto* cached = entries.object(cacheKey))
        return *cached;
    if (key.isEmpty() || !dictionaryReady())
        return {};
    QSqlQuery row(lexicon());
    row.prepare("SELECT pos,vi,en FROM forms JOIN senses ON sense=id WHERE word=? "
                "AND (exact OR ?) ORDER BY (pos=?) DESC, exact DESC, frequency DESC, id");
    row.addBindValue(key);
    row.addBindValue(part != "pron");
    row.addBindValue(part);
    Definition result;
    QStringList options;
    if (row.exec()) {
        while (row.next()) {
            auto lines = row.value(1).toString().split('\n', Qt::SkipEmptyParts);
            if (lines.isEmpty())
                continue;
            if (result.original.isEmpty()) {
                result.original = lines.first().section(';', 0, 0).trimmed();
                result.type = row.value(0).toString();
                result.meaning = row.value(2).toString();
            }
            if (row.value(0).toString() != result.type)
                continue;
            for (const auto& line : lines)
                if (!options.contains(line))
                    options << line;
        }
    }
    result.alternatives = options.join("; ");
    entries.insert(cacheKey, new Definition(result));
    return result;
}
} // namespace glim
