#pragma once
#include "dialogue.h"
namespace glim {
enum class ReadRisk { Normal, Uncertain, Clipped };
ReadRisk readRisk(const Block& block, int index);
bool dictionaryReady();
bool knownWord(const QString& key);
bool knownCompound(const QString& vietnamese);
Definition localEntry(const QString& key, const QString& part = {});
} // namespace glim
