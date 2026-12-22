#include "document.h"
#include "lexicon.h"
#include <QRegularExpression>
#include <algorithm>
#include <climits>
#include <numeric>
#include <tesseract/baseapi.h>
#include <tesseract/resultiterator.h>

namespace glim {
namespace {
// Interface text is usually 11 to 20 pixels high. The model expects about twice that.
constexpr int scale = 2;

QImage enlarged(const QImage& image, int factor) {
    return image.scaled(image.size() * factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Grayscale8);
}

// Dark text on a light background, judged around the pointer.
QImage normalized(const Frame& f) {
    auto gray = f.image.convertToFormat(QImage::Format_Grayscale8);
    const auto near =
        QRect(f.point - f.origin - QPoint(80, 12), QSize(160, 24)).intersected(gray.rect());
    int light = 0, count = 0;
    for (int y = near.top(); y <= near.bottom(); ++y)
        for (int x = near.left(); x <= near.right(); ++x, ++count)
            light += gray.constScanLine(y)[x] > 127;
    if (light * 2 < count)
        gray.invertPixels();
    return gray;
}

QVector<QRect> layout(tesseract::TessBaseAPI& api) {
    QVector<QRect> pieces;
    api.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    std::unique_ptr<tesseract::PageIterator> it(api.AnalyseLayout());
    if (!it)
        return pieces;
    do {
        int l, t, r, b;
        if (it->BoundingBox(tesseract::RIL_TEXTLINE, &l, &t, &r, &b))
            pieces.append(QRect(QPoint(l, t), QPoint(r - 1, b - 1)));
    } while (it->Next(tesseract::RIL_TEXTLINE));
    // Sparse layout can cut one line at a wide word space.
    std::sort(pieces.begin(), pieces.end(), [](QRect a, QRect b) { return a.left() < b.left(); });
    for (int i = 0; i < pieces.size(); ++i)
        for (int j = i + 1; j < pieces.size();) {
            const auto a = pieces[i], b = pieces[j];
            const int low = std::min(a.height(), b.height()), high = std::max(a.height(), b.height());
            const int overlap = std::min(a.bottom(), b.bottom()) - std::max(a.top(), b.top());
            if (overlap * 2 > low && low * 2 > high && b.left() - a.right() < low) {
                pieces[i] = a | b;
                pieces.removeAt(j);
                j = i + 1;
            } else
                ++j;
        }
    std::sort(pieces.begin(), pieces.end(), [](QRect a, QRect b) { return a.top() < b.top(); });
    return pieces;
}

QVector<QRect> paragraph(const QVector<QRect>& lines, QPoint point, int bottom) {
    int hit = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const int pad = std::max(6, lines[i].height() / 4);
        if (lines[i].adjusted(-pad, -pad, pad, pad).contains(point) &&
            (hit < 0 || std::abs(lines[i].center().y() - point.y()) <
                            std::abs(lines[hit].center().y() - point.y())))
            hit = i;
    }
    if (hit < 0)
        return {};
    // The next line of the same column in one direction, if it can belong to this text.
    auto neighbour = [&](int from, int step) {
        const auto line = lines[from];
        for (int i = from + step; i >= 0 && i < lines.size(); i += step) {
            const auto next = lines[i];
            const int size = std::max(line.height(), next.height());
            const int distance = std::abs(next.center().y() - line.center().y());
            if (distance * 4 > size * 7)
                break;
            const bool aligned = std::abs(next.left() - line.left()) < size * 3 / 2 ||
                                 std::abs(next.center().x() - line.center().x()) < size;
            if (distance * 2 > size && aligned && next.top() > 0 && next.bottom() + 1 < bottom &&
                std::min(line.height(), next.height()) * 3 >= size * 2)
                return i;
        }
        return -1;
    };
    auto spacing = [&](int a, int b) {
        return std::abs(lines[a].center().y() - lines[b].center().y());
    };
    // Lines of one paragraph are evenly spaced. A heading or a new paragraph sits farther away.
    int pitch = INT_MAX;
    for (int step : {-1, 1})
        if (int next = neighbour(hit, step); next >= 0) {
            pitch = std::min(pitch, spacing(hit, next));
            if (int after = neighbour(next, step); after >= 0)
                pitch = std::min(pitch, spacing(next, after));
        }
    QVector<QRect> group{lines[hit]};
    for (int step : {-1, 1})
        for (int from = hit, next; (next = neighbour(from, step)) >= 0; from = next) {
            if (spacing(from, next) * 8 > pitch * 9)
                break;
            step < 0 ? group.prepend(lines[next]) : group.append(lines[next]);
        }
    return group;
}
struct Line {
    QVector<Token> words;
    int unknown = 0, confidence = 0;
    bool betterThan(const Line& other) const {
        return unknown != other.unknown ? unknown < other.unknown : confidence > other.confidence;
    }
};

Line recognize(tesseract::TessBaseAPI& api, const QImage& gray, QRect area, int factor) {
    Line line;
    const auto image = enlarged(gray.copy(area), factor);
    api.SetImage(image.constBits(), image.width(), image.height(), 1, image.bytesPerLine());
    if (api.Recognize(nullptr))
        return line;
    std::unique_ptr<tesseract::ResultIterator> it(api.GetIterator());
    if (!it)
        return line;
    do {
        int l, t, r, b;
        std::unique_ptr<char[]> value(it->GetUTF8Text(tesseract::RIL_WORD));
        if (!value || !it->BoundingBox(tesseract::RIL_WORD, &l, &t, &r, &b))
            continue;
        const auto text = QString::fromUtf8(value.get()).trimmed();
        static const QRegularExpression readable("[\\p{L}\\p{N}]");
        if (!text.contains(readable))
            continue;
        Token word;
        word.text = text;
        word.box = {area.x() + l / factor, area.y(), std::max(1, (r - l) / factor), area.height()};
        word.confidence = qRound(it->Confidence(tesseract::RIL_WORD));
        line.confidence += word.confidence;
        const auto key = word.key();
        line.unknown += key.size() > 2 && !knownWord(key);
        line.words.append(word);
    } while (it->Next(tesseract::RIL_WORD));
    if (!line.words.isEmpty())
        line.confidence /= line.words.size();
    return line;
}

// Neighbouring buttons or table cells can share a layout line. Keep the run nearest to x.
QVector<Token> run(const QVector<Token>& words, int x) {
    QVector<Token> best, current;
    int nearest = INT_MAX;
    for (int i = 0; i < words.size(); ++i) {
        current.append(words[i]);
        if (i + 1 < words.size() &&
            words[i + 1].box.left() - words[i].box.right() < words[i].box.height() * 5 / 4)
            continue;
        const int distance =
            std::max({current.first().box.left() - x, 0, x - current.last().box.right()});
        if (distance < nearest) {
            nearest = distance;
            best = current;
        }
        current.clear();
    }
    return best;
}
} // namespace

bool shows(tesseract::TessBaseAPI& api, const Frame& f, const Token& word) {
    const auto wanted = word.key();
    if (wanted.size() < 3)
        return true;
    const auto gray = normalized(f);
    api.SetPageSegMode(tesseract::PSM_SINGLE_LINE);
    const auto area = word.box.translated(-f.origin).adjusted(-3, -2, 3, 2).intersected(gray.rect());
    if (area.isEmpty())
        return false;
    QString seen;
    for (const auto& part : recognize(api, gray, area, scale).words)
        seen += part.key();
    api.Clear();
    // Edit distance over the longer word. Half of the letters must agree.
    QVector<int> row(seen.size() + 1);
    std::iota(row.begin(), row.end(), 0);
    for (int i = 1; i <= wanted.size(); ++i) {
        int diagonal = std::exchange(row[0], i);
        for (int j = 1; j <= seen.size(); ++j) {
            const int replace = diagonal + (wanted[i - 1] != seen[j - 1]);
            diagonal = row[j];
            row[j] = std::min({replace, row[j] + 1, row[j - 1] + 1});
        }
    }
    return row.last() * 2 <= std::max(wanted.size(), seen.size());
}

Block readDocument(tesseract::TessBaseAPI& api, const Frame& f) {
    const auto gray = normalized(f);
    const auto page = enlarged(gray, scale);
    const auto point = f.point - f.origin;
    api.SetImage(page.constBits(), page.width(), page.height(), 1, page.bytesPerLine());
    const auto lines = paragraph(layout(api), point * scale, page.height());
    api.SetPageSegMode(tesseract::PSM_SINGLE_LINE);
    Block block;
    bool unfamiliar = false;
    for (const auto& line : lines) {
        const auto area = QRect(line.topLeft() / scale, line.size() / scale)
                              .adjusted(-4, -3, 4, 3)
                              .intersected(gray.rect());
        // A review reads at another size, so an accidental spelling does not repeat.
        const int size = scale + std::min(f.review, 2);
        auto reading = recognize(api, gray, area, size);
        // A second size settles most unfamiliar spellings, such as an l read as an exclamation mark.
        if (reading.unknown)
            if (auto second = recognize(api, gray, area, size + 1); second.betterThan(reading))
                reading = second;
        unfamiliar |= reading.unknown > 0;
        for (auto& word : run(reading.words, point.x())) {
            word.box.translate(f.origin);
            block.append(word);
        }
    }
    api.Clear();
    const int hit = block.indexAt(f.point);
    if (hit < 0)
        return {};
    int sum = 0;
    for (const auto& word : block.words)
        sum += word.confidence;
    block.quality = (sum / int(block.words.size()) + 2 * block.words[hit].confidence) / 3;
    // Below 78 the engine waits for a second reading before it shows a word.
    if (unfamiliar)
        block.quality = std::min(block.quality, 77);
    return block;
}
} // namespace glim
