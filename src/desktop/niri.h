#pragma once
#include "events.h"
#include "overlay.h"
#include <QJsonArray>
#include <QTimer>
namespace glim {
class Niri final : public Overlay {
    Q_OBJECT
    struct Stroke {
        uint symbol = 0, modifiers = 0;
    };
    Events events{qEnvironmentVariable("NIRI_SOCKET")};
    QTimer settle;
    std::array<Stroke, Chords> strokes;
    bool running = false, keyboard = false;
    QJsonValue request(const QByteArray& name) const;
    void hear(const QByteArray& event);
    void survey() override;
    bool claim() const;
    bool grab(Chord chord, const QString& keys) override;
    void drop(Chord chord) override;

  private slots:
    void key(bool released, uint state, uint symbol, uint letter, ushort code);

  public:
    explicit Niri(std::function<void()> changed);
    ~Niri() override;
    // Collects the windows on screen, the topmost last. A tiled window has no known place in
    // most versions of niri. The windows of such a workspace are then read as one.
    static QVector<Window> visible(const QJsonArray& windows, const QJsonArray& workspaces,
                                   const QJsonObject& outputs);
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
};
} // namespace glim
