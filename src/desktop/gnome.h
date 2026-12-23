#pragma once
#include "desktop.h"
namespace glim {
// GNOME answers questions about its windows only from inside, so Glim brings an extension along.
class Gnome final : public Desktop {
    Q_OBJECT
    bool ready = false;
    QPoint place;
    void connectShell();
    bool grab(Chord chord, const QString& keys) override;
    void drop(Chord chord) override;
    void watch(bool on) override;
    Capture capture(const Window& window) const override;

  private slots:
    void greeted();
    void keys(int held, int x, int y);
    void windows(const QString& text);
    void pressed(const QString& name, bool down);

  public:
    explicit Gnome(std::function<void()> changed);
    ~Gnome() override;
    static bool running();
    // Copies the extension into the home folder and switches it on for the next login.
    static bool install();
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
    QImage screenshot(const QString& output, QString& error) const override;
};
} // namespace glim
