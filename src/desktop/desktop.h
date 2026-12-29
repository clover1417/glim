#pragma once
#include "config.h"
#include "surface.h"
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QVector>
#include <array>
#include <functional>
#include <memory>
#include <optional>
class QScreen;
class QWidget;
namespace glim {
// How long a picture of the whole screen may take, in milliseconds. A person asked for it with a key,
// so a busy computer gets the time it needs.
constexpr int screenshotLimit = 3000;
struct Target {
    quint32 id = 0;
    QString name;
    QSize size;
    Profile keys;
    bool native = false;
    bool game = false;
    Surface surface{};
};
enum class Shot { NoneRequested, Screen, Region };
struct Pointer {
    QPoint pos;
    bool held = false, toggle = false;
    QPoint global;
    Shot shot = Shot::NoneRequested;
    bool waiting = false; // The keys are down but the pointer is not known yet.
    bool known = false;
};
// Copies part of a window. Safe to call from any thread, also after the desktop is gone.
using Camera = std::function<QImage(QRect)>;
using Capture = std::function<QImage(QRect, QString& error)>;
struct Window {
    QString id, name;
    QRect rect;
    Surface surface;
    QVector<QRect> covers; // Where other windows hide this one, measured from its corner.
    QStringList others{};  // Apps that can be here as well, if the desktop does not tell exactly.
    bool operator==(const Window&) const = default;
};
// Text of a window on top does not belong to the one under the pointer. It gives way to the
// commonest colour around it, so that it reads as empty space.
void hide(const QVector<QRect>& covers, QRect region, QImage& image);

// Decides which window is read and when. Each desktop only tells what it sees and takes shortcuts.
class Desktop : public QObject {
  public:
    enum Chord { Hold, Expand, Copy, Print, Region, Chords };

  private:
    std::array<QString, Chords> bound;
    QString hold, reportChord, profileChord, copyError, issue;
    quint32 reportTarget = 0, serial = 0x80000000u;
    Shot pending = Shot::NoneRequested;
    QElapsedTimer positionWait, retryCopy;
    std::shared_ptr<QString> captureError = std::make_shared<QString>();
    QPoint pointer;
    Window focused, pointed, window; // Keyboard, pointer, and active lookup target.
    int patience = 0;
    bool tracking = false, held = false, positioned = false, toggle = false, lost = false;
    bool idlePointer = false, unsupportedPrefetch = false;
    bool bind(Chord chord, const QString& keys, bool optional = false);
    void unbind(Chord chord);
    void track(bool active);
    void selectWindow(const Window& next);
    bool pressing(const Config& config) const;
    void follow(const Config& config);
    void release();

  protected:
    std::function<void()> changed;
    Qt::KeyboardModifiers modifiers;
    QVector<Window> stack; // The windows on screen, the topmost last.
    QRect area;            // The whole desktop, in the units of its windows.
    enum Key { Alt = 1, Control = 2, Shift = 4, Meta = 8 };
    // Orders the windows from the lowest to the topmost. On some desktops the picture of a window
    // is the screen, so that others can be in front of it.
    void arrange(QVector<Window> windows, bool shared = false);
    void look(int keys, QPoint position);
    void find(QPoint position);
    // How long the keys have to be down before the card opens.
    int delay() const {
        return patience;
    }
    void focus(Window next);
    void point(QPoint position, std::optional<Window> under);
    void fired(Chord chord, bool down);
    void fail(const QString& problem);
    void close();
    bool looking() const {
        return tracking;
    }
    const Window& keyboardWindow() const {
        return focused;
    }
    virtual bool grab(Chord chord, const QString& keys) = 0;
    virtual bool supportsRegion() const {
        return false;
    }
    // Only backends that can follow the pointer without redirecting input.
    virtual bool supportsIdlePointer() const {
        return false;
    }
    int pointerInterval() const {
        return idlePointer ? 50 : 8;
    }
    virtual void drop(Chord chord) = 0;
    // Tell where the pointer is until this is called again.
    virtual void watch(bool on) = 0;
    virtual Capture capture(const Window& window) const = 0;
    // Where a point of the desktop is for the card.
    virtual QPoint logical(QPoint position) const;

  public:
    explicit Desktop(std::function<void()> changed);
    // The desktop of this session, if there is one that Glim can ask.
    static std::unique_ptr<Desktop> open(std::function<void()> changed);
    // Whether the card is part of the desktop instead of an X11 window.
    static bool layered();
    // Places the card if a window cannot do that itself.
    static bool lay(QWidget& card, QScreen* screen, QPoint corner);
    virtual QString name() const = 0;
    virtual bool available() const = 0;
    // Whether modifier keys are announced.
    virtual bool reportsKeys() const = 0;
    // Whether X11 windows are described as well.
    virtual bool complete() const {
        return true;
    }
    virtual QImage screenshot(const QString& output, QString& error) const = 0;
    // The card is about to open here, or closes.
    virtual void cover(QRect) {}
    // The window under the pointer while the keys are down, otherwise the focused one. A focused
    // window that is foreign is left to the caller, which reads it through X11.
    Target target(const Config& config, bool foreign);
    // The keys are down, but it is not known yet which window they are for.
    bool seeking() const;
    // The keys were last used on a window without the focus.
    bool elsewhere() const;
    void suspend();
    void disconnected();
    bool modifiersDown(const QString& hold) const;
    Pointer poll(const Target& app);
    void details(const Target* app);
    void reportProfile(const Target& app);
    void reports(const Target* app);
    Shot takeShot();
    Camera camera() const;
    QString trouble() const;
    QStringList apps;
};
} // namespace glim
