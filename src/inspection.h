#pragma once
#include "desktop/desktop.h"
#include "reader.h"
#include "texttrack.h"

namespace glim {
inline bool supports(Change change) {
    return change == Change::Supported || change == Change::Growth;
}
// One look at the screen. The reader thread captures, compares and reads.
struct Look {
    enum class Outcome { Nothing, Kept, Blank, Read };
    bool band = false, automatic = false, game = false;
    bool tracking = false, settling = false, recent = false;
    Frame frame;
    QSize window;
    QRect area;
    TextTrack known;
    struct Pending {
        Block block;
        TextTrack track;
    } pending;
    std::optional<quint64> seen;
    QRect covered;
    QImage cover;
    quint64 generation = 0;
    qint64 pressedAt = -1;

    Outcome outcome = Outcome::Nothing;
    bool uncovered = false;
    Change change = Change::Gone, state = Change::Stable;
    quint64 hash = 0;
    QImage image;
    Block block;
    TextTrack track;
    void inspect(Reader& reader, const Camera& camera, const std::function<void(bool)>& starting);
};
} // namespace glim
