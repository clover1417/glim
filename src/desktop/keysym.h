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
} // namespace glim
