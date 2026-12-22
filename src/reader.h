#pragma once
#include "dialogue.h"
#include <QImage>
#include <memory>
namespace tesseract {
class TessBaseAPI;
}
namespace glim {
struct Frame {
    QImage image;
    QPoint origin;
    QPoint point;
    bool subtitle = false;
    bool desktop = false;
    bool fallback = false;
    int review = 0;
};
class Reader {
    std::unique_ptr<tesseract::TessBaseAPI> api;

  public:
    Reader();
    ~Reader();
    Block read(const Frame& frame);
    bool available() const;
};
QRect subtitleArea(QSize window);
QRect searchArea(QSize window, QPoint point);
quint64 signature(const QImage& image, bool desktop = false);
} // namespace glim
