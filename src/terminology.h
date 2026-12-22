#pragma once
#include "dialogue.h"
#include <QHash>

namespace glim {
struct Term {
    QString spelling, expansion, meaning;
};

// The request can use expanded terms, but hit-testing and underlines always use
// the unmodified OCR tokens.
class Terminology {
    QHash<int, Term> matches;
    QHash<QString, QString> aliases;
    QString expanded(const Block& b, int first, int last) const;

  public:
    QString body;
    static QString cacheKey(const Block& b) {
        return (b.game ? "game:" : "document:") + b.text;
    }
    QStringList keys;
    explicit Terminology(const Block& source);
    Page resolve(const Block& source, QString translated, const QHash<QString, QString>& raw) const;
};
} // namespace glim
