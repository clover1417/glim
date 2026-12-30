#pragma once
#include "desktop/desktop.h"
namespace glim {
class X11;
// The one place that knows whether a window is read through the desktop or through X11.
class Screen {
#ifdef Q_OS_LINUX
    std::unique_ptr<X11> x;
#endif
    std::unique_ptr<Desktop> desktop;
    bool opened = false;
    Desktop* running() const;
    Target resolve(const Config& cfg);

  public:
    QString warning;
    std::function<void()> changed; // Keys, focus or pointer changed.
    Screen();
    ~Screen();
    Target active(const Config& cfg);
    QStringList apps() const;
    // How the windows are read.
    QString source(const Target& target) const;
    bool native() const;
    Pointer poll(const Target& target);
    Camera camera(const Target& target) const;
    // Whether changes are announced, so nothing has to be polled while idle.
    bool eventful() const;
    void arm(const Target& target);
    QImage screenshot(QPoint anchor, QString& error);
    // The card opens here, or closes.
    void cover(QRect card);
    void release();
    void rebind();
    void suspend();
};
} // namespace glim
