#pragma once
#include "screen.h"
#include <QAction>
#include <QDBusContext>
#include <QObject>
namespace glim {
class Plasma : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.glim.Reader")
    struct State;
    std::unique_ptr<State> d;
    bool trusted() const;
    bool script(QString name, bool start);
    bool bind(QAction& action, const QString& shortcut, bool optional = false);
    void track(bool active);
    void syncPointer();
    bool pressing(const Config& config) const;
    void follow(const Config& config);
    void release();

  public:
    explicit Plasma(std::function<void()> changed);
    ~Plasma() override;
    bool available() const;
    // The window under the pointer while the keys are down, otherwise the focused one. A focused
    // X11 window is left to the caller, which reads it without KWin.
    Target target(const Config& config, bool foreign);
    // The keys are down, but KWin has not told yet which window they are for.
    bool seeking() const;
    // The keys were last used on a window without the focus.
    bool elsewhere() const;
    void suspend();
    bool modifiersDown(const QString& hold) const;
    Pointer pollNative(const Target& app);
    void details(const Target* app);
    void reportProfile(const Target& app);
    void reports(const Target* app);
    Shot takeShot();
    static QImage screenshot(QString& error);
    Camera camera() const;
    bool reportsKeys() const;
    QString trouble() const;
    QStringList apps;
    QString issue;
  public slots:
    void Focus(const QString& json);
    void Point(const QString& json);
};
} // namespace glim
