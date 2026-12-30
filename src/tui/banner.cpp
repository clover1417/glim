#include "banner.h"
#include "paint.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QPainter>

namespace glim::tui {
namespace {
constexpr QRgb Night = 0x0e1b24, Ink = 0xfff5de, Gold = 0xffcc87;
bool supportsImages() {
    const auto term = qgetenv("TERM"), app = qgetenv("TERM_PROGRAM");
    if (qEnvironmentVariableIsSet("GLIM_NO_IMAGES") || qEnvironmentVariableIsSet("TMUX") ||
        qEnvironmentVariableIsSet("STY") || term.startsWith("screen") || term.startsWith("tmux"))
        return false;
    return qEnvironmentVariableIntValue("KONSOLE_VERSION") >= 240000 || term == "xterm-kitty" ||
           term == "xterm-ghostty" || app == "WezTerm" || app == "ghostty" || app == "kitty";
}
QByteArray imageId(int part) {
    return QByteArray::number(QCoreApplication::applicationPid() * 2 + part);
}
QByteArray erase(int part) {
    return "\033_Ga=d,d=I,q=2,i=" + imageId(part) + "\033\\";
}
QByteArray graphic(const QImage& img, int col, int row, int w, int h, int part) {
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    img.save(&buffer, "PNG");
    const auto bytes = png.toBase64();
    auto out = erase(part) + moveTo(row, col);
    for (int i = 0; i < bytes.size(); i += 4096) {
        out += "\033_G";
        if (!i)
            out += "a=T,f=100,C=1,i=" + imageId(part) + ",c=" + QByteArray::number(w) +
                   ",r=" + QByteArray::number(h) + ',';
        out += i + 4096 < bytes.size() ? "q=2,m=1;" : "q=2,m=0;";
        out += bytes.mid(i, 4096) + "\033\\";
    }
    return out;
}
QByteArray blocks(const QImage& img, int x, int y) {
    QByteArray out;
    for (int j = 0; j < img.height(); j += 2) {
        out += moveTo(y + j / 2, x);
        for (int i = 0; i < img.width(); ++i)
            out += color(img.pixel(i, j)) + color(img.pixel(i, j + 1), true) + "▀";
    }
    return out;
}
QImage title() {
    static constexpr const char* glyphs[] = {"  ####   ##  +           ", " ######  ## +++          ",
                                             "##       ##  +           ", "##       ## ##  ### ##   ",
                                             "##  ###  ## ##  ######## ", "##   ##  ## ##  ## ## ## ",
                                             " ######  ## ##  ## ## ## ", "  ####   ## ##  ## ## ## "};
    QImage image(24, 8, QImage::Format_RGB32);
    image.fill(Night);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 24; ++x) {
            const char c = glyphs[y][x];
            if (c != ' ')
                image.setPixel(x, y,
                               c == '+' ? Gold
                               : x > 7  ? Ink
                                        : qRgb(167 - 14 * y, 249 - 7 * y, 212 - 4 * y));
        }
    return image;
}
void boat(QImage& water, int x) {
    QPainter p(&water);
    p.translate(x, 0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(Night));
    p.drawPolygon(QPolygon{{0, 16}, {7, 18}, {25, 18}, {30, 16}, {26, 21}, {5, 21}});
    p.fillRect(12, 0, 1, 18, QColor(Night));
    for (int i = 0; i < 4; ++i) {
        const int y = 1 + i * 4;
        p.setBrush(QColor(255 - 19 * i, 167 - 21 * i, 81 - 6 * i));
        p.drawPolygon(QPolygon{{11, y}, {8 - i, y + 1}, {5 - i, y + 4}, {11, y + 3}});
        p.fillRect(13, y + 2, 5 + i, 3, QColor(190 - i * 12, 79 - i * 8, 52));
    }
    p.fillRect(21, 15, 5, 3, QColor(Night));
    p.fillRect(22, 16, 3, 2, QColor(Gold));
    p.fillRect(7, 22, 16, 1, QColor(12, 28, 37, 145));
    p.fillRect(20, 23, 4, 1, QColor(Gold));
}
} // namespace

Banner::Banner() : images(supportsImages()) {}
QByteArray Banner::clearImages() const {
    return images && width ? erase(0) + erase(1) : QByteArray{};
}
QByteArray Banner::reset() {
    auto out = clearImages();
    width = 0;
    return out;
}

QByteArray Banner::draw(int cols, bool on, int frame) {
    const int x = on ? 384 - (frame + 197) % 416 : 292;
    const bool refresh = cols != width || on != running;
    if (!refresh && x == position)
        return {};
    width = cols;
    running = on;
    position = x;
    const int w = std::min(cols - 28, 68), col = cols - w;
    QByteArray out;
    // The water and sails occupy just the last two rows.
    auto strip = [&](int top, int rows, int part) {
        QImage image = bay.copy(0, top * 14, 384, rows * 14);
        if (part)
            boat(image, x);
        QPainter p(&image);
        QLinearGradient fade(0, 0, 116, 0);
        fade.setColorAt(0, QColor(Night));
        auto veil = QColor(Night);
        veil.setAlpha(on ? 0 : 105);
        fade.setColorAt(1, veil);
        p.fillRect(image.rect(), fade);
        p.end();
        if (images)
            return graphic(image, col, top, w, rows, part);
        return blocks(image.scaled(w, rows * 2, Qt::IgnoreAspectRatio, Qt::FastTransformation), col,
                      top);
    };
    if (refresh)
        out += blocks(title(), 3, 1) + strip(0, 3, 0);
    return out + strip(3, 2, 1);
}
} // namespace glim::tui
