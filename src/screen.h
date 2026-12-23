#pragma once
#include "config.h"
#include "surface.h"
#include <QImage>
#include <functional>
#include <memory>
namespace glim {
struct Target {
    quint32 id = 0;
    QString name;
    bool silver = false;
    QSize size;
    Profile keys;
    bool wayland = false;
    bool game = false;
    Surface surface{};
};
enum class Shot { NoneRequested, Screen, Region };
struct Pointer {
    QPoint pos;
    bool held = false, toggle = false;
    QPoint global;
    Shot shot = Shot::NoneRequested;
    bool waiting = false; // The keys are down but the pointer is not known yet.
};
// Copies part of a window. Safe to call from any thread.
using Camera = std::function<QImage(QRect)>;
class Screen {
    struct Connection;
    std::unique_ptr<Connection> x;
    Target focused(const Config& cfg, quint32 id, const QString& name);
    Target resolve(const Config& cfg);

  public:
    QString warning;
    QStringList nativeApps;
    bool plasma = false;
    std::function<void()> changed; // Keys, focus or pointer changed.
    Screen();
    ~Screen();
    Target active(const Config& cfg);
    QStringList apps() const;
    Pointer poll(const Target& target);
    Camera camera(const Target& target) const;
    // Whether changes are announced, so nothing has to be polled while idle.
    bool eventful() const;
    void arm(const Target& target);
    QImage screenshot(QPoint anchor, QString& error);
    void release();
    void rebind();
    void suspend();
};
} // namespace glim
