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
// One word in one role, with a line for each meaning.
struct Entry {
    QString head, part, sound;
    QStringList vietnamese, english;
    bool paired;      // The meanings of both languages are in the same order.
    QStringList cues; // Words specific to each sense in bilingual compounds.
};
QVector<Entry> entriesOf(const QString& key, const QString& part = {});
Definition definitionOf(const Entry& entry, int meaning = 0);
QString pairedDefinition(const QString& vietnamese, const QString& part);
Definition localEntry(const QString& key, const QString& part = {});
} // namespace glim
