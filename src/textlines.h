#pragma once
#include <QImage>
#include <QVector>

namespace glim {
struct Region {
    QImage mask;
    QVector<QRect> lines;
};
Region inkBand(const QImage& image, QPoint cursor, QRect known);
Region textLines(const QImage& image, QPoint cursor);
} // namespace glim
