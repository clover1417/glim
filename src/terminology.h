#pragma once
#include "acronyms.h"
#include "meaning.h"
#include <QHash>

namespace glim {
struct Term {
    QString spelling, expansion, meaning;
};

// The request can use expanded terms, but hit-testing and underlines always use
// the unmodified OCR tokens.
class Terminology {
    QVector<Cue> cues;
    QHash<int, Term> matches;
    QHash<int, Acronym> letters;
    QHash<QString, QString> aliases;

  public:
    QString body;
    static QString cacheKey(const Block& b) {
        // Glosses are indexed by token, so a detached separator changes the mapping.
        QString key = b.game ? "game:" : "document:";
        for (const auto& word : b.words)
            key += QString::number(word.text.size()) + ':' + word.text;
        return key;
    }
    QStringList keys;
    explicit Terminology(const Block& source);
    Page offline(const Block& source, const QHash<QString, QString>& bases = {}) const;
    Page resolve(const Block& source, Rendering translated, QHash<QString, QString> bases) const;
};
} // namespace glim
