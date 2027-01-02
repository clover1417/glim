#pragma once
#include <QImage>
#include <QVector>

namespace glim {
struct Region {
    QImage mask;
    QVector<QRect> lines;
};
// Isolate faint or tinted letters on a flat or gradually shaded panel.
QImage panelInk(const QImage& image, QPoint cursor);
Region inkBand(const QImage& image, QPoint cursor, QRect known);
Region textLines(const QImage& image, QPoint cursor);
} // namespace glim
