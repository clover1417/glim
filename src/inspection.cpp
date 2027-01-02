#include "inspection.h"
#include "offline.h"
namespace glim {
void Look::inspect(Reader& reader, const Camera& camera, const std::function<void(bool)>& starting) {
    if (!cover.isNull()) {
        if (camera(covered) == cover)
            return;
        uncovered = true;
        frame.review = 0;
    }
    image = camera(area);
    if (image.isNull())
        return;
    if (tracking) {
        change = known.compare(image, area.topLeft());
        if (!settling && (change == Change::Stable || (supports(change) && recent))) {
            outcome = Look::Outcome::Kept;
            return;
        }
    }
    if (band) {
        hash = signature(image);
        if (seen == hash)
            return;
        if (!hash) {
            outcome = Look::Outcome::Blank;
            return;
        }
    }
    const auto point = frame.point;
    starting(!band && !automatic && game &&
             signature(image.copy(QRect(point - frame.origin - QPoint(10, 9), QSize(21, 19)))));
    frame.image = image;
    block = reader.read(frame, window, camera);
    image = frame.image;
    const auto origin = frame.origin;
    area = image.rect().translated(origin);
    if (!pending.block.words.empty())
        pending.track.recover(block, pending.block, point, image, origin);
    if (tracking && !band)
        known.separate(block, image, origin);
    if (!band && block.indexAt(point) < 0)
        block = {};
    block.game = game;
    track = TextTrack(block, image, origin);
    if (game && !block.words.empty()) {
        const auto rect = track.region();
        const auto current = camera(rect);
        state = current.isNull() ? Change::Gone : track.compare(current, rect.topLeft());
    }
    // The card can then open with the meaning in this sentence.
    if (block.indexAt(point) >= 0)
        Offline::shared().prepare(block);
    outcome = Look::Outcome::Read;
}
} // namespace glim
