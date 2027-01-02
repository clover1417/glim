#include "startup.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#ifdef Q_OS_LINUX
#include <QSaveFile>
#include <QStandardPaths>
#endif

namespace glim {
#ifdef Q_OS_WIN
static const QString run = R"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run)";
static QString command() {
    const auto launcher = QCoreApplication::applicationDirPath() + "/glimw.exe";
    return '"' + QDir::toNativeSeparators(launcher) + "\" serve";
}
Startup startupState() {
    const auto value = QSettings(run, QSettings::NativeFormat).value("Glim").toString();
    return value.compare(command(), Qt::CaseInsensitive) == 0 ? Startup::On : Startup::Off;
}
QString setStartAtLogin(bool enabled) {
    QSettings entries(run, QSettings::NativeFormat);
    const auto old = entries.value("Glim").toString();
    if (!old.isEmpty() && old.compare(command(), Qt::CaseInsensitive) != 0) {
        if (!enabled)
            return {};
        if (!old.endsWith("\\glimw.exe\" serve", Qt::CaseInsensitive))
            return "Another program owns the Glim startup entry.";
    }
    if (enabled) {
        const auto launcher = QCoreApplication::applicationDirPath() + "/glimw.exe";
        if (!QFileInfo(launcher).isFile())
            return "Glim's background launcher is missing.";
        if (command().size() > 260)
            return "The path to Glim is too long for Windows startup.";
        entries.setValue("Glim", command());
    } else {
        entries.remove("Glim");
    }
    entries.sync();
    if (entries.status() != QSettings::NoError || (startupState() == Startup::On) != enabled)
        return "Windows could not update Glim's startup entry.";
    return {};
}
#elif defined(Q_OS_LINUX)
static QString configFile(const QString& name) {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + '/' + name;
}
static QString entry() {
    return configFile("autostart/glim.desktop");
}
static QByteArray executable() {
    auto path = QCoreApplication::applicationFilePath();
    // Exec quoting is interpreted after desktop entry string escapes.
    path.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace('`', "\\`");
    path.replace("\\", "\\\\").replace("%", "%%");
    return ("Exec=\"" + path + "\" serve").toUtf8();
}
static QByteArray registeredCommand() {
    QFile file(entry());
    if (file.open(QIODevice::ReadOnly))
        while (!file.atEnd()) {
            const auto line = file.readLine().trimmed();
            if (line.startsWith("Exec="))
                return line;
        }
    return {};
}
Startup startupState() {
    if (registeredCommand() != executable())
        return Startup::Off;
    QSettings file(entry(), QSettings::IniFormat);
    file.beginGroup("Desktop Entry");
    return file.value("Hidden").toBool() || !file.value("X-GNOME-Autostart-enabled", true).toBool()
               ? Startup::Off
               : Startup::On;
}
static QString writeFile(const QString& path, const QByteArray& data) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return "Could not create the startup folder.";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return file.errorString();
    return {};
}
static QString removeFile(const QString& path) {
    QFile file(path);
    if (file.exists() && !file.remove())
        return file.errorString();
    return {};
}
QString setStartAtLogin(bool enabled) {
    // Hyprland's session target does not pull in xdg-desktop-autostart.target.
    // Request only Glim's generated unit, using the very same desktop entry.
    const auto hook = configFile("systemd/user/hyprland-session.target.d/glim.conf");
    const auto previous = registeredCommand();
    if (QFileInfo(entry()).isSymLink() || QFileInfo(hook).isSymLink())
        return "The Glim startup entry is managed outside Glim.";
    if (QFileInfo::exists(entry()) && previous != executable()) {
        if (!enabled)
            return {};
        QFile file(entry());
        if (!file.open(QIODevice::ReadOnly) || !file.readAll().contains("\nX-Glim-Reader=true\n"))
            return "Another program owns the Glim startup entry.";
    }
    const QByteArray wants = "[Unit]\nWants=app-glim@autostart.service\n";
    QFile existing(hook);
    if (existing.exists() && (!existing.open(QIODevice::ReadOnly) || existing.readAll() != wants))
        return "The Hyprland startup entry is managed outside Glim.";
    existing.close();
    if (!enabled) {
        if (auto error = removeFile(entry()); !error.isEmpty())
            return error;
        return removeFile(hook);
    }
    auto path = QCoreApplication::applicationFilePath();
    if (path.contains('\n') || path.contains('\r'))
        return "The path to Glim contains a line break.";
    const auto data = "[Desktop Entry]\nType=Application\nName=Glim\n" + executable() +
                      "\nTerminal=false\nX-Glim-Reader=true\n";
    if (QFileInfo::exists("/usr/lib/systemd/user/hyprland-session.target") &&
        QFileInfo::exists("/usr/lib/systemd/user-generators/systemd-xdg-autostart-generator")) {
        auto error = writeFile(hook, wants);
        if (!error.isEmpty())
            return error;
    }
    auto error = writeFile(entry(), data);
    if (!error.isEmpty() && !QFileInfo::exists(entry()))
        removeFile(hook);
    return error;
}
#endif
} // namespace glim
