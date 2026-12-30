#include "lexicon.h"
#include "phrases.h"
#include <QCache>
#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QThread>
#include <algorithm>
namespace glim {
namespace {
QSqlDatabase lexicon() {
    struct Connection {
        QString name =
            QStringLiteral("glim-dictionary-%1").arg(quintptr(QThread::currentThreadId()), 0, 16);
        ~Connection() {
            if (QCoreApplication::instance())
                QSqlDatabase::removeDatabase(name);
        }
    };
    thread_local const Connection connection;
    const auto& name = connection.name;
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
bool indexed() {
    thread_local const bool available = lexicon().record("senses").contains("cues");
    return available;
}
} // namespace
bool dictionaryReady() {
    return lexicon().isOpen();
}
bool knownWord(const QString& key) {
    // The dictionary has no function words. The tagger lists the frequent ones with a
    // single role, and these are the others. English does not gain new ones.
    static const QSet<QString> function{
        "that",    "what",     "her",       "hers",    "theirs", "yours", "myself",
        "herself", "yourself", "ourselves", "ought",   "beside", "onto",  "towards",
        "unto",    "upon",     "because",   "whereas", "can't",  "won't", "shan't"};
    static const QRegularExpression contraction("(n't|'(s|re|ve|ll|d|m))$");
    if (commonWord(key) || function.contains(key) || !dictionaryReady())
        return true;
    if (const auto ending = contraction.match(key); ending.hasMatch())
        return knownWord(key.left(ending.capturedStart()));
    QSqlQuery row(lexicon());
    row.prepare("SELECT 1 FROM forms WHERE word = ? LIMIT 1");
    row.addBindValue(key);
    return row.exec() && row.next();
}
bool knownCompound(const QString& vietnamese) {
    if (!dictionaryReady())
        return false;
    QSqlQuery row(lexicon());
    row.prepare("SELECT 1 FROM compounds WHERE vi = ?");
    row.addBindValue(vietnamese);
    return row.exec() && row.next();
}
ReadRisk readRisk(const Block& block, int index) {
    if (block.exact || block.verified || index < 0 || index >= block.words.size())
        return ReadRisk::Normal;
    const auto& token = block.words[index];
    const auto key = token.key();
    if (key.size() < 3 || token.text != key || !token.continuation.isEmpty() ||
        !std::all_of(key.cbegin(), key.cend(), [](QChar c) { return c.isLower(); }) || knownWord(key))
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
QVector<Entry> entriesOf(const QString& key, const QString& part) {
    QVector<Entry> result;
    if (key.isEmpty() || !dictionaryReady())
        return result;
    thread_local QCache<QString, QVector<Entry>> known(1024);
    const QString cacheKey = key + '\n' + part;
    if (const auto* cached = known.object(cacheKey))
        return *cached;
    QSqlQuery row(lexicon());
    // No pronoun is a form of another word: "his" is not the plural of "hi".
    row.prepare(QStringLiteral("SELECT head,pos,sound,vi,en,paired,%1 FROM forms JOIN senses "
                               "ON sense=id WHERE word=? AND (exact OR ?) ORDER BY (pos=?) DESC, "
                               "exact DESC, frequency DESC, id")
                    .arg(indexed() ? "cues" : "NULL"));
    row.addBindValue(key);
    row.addBindValue(part != "pron");
    row.addBindValue(part);
    if (row.exec())
        while (row.next())
            result.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString(),
                           row.value(3).toString().split('\n', Qt::SkipEmptyParts),
                           row.value(4).toString().split('\n', Qt::SkipEmptyParts),
                           row.value(5).toBool(), row.value(6).toString().split('\n')});
    known.insert(cacheKey, new QVector<Entry>(result));
    return result;
}
Definition definitionOf(const Entry& entry, int meaning) {
    const auto original = entry.vietnamese.value(0).section(';', 0, 0).trimmed();
    return {entry.head, entry.sound,
            entry.part, entry.english.value(meaning),
            {},         entry.vietnamese.join("; "),
            original};
}
QString pairedDefinition(const QString& vietnamese, const QString& part) {
    if (!dictionaryReady() || !indexed())
        return {};
    QSqlQuery row(lexicon());
    row.prepare("SELECT en FROM definitions WHERE vi=? AND pos=?");
    row.addBindValue(vietnamese);
    row.addBindValue(part);
    return row.exec() && row.next() ? row.value(0).toString() : QString{};
}
Definition localEntry(const QString& key, const QString& part) {
    thread_local QCache<QString, Definition> known(2048);
    const QString cacheKey = key + '\n' + part;
    if (const auto* cached = known.object(cacheKey))
        return *cached;
    const auto entries = entriesOf(key, part);
    auto result = entries.isEmpty() ? Definition{} : definitionOf(entries.first());
    QStringList options;
    for (const auto& entry : entries)
        if (entry.part == result.type)
            options += entry.vietnamese;
    options.removeDuplicates();
    result.alternatives = options.join("; ");
    known.insert(cacheKey, new Definition(result));
    return result;
}
QVector<AcronymSense> acronymSenses(const QString& spelling) {
    QVector<AcronymSense> result;
    if (!dictionaryReady())
        return result;
    QSqlQuery row(lexicon());
    row.prepare("SELECT expansion,meaning,note,about,field,spread,evidence,unit FROM acronyms "
                "WHERE spelling = ? ORDER BY rowid");
    row.addBindValue(spelling);
    if (row.exec())
        while (row.next())
            result.append({row.value(0).toString(), row.value(1).toString(), row.value(2).toString(),
                           row.value(3).toString(), row.value(4).toString(), row.value(5).toInt(),
                           row.value(6).toInt(), row.value(7).toBool()});
    return result;
}
QHash<QString, QStringList> fieldWords() {
    QHash<QString, QStringList> result;
    if (!dictionaryReady())
        return result;
    QSqlQuery row(lexicon());
    if (row.exec("SELECT name,words FROM fields"))
        while (row.next())
            result.insert(row.value(0).toString(), row.value(1).toString().split(' '));
    return result;
}
} // namespace glim
