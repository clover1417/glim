#pragma once
#include <QColor>
#include <QString>
#include <QVector>
#include <algorithm>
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
// How many cells a terminal uses for a character.
inline int cells(char32_t c) {
#ifdef Q_OS_WIN
    const auto category = QChar::category(c);
    if (category == QChar::Mark_NonSpacing || category == QChar::Mark_Enclosing)
        return 0;
    static constexpr std::pair<char32_t, char32_t> wide[] = {
        {0x1100, 0x115f}, {0x2e80, 0x303e},   {0x3041, 0x33ff},   {0x3400, 0x4dbf},   {0x4e00, 0x9fff},
        {0xa000, 0xa4cf}, {0xac00, 0xd7a3},   {0xf900, 0xfaff},   {0xfe30, 0xfe6f},   {0xff00, 0xff60},
        {0xffe0, 0xffe6}, {0x1f300, 0x1f64f}, {0x1f900, 0x1f9ff}, {0x20000, 0x3fffd},
    };
    return std::ranges::any_of(wide, [c](auto range) { return c >= range.first && c <= range.second; })
               ? 2
               : 1;
#else
    return std::max(0, wcwidth(wchar_t(c)));
#endif
}
inline int cells(const QString& s) {
    int n = 0;
    for (auto c : s.toUcs4())
        n += cells(char32_t(c));
    return n;
}
inline QString fit(const QString& s, int cols) {
    int used = 0, end = 0;
    for (auto c : s.toUcs4()) {
        used += cells(char32_t(c));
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
