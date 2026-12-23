#include "tray.h"
#include "engine.h"
#include <QApplication>
#include <QMenu>
#include <QProcess>
namespace glim {
Tray::Tray(Engine& engine) : reader(engine) {
    item.setTitle("Glim");
    item.setCategory(KStatusNotifierItem::ApplicationStatus);
    item.setStandardActionsEnabled(false);
    item.setStatus(KStatusNotifierItem::Active);
    auto* menu = new QMenu;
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
        reader.setEnabled(!reader.status()["enabled"].toBool());
        sync();
    };
    menu->addAction(QIcon::fromTheme("configure"), "Settings", &item, open);
    pause = menu->addAction("Pause lookup", &item, toggle);
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme("application-exit"), "Quit", qApp, &QApplication::quit);
    item.setContextMenu(menu);
    QObject::connect(&item, &KStatusNotifierItem::activateRequested, &item, open);
    QObject::connect(&item, &KStatusNotifierItem::secondaryActivateRequested, &item, toggle);
    sync();
}
void Tray::tell(const QString& message) {
    item.showMessage("Glim", message, "glim", 15000);
}
void Tray::sync() {
    bool on = reader.status()["enabled"].toBool();
    pause->setText(on ? "Pause lookup" : "Resume lookup");
    pause->setIcon(QIcon::fromTheme(on ? "media-playback-pause" : "media-playback-start"));
#ifdef Q_OS_WIN
    const QIcon icon(":/assets/glim.svg");
    item.setIconByPixmap(on ? icon : QIcon(icon.pixmap(64, QIcon::Disabled)));
#else
    item.setIconByName(on ? "glim-symbolic" : "media-playback-pause-symbolic");
#endif
    item.setToolTip("glim", "Glim", on ? "Lookup is on" : "Lookup is paused");
}
} // namespace glim
