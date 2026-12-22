#pragma once
#include "dialogue.h"
namespace glim {
struct Cue {
    int first, last;
    QString text, note, part;
    int start, length;
    bool predicate;
    QString key() const;
};
bool taggerReady();
QVector<Cue> phrases(const Block& block);
} // namespace glim
