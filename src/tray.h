#pragma once
#include <QtGlobal>
#ifdef Q_OS_LINUX
#include <KStatusNotifierItem>
#else
#include <QMenu>
#include <QSystemTrayIcon>
#endif
class QAction;
namespace glim {
class Engine;
class Tray {
#ifdef Q_OS_LINUX
    KStatusNotifierItem item;
#else
    QMenu actions;
    QSystemTrayIcon item;
#endif
    QAction* pause;
    Engine& reader;

  public:
    explicit Tray(Engine& engine);
    void sync();
    QString setEnabled(bool on);
    void tell(const QString& message);
};
} // namespace glim
