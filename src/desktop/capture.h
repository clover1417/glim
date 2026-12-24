#pragma once
#include <QImage>
#include <QMutex>
#include <QString>
#include <QTransform>
#include <memory>
namespace glim {
// Sets the content of a turned screen upright. The number is the one of wl_output.
QTransform upright(uint32_t transform);
// Copies windows and screens through the capture protocol that Wayland desktops share.
// Safe to call from any thread.
class WaylandCapture {
    struct Connection;
    mutable QMutex mutex;
    mutable std::unique_ptr<Connection> c;
    // The desktop can have closed the last connection.
    void connect() const;

  public:
    WaylandCapture();
    ~WaylandCapture();
    // Both copy a part, measured like a window or screen of the size after it. The identifier is
    // the one from ext-foreign-toplevel-list-v1.
    QImage window(const QString& identifier, QString& error, QRect part, QSize whole) const;
    // Without a part this is the whole screen with the pointer.
    QImage output(const QString& name, QString& error, QRect part = {}, QSize whole = {}) const;
};
} // namespace glim
