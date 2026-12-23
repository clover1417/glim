#pragma once
#include <KStatusNotifierItem>
class QAction;
namespace glim {
class Engine;
class Tray {
    KStatusNotifierItem item;
    QAction* pause;
    Engine& reader;

  public:
    explicit Tray(Engine& engine);
    void sync();
    void tell(const QString& message);
};
} // namespace glim
