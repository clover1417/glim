#pragma once
#include <QRect>
#include <QStringList>
#include <QVector>
namespace glim {
// Lower scores need confirmation from another reading.
inline constexpr int reliableTextQuality = 78;
QString wordKey(QString text);
struct Token {
    QString text;
    QRect box;
    int start = 0, end = 0;
    QRect continuation;
    int confidence = 100;
    QString key() const;
};
struct Block {
    QString text;
    QVector<Token> words;
    QRect bounds;
    bool game = false;
    int quality = 100;
    bool inferred = false; // Weak layout evidence, independent of letter confidence.
    bool partial = false;
    bool exact = false;    // Text from the application itself.
    bool verified = false; // Independent readings agree on the word under the pointer.
    bool isWeakReadOf(const Block& previous) const;
    void append(const Token& token);
    int indexAt(QPoint pos) const;
    Block confirmedBy(const Block& previous, QPoint pos) const;
    void append(const QString& text, const QRect& box);
};
struct Gloss {
    QString before, word, after;
    QString contextual, original, sentence;
    QString phrase, usage, note, part, expansion;
    QString about;  // What the thing behind an acronym is.
    QString others; // What else its letters stand for.
    int focus = 0, length = 0;
    bool provisional = false; // Only a dictionary sense, before the sentence is translated.
    bool draft = false;       // Translated on this computer, before the service answers.
};
struct Definition {
    QString head, sound, type, meaning, example, alternatives, original;
};
struct Page {
    QVector<Gloss> glosses;
    QString translated;
};
} // namespace glim
