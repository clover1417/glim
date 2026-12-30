#pragma once
#include "phrases.h"
#include <QHash>

namespace glim {
// A Vietnamese sentence in which the service marked where each English word went.
struct Rendering {
    QString text;
    QStringList words;
    QVector<int> source; // Index of the English word behind each entry of words, or -1.
    // Another opinion on the source, if there is one. It corrects marks that slipped.
    QVector<int> located;
    static Rendering read(const QString& markup);
    void replace(int index, const QString& meaning, int count = -1);
};
// Articles, pronouns, prepositions and auxiliaries, which often vanish in Vietnamese.
bool isParticle(const QString& key);
// The words of a text that carry a meaning of their own.
QStringList contentWords(const QString& text);
bool endsSentence(const QString& word);
QString markup(const Block& block, const QHash<int, QString>& replacements = {});
Page interpret(const Block& block, const Rendering& vi, const QHash<QString, QString>& bases,
               const QVector<Cue>& cues);
inline Page interpret(const Block& block, const Rendering& vi, const QHash<QString, QString>& bases) {
    return interpret(block, vi, bases, phrases(block));
}
} // namespace glim
