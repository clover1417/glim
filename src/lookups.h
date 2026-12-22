#pragma once
#include "dialogue.h"
#include <QJsonObject>
namespace glim {
// One card the user looked at.
struct Lookup {
    Gloss gloss;
    Definition entry;
};
QJsonObject toJson(const Lookup& lookup);
Lookup lookupFrom(const QJsonObject& object);
// Chooses recent lookups whose cards look different, so a preview covers short words,
// long phrases, separate original meanings and expanded abbreviations.
QVector<Lookup> varied(const QVector<Lookup>& newestFirst, int limit);
} // namespace glim
