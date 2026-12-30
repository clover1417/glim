#include "dialogue.h"
#include <QRegularExpression>
#include <algorithm>
#include <climits>
namespace glim {
QString wordKey(QString s) {
    static const QRegularExpression border(R"(^[^\p{L}\p{N}]+|[^\p{L}\p{N}]+$)");
    return s.toCaseFolded().remove(border).replace(QChar(0x2019), '\'');
}
QString Token::key() const {
    return wordKey(text);
}
void Block::append(const QString& word, const QRect& box) {
    if (!text.isEmpty())
        text += ' ';
    int start = text.size();
    text += word;
    words.append({word, box, start, int(text.size()), {}});
    bounds |= box;
}
void Block::append(const Token& token) {
    append(token.text, token.box);
    words.back().confidence = token.confidence;
    words.back().continuation = token.continuation;
    bounds |= token.continuation;
}
int Block::indexAt(QPoint pos) const {
    int idx = -1, score = INT_MAX;
    for (int i = 0; i < words.size(); ++i) {
        auto box = words[i].box;
        auto tail = words[i].continuation;
        const int margin = std::clamp(box.height() / 4, 4, 6);
        if (!tail.isEmpty() && tail.adjusted(-margin, -margin, margin, margin).contains(pos))
            box = tail;
        if (box.adjusted(-margin, -margin, margin, margin).contains(pos)) {
            int d = std::max({box.left() - pos.x(), 0, pos.x() - box.right()}) +
                    2 * std::max({box.top() - pos.y(), 0, pos.y() - box.bottom()});
            if (box.contains(pos))
                return i;
            if (d < score) {
                idx = i;
                score = d;
            }
        }
    }
    if (idx >= 0)
        return idx;
    // Cross ordinary word spaces without dropping the card or bridging columns.
    for (int i = 1; i < words.size(); ++i) {
        const auto& prev = words[i - 1];
        const auto& left = prev.continuation.isEmpty() ? prev.box : prev.continuation;
        const auto& right = words[i].box;
        int gap = right.left() - left.right() - 1;
        if (gap <= 0 || gap > std::min(left.height(), right.height()) / 2 ||
            pos.y() < std::max(left.top(), right.top()) ||
            pos.y() > std::min(left.bottom(), right.bottom()) || pos.x() <= left.right() ||
            pos.x() >= right.left())
            continue;
        return pos.x() - left.right() <= right.left() - pos.x() ? i - 1 : i;
    }
    return -1;
}
bool Block::isWeakReadOf(const Block& previous) const {
    if (words.empty() || words.size() > previous.words.size())
        return false;
    int start = previous.indexAt(words.first().box.center());
    if (start < 0 || start + words.size() > previous.words.size())
        return false;
    bool weaker = words.size() < previous.words.size();
    for (int j = 0; j < words.size(); ++j) {
        const auto& prior = previous.words[start + j];
        const auto& word = words[j];
        if (!word.box.intersects(prior.box))
            return false;
        const auto current = word.key(), original = prior.key();
        if (current == original)
            continue;
        // Confidence in the hovered word must not certify another word
        // that OCR changed at the other end of the same line.
        const bool cropped = !current.isEmpty() && word.box.width() < prior.box.width() &&
                             (original.startsWith(current) || original.endsWith(current));
        if (!cropped && word.confidence >= reliableTextQuality)
            return false;
        weaker = true;
    }
    return weaker;
}
Block Block::confirmedBy(const Block& previous, QPoint pos) const {
    const int i = indexAt(pos), j = previous.indexAt(pos);
    if (i < 0 || j < 0)
        return {};
    auto agrees = [&](int offset) {
        if (i + offset < 0 || j + offset < 0 || i + offset >= words.size() ||
            j + offset >= previous.words.size())
            return false;
        const auto& a = words[i + offset];
        const auto& b = previous.words[j + offset];
        return std::min(a.confidence, b.confidence) >= 75 && a.key() == b.key() &&
               (a.box.intersects(b.box) || a.continuation.intersects(b.continuation));
    };
    if (!agrees(0))
        return {};
    int first = 0, last = 0;
    while (agrees(first - 1))
        --first;
    while (agrees(last + 1))
        ++last;
    Block result;
    result.game = game;
    result.partial = true;
    for (int k = first; k <= last; k++) {
        result.append(words[i + k]);
        result.quality = std::min(result.quality, words[i + k].confidence);
    }
    return result;
}
} // namespace glim
