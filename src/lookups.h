#pragma once
#include "dialogue.h"
#include <QJsonObject>
namespace glim {
// One card the user looked at.
struct Lookup {
    Gloss gloss;
    Definition entry;
};
QString partLabel(const Gloss& gloss, const Definition& entry);
QJsonObject toJson(const Lookup& lookup);
Lookup lookupFrom(const QJsonObject& object);
} // namespace glim
