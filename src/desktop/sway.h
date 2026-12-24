#pragma once
#include "events.h"
#include "overlay.h"
#include <QTimer>
namespace glim {
class Sway final : public Overlay {
    Events events{qEnvironmentVariable("SWAYSOCK")};
    QTimer settle, patience, pace, nudge;
    QStringList keys, listened; // The modifiers Glim hears about, and their shortcuts.
    std::array<QString, Chords> taken;
    QSet<QString> releases;
    QByteArray buffer;
    bool running = false;
    QByteArray request(quint32 type, const QByteArray& text = {}) const;
    bool run(const QString& command) const;
    void hear(quint32 type, const QByteArray& text);
    bool bind(const QString& combination);
    void unbind(const QString& combination) const;
    void listen(const QString& chord);
    void forget();
    void check();
    void survey() override;
    void typed() override;
    void watch(bool on) override;
    bool grab(Chord chord, const QString& keys) override;
    void drop(Chord chord) override;

  public:
    explicit Sway(std::function<void()> changed);
    ~Sway() override;
    // Collects the windows on screen, the topmost last.
    static QVector<Window> visible(const QJsonObject& tree);
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
};
} // namespace glim
