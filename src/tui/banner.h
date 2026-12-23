#pragma once
#include <QImage>
namespace glim::tui {
class Banner {
    QImage bay{":/assets/bay.png"};
    int width = 0, position = -1;
    bool running = false, images;
    QByteArray clearImages() const;

  public:
    Banner();
    QByteArray reset();
    QByteArray draw(int cols, bool on, int frame);
};
} // namespace glim::tui
