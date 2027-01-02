#pragma once
#include "dialogue.h"
#include "surface.h"
#include <QImage>
#include <functional>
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
class Recognizers;
class Reader {
    std::unique_ptr<Recognizers> recognizers;
    tesseract::TessBaseAPI* api = nullptr;
    std::unique_ptr<Accessible> applications;
    // Reads letters over a moving or coloured background, starting from what is known of them.
    Block readPicture(const Frame& frame, Block known);

  public:
    Reader();
    ~Reader();
    Block read(const Frame& frame);
    // If a paragraph runs out of the crop, keep the frame that supplied the longer reading.
    Block read(Frame& frame, QSize window, const std::function<QImage(QRect)>& capture);
    bool available() const;
    // See Accessible::enable.
    bool shareText();
};
QRect subtitleArea(QSize window);
QRect searchArea(QSize window, QPoint point);
quint64 signature(const QImage& image);
} // namespace glim
