#pragma once
#include <QRect>
#include <QStringList>
#include <QVector>
namespace glim {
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
    bool partial = false;
    bool exact = false; // Text from the application itself.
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
    int focus = 0, length = 0;
    bool provisional = false;
};
struct Definition {
    QString sound, type, meaning, example, alternatives, original;
};
struct Page {
    QVector<Gloss> glosses;
    QString translated;
};
QStringList terms(const Block& block);
Page interpret(const Block& source, const QString& translated, const QHash<QString, QString>& bases);
} // namespace glim
