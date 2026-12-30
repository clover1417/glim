#pragma once
#include "capture.h"
#include "desktop.h"
#include "events.h"
#include <QJsonArray>
#include <QTimer>
namespace glim {
class Hyprland final : public Desktop {
    QString folder;
    Events events;
    QTimer pace, settle;
    std::shared_ptr<WaylandCapture> pixels;
    bool running = false;
    QByteArray front;
    QByteArray request(const QByteArray& text) const;
    void install();
    void hear(const QByteArray& event);
    void survey();
    void ask();
    bool grab(Chord chord, const QString& keys) override;
    void drop(Chord chord) override;
    void watch(bool on) override;
    bool supportsIdlePointer() const override {
        return true;
    }
    Capture capture(const Window& window) const override;

  public:
    explicit Hyprland(std::function<void()> changed);
    ~Hyprland() override;
    // Orders the windows the user can see by what covers what.
    static QVector<Window> visible(const QJsonArray& clients, const QJsonArray& monitors);
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
    QImage screenshot(const QString& output, QString& error) const override;
};
} // namespace glim
