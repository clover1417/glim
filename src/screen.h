#pragma once
#include "config.h"
#include "surface.h"
#include <QImage>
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
};
class Screen {
    struct Connection;
    std::unique_ptr<Connection> x;
    Target resolve(const Config& cfg);

  public:
    QString warning;
    QStringList nativeApps;
    bool plasma = false;
    Screen();
    ~Screen();
    Target active(const Config& cfg);
    QStringList apps() const;
    Pointer poll(const Target& target);
    QImage capture(quint32 id, QRect region);
    void arm(const Target& target);
    QImage screenshot(QPoint anchor, QString& error);
    void release();
    void suspend();
};
} // namespace glim
