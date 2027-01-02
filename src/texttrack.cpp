#include "texttrack.h"
#include <QHash>
#include <algorithm>
#include <array>
#include <cmath>
namespace glim {
namespace {
const QRgb* row(const QImage& im, int y) {
    return reinterpret_cast<const QRgb*>(im.constScanLine(y));
}
struct Shades {
    int peak, tolerance;
    bool faint;
};
Shades inkLevel(const QImage& image, QRect r) {
    std::array<int, 256> hist{};
    for (int y = r.top(); y <= r.bottom(); ++y) {
        auto line = row(image, y);
        for (int x = r.left(); x <= r.right(); ++x)
            ++hist[qGray(line[x])];
    }
    auto quantile = [&](int p) {
        int n = r.width() * r.height() * p / 100;
        for (int k = 0; k < 256; ++k)
            if ((n -= hist[k]) < 0)
                return k;
        return 255;
    };
    int lo = quantile(2), hi = quantile(98), middle = quantile(50);
    bool lightPeak = hi >= 175 && hist[hi] * 100 >= r.width() * r.height() * 2;
    int ink = lightPeak || hi - middle >= middle - lo ? hi : lo;
    if (lightPeak)
        return {ink, 6, hi - lo < 18};
    return {ink, std::clamp(std::abs(ink - middle) / 12, 6, 18), hi - lo < 18};
}
} // namespace
bool TextTrack::Patch::core(QRgb color) const {
    if (!solid)
        return std::abs(qGray(color) - ink) <= tolerance;
    return std::abs(qRed(color) - qRed(solid)) <= 2 && std::abs(qGreen(color) - qGreen(solid)) <= 2 &&
           std::abs(qBlue(color) - qBlue(solid)) <= 2;
}
TextTrack::TextTrack(const Block& block, const QImage& image, QPoint origin) : bounds(block.bounds) {
    if (block.words.isEmpty() || image.isNull())
        return;
    int pad = block.words.first().box.height() * 2;
    area = bounds.adjusted(-pad, -pad, pad, pad).intersected(image.rect().translated(origin));
    reference = image.copy(area.translated(-origin));
    for (const auto& word : block.words) {
        for (auto box : {word.box, word.continuation}) {
            if (box.isEmpty() || !area.contains(box))
                continue;
            auto local = box.translated(-area.topLeft());
            auto [ink, tol, faint] = inkLevel(reference, local);
            lowContrast |= faint;
            Patch patch{local, ink, tol, 0, 0};
            if (ink >= 175) {
                QHash<QRgb, int> count;
                int highest = std::max(3, box.width() * box.height() / 50);
                for (int y = local.top(); y <= local.bottom(); ++y)
                    for (int x = local.left(); x <= local.right(); ++x) {
                        auto color = row(reference, y)[x];
                        if (std::abs(qGray(color) - ink) <= tol && ++count[color] > highest) {
                            highest = count.value(color);
                            patch.solid = color;
                        }
                    }
            }
            for (int y = local.top(); y <= local.bottom(); y++) {
                auto line = row(reference, y);
                for (int x = local.left(); x <= local.right(); x++)
                    patch.samples += patch.core(line[x]);
            }
            const int radius = std::clamp(local.height() / 10, 1, 3);
            const int stride = std::max(2, local.height() / 9);
            for (int y = local.top() + radius; y <= local.bottom() - radius; y += stride) {
                for (int x = local.left() + radius; x <= local.right() - radius; x += stride) {
                    const int dx =
                        qGray(row(reference, y)[x + radius]) - qGray(row(reference, y)[x - radius]);
                    const int dy =
                        qGray(row(reference, y + radius)[x]) - qGray(row(reference, y - radius)[x]);
                    const bool horizontal = std::abs(dx) > std::abs(dy);
                    const int d = horizontal ? dx : dy;
                    if (std::abs(d) < 18)
                        continue;
                    const QPoint center(x, y);
                    int r = d > 0 ? radius : -radius;
                    const QPoint step = horizontal ? QPoint(r, 0) : QPoint(0, r);
                    edges.append({center + step, center - step, std::max(8, std::abs(d) / 4)});
                }
            }
            patch.edgeEnd = edges.size();
            patches.append(patch);
        }
    }
}
// Only look for new writing along a baseline or in the next line's leading
// columns. A moving icon outside the text must not invalidate a full paragraph.
bool TextTrack::extended(const QImage& image, QPoint origin) const {
    QPoint delta = area.topLeft() - origin;
    auto added = [&](QRect r, const Patch& patch, int minColumns) {
        r &= reference.rect();
        int columns = 0, strokes = 0;
        for (int x = r.left(); x <= r.right(); ++x) {
            int count = 0;
            for (int y = r.top(); y <= r.bottom(); ++y) {
                int before = qGray(row(reference, y)[x]);
                auto after = row(image, y + delta.y())[x + delta.x()];
                if (std::abs(before - patch.ink) > patch.tolerance + 12 && patch.core(after))
                    ++count;
            }
            bool peak = count >= 2 && count < r.height() * 4 / 5;
            columns += peak;
            if (peak)
                strokes += count;
        }
        return columns >= minColumns || (columns > 0 && strokes >= minColumns * 2);
    };
    for (int i = 0; i < patches.size(); ++i) {
        auto& p = patches[i];
        if (i + 1 < patches.size() && patches[i + 1].box.center().y() == p.box.center().y())
            continue;
        int h = p.box.height();
        if (added({p.box.right() + 1, p.box.top(), h * 3 / 2, h}, p, std::max(2, h / 8)))
            return true;
    }
    const auto& p = patches.last();
    int h = p.box.height();
    auto b = bounds.translated(-area.topLeft());
    return added({b.left() - h, b.bottom() + 1, b.width() + 2 * h, h * 2}, p, std::max(5, h / 3));
}
// A translucent glyph can change colour every frame. Track the direction of
// contrast across its strokes and require a common displacement for the line.
bool TextTrack::supports(const QImage& image, QPoint delta) const {
    if (edges.size() < 16)
        return false;
    const int radius = std::clamp(patches.first().box.height() / 5, 2, 6);
    const auto available = image.rect().translated(-delta);
    auto score = [&](const Edge& e, QPoint shift) {
        const auto a = e.bright + shift, b = e.dark + shift;
        if (!available.contains(a) || !available.contains(b))
            return 0;
        const int d = qGray(row(image, a.y() + delta.y())[a.x() + delta.x()]) -
                      qGray(row(image, b.y() + delta.y())[b.x() + delta.x()]);
        return d >= e.threshold ? 1 : d <= -e.threshold ? -1 : 0;
    };
    const int step = std::max(1, int(edges.size()) / 180);
    auto agreement = [&](QPoint shift) {
        int sum = 0;
        for (int i = 0; i < edges.size(); i += step)
            sum += score(edges[i], shift);
        return sum;
    };
    QPoint offset;
    int best = agreement({});
    if (best * step * 5 < edges.size() * 4) {
        for (int y = -radius; y <= radius; ++y)
            for (int x = -radius; x <= radius; ++x) {
                int value = agreement({x, y});
                if (value > best) {
                    best = value;
                    offset = {x, y};
                }
            }
    }
    if (best * step * 2 < edges.size())
        return false;
    int start = 0, total = 0;
    for (const auto& patch : patches) {
        const int end = patch.edgeEnd;
        int hits = 0;
        for (int i = start; i < end; ++i)
            hits += score(edges[i], offset);
        if (end - start >= 8 && hits * 4 < end - start)
            return false;
        total += hits;
        start = end;
    }
    return total * 2 >= edges.size();
}
Change TextTrack::compare(const QImage& image, QPoint origin) const {
    if (patches.isEmpty() || !image.rect().translated(origin).contains(area))
        return Change::Gone;
    const auto delta = area.topLeft() - origin;
    // A coloured caption can have the same luminance as the panel. In that case
    // grayscale edges cannot establish that the letters are still there.
    if (lowContrast) {
        for (int y = 0; y < area.height(); ++y) {
            const auto* before = row(reference, y);
            const auto* after = row(image, delta.y() + y) + delta.x();
            if (!std::equal(before, before + area.width(), after))
                return Change::Altered;
        }
        return Change::Stable;
    }
    int supported = 0, total = 0;
    bool altered = false;
    for (const auto& p : patches) {
        auto r = p.box;
        int hit = 0;
        int width = std::max(5, r.height() / 2);
        for (int left = r.left(); left <= r.right(); left += width) {
            int lost = 0, added = 0;
            for (int y = r.top(); y <= r.bottom(); ++y) {
                auto a = row(reference, y);
                auto b = row(image, y + delta.y());
                for (int x = left; x <= std::min(r.right(), left + width - 1); ++x) {
                    auto before = qGray(a[x]), after = qGray(b[x + delta.x()]);
                    auto d = std::abs(before - p.ink);
                    if (p.core(a[x])) {
                        bool same = std::abs(after - before) <= std::max(12, p.tolerance + 4);
                        hit += same;
                        lost += !same;
                    } else if (d > p.tolerance + 18 && p.core(b[x + delta.x()]))
                        ++added;
                }
            }
            // A changed character is significant even within a very long word.
            if (std::max(lost, added) >= std::max(4, r.height() / 4))
                altered = true;
        }
        supported += hit;
        total += p.samples;
        if (hit * 100 < p.samples * 85)
            altered = true;
    }
    if (altered && supports(image, delta))
        return Change::Supported;
    if (supported * 5 < total)
        return Change::Gone;
    if (altered)
        return Change::Altered;
    return extended(image, origin) ? Change::Growth : Change::Stable;
}
// A moving highlight can split a word off a line without erasing its letters.
// OCR agreement anchors the reading, but only the new pixels can justify restoring
// a missing word. Never carry text across a deletion or a change at the pointer.
void TextTrack::recover(Block& next, const Block& earlier, QPoint point, const QImage& image,
                        QPoint origin) const {
    if (next.words.size() < 2 || earlier.words.size() < 3 || earlier.inferred ||
        next.text == earlier.text || !next.isWeakReadOf(earlier) ||
        !image.rect().translated(origin).contains(earlier.bounds))
        return;
    const int hit = next.indexAt(point);
    const int offset = earlier.indexAt(next.words.first().box.center());
    if (hit < 0 || offset < 0 || earlier.indexAt(point) != offset + hit ||
        earlier.words[offset + hit].key() != next.words[hit].key())
        return;
    auto stillVisible = [&](QRect box) {
        if (box.isEmpty())
            return true;
        if (!area.contains(box))
            return false;
        for (int y = box.top(); y <= box.bottom(); ++y) {
            auto old = row(reference, y - area.top()) + box.left() - area.left();
            auto now = row(image, y - origin.y()) + box.left() - origin.x();
            if (!std::equal(old, old + box.width(), now))
                return false;
        }
        return true;
    };
    int anchors = 0;
    Block restored;
    restored.game = next.game;
    restored.partial = earlier.partial;
    restored.quality = next.quality;
    for (int i = 0; i < earlier.words.size(); ++i) {
        const auto& old = earlier.words[i];
        if (i >= offset && i < offset + next.words.size()) {
            const auto& word = next.words[i - offset];
            if (word.key() == old.key()) {
                anchors += std::min(word.confidence, old.confidence) >= reliableTextQuality;
                restored.append(word);
                continue;
            }
        }
        if (old.confidence < reliableTextQuality || !stillVisible(old.box) ||
            !stillVisible(old.continuation))
            return;
        restored.append(old);
        restored.quality = std::min(restored.quality, old.confidence);
    }
    if (anchors >= 2)
        next = std::move(restored);
}
void TextTrack::separate(Block& next, const QImage& image, QPoint origin) const {
    if (next.words.isEmpty() || patches.isEmpty() || next.bounds.top() >= bounds.top() ||
        !bounds.intersects(next.bounds))
        return;
    Block result;
    result.game = next.game;
    result.partial = next.partial;
    result.inferred = next.inferred;
    result.quality = next.quality;
    for (int i = 0; i < next.words.size();) {
        const QRect first = next.words[i].box;
        int end = i, old = 0;
        while (end < next.words.size() && next.words[end].box.top() == first.top()) {
            auto box = next.words[end++].box;
            if (first.bottom() >= bounds.top() || !area.contains(box) ||
                !image.rect().translated(origin).contains(box))
                continue;
            auto [peak, tolerance, faint] = inkLevel(image, box.translated(-origin));
            if (faint)
                continue;
            int hits = 0, points = 0;
            for (int y = box.top(); y <= box.bottom(); ++y) {
                auto a = row(reference, y - area.top());
                auto b = row(image, y - origin.y());
                for (int x = box.left(); x <= box.right(); x++) {
                    int now = qGray(b[x - origin.x()]);
                    if (std::abs(now - peak) > tolerance)
                        continue;
                    ++points;
                    hits += std::abs(qGray(a[x - area.left()]) - now) <= tolerance + 4;
                }
            }
            if (points && hits * 100 >= points * 85)
                ++old;
        }
        // An existing neighbouring header must not get pulled into a new sentence.
        if (old * 2 < end - i) {
            for (int k = i; k < end; k++) {
                result.append(next.words[k]);
            }
        }
        i = end;
    }
    next = std::move(result);
}
} // namespace glim
