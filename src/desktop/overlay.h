#pragma once
#include "capture.h"
#include "desktop.h"
#include <QMutex>
#include <QTimer>
#include <QWidget>
namespace glim {
// Sway and niri do not tell where the pointer is, and their picture of a window is the screen.
// A clear surface over the screen learns the first while the keys are down.
class Overlay : public Desktop {
    class Sheet;
    struct Shade {
        QMutex mutex;
        QRect area;
        QImage behind;
    };
    std::shared_ptr<WaylandCapture> pixels = std::make_shared<WaylandCapture>();
    std::shared_ptr<Shade> shade = std::make_shared<Shade>();
    std::vector<std::unique_ptr<Sheet>> sheets;
    Sheet* current = nullptr;
    QTimer patience, pace;
    void enter(Sheet* sheet, QPoint position);
    void lend();
    void check();
    std::function<QImage(QRect, QString&)> picture() const;

  protected:
    explicit Overlay(std::function<void()> changed);
    // Finds the windows and where they are.
    virtual void survey() = 0;
    // Another key was pressed while the surface had the keyboard.
    virtual void typed() {}
    // Any key but a modifier while the surface has the keyboard.
    virtual void pressed(QKeyCombination, bool down) {
        if (down)
            typed();
    }
    // Orders the windows from the lowest to the topmost, as far as the desktop tells the order.
    void place(QVector<Window> windows, bool ordered = true);
    // Sends the keys to the clear surface instead of the application, which then sees for itself
    // when they are let go.
    void takeKeyboard(int after);
    bool wantsKeyboard() const;
    bool hasKeyboard() const;
    bool knowsPointer() const;
    void watch(bool on) override;
    Capture capture(const Window& window) const override;

  public:
    ~Overlay() override;
    void cover(QRect card) override;
    QImage screenshot(const QString& output, QString& error) const override;
};
} // namespace glim
