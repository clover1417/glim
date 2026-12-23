#pragma once
#include <QColor>
#include <QString>
#include <QVector>
#include <cwchar>

namespace glim::tui {
constexpr QRgb Night = 0x0e1b24, Ink = 0xfff5de, Mint = 0x82edcb, Gold = 0xffcc87, Dim = 0x9ebac4,
               Rose = 0xff928d, Focus = 0x1e4149, Rule = 0x375461;

inline QByteArray color(QRgb rgb, bool background = false) {
    return QByteArray(background ? "\033[48;2;" : "\033[38;2;") + QByteArray::number(qRed(rgb)) + ';' +
           QByteArray::number(qGreen(rgb)) + ';' + QByteArray::number(qBlue(rgb)) + 'm';
}
inline QByteArray moveTo(int row, int col = 0) {
    return "\033[" + QByteArray::number(row + 1) + ';' + QByteArray::number(col + 1) + 'H';
}

// A reader can send arbitrary screen text, including terminal controls.
inline QString clean(QString s) {
    s = s.normalized(QString::NormalizationForm_C);
    s.removeIf([](QChar c) {
        return (c.category() == QChar::Other_Control && !c.isSpace()) ||
               c.category() == QChar::Other_Format;
    });
    return s.simplified();
}
inline int cells(const QString& s) {
    int n = 0;
    for (auto c : s.toUcs4())
        n += std::max(0, wcwidth(c));
    return n;
}
inline QString fit(const QString& s, int cols) {
    int used = 0, end = 0;
    for (auto c : s.toUcs4()) {
        used += std::max(0, wcwidth(c));
        if (used > cols)
            break;
        end += QChar::requiresSurrogates(c) ? 2 : 1;
    }
    return s.left(end);
}

struct Line {
    int left;
    QByteArray data;
    bool colors;

    Line(int width, bool colors, QRgb bg = Night) : left(width), colors(colors) {
        if (colors)
            data = color(bg, true);
    }
    void space(int n) {
        n = qBound(0, n, left);
        left -= n;
        data += QByteArray(n, ' ');
    }
    void put(const QString& text, QRgb ink = Ink, int width = -1, bool bold = false) {
        const int cap = width < 0 ? left : std::min(width, left);
        if (cap <= 0)
            return;
        auto s = clean(text);
        if (cells(s) > cap)
            s = fit(s, cap - 1) + u'…';
        if (colors)
            data += color(ink);
        if (bold)
            data += "\033[1m";
        data += s.toUtf8();
        if (bold)
            data += "\033[22m";
        const int used = cells(s);
        left -= used;
        if (width >= 0)
            space(cap - used);
    }
    void right(const QString& text, QRgb ink = Dim) {
        const int gap = left - cells(clean(text));
        if (gap >= 1) {
            space(gap);
            put(text, ink);
        }
    }
};
} // namespace glim::tui
