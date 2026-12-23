#include "translation.h"
#include "lexicon.h"
#include "offline.h"
#include "phrases.h"
#include "terminology.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSslConfiguration>
#include <QUrlQuery>
#include <QtConcurrentRun>
namespace glim {
namespace {
const QString service = "translate.googleapis.com";
// Qt closes an unused connection after two minutes.
constexpr int connectionLife = 110000;
QString clean(QString s) {
    return s.remove(QChar(0x200b)).normalized(QString::NormalizationForm_C).trimmed();
}
QJsonValue item(QJsonArray a, int i) {
    return i >= 0 && i < a.size() ? a.at(i) : QJsonValue{};
}
Definition definition(const QJsonArray& a) {
    Definition d;
    for (auto segment : item(a, 0).toArray())
        d.original += item(segment.toArray(), 0).toString();
    d.original = clean(d.original);
    d.sound = item(item(item(a, 0).toArray(), 1).toArray(), 3).toString();
    const auto part = item(item(a, 12).toArray(), 0).toArray();
    d.type = item(part, 0).toString();
    const auto entry = item(item(part, 1).toArray(), 0).toArray();
    d.meaning = item(entry, 0).toString();
    d.example = item(entry, 2).toString();
    QStringList other;
    for (auto b : item(a, 1).toArray())
        for (auto v : item(b.toArray(), 1).toArray()) {
            auto w = clean(v.toString());
            if (other.size() < 4 && !w.isEmpty() && !other.contains(w))
                other << w;
        }
    d.alternatives = other.join(", ");
    return d;
}
QNetworkRequest query(const QString& method, const QList<QPair<QString, QString>>& options) {
    QUrl url("https://" + service + "/translate_a/" + method);
    QUrlQuery args("client=gtx&sl=en&tl=vi");
    for (const auto& [name, value] : options)
        args.addQueryItem(name, value);
    url.setQuery(args);
    QNetworkRequest req(url);
    req.setTransferTimeout(4500);
    req.setRawHeader("User-Agent", "Glim/0.1");
    return req;
}
} // namespace
Translation::Translation() {
    taggerReady();
    dictionaryReady();
    Offline::shared();
    worker.setMaxThreadCount(1);
    worker.start(prepareAcronyms);
}
void Translation::connect() {
    if (!connected.hasExpired() || !resting.hasExpired())
        return;
    connected.setRemainingTime(connectionLife);
    auto ssl = QSslConfiguration::defaultConfiguration();
    ssl.setAllowedNextProtocols({QSslConfiguration::ALPNProtocolHTTP2, "http/1.1"});
    http.connectToHostEncrypted(service, 443, ssl);
}
void Translation::rest(int asked) {
    constexpr int first = 2000, longest = 60000;
    resting.setRemainingTime(
        std::clamp(std::max(asked, first << std::min(failures++, 5)), first, longest));
}
void Translation::receive(QNetworkReply* reply, Reply done) {
    ++requests;
    connected.setRemainingTime(connectionLife);
    QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, done] {
        QJsonArray payload;
        if (reply->error() == QNetworkReply::NoError)
            payload = QJsonDocument::fromJson(reply->readAll()).array();
        if (reply->error() != QNetworkReply::NoError)
            connected.setRemainingTime(0);
        if (payload.isEmpty())
            rest(reply->rawHeader("Retry-After").toInt() * 1000);
        else
            failures = 0;
        reply->deleteLater();
        done(payload);
    });
}
void Translation::request(const QStringList& texts, Reply done) {
    QByteArray body;
    for (const auto& text : texts)
        body += (body.isEmpty() ? "q=" : "&q=") + QUrl::toPercentEncoding(text);
    auto req = query("t", {{"format", "html"}});
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    receive(http.post(req, body), std::move(done));
}
void Translation::lookUp(const QString& word, Reply done) {
    receive(http.get(query("single", {{"hl", "en"},
                                      {"dt", "t"},
                                      {"dt", "bd"},
                                      {"dt", "md"},
                                      {"dt", "rm"},
                                      {"q", QString::fromLatin1(QUrl::toPercentEncoding(word))}})),
            std::move(done));
}
static Rendering answer(const QJsonArray& answers, int i) {
    const auto entry = item(answers, i);
    return Rendering::read(entry.isArray() ? entry[0].toString() : entry.toString());
}
static Page decode(const Block& b, const Terminology& plan, const Rendering& body,
                   const QJsonArray& answers, const QStringList& keys, QHash<QString, QString>& bases) {
    if (answers.size() != keys.size() + 1 || body.words.isEmpty())
        return {};
    for (int i = 0; i < keys.size(); ++i)
        if (auto meaning = answer(answers, i + 1).text; !meaning.isEmpty()) {
            // Some short words come back in capitals.
            if (meaning.size() > 1 && meaning == meaning.toUpper())
                meaning = meaning.toLower();
            bases.insert(keys[i], meaning);
        }
    return plan.resolve(b, body, bases);
}
Page Translation::parse(const Block& b, const QJsonArray& answers) {
    QHash<QString, QString> empty;
    Terminology plan(b);
    return decode(b, plan, answer(answers, 0), answers, plan.keys, empty);
}
void Translation::translate(const Block& b, std::function<void(const Page&)> done, Page* preview) {
    const auto cacheKey = QString::number(revision) + Terminology::cacheKey(b);
    if (auto hit = pages.object(cacheKey)) {
        done(*hit);
        return;
    }
    Terminology plan(b);
    QStringList missing;
    QHash<QString, QString> bases;
    for (const auto& key : plan.keys) {
        if (auto hit = hints.object(key))
            bases.insert(key, *hit);
        else
            missing << key;
    }
    if (preview) {
        auto senses = bases;
        for (const auto& word : b.words)
            if (const auto key = word.key(); !senses.contains(key))
                senses.insert(key, localEntry(key).original);
        *preview = plan.resolve(b, Offline::shared().translate(b), senses);
        for (auto& gloss : preview->glosses)
            (Offline::shared().available() ? gloss.draft : gloss.provisional) =
                gloss.expansion.isEmpty();
    }
    if (!resting.hasExpired()) {
        done({});
        return;
    }
    auto& queue = waiting[cacheKey];
    queue.append(done);
    if (queue.size() > 1)
        return;
    QStringList texts{plan.body};
    for (const auto& key : missing)
        texts << key.toHtmlEscaped();
    request(texts, [this, b, missing, bases, plan, cacheKey, version = revision](const auto& result) {
        // The marks tell where each word went, and the model on this computer checks them.
        QtConcurrent::run(&worker,
                          [b, body = answer(result, 0)]() mutable {
                              body.located = Offline::shared().align(b, body);
                              return body;
                          })
            .then(&http, [this, b, missing, bases, plan, cacheKey, version,
                          result](const Rendering& body) mutable {
                const auto page = decode(b, plan, body, result, missing, bases);
                if (!result.isEmpty() && page.glosses.isEmpty())
                    rest();
                if (version == revision && !page.translated.isEmpty()) {
                    pages.insert(cacheKey, new Page(page));
                    for (const auto& key : missing)
                        if (bases.contains(key))
                            hints.insert(key, new QString(bases.value(key)));
                }
                for (auto& notify : waiting.take(cacheKey))
                    notify(page);
            });
    });
}
void Translation::define(const QString& key, std::function<void(const Definition&)> done) {
    if (auto found = entries.object(key)) {
        done(*found);
        return;
    }
    if (!resting.hasExpired()) {
        done(localEntry(key));
        return;
    }
    auto& queue = details[key];
    queue.append(done);
    if (queue.size() > 1)
        return;
    lookUp(key, [this, key](const QJsonArray& result) {
        auto entry = definition(result);
        const auto local = localEntry(key);
        if (entry.original.isEmpty())
            entry.original = local.original;
        if (entry.meaning.isEmpty()) {
            entry.meaning = local.meaning;
            entry.type = local.type;
        }
        if (entry.alternatives.isEmpty())
            entry.alternatives = local.alternatives;
        if (!result.empty()) {
            entries.insert(key, new Definition(entry));
            if (!entry.original.isEmpty())
                hints.insert(key, new QString(entry.original));
        }
        for (auto& notify : details.take(key))
            notify(entry);
    });
}
} // namespace glim
