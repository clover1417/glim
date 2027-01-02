#include "textlines.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace glim {
namespace {
struct Contrast {
    bool dark;
    int range;
};

// Estimate the polarity and contrast of the text under the pointer, independently
// of bright icons, gutters or other columns in the same horizontal band.
Contrast contrastAt(const QImage& gray, QPoint cursor) {
    auto sample = gray.rect().intersected(QRect(cursor - QPoint(31, 10), QSize(63, 21)));
    std::array<int, 256> hist{};
    for (int y = sample.top(); y <= sample.bottom(); ++y) {
        auto row = gray.constScanLine(y);
        for (int x = sample.left(); x <= sample.right(); ++x)
            ++hist[row[x]];
    }
    auto percentile = [&](int percent) {
        int count = sample.width() * sample.height() * percent / 100;
        for (int i = 0; i < 256; ++i)
            if ((count -= hist[i]) < 0)
                return i;
        return 255;
    };
    const int bg = percentile(50), white = percentile(98) - bg, black = bg - percentile(2);
    return {black > white, std::max(white, black)};
}

// A stroke is brighter or darker than its immediate surroundings. Use local
// contrast so a single line can cross a gradient, a shadow or a patterned panel.
QImage strokes(const QImage& gray, Contrast c) {
    int w = gray.width(), h = gray.height();
    if (c.range < 18)
        return {};
    QImage mask(w, h, QImage::Format_Grayscale8);
    const int floor = c.range / 8;
    const int gain = 65536 / std::max(1, c.range - floor);
    constexpr int radius = 4;
    for (int y = 0; y < h; ++y) {
        auto above = gray.constScanLine(std::max(0, y - radius));
        auto below = gray.constScanLine(std::min(h - 1, y + radius));
        auto row = gray.constScanLine(y);
        auto out = mask.scanLine(y);
        for (int x = 0; x < w; ++x) {
            int a = std::max(0, x - radius), b = std::min(w - 1, x + radius);
            const int diff = c.dark ? std::max({above[x], below[x], row[a], row[b], above[a], below[b],
                                                above[b], below[a]}) -
                                          row[x]
                                    : row[x] - std::min({above[x], below[x], row[a], row[b], above[a],
                                                         below[b], above[b], below[a]});
            out[x] = 255 - std::clamp((diff - floor) * gain / 256, 0, 255);
        }
    }
    return mask;
}

QVector<QRect> components(const QImage& mask) {
    const int w = mask.width(), h = mask.height(), stride = w + 2;
    QByteArray binary(stride * (h + 2), 0);
    auto bits = binary.data();
    for (int y = 0; y < h; ++y) {
        auto row = mask.constScanLine(y);
        for (int x = 0; x < w; ++x)
            bits[(y + 1) * stride + x + 1] = row[x] < 151;
    }
    QVector<int> queue;
    QVector<QRect> result;
    const int neighbors[] = {-1, 1, stride, -stride, stride - 1, stride + 1, -stride - 1, -stride + 1};
    for (int i = stride; i < (h + 1) * stride; ++i) {
        if (!bits[i])
            continue;
        bits[i] = 0;
        queue.clear();
        queue.append(i);
        int left = w, right = 0;
        for (int n = 0; n < queue.size(); ++n) {
            int p = queue[n], x = p % stride - 1;
            left = std::min(left, x);
            right = std::max(right, x);
            for (int offset : neighbors) {
                int next = p + offset;
                if (bits[next]) {
                    bits[next] = 0;
                    queue.append(next);
                }
            }
        }
        int top = i / stride - 1, bottom = *std::max_element(queue.cbegin(), queue.cend()) / stride - 1;
        int height = bottom - top + 1, width = right - left + 1;
        if (height >= 4 && height <= 72 && width <= height * 3 && (width + 1) * 10 >= height &&
            queue.size() >= height)
            result.append({left, top, width, height});
    }
    std::sort(result.begin(), result.end(), [](QRect a, QRect b) { return a.left() < b.left(); });
    return result;
}

struct Run {
    QRect bounds;
    int count;
    double center, height;
    bool accepts(QRect r) const {
        if (r.left() - bounds.right() >
                std::max(12., std::min(height * 1.1, double(r.height()) * 1.1)) ||
            std::abs(r.center().y() - center) > height * .53)
            return false;
        // A dot above an i is too small to anchor the taller letters of the next run.
        return r.height() >= height * .46 &&
               (r.height() <= height * 1.94 ||
                (height >= 5 && r.height() < height * 2.6 && r.width() < height * 1.8));
    }
    void append(QRect r) {
        bounds |= r;
        ++count;
        center += (r.center().y() - center) / count;
        height += (r.height() - height) / count;
    }
};

constexpr int sampleRadius = 74;
struct Band {
    QRect box;
    int threshold = 0, sign = 1;
    int score() const {
        return box.width() - box.height();
    }
};
int tone(const QImage& image, int x, int y) {
    const auto c = reinterpret_cast<const QRgb*>(image.constScanLine(y))[x];
    return (qRed(c) + qGreen(c) + qBlue(c)) / 3;
}
Band scanBand(const QImage& image, QPoint point, QRect known, bool nearby) {
    auto sample = QRect(point - QPoint(sampleRadius, 15), QSize(2 * sampleRadius + 1, 31))
                      .intersected(image.rect());
    if (!sample.contains(point))
        return {};
    std::array<int, 256> hist{};
    for (int y = sample.top(); y <= sample.bottom(); ++y)
        for (int x = sample.left(); x <= sample.right(); ++x)
            ++hist[tone(image, x, y)];
    auto quantile = [&](int percent) {
        int n = sample.width() * sample.height() * percent / 100;
        for (int i = 0; i < 256; ++i)
            if ((n -= hist[i]) < 0)
                return i;
        return 255;
    };
    const int lo = quantile(2), mid = quantile(50), hi = quantile(98);
    const int sign = nearby || hi - mid >= (mid - lo) * .65 ? 1 : -1;
    const int peak = sign > 0 ? hi : lo, range = std::abs(peak - mid);
    if (range < 26 || (nearby && peak < 170))
        return {};
    const int margin = std::min(20, range / 2);
    auto stroke = [&](int x, int y) { return sign * (peak - tone(image, x, y)) < margin; };
    auto rowHasInk = [&](int y) {
        int count = 0;
        for (int x = std::max(0, point.x() - 44); x <= std::min(image.width() - 1, point.x() + 44); ++x)
            if (stroke(x, y) && ++count >= 4)
                return true;
        return false;
    };
    int top = point.y(), bottom = point.y();
    while (top > 0 && point.y() - top < 32 && rowHasInk(top - 1))
        --top;
    while (bottom + 1 < image.height() && bottom - point.y() < 32 && rowHasInk(bottom + 1))
        ++bottom;
    int h = bottom - top + 1;
    if (h < 6 || h > 44)
        return {};
    auto edge = [&](int direction) {
        int last = point.x();
        for (int x = last;
             x >= 0 && x < image.width() && std::abs(last - x) <= h * (nearby ? 1.1 : 1.45);
             x += direction) {
            int count = 0;
            for (int y = top; y <= bottom; ++y)
                count += stroke(x, y);
            if (count >= std::clamp((h + 2) / 4, 3, 5))
                last = x;
        }
        return last;
    };
    int left = edge(-1), right = edge(1);
    if (right - left < h ||
        (!known.isEmpty() && left >= known.left() - h && right <= known.right() + h))
        return {};
    const int pad = std::max(3, (h + 1) / 3);
    QRect band = QRect(QPoint(left, top), QPoint(right, bottom))
                     .adjusted(-2, -pad, 2, pad)
                     .intersected(image.rect());
    const int threshold =
        peak - sign * (nearby ? std::clamp(range / 3, 14, 17) : std::clamp(range / 5, 9, 22));
    return {band, threshold, sign};
}
} // namespace

Region inkBand(const QImage& image, QPoint point, QRect known) {
    auto best = scanBand(image, point, known, false);
    // An icon, cursor or bright moving object can dominate one sample.
    // Prefer longer, tighter baselines that still reach the selected word.
    for (int step : {0, 1, -1, 2, -2, 3, -3}) {
        auto candidate = scanBand(image, point + QPoint(step * sampleRadius, 0), known, true);
        if (candidate.box.contains(point) && candidate.score() > best.score() &&
            candidate.box.width() <= image.width() * 3 / 4)
            best = candidate;
    }
    if (best.box.isEmpty())
        return {};
    QImage mask(image.size(), QImage::Format_Grayscale8);
    for (int y = best.box.top(); y <= best.box.bottom(); ++y) {
        auto dst = mask.scanLine(y);
        for (int x = best.box.left(); x <= best.box.right(); ++x)
            dst[x] = std::clamp(127 - best.sign * (tone(image, x, y) - best.threshold) * 10, 0, 255);
    }
    return {mask, {best.box}};
}
QImage panelInk(const QImage& image, QPoint cursor) {
    if (image.depth() != 32 || image.height() < 32)
        return {};
    const auto sample = QRect(cursor - QPoint(40, 12), QSize(81, 25)).intersected(image.rect());
    if (sample.isEmpty())
        return {};
    // Measure the paper independently of text and drop shadows. Reject textured
    // backgrounds early, including most moving scenes.
    auto paper = [&](int x) {
        std::array<QRgb, 9> values;
        for (int i = 0; i < 9; ++i)
            values[i] = image.pixel(x, image.height() * (2 * i + 1) / 18);
        std::ranges::sort(values);
        return values[2] == values[6] ? values[4] : QRgb{};
    };
    const auto left = paper(sample.left()), right = paper(sample.right());
    if (!left || !right || std::abs(qGray(left) - qGray(right)) > 32)
        return {};
    // Choose the colour channel which separates letters from the panel most.
    // A red or blue caption can have almost the same luminance as its background.
    auto channel = [](QRgb c, int shift) { return int(c >> shift) & 255; };
    int shift = 0, ink = 0, range = 0;
    for (int bit : {0, 8, 16}) {
        std::array<int, 256> hist{};
        for (int y = sample.top(); y <= sample.bottom(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = sample.left(); x <= sample.right(); ++x)
                ++hist[channel(row[x], bit)];
        }
        const int base = (channel(left, bit) + channel(right, bit)) / 2;
        const int threshold = sample.width() * sample.height() / 40;
        for (int direction : {-1, 1}) {
            int count = 0;
            for (int value = direction < 0 ? 0 : 255; value != base; value -= direction) {
                if ((count += hist[value]) <= threshold)
                    continue;
                if (std::abs(value - base) > range) {
                    ink = value;
                    shift = bit;
                    range = std::abs(value - base);
                }
                break;
            }
        }
    }
    if (range < 12 || (range >= 80 && left == right))
        return {};
    QVector<int> background(image.width());
    int present = 0;
    for (int x = 0; x < image.width(); ++x) {
        const auto color = paper(x);
        if (color)
            ++present;
        background[x] = color ? channel(color, shift) : -1;
    }
    if (present * 10 < image.width() * 9)
        return {};
    QImage result(image.size(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        auto* out = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int base = background[x], delta = ink - base;
            const int value = base < 0 || std::abs(delta) < 6
                                  ? 0
                                  : std::clamp((channel(row[x], shift) - base) * 255 / delta, 0, 255);
            out[x] = qRgb(value, value, value);
        }
    }
    return result;
}
Region textLines(const QImage& image, QPoint cursor) {
    auto gray = image.convertToFormat(QImage::Format_Grayscale8);
    auto contrast = contrastAt(gray, cursor);
    if (!contrast.dark) {
        for (int y = 0; y < gray.height(); ++y) {
            auto in = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            auto out = gray.scanLine(y);
            for (int x = 0; x < gray.width(); ++x) {
                auto c = in[x];
                out[x] = std::min({qRed(c), qGreen(c), qBlue(c)});
            }
        }
        auto toned = contrastAt(gray, cursor);
        if (!toned.dark && toned.range >= 24)
            contrast = toned;
        else
            gray = image.convertToFormat(QImage::Format_Grayscale8);
    }
    Region region{strokes(gray, contrast), {}};
    if (region.mask.isNull())
        return {};
    QVector<Run> runs;
    for (auto rect : components(region.mask)) {
        auto match =
            std::find_if(runs.rbegin(), runs.rend(), [&](const Run& r) { return r.accepts(rect); });
        // A thin stem can extend a line, but shouldn't set its height or baseline.
        if (rect.width() * 10 < rect.height()) {
            if (match != runs.rend() && rect.height() >= match->height) {
                const int gap = rect.left() - match->bounds.right() - 1;
                // At the start of a word like "all", only the first letter has width.
                if (match->count == 1 && gap >= 0 && gap <= rect.height() / 4 &&
                    rect.bottom() == match->bounds.bottom()) {
                    match->bounds |= rect;
                    ++match->count;
                } else if (match->count >= 2 && gap >= 0 && gap <= (rect.height() + 1) / 2 &&
                           rect.top() >= match->bounds.top() && rect.bottom() <= match->bounds.bottom())
                    match->bounds.setRight(rect.right());
            }
            continue;
        }
        if (match == runs.rend())
            runs.append({rect, 1, double(rect.center().y()), double(rect.height())});
        else
            match->append(rect);
    }
    constexpr int leftPad = 2, rightPad = 1;
    for (const auto& run : runs) {
        if (run.count < 2 || run.height < 5 || run.bounds.height() > run.height * 2.5)
            continue;
        auto rect = run.bounds;
        int extra = std::max(2, int(run.height / 5));
        rect = rect.adjusted(-leftPad, -extra, 0, extra).intersected(image.rect());
        // Keep a terminal period, comma or hyphen even if it was too small
        // to be a letter component. Ignore tall fragments of the next icon.
        const int edge = run.bounds.right();
        int end = edge;
        const int limit = std::min(image.width() - 1, edge + rect.height() / 2);
        // The horizontal side bearing scales with the glyph, independently
        // of the amount of padding added above its ascenders.
        const int spacing = std::max(extra + 2, rect.height() / 4);
        for (int x = edge + 1; x <= limit && x - end <= spacing; ++x) {
            int ink = 0;
            for (int y = rect.top(); y <= rect.bottom(); ++y)
                if (region.mask.constScanLine(y)[x] < 140)
                    ++ink;
            if (ink > rect.height() / 3)
                break;
            if (ink)
                end = x;
        }
        rect.setRight(std::min(image.width() - 1, end + rightPad));
        region.lines.append(rect);
    }
    std::sort(region.lines.begin(), region.lines.end(),
              [](QRect a, QRect b) { return a.left() < b.left(); });
    QVector<QRect> joined;
    for (auto rect : region.lines) {
        bool connected = false;
        for (auto& row : joined) {
            if (std::abs(rect.center().y() - row.center().y()) >
                std::min(rect.height(), row.height()) / 5)
                continue;
            auto a = row, b = rect;
            if (a.x() > b.x())
                std::swap(a, b);
            int gap = b.left() - a.right() - 1, h = std::min(a.height(), b.height());
            // Adjacent glyphs can share the padding added for OCR.
            if (gap < -leftPad - rightPad || gap > h * 1.3 || h < std::max(a.height(), b.height()) * .7)
                continue;
            int ink = 0, highest = 0;
            for (int x = a.right() + 1; x < b.left(); ++x) {
                int pixels = 0;
                for (int y = std::max(a.top(), b.top()) + 1; y < std::min(a.bottom(), b.bottom()); ++y)
                    if (region.mask.constScanLine(y)[x] < 125)
                        ++pixels;
                if (pixels)
                    ++ink;
                highest = std::max(highest, pixels);
            }
            if (highest < h * .75 && (gap <= h * .54 || ink >= std::max(1, gap / 7))) {
                row |= rect;
                connected = true;
                break;
            }
        }
        if (!connected)
            joined.append(rect);
    }
    std::sort(joined.begin(), joined.end(),
              [](QRect a, QRect b) { return a.center().y() < b.center().y(); });
    region.lines = std::move(joined);
    return region;
}
} // namespace glim
