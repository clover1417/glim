#pragma once
#include <QString>
#include <X11/keysym.h>
namespace glim {
// The number that X11 and Wayland use for a key of the settings.
inline uint keysym(const QString& key) {
    return key == "Print"    ? XK_Print
           : key == "Space"  ? XK_space
           : key.size() == 1 ? key.toLower().front().unicode()
                             : XK_F1 + key.mid(1).toInt() - 1;
}
// The modifier keys as the keyboard maps of X11 and Wayland number them.
enum Mask : uint {
    ShiftMask = 1,
    LockMask = 2,
    ControlMask = 4,
    AltMask = 8,
    NumMask = 16,
    MetaMask = 64
};
inline uint maskOf(uint symbol) {
    switch (symbol) {
    case XK_Alt_L:
    case XK_Alt_R:
    case XK_Meta_L:
    case XK_Meta_R:
        return AltMask;
    case XK_Control_L:
    case XK_Control_R:
        return ControlMask;
    case XK_Shift_L:
    case XK_Shift_R:
        return ShiftMask;
    case XK_Super_L:
    case XK_Super_R:
        return MetaMask;
    }
    return 0;
}
inline Qt::KeyboardModifiers modifiersIn(uint mask) {
    Qt::KeyboardModifiers held;
    held.setFlag(Qt::AltModifier, mask & AltMask);
    held.setFlag(Qt::ControlModifier, mask & ControlMask);
    held.setFlag(Qt::ShiftModifier, mask & ShiftMask);
    held.setFlag(Qt::MetaModifier, mask & MetaMask);
    return held;
}
} // namespace glim
