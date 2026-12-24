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
    // The identifier is the one from ext-foreign-toplevel-list-v1.
    QImage window(const QString& identifier, QString& error) const;
    // A whole screen, or a part of it, measured like a screen of this size.
    QImage output(const QString& name, QString& error, QRect part = {}, QSize whole = {}) const;
};
} // namespace glim
