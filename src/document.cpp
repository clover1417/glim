#include "document.h"
#include "lexicon.h"
#include "meaning.h"
#include <QCryptographicHash>
#include <QKeySequence>
#include <QRegularExpression>
#include <algorithm>
#include <array>
#include <climits>
#include <numeric>
#include <tesseract/baseapi.h>
#include <tesseract/resultiterator.h>

namespace glim {
bool rowBoundary(const QImage& image, QRect first, QRect second) {
    if (first.top() > second.top())
        std::swap(first, second);
    const int left = std::max(first.left(), second.left());
    const int right = std::min(first.right(), second.right());
    if (left >= right)
        return false;
    for (int y = first.bottom(); y < second.top(); ++y) {
        int lighter = 0, darker = 0;
        for (int x = left; x <= right; ++x) {
            const int change = qGray(image.pixel(x, y + 1)) - qGray(image.pixel(x, y));
            lighter += change >= 12;
            darker += change <= -12;
        }
        if (std::max(lighter, darker) * 4 >= (right - left + 1) * 3)
            return true;
    }
    // Touching chat bubbles have no gap across the common width. Look for the two
    // outside edges inset by the same padding from their respective last letters.
    auto edge = [&](QRect row) {
        const int y = row.center().y();
        const int end = std::min(image.width() - 1, row.right() + 2 * row.height());
        for (int x = row.right() + 3; x <= end; ++x) {
            int step = 0;
            for (int dy : {-row.height() / 4, 0, row.height() / 4}) {
                const int diff = qGray(image.pixel(x, y + dy)) - qGray(image.pixel(x - 1, y + dy));
                step += (diff >= 12) - (diff <= -12);
            }
            if (std::abs(step) == 3)
                return x;
        }
        return -1;
    };
    if (std::abs(first.right() - second.right()) >= 4 && image.rect().contains(first) &&
        image.rect().contains(second)) {
        const int a = edge(first), b = edge(second);
        return a >= 0 && b >= 0 && a != b && std::abs((a - first.right()) - (b - second.right())) <= 3;
    }
    return false;
}
namespace {
// Interface text is usually 11 to 20 pixels high. The model expects about twice that.
constexpr int scale = 2;
// The lengths of the pieces a line is cut into, in line heights. Sixteen are about 35 letters.
constexpr int shortest = 7, longest = 16;
// What a line gets above and below its letters.
constexpr int room = 3;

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

// Letters are made of thin strokes, whatever their colour. An icon or a picture has a filled square.
bool filled(const QImage& gray, QRect box, int side) {
    const auto around = box.adjusted(-3, -3, 3, 3).intersected(gray.rect());
    std::array<int, 256> ring{};
    int total = 0;
    auto take = [&](int x, int y) {
        ++ring[gray.constScanLine(y)[x]];
        ++total;
    };
    for (int x = around.left(); x <= around.right(); ++x) {
        take(x, around.top());
        take(x, around.bottom());
    }
    for (int y = around.top(); y <= around.bottom(); ++y) {
        take(around.left(), y);
        take(around.right(), y);
    }
    int ground = 0;
    for (int seen = ring[0]; seen * 2 < total; seen += ring[++ground])
        ;
    int contrast = 0;
    for (int y = box.top(); y <= box.bottom(); ++y)
        for (int x = box.left(); x <= box.right(); ++x)
            contrast = std::max(contrast, std::abs(gray.constScanLine(y)[x] - ground));
    // The side of the largest filled square that ends at each pixel.
    QVector<int> above(box.width() + 1), row(box.width() + 1);
    for (int y = box.top(); y <= box.bottom(); ++y) {
        const auto* line = gray.constScanLine(y) + box.left();
        for (int x = 0; x < box.width(); ++x) {
            const bool ink = std::abs(line[x] - ground) * 2 > contrast;
            row[x + 1] = ink ? 1 + std::min({above[x], above[x + 1], row[x]}) : 0;
            if (row[x + 1] >= side)
                return true;
        }
        std::swap(above, row);
    }
    return false;
}

// Sparse layout sometimes gives a complete line the height of two lines
// when the crop cuts through the next one. A band of paper between the two
// lets us drop just the clipped edge before comparing row sizes and spacing.
static void trimFragment(const QImage& page, QRect& line) {
    const bool top = line.top() == 0;
    if ((!top && line.bottom() + 1 != page.height()) || line.height() < 20)
        return;
    int blank = 0;
    for (int i = 0; i < line.height() * 2 / 3; ++i) {
        const int y = top ? line.top() + i : line.bottom() - i;
        const auto* start = page.constScanLine(y) + line.left();
        auto [low, high] = std::minmax_element(start, start + line.width());
        if (*high - *low < 12) {
            ++blank;
            continue;
        }
        if (blank * 6 >= line.height() && (i - blank) * 4 <= line.height()) {
            if (top)
                line.setTop(y);
            else
                line.setBottom(y);
            return;
        }
        blank = 0;
    }
}
QVector<QRect> layout(tesseract::TessBaseAPI& api, const QImage& page, QVector<QRect>& words) {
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
    it->Begin();
    do {
        int l, t, r, b;
        if (it->BoundingBox(tesseract::RIL_WORD, &l, &t, &r, &b))
            words.append(QRect(QPoint(l, t), QPoint(r - 1, b - 1)).intersected(page.rect()));
    } while (it->Next(tesseract::RIL_WORD));
    for (auto& piece : pieces) {
        piece &= page.rect();
        if (piece.isEmpty())
            continue;
        trimFragment(page, piece);
        QRect text;
        bool pictures = false;
        for (const auto& word : std::as_const(words))
            if (piece.contains(word.center())) {
                const bool picture = filled(page, word, std::max(8, piece.height() * 2 / 5));
                pictures |= picture;
                if (!picture)
                    text |= word;
            }
        if (pictures)
            piece = text;
    }
    pieces.removeIf([](QRect piece) { return piece.isEmpty(); });
    std::sort(words.begin(), words.end(), [](QRect a, QRect b) { return a.left() < b.left(); });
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

// Lists can clip a preview at the right edge and start the same sentence again below it.
bool restartsSentence(const QVector<Token>& words, const QVector<Token>& row) {
    const int start = std::max(0, int(words.size() - row.size()));
    for (int i = start; i + 3 <= words.size(); ++i) {
        if (i && !endsSentence(words[i - 1].text))
            continue;
        if (std::equal(words.cbegin() + i, words.cend(), row.cbegin(),
                       [](const Token& a, const Token& b) { return a.text == b.text; }))
            return true;
    }
    return false;
}

bool loose(QRect a, QRect b) {
    const int distance = std::abs(a.center().y() - b.center().y());
    return distance * 4 > std::max(a.height(), b.height()) * 7;
}

QVector<QRect> paragraph(const QVector<QRect>& lines, QPoint point, const QImage& gray) {
    int hit = -1;
    for (int i = 0; i < lines.size(); ++i) {
        // A word reaches as far as Block::indexAt lets it, measured from the box with its room.
        const int pad = scale * (room + std::clamp((lines[i].height() / scale + 2 * room) / 4, 4, 6));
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
            const int left = std::abs(next.left() - line.left());
            const int center = std::abs(next.center().x() - line.center().x());
            if (next.right() < line.left() || next.left() > line.right() || distance * 2 <= size ||
                distance * 5 > size * 13 || next.top() <= 0 ||
                next.bottom() + 1 >= gray.height() * scale ||
                std::min(line.height(), next.height()) * 3 < size * 2)
                continue;
            // Short letters can leave more white space. Require closer alignment across it.
            const bool aligned =
                loose(line, next)
                    ? std::min(left, center) * 4 <= size ||
                          (left <= size && std::min(line.width(), next.width()) >= 9 * size)
                    : left < size * 3 / 2 || center < size;
            if (!aligned)
                continue;
            auto pixels = [](QRect r) { return QRect(r.topLeft() / scale, r.size() / scale); };
            return rowBoundary(gray, pixels(line), pixels(next)) ? -1 : i;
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
            if (spacing(from, next) * 8 > pitch * 9 + scale * 8)
                break;
            step < 0 ? group.prepend(lines[next]) : group.append(lines[next]);
        }
    return group;
}

// Cuts a line at its widest spaces, so that several cores can share it.
QVector<QRect> divided(QRect line, const QVector<QRect>& words) {
    QVector<QRect> pieces;
    const int height = line.height();
    int left = line.left();
    while (line.right() - left > height * longest) {
        int cut = -1, widest = height / 6, end = left;
        for (const auto& word : words) {
            if (!line.contains(word.center()) || word.right() < left)
                continue;
            const int gap = word.left() - end, middle = end + gap / 2;
            end = std::max(end, word.right());
            if (middle - left > height * longest)
                break;
            if (middle - left >= height * shortest && gap > widest) {
                widest = gap;
                cut = middle;
            }
        }
        if (cut < 0)
            break;
        pieces.append(QRect(QPoint(left, line.top()), QPoint(cut - 1, line.bottom())));
        left = cut;
    }
    pieces.append(QRect(QPoint(left, line.top()), line.bottomRight()));
    // Room around the line, but none at a cut, where the next letter is close.
    for (auto& piece : pieces)
        piece = QRect(piece.topLeft() / scale, piece.size() / scale).adjusted(0, -room, 0, room);
    pieces.first().adjust(-4, 0, 0, 0);
    pieces.last().adjust(0, 0, 4, 0);
    return pieces;
}

struct Line {
    QVector<Token> words;
    int unknown = 0, confidence = 0;
    bool divided = false;
    bool betterThan(const Line& other) const {
        return unknown != other.unknown ? unknown < other.unknown : confidence > other.confidence;
    }
    const Token* at(QPoint point) const {
        for (const auto& word : words)
            if (word.box.adjusted(-3, -3, 3, 3).contains(point))
                return &word;
        return nullptr;
    }
};

QRect capitalI(const tesseract::PageIterator& it, const QImage& image, QRect box, int pad) {
    int x1, y1, x2, y2;
    if (box.isEmpty() || !image.rect().contains(box) ||
        !it.Baseline(tesseract::RIL_WORD, &x1, &y1, &x2, &y2))
        return {};
    float height, below, above;
    it.RowAttributes(&height, &below, &above);
    const int cap = qRound(height + below); // Descenders are negative.
    if (cap <= 0)
        return {};
    // Tesseract sometimes puts the space before a thin letter inside its box.
    const auto* row = image.constScanLine(box.center().y());
    const int end = std::min(image.width(), box.right() + 1 + cap / 4);
    const int x = std::min_element(row + box.left(), row + end) - row;
    const int threshold = (row[x] + image.constScanLine(0)[x]) / 2;
    int top = box.center().y(), bottom = top;
    while (top > pad && image.constScanLine(top - 1)[x] < threshold)
        --top;
    while (bottom < image.height() - pad && image.constScanLine(bottom)[x] < threshold)
        ++bottom;
    if (top <= pad || bottom >= image.height() - pad || std::abs(bottom - (y1 + y2) / 2) * 10 > cap ||
        (bottom - top) * 5 < cap * 4 || (bottom - top) * 10 > cap * 11)
        return {};
    int left = x, right = x;
    while (left > 0 && row[left - 1] < threshold)
        --left;
    while (right < image.width() && row[right] < threshold)
        ++right;
    if ((right - left) * 4 > bottom - top)
        return {};
    return {left, top, right - left, bottom - top};
}

bool divider(const tesseract::PageIterator& it, const QImage& image, int left, int right, int pad) {
    int x1, y1, x2, y2;
    if (!it.Baseline(tesseract::RIL_WORD, &x1, &y1, &x2, &y2))
        return false;
    const int base = (y1 + y2) / 2;
    const int top = pad + (base - pad) / 3;
    const int bottom = std::min(image.height() - pad, base + (base - pad) / 8);
    if (top < pad || bottom <= top)
        return false;
    for (int x = std::max(0, left); x < std::min(image.width(), right); ++x) {
        int y = top;
        while (y < bottom && image.constScanLine(y)[x] < 151)
            ++y;
        if (y == bottom)
            return true;
    }
    return false;
}

Line recognize(tesseract::TessBaseAPI& api, const QImage& gray, QRect area, int factor, int x) {
    Line line;
    const auto image = enlarged(gray.copy(area), factor);
    auto result = readLine(api, image, area, factor, x);
    line.divided = result.divided;
    line.words = std::move(result.words);
    static const QRegularExpression readable("[\\p{L}\\p{N}]");
    line.words.removeIf([](const Token& word) { return !word.text.contains(readable); });
    for (const auto& word : std::as_const(line.words)) {
        line.confidence += word.confidence;
        const auto key = word.key();
        line.unknown += key.size() > 2 && !knownWord(key);
    }
    if (!line.words.isEmpty())
        line.confidence /= line.words.size();
    return line;
}

bool shortcut(const QString& text) {
    return text.contains('+') &&
           QKeySequence::fromString(text).toString(QKeySequence::PortableText) == text;
}

// Neighbouring buttons or table cells can share a layout line. Keep the run nearest to x.
QVector<Token> run(const QVector<Token>& words, int x) {
    QVector<Token> best, current;
    int nearest = INT_MAX;
    for (int i = 0; i < words.size(); ++i) {
        current.append(words[i]);
        if (i + 1 < words.size()) {
            const int gap = words[i + 1].box.left() - words[i].box.right() - 1;
            const int height = std::max(6, words[i].box.height() - 2 * room);
            if (gap * 5 < height * 4 && !(gap * 2 >= height && shortcut(words[i + 1].text)))
                continue;
        }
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

Join joinRows(const Block& block, int previousWords, const QVector<Token>& row, QRect above,
              QRect below, int count) {
    if (previousWords <= 0 || row.isEmpty() || block.words.empty())
        return Join::Separate;
    const auto& start = block.words[block.words.size() - previousWords];
    const auto& last = block.words.last();
    const auto& next = row.first();
    const bool upper = next.text.front().isUpper();
    const bool lower = next.text.front().isLower();
    const bool finished = endsSentence(last.text);
    const bool ending = endsSentence(row.last().text);
    const bool spaced = loose(above, below);
    const int h = std::max(above.height(), below.height());
    const int gap = below.center().y() - above.center().y();
    const bool aligned = std::abs(above.left() - below.left()) * 3 <= h;
    const bool compact = previousWords <= 4 && row.size() <= 4;
    const bool continues = isParticle(last.key()) || last.text.endsWith(',') ||
                           last.text.endsWith('-') || (!finished && last.text.endsWith('.'));

    // Repeated short captions, numbered objectives and speaker labels are independent hits.
    static const QRegularExpression marker(R"(^(?:\d+[.)]|\[\d+/\d+\]|\p{L}+:\s*)$)");
    if (marker.match(start.text).hasMatch() && marker.match(next.text).hasMatch())
        return Join::Separate;
    if (previousWords <= 3 && last.text.endsWith(':') && upper)
        return Join::Separate;
    if (!continues && !finished && !ending && compact && count >= 3 && aligned) {
        auto capital = [](const Token& word) { return word.text.front().isUpper(); };
        const bool titles =
            std::all_of(block.words.cend() - previousWords, block.words.cend(), capital) &&
            std::ranges::all_of(row, capital);
        const bool actions = !isParticle(start.key()) && !isParticle(next.key()) &&
                             localEntry(start.key(), "v").type == "v" &&
                             localEntry(next.key(), "v").type == "v";
        if (titles || actions)
            return Join::Separate;
    }
    if (!continues && !finished && upper && previousWords == 1 && start.text.front().isUpper() &&
        above.width() * 2 < below.width())
        return Join::Separate;
    // A short question can start a new chat message even with no visible separator.
    static const QRegularExpression question(R"(^(?:who|what|where|when|why|how)$)");
    if (aligned && !continues && !finished && !ending && previousWords <= 6 && row.size() <= 7 &&
        question.match(start.text).hasMatch() && question.match(next.text).hasMatch() &&
        isParticle(row.value(1).key()))
        return Join::Separate;
    if (!spaced)
        return Join::Clear;
    if (finished || restartsSentence(block.words, row))
        return Join::Separate;
    // At unusually large spacing a period on the next line says nothing about
    // whether it belongs to this one. Require a syntactic link or repeated prose.
    if (!continues && gap * 4 > h * 9 && (count < 3 || !lower || !aligned))
        return Join::Separate;
    if (continues || (lower && above.width() > below.width() && previousWords >= 2))
        return Join::Clear;
    if (count >= 3 && lower && !ending && aligned && previousWords >= 2 &&
        block.words.first().text.front().isUpper())
        return Join::Inferred;
    const bool prose = !upper && previousWords >= 3 && row.size() >= 3 && gap <= 2 * h &&
                       (count >= 3 || block.words.first().text.front().isUpper());
    return prose || ending ? Join::Inferred : Join::Separate;
}

OcrLine readLine(tesseract::TessBaseAPI& api, const QImage& image, QRect area, int factor, int x,
                 int pad) {
    api.SetImage(image.constBits(), image.width(), image.height(), 1, image.bytesPerLine());
    if (api.Recognize(nullptr))
        return {};
    std::unique_ptr<tesseract::ResultIterator> it(api.GetIterator());
    if (!it)
        return {};
    OcrLine line;
    const int pointer = (x - area.x() + pad) * factor;
    const int margin = pad * factor;
    constexpr auto level = tesseract::RIL_WORD;
    do {
        int l, t, r, b;
        std::unique_ptr<char[]> value(it->GetUTF8Text(level));
        if (!value || !it->BoundingBox(level, &l, &t, &r, &b))
            continue;
        auto text = QString::fromUtf8(value.get()).trimmed();
        if (text == "|") {
            const auto letter = capitalI(*it, image, {l, t, r - l, b - t}, margin);
            if (!letter.isEmpty()) {
                text = "I";
                l = letter.left();
                r = letter.right() + 1;
            }
        }
        // A border can be read as punctuation on a word. Check the ink at that edge first.
        const int edge = std::max(1, (b - t) / 4);
        if (text.startsWith('|') &&
            divider(*it, image, l - edge, (text == "|" ? r : l) + edge, margin)) {
            line.divided = true;
            if (pointer < l)
                break;
            if (text == "|" && pointer < r + factor)
                return {{}, true};
            line.words.clear();
            text.remove(0, 1);
        }
        const bool end = text.size() > 1 &&
                         (text.endsWith('|') || (t <= margin && b >= image.height() - margin &&
                                                 !text.back().isLetterOrNumber())) &&
                         divider(*it, image, r - edge, r + edge, margin);
        if (end) {
            line.divided = true;
            if (std::abs(pointer - r) <= factor)
                return {{}, true};
            if (pointer > r) {
                line.words.clear();
                continue;
            }
            text.chop(1);
        }
        if (text.isEmpty())
            continue;
        Token word;
        word.text = text;
        word.box = {area.x() + l / factor - pad, area.y(), std::max(1, (r - l) / factor),
                    area.height()};
        if (text == "I" && !line.words.isEmpty()) {
            auto& previous = line.words.last().box;
            if (previous.left() < word.box.left() && previous.intersects(word.box))
                previous.setRight(word.box.left() - 1);
        }
        word.confidence = qRound(it->Confidence(level));
        line.words.append(word);
        if (end)
            break;
    } while (it->Next(level));
    return line;
}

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
    for (const auto& part : recognize(api, gray, area, scale, area.center().x()).words)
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

// The capture can move or expand while its lines do not. Keep only a digest and
// local word rectangles. The pointer, layout and sentence boundaries stay live.
static QByteArray stripKey(const QImage& gray, QRect area) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArray::number(area.width()) + ':');
    for (int y = area.top(); y <= area.bottom(); ++y)
        hash.addData(QByteArrayView(gray.constScanLine(y) + area.left(), area.width()));
    return hash.result();
}
Block readDocument(Recognizers& recognizers, const Frame& f) {
    const auto gray = normalized(f);
    const auto point = f.point - f.origin;
    auto& api = recognizers.first();
    const auto page = enlarged(gray, scale);
    api.SetImage(page.constBits(), page.width(), page.height(), 1, page.bytesPerLine());
    QVector<QRect> spaced;
    const auto lines = paragraph(layout(api, page, spaced), point * scale, gray);
    api.SetPageSegMode(tesseract::PSM_SINGLE_LINE);

    struct Piece {
        int line;
        QRect area;
        Line reading{};
        bool verified = false, doubtful = false;
        QByteArray key{};
        bool reused = false;
    };
    std::vector<Piece> pieces;
    for (int i = 0; i < lines.size(); ++i)
        for (const auto& part : divided(lines[i], spaced))
            pieces.push_back({i, part.intersected(gray.rect())});
    for (auto& piece : pieces) {
        if (f.review || piece.area.isEmpty())
            continue;
        piece.key = stripKey(gray, piece.area);
        if (const auto* words = recognizers.lines.object(piece.key)) {
            piece.reading.words = *words;
            for (auto& word : piece.reading.words)
                word.box.translate(piece.area.topLeft());
            piece.reused = true;
        }
    }
    // A review reads at another size, so an accidental spelling does not repeat.
    const int size = scale + std::min(f.review, 2);
    recognizers.share(int(pieces.size()), [&](tesseract::TessBaseAPI& engine, int i) {
        if (pieces[i].reused)
            return;
        auto& [line, area, reading, verified, doubtful, key, reused] = pieces[i];
        reading = recognize(engine, gray, area, size, point.x());
        const auto* word = lines[line].contains(point * scale) ? reading.at(point) : nullptr;
        const bool unsure = word && (!knownWord(word->key()) || word->confidence < 80);
        if (!reading.unknown && !unsure)
            return;
        key.clear();
        const bool chord = unsure && reading.words.size() == 1 && word->text.contains('+');
        if (chord)
            area = area.adjusted(-2, -2, 2, 2).intersected(gray.rect());
        // A second size settles most unfamiliar spellings, such as an l read as an exclamation mark.
        QVector<Line> readings{reading, recognize(engine, gray, area, size + 1, point.x())};
        // A shortcut is a single token. Prefer a reading that round-trips through Qt.
        if (chord) {
            auto canonical = [](const Line& line) {
                return line.words.size() == 1 && shortcut(line.words.first().text);
            };
            if (std::none_of(readings.cbegin(), readings.cend(), canonical)) {
                engine.SetPageSegMode(tesseract::PSM_SINGLE_WORD);
                auto isolated = recognize(engine, gray, area, size + 1, point.x());
                engine.SetPageSegMode(tesseract::PSM_SINGLE_LINE);
                if (isolated.words.size() == 1) {
                    auto& candidate = isolated.words.first().text;
                    if (candidate.size() == word->text.size() + 1 &&
                        !candidate.back().isLetterOrNumber())
                        candidate.chop(1);
                    readings.append(std::move(isolated));
                }
            }
            for (const auto& line : std::as_const(readings)) {
                if (!canonical(line) || !line.at(point))
                    continue;
                const auto& candidate = line.words.first().text;
                if (candidate.size() != word->text.size())
                    continue;
                int differences = 0;
                for (int j = 0; j < candidate.size(); ++j)
                    differences += candidate[j] != word->text[j];
                if (differences > 1)
                    continue;
                reading = line;
                verified = true;
                return;
            }
        }
        if (readings[1].betterThan(readings[0]))
            std::swap(readings[0], readings[1]);
        reading = readings[0];
        if (!unsure || !reading.at(point))
            return;
        // The first spelling that two sizes agree on wins.
        auto settled = [&] {
            const auto* latest = readings.last().at(point);
            for (int i = 0; latest && i + 1 < readings.size(); ++i) {
                const auto* same = readings[i].at(point);
                if (!same || same->text != latest->text)
                    continue;
                reading = readings[i];
                return true;
            }
            return false;
        };
        verified = settled();
        for (int other = 4; other > 0 && !verified; --other) {
            if (other == size || other == size + 1)
                continue;
            readings.append(recognize(engine, gray, area, other, point.x()));
            verified = settled();
        }
        doubtful = !verified;
    });
    for (const auto& piece : pieces) {
        const auto& line = piece.reading;
        if (piece.reused || piece.key.isEmpty() || line.divided || line.words.isEmpty() ||
            std::ranges::any_of(line.words, [](const Token& w) { return w.confidence < 80; }))
            continue;
        auto words = line.words;
        for (auto& word : words)
            word.box.translate(-piece.area.topLeft());
        recognizers.lines.insert(piece.key, new QVector<Token>(std::move(words)));
    }
    Block block;
    int previousWords = 0;
    for (int i = 0; i < lines.size(); ++i) {
        QVector<Token> words;
        for (const auto& piece : pieces)
            if (piece.line == i)
                words += piece.reading.words;
        auto row = run(words, point.x());
        if (i && !block.words.isEmpty()) {
            auto join = joinRows(block, previousWords, row, lines[i - 1], lines[i], lines.size());
            if (join == Join::Separate) {
                if (block.indexAt(f.point) >= 0)
                    break;
                block = {};
            } else if (join == Join::Inferred)
                block.inferred = true;
        }
        previousWords = row.size();
        for (auto& word : row) {
            word.box.translate(f.origin);
            block.append(word);
        }
    }
    api.Clear();
    const int hit = block.indexAt(f.point);
    if (hit < 0)
        return {};
    const bool verified = std::ranges::any_of(pieces, &Piece::verified);
    const bool doubtful = std::ranges::any_of(pieces, &Piece::doubtful);
    int sum = 0;
    for (const auto& word : block.words)
        sum += word.confidence;
    const int clarity = sum / int(block.words.size());
    block.quality = (clarity + 2 * block.words[hit].confidence) / 3;
    block.verified = verified;
    if (verified)
        block.quality = std::max(block.quality, 80);
    else if (doubtful)
        block.quality = std::min(clarity, reliableTextQuality - 1);
    return block;
}
} // namespace glim
