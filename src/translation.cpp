#include "translation.h"
#include "lexicon.h"
#include "phrases.h"
#include "terminology.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrlQuery>
namespace glim {
namespace {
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
} // namespace
Translation::Translation() {
    taggerReady();
    dictionaryReady();
}
void Translation::request(QString text, bool dictionary, Reply done) {
    ++requests;
    QUrl url("https://translate.googleapis.com/translate_a/single");
    QUrlQuery args("client=gtx&sl=en&tl=vi&hl=en&dt=t");
    if (dictionary)
        for (auto field : {"bd", "md", "rm"})
            args.addQueryItem("dt", field);
    args.addQueryItem("q", QString::fromLatin1(QUrl::toPercentEncoding(text)));
    url.setQuery(args);
    QNetworkRequest req(url);
    req.setTransferTimeout(4500);
    req.setRawHeader("User-Agent", "Glim/0.1");
    auto reply = http.get(req);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, done] {
        auto payload = reply->error() == QNetworkReply::NoError
                           ? QJsonDocument::fromJson(reply->readAll()).array()
                           : QJsonArray{};
        reply->deleteLater();
        done(payload);
    });
}
static Page decode(const Block& b, const Terminology& plan, const QJsonArray& payload,
                   const QStringList& keys, QHash<QString, QString>& bases) {
    QString full;
    bool body = true;
    for (auto part : item(payload, 0).toArray()) {
        auto line = part.toArray();
        auto src = item(line, 1).toString();
        auto vi = item(line, 0).toString();
        // A response segment can span the boundary between dialogue and lookup terms.
        auto sourceLines = src.split('\n');
        auto translations = vi.split('\n');
        if (body) {
            full += translations.takeFirst();
            sourceLines.removeFirst();
            body = sourceLines.empty() && translations.empty();
        }
        if (sourceLines.size() != translations.size())
            continue;
        for (int i = 0; i < sourceLines.size(); ++i) {
            auto key = clean(sourceLines[i]).toCaseFolded().replace(QChar(0x2019), '\'');
            const auto value = clean(translations[i]);
            if (keys.contains(key) && !value.isEmpty())
                bases.insert(key, value);
        }
    }
    if (full.trimmed().isEmpty() || (body && !keys.isEmpty()))
        return {};
    return plan.resolve(b, clean(full), bases);
}
Page Translation::parse(const Block& b, const QJsonArray& payload) {
    QHash<QString, QString> empty;
    Terminology plan(b);
    return decode(b, plan, payload, plan.keys, empty);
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
        *preview = plan.resolve(b, {}, bases);
        for (int i = 0; i < preview->glosses.size(); ++i) {
            auto& g = preview->glosses[i];
            if (g.original.isEmpty())
                g.original = localEntry(b.words[i].key(), g.part).original;
            g.contextual = g.original;
            g.usage.clear();
            g.provisional = g.expansion.isEmpty();
        }
    }
    auto& queue = waiting[cacheKey];
    queue.append(done);
    if (queue.size() > 1)
        return;
    QString input = plan.body;
    if (!missing.isEmpty())
        input += "\n" + missing.join('\n');
    request(input, false,
            [this, b, missing, bases, plan, cacheKey,
             version = revision](const QJsonArray& result) mutable {
                auto page = decode(b, plan, result, missing, bases);
                if (version == revision && !page.translated.isEmpty()) {
                    pages.insert(cacheKey, new Page(page));
                    for (const auto& key : missing)
                        if (bases.contains(key))
                            hints.insert(key, new QString(bases.value(key)));
                }
                for (auto& notify : waiting.take(cacheKey))
                    notify(page);
            });
}
void Translation::define(const QString& key, std::function<void(const Definition&)> done) {
    if (auto found = entries.object(key)) {
        done(*found);
        return;
    }
    auto& queue = details[key];
    queue.append(done);
    if (queue.size() > 1)
        return;
    request(key, true, [this, key](const QJsonArray& result) {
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
