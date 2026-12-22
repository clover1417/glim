#pragma once
#include "dialogue.h"
#include <QCache>
#include <QNetworkAccessManager>
#include <functional>
namespace glim {
using Reply = std::function<void(const QJsonArray&)>;
class Translation {
    QNetworkAccessManager http;
    QCache<QString, Page> pages{48};
    quint64 revision = 0;
    QCache<QString, Definition> entries{128};
    QCache<QString, QString> hints{2048};
    QHash<QString, QList<std::function<void(const Page&)>>> waiting;
    QHash<QString, QList<std::function<void(const Definition&)>>> details;
    void request(QString input, bool dictionary, Reply done);

  public:
    Translation();
    int requests = 0;
    void invalidatePages() {
        ++revision;
        pages.clear();
    }
    int size() const {
        return pages.size();
    }
    static Page parse(const Block& b, const QJsonArray& payload);
    void translate(const Block& b, std::function<void(const Page&)> done, Page* preview = nullptr);
    void define(const QString& key, std::function<void(const Definition&)> done);
};
} // namespace glim
