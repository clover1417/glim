#pragma once
#include <QImage>
#include <QString>
#include <memory>
namespace glim {
// Copies windows and screens through the capture protocol that Wayland desktops share.
// Safe to call from any thread.
class WaylandCapture {
    struct Connection;
    std::unique_ptr<Connection> c;

  public:
    WaylandCapture();
    ~WaylandCapture();
    bool windows() const;
    // The identifier is the one from ext-foreign-toplevel-list-v1.
    QImage window(const QString& identifier, QString& error) const;
    // A whole screen, or a part of it, measured like a screen of this size.
    QImage output(const QString& name, QString& error, QRect part = {}, QSize whole = {}) const;
};
} // namespace glim
