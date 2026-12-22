#include "tray.h"
#include "engine.h"
#include <QApplication>
#include <QMenu>
#include <QPalette>
#include <QProcess>
#include <QStyleHints>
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
    menu->addAction(QIcon::fromTheme("configure"), "Glim settings", &item, open);
    pause = menu->addAction("Pause lookup", &item, toggle);
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme("application-exit"), "Quit Glim", qApp, &QApplication::quit);
    item.setContextMenu(menu);
    QObject::connect(&item, &KStatusNotifierItem::activateRequested, &item, open);
    QObject::connect(&item, &KStatusNotifierItem::secondaryActivateRequested, &item, toggle);
    QObject::connect(
        QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &item, [this] { sync(); },
        Qt::QueuedConnection);
    sync();
}
void Tray::sync() {
    bool on = reader.status()["enabled"].toBool();
    pause->setText(on ? "Pause lookup" : "Resume lookup");
    pause->setIcon(QIcon::fromTheme(on ? "media-playback-pause" : "media-playback-start"));
    auto brand =
        QIcon(QApplication::palette().window().color().lightness() < 140 ? ":/assets/glim-tray.svg"
                                                                         : ":/assets/glim.svg");
    auto icon = on ? brand : QIcon::fromTheme("media-playback-pause", brand);
    item.setIconByPixmap(icon);
    item.setToolTip(icon, "Glim", on ? "English to Vietnamese" : "Lookup paused");
}
} // namespace glim
