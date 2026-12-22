#pragma once
#include "dialogue.h"
#include "surface.h"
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
    Surface surface{};
};
class Accessible;
class Reader {
    std::unique_ptr<tesseract::TessBaseAPI> api;
    std::unique_ptr<Accessible> applications;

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
