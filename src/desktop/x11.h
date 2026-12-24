#pragma once
#include "desktop.h"
namespace glim {
// Windows of an X11 session, or those that run through XWayland.
class X11 {
    struct Connection;
    std::unique_ptr<Connection> x;
    std::optional<Target> describe(quint32 id, const Config& cfg);

  public:
    X11();
    ~X11();
    QStringList apps() const;
    // The window with the keyboard. Nothing if that is not an X11 window, an empty target if it
    // must not be read.
    std::optional<Target> focused(const Config& cfg);
    // The window under the pointer while keys are down, and otherwise the one with the keyboard.
    std::optional<Target> pointed(const Config& cfg);
    // A desktop beside X11 knows keys and windows that XWayland does not see.
    Pointer poll(const Target& target, Desktop* desktop);
    Camera camera(quint32 id) const;
    void arm(const Target& target, Desktop* desktop);
    void release();
};
} // namespace glim
