#pragma once
#include "dialogue.h"
#include <QHash>

namespace glim {
struct Acronym {
    QString spelling;
    QString full;       // Empty for a name that is only known by its letters.
    QString meaning;    // In Vietnamese. Empty if it has to be translated.
    QString note;       // A short explanation in Vietnamese, or empty.
    QString about;      // The same in English.
    QString said;       // How a translation of the text puts it, if that agrees with this sense.
    QStringList others; // What the letters often stand for elsewhere, the likeliest first.
    // The English texts that still need a translation.
    QStringList untranslated() const;
};
// The acronyms and units of a text, by word. The words around them choose the sense, together
// with what a translation of the text says in their place.
QHash<int, Acronym> acronyms(const Block& block, const QHash<int, QString>& said);
// The same with the translation made on this computer. The answers are remembered.
QHash<int, Acronym> acronyms(const Block& block);
// Reads what the choice needs, so that the first lookup does not wait for it.
void prepareAcronyms();
// The same letters without case, accents and punctuation.
bool sameLetters(const QString& a, const QString& b);
} // namespace glim
