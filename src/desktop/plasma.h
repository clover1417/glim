#pragma once
#include "desktop.h"
#include <QDBusContext>
namespace glim {
class Plasma final : public Desktop, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.glim.Reader")
    struct State;
    std::unique_ptr<State> d;
    bool trusted() const;
    bool script(QString name, bool start);
    bool grab(Chord chord, const QString& keys) override;
    bool supportsRegion() const override {
        return true;
    }
    void drop(Chord chord) override;
    void watch(bool on) override;
    bool supportsIdlePointer() const override {
        return true;
    }
    Capture capture(const Window& window) const override;

  public:
    explicit Plasma(std::function<void()> changed);
    ~Plasma() override;
    static bool running();
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
    // XWayland windows are read through X11, which a game does not notice.
    bool complete() const override {
        return false;
    }
    QImage screenshot(const QString& output, QString& error) const override;
  public slots:
    void Focus(const QString& json);
    void Point(const QString& json);
};
} // namespace glim
