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

  public:
    Plasma();
    ~Plasma() override;
    bool available() const;
    Target target(const Config& config);
    void suspend();
    bool modifiersDown(const QString& hold) const;
    Pointer pollNative(const Target& app);
    void details(const Target* app);
    void reportProfile(const Target& app);
    void reports(const Target* app);
    Shot takeShot();
    static QImage screenshot(QString& error);
    QImage capture(QRect region);
    QStringList apps;
    QString issue;
  public slots:
    void Focus(const QString& json);
    void Position(const QString& id, const QString& x, const QString& y);
};
} // namespace glim
