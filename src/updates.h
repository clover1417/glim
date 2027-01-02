#pragma once
#include <QFileSystemWatcher>
#include <QSettings>
#include <QUrl>
#include <optional>

class QJsonObject;
class QNetworkReply;
namespace glim {
struct Release {
    QString version;
    QString asset;
    static std::optional<Release> read(const QJsonObject& response);
    bool newerThan(const QString& installed) const;
    QUrl url() const;
};

class Updates final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString available READ available NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic NOTIFY changed)
    Q_PROPERTY(bool reminder READ reminder NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)

    QSettings settings;
    QFileSystemWatcher watcher;
    QNetworkReply* request = nullptr;
    Release latest;
    QString message;
    bool enabled = false;
    bool background = false;
    void reload();
    void due();
    void fetch(bool scheduled);

  public:
    explicit Updates(bool reader = false);
    QString version() const;
    QString available() const;
    QString status() const;
    bool automatic() const {
        return enabled;
    }
    bool reminder() const;
    bool checking() const {
        return request != nullptr;
    }
    Q_INVOKABLE void setAutomatic(bool on);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void check();
    Q_INVOKABLE void update();

  signals:
    void changed();
};
} // namespace glim
