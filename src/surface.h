#pragma once
#include <QRect>
namespace glim {
// A window as the compositor sees it, in logical desktop coordinates.
struct Surface {
    int pid = 0;
    // With decorations, without them, and with the shadow an application draws itself.
    QRect frame, client, buffer;
    double scale = 1;
    bool focused = true;
    bool operator==(const Surface&) const = default;
};
} // namespace glim
