#include "reader.h"
#include "accessible.h"
#include "document.h"
#include "lexicon.h"
#include "textlines.h"
#include "texttrack.h"
#include <QCoreApplication>
#include <QDir>
#include <QRegularExpression>
#include <algorithm>
#include <array>
#include <cmath>
#include <tesseract/baseapi.h>
namespace glim {
Reader::Reader()
    : recognizers(std::make_unique<Recognizers>()), applications(std::make_unique<Accessible>()) {
    if (recognizers->available())
        api = &recognizers->first();
}
Reader::~Reader() = default;
bool Reader::available() const {
    return api;
}
bool Reader::shareText() {
    return applications->enable();
}
QRect subtitleArea(QSize size) {
    // Search the lower third and let the line layout choose the subtitle.
    const int top = 2 * size.height() / 3;
    return {0, top, size.width(), size.height() - top};
}
QRect searchArea(QSize size, QPoint p) {
    int h = std::clamp(size.height() / 5, 170, 350);
    return QRect(0, p.y() - h / 2, size.width(), h).intersected({QPoint(), size});
}
namespace {
// Thin light letters have a darker edge on both sides along at least one
// direction. Project pixels onto the local ink colour before finding rows.
enum class Projection { Core, Outline, HighContrast };
struct OutlinedText {
    QImage gray;
    QRgb ink = 0;
    int peak = 0;
    OutlinedText(const QImage& image, QPoint point) {
        gray = image.convertToFormat(QImage::Format_Grayscale8);
        const auto sample = QRect(point - QPoint(66, 11), QSize(132, 22)).intersected(gray.rect());
        std::array<int, 256> histogram{};
        for (int y = sample.top(); y <= sample.bottom(); ++y)
            for (int x = sample.left(); x <= sample.right(); ++x)
                ++histogram[gray.constScanLine(y)[x]];
        int count = sample.width() * sample.height();
        auto quantile = [&](int pct) {
            int n = count * pct / 100;
            for (int i = 255; i > 0; --i)
                if ((n -= histogram[i]) <= 0)
                    return i;
            return 0;
        };
        peak = quantile(2);
        if (!count || peak < 170 || histogram[peak] * 100 < count * 4 || histogram[peak] * 2 > count ||
            quantile(45) - quantile(90) < 12)
            return;
        int red = 0, green = 0, blue = 0;
        for (int y = sample.top(); y <= sample.bottom(); y++)
            for (int x = sample.left(); x <= sample.right(); x++)
                if (gray.constScanLine(y)[x] == peak) {
                    auto c = image.pixel(x, y);
                    red += qRed(c);
                    green += qGreen(c);
                    blue += qBlue(c);
                }
        int samples = histogram[peak];
        ink = qRgb(red / samples, green / samples, blue / samples);
    }
    QImage project(const QImage& image, Projection mode) const {
        QImage out(image.size(), QImage::Format_RGB32);
        out.fill(Qt::black);
        const int stride = gray.bytesPerLine();
        const int directions[] = {1, stride, stride - 1, stride + 1};
        for (int y = 3; y < image.height() - 3; ++y) {
            auto in = gray.constScanLine(y);
            auto colors = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            auto line = reinterpret_cast<QRgb*>(out.scanLine(y));
            for (int x = 3; x < image.width() - 3; ++x) {
                int color = in[x];
                int distance = std::abs(color - peak);
                if (distance > 85)
                    continue;
                int u = qRed(colors[x]) - qRed(ink), v = qGreen(colors[x]) - qGreen(ink),
                    w = qBlue(colors[x]) - qBlue(ink);
                int chroma = std::max({u, v, w}) - std::min({u, v, w});
                if (chroma > 4)
                    continue;
                auto p = in + x;
                int dark = 255;
                for (int d : directions) {
                    int a = std::min({p[-d], p[-2 * d], p[-3 * d]}),
                        b = std::min({p[d], p[2 * d], p[3 * d]});
                    dark = std::min(dark, std::max(a, b));
                }
                int contrast = color - dark;
                // Keep antialiased edges attached to ink, rejecting disconnected bright scenery.
                if (mode == Projection::Core && (distance > 4 || chroma > 1)) {
                    bool nearby = false;
                    for (int j = -1; j <= 1 && !nearby; ++j) {
                        auto row = reinterpret_cast<const QRgb*>(image.constScanLine(y + j));
                        for (int i = -1; i <= 1; ++i) {
                            auto c = row[x + i];
                            if (std::abs(qRed(c) - qRed(ink)) <= 1 &&
                                std::abs(qGreen(c) - qGreen(ink)) <= 1 &&
                                std::abs(qBlue(c) - qBlue(ink)) <= 1) {
                                nearby = true;
                                break;
                            }
                        }
                    }
                    if (!nearby)
                        continue;
                }
                int value = mode == Projection::HighContrast
                                ? std::min(255 - distance * 3 - chroma * 56, (contrast - 95) * 6)
                                : std::min(255 - distance * 4 - chroma * 52, (contrast - 24) * 4);
                value = std::clamp(value, 0, 255);
                line[x] = qRgb(value, value, value);
            }
        }
        return out;
    }
};
QImage isolateInk(const QImage& image, QPoint cursor) {
    auto sample = image.rect().intersected(QRect(cursor - QPoint(40, 11), QSize(81, 23)));
    std::array<int, 256> hist{};
    for (int y = sample.top(); y <= sample.bottom(); y++) {
        auto line = (const QRgb*)image.constScanLine(y);
        for (int x = sample.left(); x <= sample.right(); x++)
            ++hist[qGray(line[x])];
    }
    auto quantile = [&](int p) {
        int n = sample.height() * sample.width() * p / 100;
        for (int i = 0; i < 256; i++)
            if ((n -= hist[i]) < 0)
                return i;
        return 255;
    };
    const int strongest = quantile(98), baseline = quantile(25);
    // On a colourful background, bright scenery in just one channel can join two letters.
    // Use the weakest channel for neutral ink, keeping its antialiased edges.
    int light = 0, neutral = 0;
    for (int y = sample.top(); y <= sample.bottom(); ++y) {
        auto row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = sample.left(); x <= sample.right(); ++x) {
            if (qGray(row[x]) < strongest)
                continue;
            ++light;
            neutral += qGray(row[x]) - std::min({qRed(row[x]), qGreen(row[x]), qBlue(row[x])}) < 8;
        }
    }
    const bool white = light && neutral * 2 > light;
    const int tol = white ? std::clamp((strongest - baseline) / 2, 15, 78)
                          : std::clamp((strongest - baseline) / 3, 10, 52);
    if (quantile(55) - quantile(10) < 12 || strongest < 176 || strongest - baseline < 52 ||
        quantile(50) - quantile(2) > strongest - quantile(50))
        return {};
    QImage out(image.size(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); y++) {
        auto src = (const QRgb*)image.constScanLine(y);
        auto dst = (QRgb*)out.scanLine(y);
        for (int x = 0; x < image.width(); x++) {
            const int level =
                white ? std::min({qRed(src[x]), qGreen(src[x]), qBlue(src[x])}) : qGray(src[x]);
            const int v = std::clamp((level - strongest + tol) * 255 / tol, 0, 255);
            dst[x] = qRgb(v, v, v);
        }
    }
    return out;
}

// Blurred edges on a video frame can join a whole word into one component.
// Estimate the foreground at the cursor and recover the cores of its strokes.
QImage recoverStrokes(const QImage& image, QPoint point, bool alternate) {
    const auto gray = image.convertToFormat(QImage::Format_Grayscale8);
    const auto sample = QRect(point - QPoint(74, 15), QSize(149, 31)).intersected(gray.rect());
    if (sample.isEmpty())
        return {};
    std::array<int, 256> levels{};
    for (int y = sample.top(); y <= sample.bottom(); ++y)
        for (int x = sample.left(); x <= sample.right(); ++x)
            ++levels[gray.constScanLine(y)[x]];
    auto percentile = [&](int p) {
        int n = sample.width() * sample.height() * p / 100;
        for (int j = 0; j < 256; ++j)
            if ((n -= levels[j]) < 0)
                return j;
        return 255;
    };
    const int mid = percentile(50), bright = percentile(98), dark = percentile(2);
    const bool light = (bright - mid > mid - dark) != alternate;
    const int foreground = light ? bright : dark;
    if (std::abs(foreground - mid) < 22)
        return {};
    const int threshold = mid + (foreground - mid) * (alternate ? 85 : 75) / 100;
    const int gain = foreground > mid ? 8 : -8;
    QImage output(gray.size(), QImage::Format_RGB32);
    for (int y = 0; y < gray.height(); ++y) {
        auto line = reinterpret_cast<QRgb*>(output.scanLine(y));
        auto in = gray.constScanLine(y);
        for (int x = 0; x < gray.width(); ++x) {
            int v = std::clamp(128 + (in[x] - threshold) * gain, 0, 255);
            line[x] = qRgb(v, v, v);
        }
    }
    return output;
}
// A compact numeric readout on its own baseline changes independently of
// the sentence above it. Keep it selectable without adding it to the page key.
void splitReadout(Block& block, QPoint point) {
    const auto& words = block.words;
    if (words.size() < 3)
        return;
    const auto& last = words.last();
    const auto& prior = words[words.size() - 2];
    static const QRegularExpression value(R"(^\d+(?:[.,]\d+)?(?:\p{L}{1,3}|[%°])$)");
    if (last.box.top() <= prior.box.center().y() || last.box.height() >= prior.box.height() ||
        !value.match(last.text).hasMatch())
        return;
    Block part;
    if (block.indexAt(point) == words.size() - 1)
        part.append(last);
    else
        for (int i = 0; i + 1 < words.size(); ++i)
            part.append(words[i]);
    block = std::move(part);
}
void splitHeading(Block& block, QPoint point) {
    if (block.words.size() < 3)
        return;
    const auto& words = block.words;
    int line = 1;
    while (line < words.size() && words[line].box.top() == words[0].box.top())
        ++line;
    if (line == words.size() || line < 2 || !words[line].text.front().isUpper())
        return;
    int caps = 0;
    for (int i = 0; i < line; i++) {
        for (auto c : words[i].text) {
            if (c.isLetter()) {
                caps += c.isUpper();
                break;
            }
        }
    }
    if (caps * 4 < line * 3 || !words[line - 1].text.back().isLetter())
        return;
    int h = words[0].box.height();
    const int spacing = words[line].box.center().y() - words[0].box.center().y();
    if (spacing * 10 < h * 15 && std::abs(words[line].box.height() - h) * 5 < h)
        return;
    int index = block.indexAt(point);
    if (index < 0)
        return;
    Block part;
    for (int i = 0; i < words.size(); i++)
        if ((index < line) == (i < line))
            part.append(words[i]);
    block = std::move(part);
}
int ink(QRgb c) {
    int r = qRed(c), g = qGreen(c), b = qBlue(c);
    if (std::max({r, g, b}) - std::min({r, g, b}) > 55)
        return 0;
    return (r + g + b) / 3;
}
Region findLines(const Frame& f) {
    auto& im = f.image;
    int w = im.width(), h = im.height();
    QPoint p = f.point - f.origin;
    Region result{QImage(w, h, QImage::Format_Grayscale8), {}};
    QVector<int> rows(h);
    constexpr int threshold = 164;
    for (int y = 0; y < h; ++y) {
        auto* src = reinterpret_cast<const QRgb*>(im.constScanLine(y));
        auto* out = result.mask.scanLine(y);
        for (int x = 0; x < w; ++x) {
            int lum = ink(src[x]);
            int v = std::clamp((lum - threshold + 52) * 3, 0, 255);
            out[x] = 255 - v;
            if (lum >= threshold && (f.subtitle || std::abs(x - p.x()) < std::max(190, w / 4)))
                ++rows[y];
        }
    }
    const int minHeight = std::clamp(w / 230, 6, 12);
    for (int y = 0; y < h;) {
        if (rows[y] < 3) {
            ++y;
            continue;
        }
        int a = y, b = y;
        while (y < h && y - b <= 3) {
            if (rows[y] >= 3)
                b = y;
            ++y;
        }
        int height = b - a + 1;
        if (height < minHeight || height > std::max(44, w / 25))
            continue;
        QVector<int> columns(w, 0);
        for (int j = a; j <= b; ++j) {
            auto* row = result.mask.constScanLine(j);
            for (int i = 0; i < w; ++i)
                if (row[i] < 110)
                    ++columns[i];
        }
        int x = 0;
        while (x < w) {
            if (!columns[x]) {
                ++x;
                continue;
            }
            int left = x, right = x;
            int gap = std::clamp(int(height * 1.32), 12, 46);
            while (x < w && x - right <= gap) {
                if (columns[x])
                    right = x;
                ++x;
            }
            if (right - left >= 4)
                result.lines.append({left, a, right - left + 1, height});
        }
    }
    return result;
}
// A rule crosses the whole strip or sticks out below the letters. Leave space on
// both sides of the stroke so the stem of a p or q cannot split a word.
QRect cell(const QImage& mask, QRect line, int pointer, bool singleBand) {
    const int left = singleBand ? line.left() : std::max(0, std::min(line.left(), pointer - 1));
    const int right =
        singleBand ? line.right() : std::min(mask.width() - 1, std::max(line.right(), pointer + 1));
    const int top = line.top() + line.height() / 3;
    auto ink = [&](int y) {
        const auto row = mask.constScanLine(y);
        return std::count_if(row + left, row + right + 1, [](uchar v) { return v < 151; });
    };
    int bottom = line.bottom();
    while (bottom > top && !ink(bottom))
        --bottom;
    if (bottom <= top + 2 || (bottom < line.bottom() && ink(bottom) * 4 >= ink(bottom - 2)))
        return line;
    const int gap = std::max(2, line.height() / 5);
    for (int x = left; x <= right; ++x) {
        int y = bottom;
        for (; y >= top; --y) {
            const auto row = mask.constScanLine(y);
            if (row[x] >= 151 || (x - gap >= left && row[x - gap] < 151) ||
                (x + gap <= right && row[x + gap] < 151))
                break;
        }
        if (y >= top)
            continue;
        if (std::abs(x - pointer) <= 1)
            return {};
        if (x > pointer) {
            line.setRight(std::min(line.right(), x - 2));
            break;
        }
        line.setLeft(std::max(line.left(), x + 2));
    }
    return line;
}
int distance(QRect r, QPoint p) {
    int dx = std::max({r.left() - p.x(), 0, p.x() - r.right()});
    int dy = std::max({r.top() - p.y(), 0, p.y() - r.bottom()});
    return dx + dy * 3;
}
QVector<QRect> choose(const Region& region, const Frame& f) {
    auto& lines = region.lines;
    int choice = -1, best = INT_MAX;
    QPoint point = f.point - f.origin;
    for (int i = 0; i < lines.size(); ++i) {
        QRect rect = lines[i];
        int score = distance(rect, point);
        if (f.subtitle) {
            if (rect.width() < 90 || rect.height() < 10)
                continue;
            score = std::abs(rect.center().x() - region.mask.width() / 2) +
                    std::abs(rect.center().y() - point.y()) - rect.width() / 3;
        } else if (!rect.adjusted(-5, -6, 5, 6).contains(point))
            continue;
        if (!f.subtitle)
            score = score * 8 + std::abs(rect.center().y() - point.y()) + rect.height() / 6;
        if (score < best) {
            best = score;
            choice = i;
        }
    }
    if (choice < 0)
        return {};
    QVector<QRect> group{lines[choice]};
    auto brightness = [&](QRect box) {
        int total = 0, count = 0;
        for (int y = box.top(); y <= box.bottom(); ++y) {
            auto row = reinterpret_cast<const QRgb*>(f.image.constScanLine(y));
            auto mask = region.mask.constScanLine(y);
            for (int x = box.left(); x <= box.right(); ++x)
                if (mask[x] < 85) {
                    total += qGray(row[x]);
                    ++count;
                }
        }
        return count ? total / count : 0;
    };
    const int level = brightness(lines[choice]);
    for (int dir : {-1, 1}) {
        QRect last = lines[choice];
        for (int i = choice + dir; i >= 0 && i < lines.size(); i += dir) {
            QRect next = lines[i];
            int height = std::max(last.height(), next.height());
            int delta = dir * (next.center().y() - last.center().y());
            if (delta < height / 2)
                continue;
            if (delta > std::max(lines[choice].height(), last.height()) * (f.subtitle ? 2.15 : 1.58)) {
                // A short row without descenders can exaggerate the gap in centered dialogue.
                const bool centered = std::abs(next.center().x() - last.center().x()) * 4 <= height;
                const auto above = dir > 0 ? last : next;
                const bool aligned = std::abs(next.left() - last.left()) * 4 <= height &&
                                     std::abs(next.height() - last.height()) * 8 <= height &&
                                     above.width() >= 10 * height;
                if (f.subtitle || delta > height * 1.85 || !(centered || aligned))
                    break;
            }
            if (!f.subtitle && (next.top() <= 0 || next.bottom() + 1 >= region.mask.height() ||
                                std::min(last.height(), next.height()) < height * .72 ||
                                std::abs(level - brightness(next)) > 41))
                continue;
            if (std::abs(next.left() - last.left()) > height * 1.1 &&
                std::abs(next.center().x() - last.center().x()) > height * 1.8)
                continue;
            if (!f.subtitle && rowBoundary(f.image, last, next))
                break;
            // A badge beside a name can look like a short centered line above the paragraph.
            if (!f.subtitle && dir < 0 && next.left() > last.left() + height &&
                next.width() * 2 < last.width() && std::ranges::any_of(lines, [&](QRect other) {
                    return other.right() < next.left() &&
                           other.contains(last.left(), next.center().y());
                }))
                break;
            if (dir < 0)
                group.prepend(next);
            else
                group.append(next);
            last = next;
        }
    }
    return group;
}
} // namespace
quint64 signature(const QImage& image) {
    quint64 value = 1469598103934665603ULL;
    int count = 0;
    for (int y = 1; y < image.height(); y += 3) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 1; x < image.width(); x += 4) {
            if (ink(row[x]) < 182)
                continue;
            value = (value ^ quint64(y * image.width() + x)) * 1099511628211ULL;
            ++count;
        }
    }
    return count >= 3 ? value : 0;
}
// Whether there is nothing but background around the pointer.
static bool blank(const Frame& f) {
    const auto near = f.image.copy(QRect(f.point - f.origin - QPoint(30, 14), QSize(61, 29)))
                          .convertToFormat(QImage::Format_Grayscale8);
    int low = 255, high = 0;
    for (int y = 0; y < near.height(); ++y) {
        const auto [least, most] =
            std::minmax_element(near.constScanLine(y), near.constScanLine(y) + near.width());
        low = std::min<int>(low, *least);
        high = std::max<int>(high, *most);
    }
    return high - low < 16;
}
// Shapes in a picture can look like single letters, but not like words.
static bool sensible(const Block& block, QPoint point) {
    const int hit = block.indexAt(point);
    if (hit < 0)
        return false;
    auto known = [](const Token& word) { return word.key().size() > 2 && knownWord(word.key()); };
    const auto words =
        std::ranges::count_if(block.words, [](const Token& word) { return word.key().size() > 2; });
    const auto real = std::ranges::count_if(block.words, known);
    return real * 2 >= words && (real > 2 || known(block.words[hit]));
}
Block Reader::read(Frame& frame, QSize window, const std::function<QImage(QRect)>& capture) {
    auto block = read(frame);
    if (frame.subtitle || block.words.empty())
        return block;

    // A crop centred on the pointer may fit a paragraph only when hovering its middle.
    // Look farther only on sides without room for another line at the observed spacing.
    const auto first = block.words.first().box;
    int pitch = 0;
    for (const auto& word : std::as_const(block.words)) {
        const auto box = word.continuation.isEmpty() ? word.box : word.continuation;
        if (box.center().y() > first.bottom()) {
            pitch = box.center().y() - first.center().y();
            break;
        }
    }
    if (!pitch)
        return block;
    const auto area = frame.image.rect().translated(frame.origin);
    auto wider = area;
    // Limit one follow-up to eight lines per side even on a very tall display.
    const int reach = std::min(8 * pitch, 360);
    if (block.bounds.top() - area.top() <= pitch + 3)
        wider.setTop(std::min(area.top(), frame.point.y() - reach));
    if (area.bottom() - block.bounds.bottom() <= pitch + 3)
        wider.setBottom(std::max(area.bottom(), frame.point.y() + reach));
    wider &= QRect(QPoint(), window);
    if (wider == area || !wider.contains(area))
        return block;

    Frame next = frame;
    next.origin = wider.topLeft();
    next.image = capture(wider);
    if (next.image.size() != wider.size())
        return block;
    // Never splice captures. The screen may have changed while we read the first one.
    auto longer = read(next);
    const int hit = block.indexAt(frame.point), selected = longer.indexAt(frame.point);
    if (hit < 0 || selected < 0 || longer.words[selected].key() != block.words[hit].key() ||
        !longer.words[selected].box.intersects(block.words[hit].box))
        return {};
    if (longer.words.size() > block.words.size() && block.isWeakReadOf(longer) &&
        (!block.exact || longer.exact) && (block.partial || !longer.partial) &&
        (block.quality < reliableTextQuality || longer.quality >= reliableTextQuality)) {
        frame = std::move(next);
        return longer;
    }
    // Fractional scaling resamples glyphs when the crop changes size. Check their strokes
    // rather than requiring identical pixels. Games already check the latest frame in Look.
    if (frame.desktop && longer.text != block.text) {
        const TextTrack track(block, frame.image, frame.origin);
        const auto change = track.compare(next.image, next.origin);
        if (change == Change::Altered || change == Change::Gone)
            return {};
    }
    return block;
}
Block Reader::read(const Frame& f) {
    if (!api || f.image.isNull())
        return {};
    Recognizers::useOneThread();
    if (f.desktop && !f.subtitle && f.surface.pid) {
        auto [block, secret] =
            applications->read(f, [&](const Token& word) { return shows(*api, f, word); });
        if (secret || !block.words.isEmpty())
            return block;
    }
    if (!f.subtitle && !f.review) {
        auto ink = panelInk(f.image, f.point - f.origin);
        if (!ink.isNull()) {
            auto panel = f;
            panel.image = std::move(ink);
            auto reading = f.desktop ? readDocument(*recognizers, panel) : readPicture(panel, {});
            if (reading.quality >= reliableTextQuality && sensible(reading, f.point))
                return reading;
        }
    }
    // Pictures and videos inside an application read like a game.
    Block flat;
    if (f.desktop) {
        flat = readDocument(*recognizers, f);
        if (flat.words.isEmpty() && blank(f))
            return {};
        if (!f.fallback || (!flat.words.isEmpty() && flat.quality >= 76))
            return flat;
    }
    auto block = readPicture(f, std::move(flat));
    return f.desktop && !sensible(block, f.point) ? Block{} : block;
}
Block Reader::readPicture(const Frame& f, Block flat) {
    auto unfamiliar = [&](const Token& word) {
        auto key = word.key();
        return key.size() >= 3 && word.text != word.text.toUpper() &&
               !api->IsValidWord(key.toUtf8().constData()) &&
               !api->IsValidWord(word.text.toUtf8().constData());
    };
    const QPoint point = f.point - f.origin;
    bool divider = false;
    auto recognize = [&](const Region& region, const QImage& filtered = QImage{},
                         bool singleBand = false, int bias = 0) -> Block {
        if (divider)
            return {};
        Frame view = f;
        if (!filtered.isNull())
            view.image = filtered;
        auto lines = choose(region, view);
        Block block;
        int reliable = 0;
        // A descender or background stroke can make one wrapped row look
        // taller. Keep the same minimum scale across aligned lines.
        const bool enlargeGroup =
            !singleBand && !f.subtitle &&
            std::any_of(lines.cbegin(), lines.cend(), [](QRect r) { return r.height() < 26; });
        int previousWords = 0;
        QRect previous;
        for (auto r : lines) {
            if (!f.subtitle && r.top() <= point.y() && point.y() <= r.bottom()) {
                r = cell(region.mask, r, point.x(), singleBand);
                if (r.isEmpty()) {
                    divider = true;
                    break;
                }
            }
            constexpr int pad = 9;
            int factor = r.height() < 17                                     ? 3
                         : (enlargeGroup || (f.subtitle && r.height() < 26)) ? 2
                                                                             : 1;
            if (f.review && r.contains(point))
                factor = std::clamp((f.review == 1 ? 60 : 46) / r.height(), 1, 4);
            QImage strip(r.width() + 2 * pad, r.height() + 2 * pad, QImage::Format_Grayscale8);
            strip.fill(255);
            for (int y = 0; y < r.height(); ++y) {
                auto src = region.mask.constScanLine(r.top() + y) + r.left();
                auto dst = strip.scanLine(y + pad) + pad;
                if (bias)
                    std::transform(src, src + r.width(), dst,
                                   [bias](int value) { return std::clamp(value + bias, 0, 255); });
                else
                    std::copy_n(src, r.width(), dst);
            }
            if (factor > 1)
                strip =
                    strip.scaled(strip.size() * factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                        .convertToFormat(QImage::Format_Grayscale8);
            const auto line = readLine(*api, strip, r, factor, point.x(), pad);
            if (line.onDivider && r.contains(point)) {
                divider = true;
                break;
            }
            if (!f.subtitle && !block.words.isEmpty()) {
                const auto join = joinRows(block, previousWords, line.words, previous, r, lines.size());
                if (join == Join::Separate) {
                    if (block.indexAt(f.point) >= 0)
                        break;
                    block = {};
                    reliable = 0;
                } else if (join == Join::Inferred)
                    block.inferred = true;
            }
            const auto lineStart = block.words.size();
            for (const auto& word : line.words) {
                const auto& token = word.text;
                if (!token.contains(QRegularExpression("[A-Za-z0-9]"))) {
                    static const QRegularExpression separator(R"(^[-:;|/\x{2013}\x{2014}]$)");
                    if (block.words.size() > lineStart && separator.match(token).hasMatch()) {
                        block.text += " " + token;
                        block.words.last().text += " " + token;
                        block.words.last().end = block.text.size();
                    }
                    continue;
                }
                const int confidence = word.confidence;
                if (confidence > 55)
                    ++reliable;
                const auto box = word.box.translated(f.origin);
                if (lineStart > 0 && block.words.size() == lineStart && token.front().isLower()) {
                    auto& prev = block.words.back();
                    if (prev.text.endsWith('-') && prev.continuation.isEmpty()) {
                        const auto joined = prev.text.chopped(1) + token;
                        auto plain = joined.toLower();
                        while (!plain.isEmpty() && !plain.back().isLetter())
                            plain.chop(1);
                        if (api->IsValidWord(plain.toUtf8().constData())) {
                            block.text.truncate(prev.start);
                            block.text += joined;
                            prev.text = joined;
                            prev.end = block.text.size();
                            prev.confidence = std::min(prev.confidence, confidence);
                            prev.continuation = box;
                            block.bounds |= box;
                            continue;
                        }
                    }
                }
                // Tesseract can group both sides of a typographic dash into one word.
                static const QRegularExpression dash(R"([\x{2013}\x{2014}])");
                auto at = token.indexOf(dash);
                if (at > 0 && at + 1 < token.size()) {
                    int x = box.width() * at / token.size();
                    int skip = box.width() * (at + 1) / token.size();
                    block.append(token.left(at + 1), QRect(box.topLeft(), QSize(x, box.height())));
                    block.words.back().confidence = confidence;
                    block.append(token.mid(at + 1), box.adjusted(skip, 0, 0, 0));
                    if (confidence > 55)
                        ++reliable;
                } else
                    block.append(token, box);
                block.words.back().confidence = confidence;
            }
            previous = r;
            previousWords = block.words.size() - lineStart;
        }
        api->Clear();
        if (divider || reliable * 2 < block.words.size() ||
            (f.subtitle && (reliable < 3 || reliable * 4 < block.words.size() * 3)))
            return {};
        if (!f.subtitle) {
            splitReadout(block, f.point);
            splitHeading(block, f.point);
        }
        if (block.words.empty())
            return {};
        int hit = block.indexAt(f.point);
        if (!f.subtitle && hit < 0)
            return {};
        int score = 0, weakest = 100;
        bool verifySpelling = false;
        int first = 0, last = block.words.size() - 1;
        static const QRegularExpression broken(R"([a-zA-Z][^\w'’.,!?-]+[a-zA-Z]|^[^\w]{3}|[^\w]{4})");
        for (int i = 0; i < block.words.size(); i++) {
            auto& word = block.words[i];
            auto key = word.key();
            if (key.isEmpty() || broken.match(word.text).hasMatch()) {
                if (f.subtitle)
                    return {};
                word.confidence = 0;
            }
            if (key.size() >= 3 && !api->IsValidWord(key.toUtf8().constData())) {
                if (key.size() >= 5 && word.text.front().isLower() && word.confidence < 90)
                    word.confidence -= 18;
                // A bright object can erase a few letters while Tesseract remains
                // confident. Require corroboration for unfamiliar spellings, but
                // keep names and abbreviations that repeat across frames.
                if (!f.subtitle && unfamiliar(word))
                    verifySpelling = true;
            }
            // Broken neighbours should not veto a clear word or become its context.
            if (f.subtitle) {
                if (hit == i && word.confidence < 36)
                    return {};
                continue;
            }
            if (word.confidence < 42) {
                if (hit == i)
                    return {};
                if (i < hit)
                    first = i + 1;
                else
                    last = std::min(last, i - 1);
            }
        }
        if (first > 0 || last + 1 < block.words.size()) {
            Block intact;
            intact.partial = true;
            intact.inferred = block.inferred;
            for (int i = first; i <= last; ++i)
                intact.append(block.words[i]);
            block = std::move(intact);
            hit -= first;
        }
        for (const auto& word : block.words) {
            weakest = std::min(weakest, word.confidence);
            score += word.confidence;
        }
        block.quality = score / block.words.size();
        if (hit >= 0) {
            int confidence = block.words[hit].confidence;
            block.quality = (block.quality + confidence * 2) / 3;
            block.quality -= std::max(0, 82 - weakest) / 2;
        }
        // A readable full line may enter temporal confirmation even when a shadow crosses the selected
        // word.
        if (singleBand && !verifySpelling && block.words.size() > 1 && hit >= 0 &&
            block.words[hit].confidence >= 48)
            block.quality = std::max(70, block.quality);
        if (verifySpelling) {
            if (block.words.size() == 1 && block.quality < 55)
                return {};
            block.quality = std::min(block.quality, reliableTextQuality - 1);
        }
        return block;
    };
    if (f.subtitle)
        return recognize(findLines(f));
    if (f.review) {
        auto region = textLines(f.image, point);
        // On a fresh capture, include a continuation that a cursor or
        // transient overlay may have separated from the hovered line.
        for (int i = 0; i < region.lines.size(); ++i) {
            auto r = region.lines[i];
            if (!r.adjusted(-4, -4, 4, 4).contains(point))
                continue;
            const int h = r.height();
            for (auto other : region.lines) {
                if (std::abs(other.center().y() - r.center().y()) > h / 4 ||
                    std::abs(other.height() - h) > h / 3)
                    continue;
                int edge = other.left() > r.right() ? r.right() : r.left();
                if (std::abs(edge - point.x()) <= h &&
                    r.adjusted(-2 * h, 0, 2 * h, 0).intersects(other))
                    r |= other;
            }
            region.lines[i] = r;
            break;
        }
        auto expanded = recognize(region, {}, false, f.review == 1 ? -24 : 24);
        if (!expanded.words.isEmpty())
            return expanded;
    }
    Block best = std::move(flat);
    bool triedLocal = false;
    // Later contrast passes can report a high-confidence suffix of an
    // occluded word. Retain the extent seen in the original image.
    QRect extent;
    auto clipped = [&](const Block& result) {
        return !extent.isEmpty() && (result.bounds.left() - extent.left() > extent.height() ||
                                     extent.right() - result.bounds.right() > extent.height());
    };
    auto consider = [&](Block option) {
        if (option.words.isEmpty())
            return;
        if (clipped(option)) {
            option.partial = true;
            auto hit = option.indexAt(f.point);
            if (hit >= 0 && (hit == 0 || hit == option.words.size() - 1) &&
                unfamiliar(option.words[hit]))
                return;
        }
        // A clean first line alone can score higher than the same line plus a
        // less certain continuation. Keep the full reading for confirmation.
        if (best.quality >= 70 && best.words.size() > option.words.size() &&
            best.text.startsWith(option.text + ' ') &&
            best.words[option.words.size()].box.top() > best.words[option.words.size() - 1].box.top())
            return;
        if (!best.words.empty() && !best.partial && option.partial && best.quality >= 70)
            return;
        if (option.text == best.text) {
            if (std::none_of(best.words.cbegin(), best.words.cend(), unfamiliar))
                best.quality = std::max({best.quality, option.quality, 80});
        } else if (best.words.isEmpty() || option.quality > best.quality)
            best = std::move(option);
    };
    auto recoverBand = [&] {
        QRect known;
        if (!best.partial && best.quality >= reliableTextQuality) {
            for (const auto& word : best.words)
                if (word.box.top() <= f.point.y() && word.box.bottom() >= f.point.y())
                    known |= word.box.translated(-f.origin);
        }
        auto band = inkBand(f.image, point, known);
        if (band.lines.empty())
            return;
        auto option = recognize(band, {}, true);
        extent = band.lines.front().translated(f.origin);
        if (best.words.empty() || best.quality < reliableTextQuality) {
            // Vary only the antialiasing threshold. A repeated spelling from
            // one image is insufficient to validate an unfamiliar word.
            for (int delta : {32, -32}) {
                if (!option.words.isEmpty() && option.quality >= reliableTextQuality && !option.partial)
                    break;
                auto reading = recognize(band, {}, true, delta);
                if (reading.words.empty())
                    continue;
                if (reading.text == option.text && !reading.partial && !option.partial &&
                    reading.quality >= 60 && option.quality >= 60 &&
                    std::none_of(reading.words.cbegin(), reading.words.cend(), unfamiliar))
                    option.quality = std::max(80, option.quality);
                else if (option.words.empty() || (reading.quality > option.quality && !reading.partial))
                    option = std::move(reading);
            }
        }
        if (option.words.empty())
            return;
        if (clipped(option))
            option.partial = true;
        if (!best.words.empty() && clipped(best) &&
            (option.partial || option.quality < reliableTextQuality))
            best.partial = true;
        if (best.words.empty()) {
            best = std::move(option);
            return;
        }
        auto hit = best.indexAt(f.point);
        auto n = option.indexAt(f.point);
        if (hit < 0 || n < 0 ||
            (option.words[n].key() != best.words[hit].key() && best.quality >= reliableTextQuality))
            return;
        if (option.quality >= reliableTextQuality && !option.partial &&
            (best.partial || best.quality < reliableTextQuality ||
             (!known.isEmpty() && option.bounds.width() > known.width() + known.height() / 2 &&
              option.quality >= best.quality - 10))) {
            best = std::move(option);
        }
    };
    OutlinedText letters(f.image, point);
    if (letters.ink) {
        for (auto mode : {Projection::Core, Projection::Outline, Projection::HighContrast}) {
            auto filtered = letters.project(f.image, mode);
            auto candidate = recognize(textLines(filtered, point), filtered);
            consider(candidate);
            if (!best.words.empty() && best.quality >= 90)
                return best;
        }
    }
    if (!letters.ink) {
        triedLocal = true;
        consider(recognize(textLines(f.image, point)));
        recoverBand();
        if (!best.words.empty() && best.quality >= 80)
            return best;
    }
    auto cleaned = isolateInk(f.image, point);
    if (!cleaned.isNull()) {
        consider(recognize(textLines(cleaned, point)));
        if (!best.words.empty() && best.quality >= 86)
            return best;
    }
    if (!triedLocal && (best.words.empty() || best.quality < 80)) {
        consider(recognize(textLines(f.image, point)));
        recoverBand();
    }
    if (best.words.isEmpty() || best.quality < 76) {
        for (bool alternate : {false, true}) {
            auto filtered = recoverStrokes(f.image, point, alternate);
            if (!filtered.isNull())
                consider(recognize(textLines(filtered, point), filtered));
            if (!best.words.empty() && best.quality >= 80)
                break;
        }
    }
    // Menus inside a game read like a document.
    if (f.fallback && !f.desktop && (best.words.isEmpty() || best.quality < reliableTextQuality))
        consider(readDocument(*recognizers, f));
    return best;
}
} // namespace glim
