#include "card.h"
#include "acronyms.h"
#include "meaning.h"
#include <LayerShellQt/Window>
#include <QApplication>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QTextLayout>
#include <QWindow>
namespace glim {
Gloss sample() {
    Block b;
    for (const auto& word : QStringLiteral("My conclusion should be watertight.").split(' '))
        b.append(word, {});
    const auto vi = Rendering::read("<a i=1>Kết luận</a> của tôi phải <a i=4>chắc chắn</a> .");
    return interpret(b, vi, {{"watertight", "kín nước"}}).glosses.last();
}
namespace {
struct Row {
    QString text;
    QFont font;
    QColor color;
    int gap;
};

QColor mixed(const QColor& a, const QColor& b) {
    return QColor::fromRgbF((a.redF() + b.redF()) / 2, (a.greenF() + b.greenF()) / 2,
                            (a.blueF() + b.blueF()) / 2);
}
QTextLayout::FormatRange underline(const Gloss& gloss, bool compact, const QColor& ink) {
    int first = 0, end = gloss.word.size();
    while (first < end && !gloss.word[first].isLetterOrNumber())
        ++first;
    while (end > first && !gloss.word[end - 1].isLetterOrNumber())
        --end;
    QTextCharFormat focus;
    focus.setUnderlineStyle(QTextCharFormat::SingleUnderline);
    focus.setForeground(ink);
    if (compact && !gloss.phrase.isEmpty())
        return {gloss.focus, gloss.length, focus};
    return {int(gloss.before.size()) + first, end - first, focus};
}
} // namespace
QImage Card::render(const Style& s, const Gloss& g, bool expanded, const Definition& entry,
                    qreal ratio) {
    auto px = [&](double n) { return qRound(s.scale * n); };
    auto font = [&](int size, QFont::Weight weight) {
        QFont f(s.font);
        f.setPixelSize(px(size));
        f.setWeight(weight);
        f.setHintingPreference(QFont::PreferNoHinting);
        return f;
    };
    const int em = s.size, pad = px(em * .88), inner = px(s.width + (expanded ? 90 : 0)) - 2 * pad;
    QList<Row> rows;
    auto add = [&](const QString& text, int size, QFont::Weight weight, QColor color, int gap) {
        if (!text.isEmpty())
            rows.append({text, font(size, weight), color, px(gap)});
    };
    const auto original = g.original.isEmpty() ? entry.original : g.original;
    const auto headline = g.contextual.isEmpty() ? original : g.contextual;
    const auto title = g.provisional && !original.isEmpty() ? "Gốc: " + original : headline;
    // The meaning takes its full colour once the service has confirmed it.
    add(title.isEmpty() ? QStringLiteral("…") : title, qRound(em * 1.3125), QFont::DemiBold,
        g.draft ? mixed(s.accent, s.muted) : s.accent, 0);
    auto same = [](QString a, QString b) {
        static const QRegularExpression terminal(R"([.,;:!?]+$)");
        return a.simplified().remove(terminal).compare(b.simplified().remove(terminal),
                                                       Qt::CaseInsensitive) == 0;
    };
    if (!same(g.usage, headline))
        add(g.usage, em, QFont::Medium, s.foreground, 1);
    if (!sameLetters(g.expansion, headline))
        add(g.expansion, em - 2, QFont::Normal, s.foreground, 2);
    // A name that is the same in both languages needs a word of explanation.
    const bool unexplained = sameLetters(g.expansion, headline) || sameLetters(g.word, headline);
    if (unexplained || expanded)
        add(g.about, em - 2, QFont::Normal, s.foreground, 2);
    if (!g.provisional && g.expansion.isEmpty() &&
        (expanded || (!original.isEmpty() && !same(original, headline) && !same(original, g.usage))))
        add("Gốc: " + (original.isEmpty() ? QStringLiteral("…") : original), em - 2, QFont::Normal,
            s.foreground, 2);
    const int sourceRow = rows.size();
    add(g.phrase.isEmpty() ? g.word : g.phrase, em - 2, QFont::Normal, s.muted, 4);
    int sentenceRow = -1;
    int rule = -1;
    if (expanded) {
        rule = rows.size();
        auto detail = g.word;
        detail.remove(QRegularExpression(R"([.,!?;:]+$)"));
        if (!entry.type.isEmpty() && g.expansion.isEmpty())
            detail += "   " + entry.type;
        if (!entry.sound.isEmpty())
            detail += "   /" + entry.sound + "/";
        add(detail, em, QFont::DemiBold, s.foreground, 20);
        add(g.note, em - 1, QFont::Normal, s.foreground, 5);
        // A dictionary entry for the letters of an acronym is about another word.
        if (g.expansion.isEmpty()) {
            add(entry.meaning, em - 1, QFont::Normal, s.foreground, 6);
            add(entry.example, em - 2, QFont::Normal, s.muted, 5);
            if (!same(entry.alternatives, headline) && !same(entry.alternatives, original))
                add(entry.alternatives, em - 1, QFont::Normal, s.accent, 6);
        } else if (!g.others.isEmpty())
            add("Nghĩa khác: " + g.others, em - 1, QFont::Normal, s.foreground, 6);
        if (!g.before.isEmpty() || !g.after.isEmpty()) {
            sentenceRow = rows.size();
            add(g.before + g.word + g.after, em - 1, QFont::Normal, s.muted, 12);
        }
        if (!same(g.sentence, headline) && !same(g.sentence, g.usage))
            add(g.sentence, em - 1, QFont::Normal, s.foreground, 4);
    }
    int width = 0;
    for (const auto& row : rows)
        width = std::max(width, qCeil(QFontMetricsF(row.font).horizontalAdvance(row.text)));
    width = std::min(inner, std::max(px(expanded ? 194 : 112), width + px(6)));
    int outer = width + 2 * pad, y = px(.60 * em), lineY = 0;
    QList<QPair<int, QSharedPointer<QTextLayout>>> layouts;
    for (int i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        if (i == rule)
            lineY = y + px(10);
        y += row.gap;
        auto layout = QSharedPointer<QTextLayout>::create(row.text, row.font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout->setTextOption(option);
        QTextCharFormat format;
        format.setForeground(row.color);
        QList<QTextLayout::FormatRange> ranges{{0, int(row.text.size()), format}};
        if (i == sourceRow || i == sentenceRow)
            ranges.append(underline(g, i == sourceRow, s.foreground));
        layout->setFormats(ranges);
        layout->beginLayout();
        int h = 0;
        for (;;) {
            auto line = layout->createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(width);
            line.setPosition({0, qreal(h)});
            h += qCeil(line.height()) + px(1);
        }
        layout->endLayout();
        layouts.append({y, layout});
        y += h;
    }
    int height = y + px(.60 * em);
    QImage out(QSize(qCeil(outer * ratio), qCeil(height * ratio)), QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(ratio);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    QColor edge = s.muted;
    edge.setAlpha(90);
    p.setPen(QPen(edge, 1));
    p.setBrush(s.background);
    p.drawRoundedRect(QRectF(.5, .5, outer - 1, height - 1), px(9), px(9));
    if (lineY)
        p.drawLine(pad, lineY, outer - pad, lineY);
    for (auto& pair : layouts)
        pair.second->draw(&p, {qreal(pad), qreal(pair.first)});
    return out;
}
Card::Card(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                          Qt::WindowTransparentForInput | Qt::WindowStaysOnTopHint |
                          Qt::X11BypassWindowManagerHint) {
    setWindowTitle("Glim");
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
}
void Card::paintEvent(QPaintEvent*) {
    QPainter(this).drawImage(0, 0, face);
}
void Card::hideEvent(QHideEvent*) {
    if (covering)
        covering({});
}
void Card::present(const Style& s, const Gloss& g, bool expanded, const Definition& entry,
                   std::optional<QPoint> anchor) {
    auto pos = anchor ? *anchor : QCursor::pos();
    auto screen = QGuiApplication::screenAt(pos);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    auto bounds = screen->geometry().adjusted(8, 8, -8, -8);
    face = render(s, g, expanded, entry, screen->devicePixelRatio());
    auto extent = face.deviceIndependentSize().toSize();
    extent.scale(extent.boundedTo(bounds.size()), Qt::KeepAspectRatio);
    if (extent != face.deviceIndependentSize().toSize())
        face = face.scaled(extent * screen->devicePixelRatio(), Qt::KeepAspectRatio,
                           Qt::SmoothTransformation);
    setFixedSize(extent);
    const int margin = qRound(s.margin * s.scale);
    int above = pos.y() - height() - margin, below = pos.y() + margin + 6;
    bool up = (s.position == "above" || (s.position == "auto" && pos.y() > bounds.center().y()) ||
               below + height() > bounds.bottom()) &&
              above >= bounds.top();
    spot = {QPoint(qBound(bounds.left(), pos.x() - width() / 3, bounds.right() - width() + 1),
                   qBound(bounds.top(), up ? above : below, bounds.bottom() - height() + 1)),
            extent};
    if (QGuiApplication::platformName() == "wayland") {
        // A Wayland window cannot place itself. The layer shell measures from a screen corner.
        winId();
        auto* layer = LayerShellQt::Window::get(windowHandle());
        if (layer->scope() != "glim") {
            using Layer = LayerShellQt::Window;
            layer->setScope("glim");
            layer->setLayer(Layer::LayerOverlay);
            layer->setAnchors({Layer::AnchorTop | Layer::AnchorLeft});
            layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
            layer->setExclusiveZone(-1);
        }
        if (layer->screen() != screen) {
            hide();
            layer->setScreen(screen);
        }
        const auto corner = spot.topLeft() - screen->geometry().topLeft();
        layer->setMargins({corner.x(), corner.y(), 0, 0});
    } else
        move(spot.topLeft());
    if (covering)
        covering(spot);
    show();
    update();
}
} // namespace glim
