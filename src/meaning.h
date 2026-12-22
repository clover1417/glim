#pragma once
#include "dialogue.h"
#include <QHash>

namespace glim {
// A Vietnamese sentence in which the service marked where each English word went.
struct Rendering {
    QString text;
    QStringList words;
    QVector<int> source; // Index of the English word behind each entry of words, or -1.
    static Rendering read(const QString& markup);
    void replace(int index, const QString& meaning);
};
QString markup(const Block& block, const QHash<int, QString>& replacements = {});
Page interpret(const Block& block, const Rendering& vi, const QHash<QString, QString>& bases);
} // namespace glim
