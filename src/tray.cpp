#include "tray.h"
#include "engine.h"
#include "updates.h"
#include <QApplication>
#include <QMenu>
#include <QProcess>
namespace glim {
Tray::Tray(Engine& engine) : reader(engine) {
#ifdef Q_OS_LINUX
    item.setTitle("Glim");
    item.setCategory(KStatusNotifierItem::ApplicationStatus);
    item.setStandardActionsEnabled(false);
    item.setStatus(KStatusNotifierItem::Active);
    auto* menu = new QMenu;
#else
    auto* menu = &actions;
#endif
    auto open = [] {
        QProcess settings;
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("QT_QPA_PLATFORM");
        settings.setProcessEnvironment(env);
        settings.setProgram(QCoreApplication::applicationFilePath());
        settings.setArguments({"gui"});
        settings.startDetached();
    };
    auto toggle = [this] {
        if (auto error = setEnabled(!reader.status()["enabled"].toBool()); !error.isEmpty())
            tell(error);
    };
    auto settings = menu->addAction(QIcon::fromTheme("configure"), "Settings", &item, open);
    auto updates = new Updates(true);
    updates->setParent(&item);
    auto remind = [updates, settings] {
        settings->setText(updates->reminder() ? "Settings (Glim " + updates->available() + " available)"
                                              : "Settings");
    };
    QObject::connect(updates, &Updates::changed, settings, remind);
    remind();
    pause = menu->addAction("Pause lookup", &item, toggle);
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme("application-exit"), "Quit", qApp, &QApplication::quit);
    item.setContextMenu(menu);
#ifdef Q_OS_LINUX
    QObject::connect(&item, &KStatusNotifierItem::activateRequested, &item, open);
    QObject::connect(&item, &KStatusNotifierItem::secondaryActivateRequested, &item, toggle);
#else
    QObject::connect(&item, &QSystemTrayIcon::activated, &item, [open, toggle](auto action) {
        if (action == QSystemTrayIcon::Trigger)
            open();
        if (action == QSystemTrayIcon::MiddleClick)
            toggle();
    });
#endif
    sync();
#ifndef Q_OS_LINUX
    item.show();
#endif
}
QString Tray::setEnabled(bool on) {
    if (on) {
        if (auto error = reader.reload(); !error.isEmpty())
            return error;
    }
    reader.setEnabled(on);
    sync();
    return {};
}
void Tray::tell(const QString& message) {
#ifdef Q_OS_LINUX
    item.showMessage("Glim", message, "glim", 15000);
#else
    item.showMessage("Glim", message, QSystemTrayIcon::Information, 15000);
#endif
}
void Tray::sync() {
    bool on = reader.status()["enabled"].toBool();
    pause->setText(on ? "Pause lookup" : "Resume lookup");
    pause->setIcon(QIcon::fromTheme(on ? "media-playback-pause" : "media-playback-start"));
    const QIcon icon(on ? ":/assets/glim.svg" : ":/assets/glim-paused.svg");
#ifdef Q_OS_LINUX
    // Qt panels that were already running can't find a newly installed icon by name.
    QIcon drawn;
    for (int size : {16, 22, 24, 32, 44, 48, 64})
        drawn.addPixmap(icon.pixmap(QSize(size, size), 1.0));
    item.setIconByPixmap(drawn);
    item.setToolTip(drawn, "Glim", on ? "Lookup is on" : "Lookup is paused");
#else
    item.setIcon(icon);
    item.setToolTip(on ? "Glim: lookup is on" : "Glim: lookup is paused");
#endif
}
} // namespace glim
