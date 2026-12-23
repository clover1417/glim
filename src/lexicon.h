#pragma once
#include "dialogue.h"
namespace glim {
enum class ReadRisk { Normal, Uncertain, Clipped };
ReadRisk readRisk(const Block& block, int index);
bool dictionaryReady();
bool knownWord(const QString& key);
bool knownCompound(const QString& vietnamese);
struct AcronymSense {
    QString full, meaning, note, about, field;
    int spread;   // How many Wikipedias describe it.
    int evidence; // Who uses these letters for it, as a sum of Evidence.
    bool unit;    // Used after numbers.
};
enum Evidence { Listed = 1, Defined = 2, Main = 4 }; // By Wikidata, Wiktionary and Wikipedia.
QVector<AcronymSense> acronymSenses(const QString& spelling);
// The words that are typical for each field of knowledge.
QHash<QString, QStringList> fieldWords();
Definition localEntry(const QString& key, const QString& part = {});
} // namespace glim
