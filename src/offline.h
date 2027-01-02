#pragma once
#include "meaning.h"
#include "network.h"
#include "pieces.h"
#include <QCache>
#include <QFile>
#include <QMutex>
#include <optional>

namespace glim {
// What some words are about, as a vector of length one.
using Direction = std::vector<float>;
double likeness(const Direction& a, const Direction& b);
// Translates on this computer with Mozilla's English to Vietnamese model. It is quick
// enough to be ready when the card opens. Online mode can replace it with the service response.
class Offline {
    struct Sentence {
        QStringList words;
        QVector<int> source;
    };
    QFile vocabularyFile, modelFile, shortlistFile;
    std::optional<Pieces> pieces;
    std::optional<Network> network;
    std::vector<float> middle; // The average of all word vectors.
    mutable QMutex lock;
    mutable QCache<QStringList, Sentence> known{2048};

    Sentence translate(const QStringList& words) const;
    QVector<int> align(const QStringList& words, const QStringList& translated) const;
    Offline();

  public:
    static const Offline& shared();
    bool available() const {
        return network && network->available();
    }
    // Thread-safe. The sentences are remembered.
    Rendering translate(const Block& block) const;
    QString translate(const QString& phrase) const;
    // Does the work for a text ahead of time, so the card finds the answers ready.
    void prepare(const Block& block) const;
    void prepare(QStringList phrases) const;
    // The English word behind each word of a translation made elsewhere, or -1.
    QVector<int> align(const Block& block, const Rendering& translated) const;
    // Rare words count most.
    Direction topic(const QStringList& words) const;
};
} // namespace glim
