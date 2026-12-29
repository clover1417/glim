#pragma once
#include "dialogue.h"
#include <QCache>
#include <QDeadlineTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QThreadPool>
#include <functional>
namespace glim {
class Translation {
    QNetworkAccessManager http;
    bool online = true;
    QCache<QString, Page> pages{48};
    quint64 revision = 0;
    QCache<QString, Definition> entries{128};
    QCache<QString, QString> hints{2048};
    QHash<QString, QList<std::function<void(const Page&)>>> waiting;
    QHash<QString, QList<std::function<void(const Definition&)>>> details;
    int failures = 0;
    QDeadlineTimer resting{0}, connected{0};
    QThreadPool worker;
    using Reply = std::function<void(const QJsonArray&)>;
    void receive(QNetworkReply* reply, Reply done);
    void rest(int asked = 0);
    void request(const QStringList& texts, Reply done);
    void lookUp(const QString& word, Reply done);

  public:
    Translation();
    int requests = 0;
    void setOnline(bool enabled) {
        if (online == enabled)
            return;
        online = enabled;
        invalidatePages();
        hints.clear();
        entries.clear();
        if (!online) {
            for (auto* reply : http.findChildren<QNetworkReply*>())
                if (!reply->isFinished())
                    reply->abort();
            http.clearConnectionCache();
            connected.setRemainingTime(0);
        }
    }
    void invalidatePages() {
        ++revision;
        pages.clear();
    }
    int size() const {
        return pages.size();
    }
    // Opens the connection, so that the first request does not wait for the handshakes.
    void connect();
    // Milliseconds until the service should be asked again after a failure.
    int pause() const {
        return int(resting.remainingTime());
    }
    static Page parse(const Block& b, const QJsonArray& answers);
    void translate(const Block& b, std::function<void(const Page&)> done, Page* preview = nullptr);
    // For words that the dictionary lacks.
    void define(const QString& key, std::function<void(const Definition&)> done);
};
} // namespace glim
