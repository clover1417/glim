#pragma once
#include "dialogue.h"
namespace glim {
enum class ReadRisk { Normal, Uncertain, Clipped };
ReadRisk readRisk(const Block& block, int index);
bool repairObstruction(Block& current, const Block& previous, QPoint point);
bool dictionaryReady();
Definition localEntry(const QString& key, const QString& part = {});
} // namespace glim
