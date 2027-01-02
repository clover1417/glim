#include "updates.h"
#include "config.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>
#include <QVersionNumber>

namespace glim {
namespace {
bool valid(const QString& version) {
    static const QRegularExpression pattern(
        R"(\A(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}\z)");
    return pattern.match(version).hasMatch();
}
QString package(const QString& version) {
    const auto cpu = QSysInfo::buildCpuArchitecture();
    const bool arm = cpu == "arm64";
    if (!arm && cpu != "x86_64")
        return {};
    const auto path = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    if (path.contains("/apps/glim-dict/", Qt::CaseInsensitive))
        return {};
    const QString arch = arm ? "arm64" : "x64";
    if (QFileInfo::exists(path + "/../unins000.exe"))
        return "glim-" + version + "-windows-" + arch + "-setup.exe";
    return "Glim-Windows-" + arch + ".zip";
#elif defined(Q_OS_MACOS)
    Q_UNUSED(version)
    if (path.contains("/Caskroom/") || QFileInfo::exists("/opt/homebrew/Caskroom/glim-dict") ||
        QFileInfo::exists("/usr/local/Caskroom/glim-dict"))
        return {};
    return "Glim-macOS-" + cpu + ".zip";
#else
    const QString arch = arm ? "aarch64" : "x86_64";
    // Release archives have a fixed /opt/glim loader. They cannot replace a local build.
    if (path != "/opt/glim/bin")
        return {};
    const auto distro = QSysInfo::productType();
    if (distro == "debian" || distro == "ubuntu" || distro == "linuxmint")
        return arm ? "glim-dict_arm64.deb" : "glim-dict_amd64.deb";
    if (distro == "fedora" || distro.startsWith("opensuse"))
        return "glim-dict-" + version + "-1." + arch + ".rpm";
    if (distro == "arch" || distro == "cachyos")
        return "glim-dict-" + version + "-1-" + arch + ".pkg.tar.zst";
    return "glim-linux-" + arch + ".tar.xz";
#endif
}
bool recent(const QVariant& timestamp, int seconds) {
    const auto then = timestamp.toLongLong();
    const auto now = QDateTime::currentSecsSinceEpoch();
    return then <= now && then > now - seconds;
}
constexpr int day = 24 * 60 * 60;
} // namespace

std::optional<Release> Release::read(const QJsonObject& response) {
    const auto tag = response["tag_name"].toString();
    if (response["draft"].toBool(true) || response["prerelease"].toBool(true) || !tag.startsWith('v') ||
        !valid(tag.mid(1)) || !response["assets"].isArray())
        return {};
    Release release{tag.mid(1), {}};
    const auto name = package(release.version);
    for (const auto& asset : response["assets"].toArray())
        if (asset.toObject()["name"].toString() == name)
            release.asset = name;
    return release;
}
bool Release::newerThan(const QString& installed) const {
    return valid(version) && valid(installed) &&
           QVersionNumber::fromString(version) > QVersionNumber::fromString(installed);
}
QUrl Release::url() const {
    if (!valid(version))
        return {};
    // Neither the API nor the on-disk cache can supply an arbitrary URL.
    const QString base = "https://github.com/clover1417/glim/releases/";
    if (asset.isEmpty() || asset != package(version))
        return QUrl(base + "tag/v" + version);
    return QUrl(base + "download/v" + version + "/" + asset);
}

Updates::Updates(bool reader)
    : settings(QFileInfo(configPath()).dir().filePath("updates.ini"), QSettings::IniFormat) {
    reload();
    // The reader and settings window share state without restarting either one.
    watcher.addPath(QFileInfo(settings.fileName()).absolutePath());
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, &Updates::reload);
    connect(&watcher, &QFileSystemWatcher::fileChanged, this, &Updates::reload);
    if (reader) {
        auto timer = new QTimer(this);
        timer->setTimerType(Qt::VeryCoarseTimer);
        connect(timer, &QTimer::timeout, this, &Updates::due);
        timer->start(60 * 60 * 1000);
        QTimer::singleShot(30000, this, &Updates::due);
    }
}
QString Updates::version() const {
    return GLIM_VERSION;
}
void Updates::reload() {
    settings.sync();
    if (QFileInfo::exists(settings.fileName()) && !watcher.files().contains(settings.fileName()))
        watcher.addPath(settings.fileName());
    const auto automatic = settings.value("automatic").toString();
    enabled = automatic == "true" || automatic == "1";
    if (!enabled && background && request)
        request->abort();
    latest = {settings.value("latest").toString(), settings.value("asset").toString()};
    if (!latest.asset.isEmpty() && (!valid(latest.version) || latest.asset != package(latest.version)))
        latest.asset.clear();
    if (settings.status() != QSettings::NoError)
        message = "Could not save update settings.";
    emit changed();
}
QString Updates::available() const {
    return latest.newerThan(version()) ? latest.version : QString();
}
bool Updates::reminder() const {
    return enabled && !available().isEmpty() &&
           settings.value("dismissed").toString() != latest.version;
}
QString Updates::status() const {
    if (checking())
        return "Checking GitHub…";
    if (!message.isEmpty())
        return message;
    if (!available().isEmpty()) {
        if (latest.asset.isEmpty())
            return "View the release on GitHub. For a managed install, use your package manager.";
        return "Download the update in your browser. Quit Glim before installing.";
    }
    if (valid(latest.version) && recent(settings.value("checked"), day))
        return "Glim is up to date.";
    return "Check GitHub for a newer stable release.";
}
void Updates::setAutomatic(bool on) {
    settings.setValue("automatic", on);
    reload();
    if (on)
        due();
}
void Updates::dismiss() {
    settings.setValue("dismissed", available());
    reload();
}
void Updates::due() {
    if (!enabled || checking())
        return;
    // The reader can retry an interrupted check on its next hourly tick.
    if (!recent(settings.value("checked"), day) && !recent(settings.value("attempt"), 15 * 60))
        fetch(true);
}
void Updates::check() {
    if (!checking())
        fetch(false);
}
void Updates::fetch(bool scheduled) {
    background = scheduled;
    settings.setValue("attempt", QDateTime::currentSecsSinceEpoch());
    settings.sync();
    auto http = new QNetworkAccessManager(this);
    QNetworkRequest query(QUrl("https://api.github.com/repos/clover1417/glim/releases/latest"));
    query.setRawHeader("User-Agent", "Glim/" + version().toLatin1());
    query.setRawHeader("Accept", "application/vnd.github+json");
    query.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request = http->get(query);
    constexpr int limit = 512 * 1024;
    request->setReadBufferSize(limit + 1);
    connect(request, &QNetworkReply::readyRead, request, [reply = request] {
        if (reply->bytesAvailable() > limit)
            reply->abort();
    });
    QTimer::singleShot(15000, request, &QNetworkReply::abort);
    connect(request, &QNetworkReply::finished, this, [this, http] {
        auto reply = request;
        request = nullptr;
        http->deleteLater();
        if (background && !enabled) {
            emit changed();
            return;
        }
        std::optional<Release> result;
        if (reply->error() == QNetworkReply::NoError &&
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
            reply->bytesAvailable() <= limit)
            result = Release::read(QJsonDocument::fromJson(reply->readAll()).object());
        message.clear();
        if (result) {
            settings.setValue("checked", QDateTime::currentSecsSinceEpoch());
            settings.setValue("latest", result->version);
            settings.setValue("asset", result->asset);
        } else
            message = "Could not check for updates. Try again.";
        reload();
    });
    emit changed();
}
void Updates::update() {
    if (available().isEmpty())
        return;
    if (!QDesktopServices::openUrl(latest.url())) {
        message = "Could not open your browser. Try again.";
        emit changed();
    }
}
} // namespace glim
