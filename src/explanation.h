#pragma once
#include "dialogue.h"
namespace glim {
struct Rendering;
bool refineSenses(Rendering& rendering, const Page& page);
// The dictionary entry of the word, or of the expression it belongs to, with the meaning that
// fits its sentence. Empty for words that the dictionary lacks.
Definition explain(const Gloss& gloss);
} // namespace glim
