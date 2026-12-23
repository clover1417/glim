#pragma once
#include <QByteArray>
#include <QStringList>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace glim {
// The word pieces of a SentencePiece unigram model. The model has to outlive this object.
class Pieces {
    struct Piece {
        std::string_view text;
        float score = 0;
        int byte = -1; // Stands for one raw byte of a character the model does not have.
    };
    std::vector<Piece> pieces;
    std::unordered_map<std::string_view, int> ids;
    std::vector<int> bytes;
    size_t longest = 0;
    float unknown = 0;

  public:
    struct Source {
        std::vector<int> ids;
        std::vector<int> word; // Index of the word behind each piece.
    };
    explicit Pieces(std::string_view model);
    int size() const {
        return int(pieces.size());
    }
    bool available() const {
        return !ids.empty() && bytes.size() == 256;
    }
    // The logarithm of how often a piece occurs.
    float score(int id) const {
        return pieces[id].score;
    }
    Source encode(const QStringList& words) const;
    // Raw bytes, because one character can span several pieces.
    QByteArray text(int id) const;
    static bool startsWord(const QByteArray& text);
};
} // namespace glim
