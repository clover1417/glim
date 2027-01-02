#pragma once
#include "dialogue.h"
#include <QImage>

namespace glim {
enum class Change { Stable, Supported, Growth, Altered, Gone };

class TextTrack {
    struct Patch {
        QRect box;
        int ink, tolerance;
        int samples;
        QRgb solid;
        int edgeEnd = 0;
        bool core(QRgb c) const;
    };
    struct Edge {
        QPoint bright, dark;
        int threshold;
    };
    QVector<Edge> edges;
    bool supports(const QImage& image, QPoint delta) const;
    QRect area, bounds;
    QImage reference;
    bool lowContrast = false;
    QVector<Patch> patches;
    bool extended(const QImage& current, QPoint origin) const;

  public:
    TextTrack() = default;
    TextTrack(const Block& block, const QImage& image, QPoint origin);
    QRect region() const {
        return area;
    }
    Change compare(const QImage& image, QPoint origin) const;
    void recover(Block& next, const Block& earlier, QPoint point, const QImage& image,
                 QPoint origin) const;
    void separate(Block& next, const QImage& image, QPoint origin) const;
};
} // namespace glim
