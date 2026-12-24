#pragma once
#include "overlay.h"
#include <QKeySequence>
#include <QTimer>
namespace glim {
// Desktops that only offer the interfaces which Wayland desktops share. labwc tells every program
// about the modifier keys, and COSMIC tells X11 programs if its settings allow that.
class Shared final : public Overlay {
    struct Connection;
    class Keys;
    const bool cosmic;
    std::unique_ptr<Connection> link;
    std::unique_ptr<Keys> keys;
    QTimer settle, grace;
    uint heard = 0; // The modifier keys as the desktop told them last.
    std::array<QKeySequence, Chords> strokes;
    void survey() override;
    void hold(uint mask);
    void obey();
    void typed() override;
    void pressed(QKeyCombination stroke, bool down) override;
    void watch(bool on) override;
    bool grab(Chord chord, const QString& shortcut) override;
    void drop(Chord chord) override;

  public:
    // What the desktop tells about a window. Only COSMIC knows the place.
    struct Toplevel {
        QString id, name, title;
        QStringList outputs{};
        QRect place{};
        bool focused = false, shown = true;
        quint64 used = 0; // When it had the focus, compared with the others.
    };
    struct Monitor {
        QString name;
        QRect area;
        double scale = 1;
    };
    Shared(bool cosmic, std::function<void()> changed);
    ~Shared() override;
    // Whether this session is one of these desktops.
    static bool running();
    // Whether COSMIC lets X11 programs hear the modifier keys, according to its settings.
    static bool allows(const QByteArray& setting);
    // Collects the windows on screen, the one used last at the end. Those without a known place
    // are read as one, because nobody tells which of them is under the pointer.
    static QVector<Window> visible(QVector<Toplevel> windows, const QVector<Monitor>& monitors);
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
};
} // namespace glim
