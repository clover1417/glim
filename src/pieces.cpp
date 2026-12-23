#include "pieces.h"
#include <algorithm>
#include <cstring>
#include <optional>

namespace glim {
namespace {
constexpr std::string_view space = "\u2581";
constexpr int normal = 1, raw = 6;

// The fields of a protocol buffer message.
class Fields {
    std::string_view data;

    std::optional<uint64_t> number() {
        uint64_t value = 0;
        for (int shift = 0; shift < 64 && !data.empty(); shift += 7) {
            const auto byte = uint8_t(data.front());
            data.remove_prefix(1);
            value |= uint64_t(byte & 127) << shift;
            if (byte < 128)
                return value;
        }
        return {};
    }

  public:
    int field = 0;
    uint64_t value = 0;
    std::string_view bytes;

    explicit Fields(std::string_view message) : data(message) {}
    bool next() {
        const auto tag = number();
        if (!tag)
            return false;
        field = int(*tag >> 3);
        size_t length = 0;
        switch (*tag & 7) {
        case 0:
            value = number().value_or(0);
            return true;
        case 1:
            length = 8;
            break;
        case 2:
            length = number().value_or(data.size() + 1);
            break;
        case 5:
            length = 4;
            break;
        default:
            return false;
        }
        if (length > data.size())
            return false;
        bytes = data.substr(0, length);
        data.remove_prefix(length);
        return true;
    }
    float real() const {
        float result = 0;
        if (bytes.size() == sizeof result)
            std::memcpy(&result, bytes.data(), sizeof result);
        return result;
    }
};
bool continues(char c) {
    return (uint8_t(c) & 0xc0) == 0x80;
}
} // namespace

Pieces::Pieces(std::string_view model) {
    float lowest = 0;
    bytes.assign(256, -1);
    for (Fields file(model); file.next();) {
        if (file.field != 1)
            continue;
        Piece piece;
        int kind = normal;
        for (Fields entry(file.bytes); entry.next();) {
            if (entry.field == 1)
                piece.text = entry.bytes;
            else if (entry.field == 2)
                piece.score = entry.real();
            else if (entry.field == 3)
                kind = int(entry.value);
        }
        const int id = int(pieces.size());
        if (kind == normal) {
            ids.emplace(piece.text, id);
            longest = std::max(longest, piece.text.size());
            lowest = std::min(lowest, piece.score);
        } else if (kind == raw && piece.text.size() == 6) { // <0x41>
            piece.byte = QByteArray(piece.text.data() + 3, 2).toInt(nullptr, 16);
            bytes[piece.byte] = id;
        }
        pieces.push_back(piece);
    }
    if (std::ranges::find(bytes, -1) != bytes.end())
        bytes.clear();
    unknown = lowest - 10;
}

Pieces::Source Pieces::encode(const QStringList& words) const {
    std::string line;
    std::vector<int> owner;
    for (int i = 0; i < words.size(); ++i) {
        const auto word = words[i].normalized(QString::NormalizationForm_KC).simplified().toUtf8();
        for (const auto& part : word.split(' ')) {
            if (part.isEmpty())
                continue;
            line.append(space).append(part.constData(), part.size());
            owner.resize(line.size(), i);
        }
    }
    struct Step {
        float score = -1e30f;
        int from = 0, id = -1;
    };
    std::vector<Step> best(line.size() + 1);
    best[0].score = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        if (i && continues(line[i]))
            continue;
        const auto reach = std::min(longest, line.size() - i);
        for (size_t length = 1; length <= reach; ++length) {
            if (i + length < line.size() && continues(line[i + length]))
                continue;
            const auto found = ids.find(std::string_view(line).substr(i, length));
            if (found == ids.end())
                continue;
            if (const float score = best[i].score + pieces[found->second].score;
                score > best[i + length].score)
                best[i + length] = {score, int(i), found->second};
        }
        size_t end = i + 1;
        while (end < line.size() && continues(line[end]))
            ++end;
        if (best[i].score + unknown > best[end].score)
            best[end] = {best[i].score + unknown, int(i), -1};
    }
    Source source;
    for (int end = int(line.size()); end > 0; end = best[end].from) {
        const auto& step = best[end];
        if (step.id >= 0) {
            source.ids.push_back(step.id);
            source.word.push_back(owner[step.from]);
            continue;
        }
        for (int i = end - 1; i >= step.from; --i) {
            source.ids.push_back(bytes[uint8_t(line[i])]);
            source.word.push_back(owner[i]);
        }
    }
    std::ranges::reverse(source.ids);
    std::ranges::reverse(source.word);
    return source;
}

QByteArray Pieces::text(int id) const {
    const auto& piece = pieces[id];
    if (piece.byte >= 0)
        return QByteArray(1, char(piece.byte));
    return QByteArray(piece.text.data(), piece.text.size());
}
bool Pieces::startsWord(const QByteArray& text) {
    return text.startsWith(QByteArrayView(space.data(), space.size()));
}
} // namespace glim
