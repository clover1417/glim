#pragma once
#include "capture.h"
#include "desktop.h"
#include <QJsonArray>
#include <QLocalSocket>
#include <QTimer>
namespace glim {
class Hyprland final : public Desktop {
    QString folder;
    QLocalSocket events;
    QTimer pace, settle;
    std::shared_ptr<WaylandCapture> pixels;
    QVector<Window> stack; // The windows on screen, the topmost last.
    bool running = false;
    QByteArray ask(const QByteArray& request) const;
    bool install();
    void hear(const QByteArray& event);
    void survey();
    void look();
    bool grab(Chord chord, const QString& keys) override;
    void drop(Chord chord) override;
    void watch(bool on) override;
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
