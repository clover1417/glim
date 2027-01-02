#include "card.h"
#include "acronyms.h"
#include "desktop/desktop.h"
#include "explanation.h"
#include "terminology.h"
#include <QApplication>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QTextLayout>
namespace glim {
Lookup sample() {
    static const Lookup example = [] {
        Block block;
        for (const auto& word : QStringLiteral("We sat on the bank of the river.").split(' '))
            block.append(word, {});
        const auto gloss = Terminology(block).offline(block).glosses.value(4);
        return Lookup{gloss, explain(gloss)};
    }();
    return example;
}
namespace {
struct Row {
    QString text;
    QFont font;
    QColor color;
    int gap;
    CardField field;
};

int cardWidth(const Style& style, bool expanded, int available) {
    const int limit = qRound(style.scale * (style.width + (expanded ? 90 : 0)));
    return available > 0 ? std::min(limit, available) : limit;
}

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
QList<Row> content(const Style& s, const Gloss& g, bool expanded, const Definition& entry) {
    auto px = [&](double n) { return qRound(s.scale * n); };
    auto font = [&](int size, QFont::Weight weight) {
        QFont f(s.font);
        f.setPixelSize(px(size));
        f.setWeight(weight);
        f.setHintingPreference(QFont::PreferVerticalHinting);
        // An alpha surface can be copied to a display with a different subpixel order.
        f.setStyleStrategy(QFont::NoSubpixelAntialias);
        return f;
    };
    const int em = s.size;
    const auto& fields = s.layout(expanded).fields;
    QList<Row> rows;
    const auto original = g.original.isEmpty() ? entry.original : g.original;
    const auto headline = g.contextual.isEmpty() ? original : g.contextual;
    const auto title = g.provisional && !original.isEmpty() ? "Gốc: " + original : headline;
    const auto draft = mixed(s.accent, s.muted);
    auto same = [](QString a, QString b) {
        static const QRegularExpression terminal(R"([.,;:!?]+$)");
        return a.simplified().remove(terminal).compare(b.simplified().remove(terminal),
                                                       Qt::CaseInsensitive) == 0;
    };
    using F = CardField;
    const bool hasMeaning = fields.contains(F::Meaning);
    const bool hasUsage = fields.contains(F::Usage);
    const bool context = !g.before.isEmpty() || !g.after.isEmpty();
    const bool acronym = !g.expansion.isEmpty();
    const bool literal =
        fields.contains(F::Original) && (!g.provisional || !hasMeaning) && !acronym &&
        (expanded || (!original.isEmpty() && !(hasMeaning && same(original, headline)) &&
                      !(hasUsage && same(original, g.usage))));
    for (const auto field : fields) {
        auto add = [&](const QString& text, int size, QFont::Weight weight, QColor color, int gap) {
            if (!text.isEmpty())
                rows.append({text, font(size, weight), color, rows.isEmpty() ? 0 : px(gap), field});
        };
        switch (field) {
        case F::Meaning:
            add(title.isEmpty() ? QStringLiteral("…") : title, qRound(em * 1.4), QFont::Bold,
                g.draft && contrast(draft, s.background) >= minimumTextContrast ? draft : s.accent,
                em / 2);
            break;
        case F::Usage:
            if (!hasMeaning || !same(g.usage, headline))
                add(g.usage, em, QFont::Medium, s.foreground, 2);
            break;
        case F::Expansion:
            if (!hasMeaning || !sameLetters(g.expansion, headline))
                add(g.expansion, em - 2, QFont::Normal, s.foreground, 2);
            break;
        case F::About:
            if (expanded || !hasMeaning || sameLetters(g.expansion, headline) ||
                sameLetters(g.word, headline))
                add(g.about, em - 2, QFont::Normal, s.foreground, 2);
            break;
        case F::Original:
            if (literal)
                add("Gốc: " + (original.isEmpty() ? QStringLiteral("…") : original), em - 2,
                    QFont::Normal, s.foreground, 2);
            break;
        case F::Phrase:
            add(g.phrase.isEmpty() ? g.word : g.phrase, em - 2, QFont::Normal, s.muted, em / 2);
            break;
        case F::Translation:
            if (context || (!(hasMeaning && same(g.sentence, headline)) &&
                            !(hasUsage && same(g.sentence, g.usage))))
                add(g.sentence, em, QFont::Normal, s.foreground, em / 2);
            break;
        case F::Source:
            if (context || !fields.contains(F::Phrase))
                add(g.before + g.word + g.after, em - 1, QFont::Normal, s.muted, 4);
            break;
        case F::Headword: {
            auto word = g.word;
            static const QRegularExpression terminal(R"([.,!?;:]+$)");
            word.remove(terminal);
            if (!acronym && !entry.head.isEmpty() && entry.head.compare(word, Qt::CaseInsensitive) != 0)
                word = entry.head;
            add(word, em, QFont::DemiBold, s.foreground, em + 6);
            break;
        }
        case F::Grammar:
            if (!acronym) {
                const auto label = partLabel(g, entry);
                if (!rows.isEmpty() && rows.last().field == F::Headword && !label.isEmpty())
                    rows.last().text += QChar::Nbsp + label;
                else
                    add(label, em, QFont::DemiBold, s.foreground, 5);
            }
            break;
        case F::Pronunciation:
            if (!entry.sound.isEmpty()) {
                const auto sound = "/" + entry.sound + "/";
                if (!rows.isEmpty() && rows.last().field == F::Headword)
                    rows.last().text += "   " + sound;
                else
                    add(sound, em, QFont::DemiBold, s.foreground, 5);
            }
            break;
        case F::Note:
            add(g.note, em - 1, QFont::Normal, s.foreground, 5);
            break;
        case F::Definition:
            if (!acronym)
                add(entry.meaning, em - 1, QFont::Normal, s.foreground, 6);
            break;
        case F::Example:
            if (!acronym)
                add(entry.example, em - 2, QFont::Normal, s.muted, 5);
            break;
        case F::Alternatives:
            if (acronym && !g.others.isEmpty())
                add("Nghĩa khác: " + g.others, em - 1, QFont::Normal, s.foreground, 6);
            else if (!acronym && !(hasMeaning && same(entry.alternatives, headline)) &&
                     !(literal && same(entry.alternatives, original)))
                add(entry.alternatives, em - 1, QFont::Normal, s.accent, 6);
            break;
        case F::Word:
            add(g.word, em, QFont::DemiBold, s.foreground, 5);
            break;
        }
    }
    if (rows.isEmpty())
        rows.append(
            {QStringLiteral("Chưa có thông tin"), font(em, QFont::Normal), s.muted, 0, F::Note});
    return rows;
}
} // namespace

QString Card::description(const Style& style, const Lookup& lookup, bool expanded) {
    QStringList parts;
    for (const auto& row : content(style, lookup.gloss, expanded, lookup.entry))
        parts << row.text;
    return parts.join(". ");
}

struct Card::Face {
    QSize size;
    QColor background, separator;
    QRect divider;
    int radius, padding;
    QList<QPair<int, QSharedPointer<QTextLayout>>> layouts;

    Face(const Style& style, const Gloss& gloss, bool expanded, const Definition& entry,
         int availableWidth);
    void paint(QPainter& painter) const;
};

Card::Face::Face(const Style& s, const Gloss& g, bool expanded, const Definition& entry,
                 int availableWidth)
    : background(s.background), separator(s.muted) {
    auto px = [&](double n) { return qRound(s.scale * n); };
    const int em = s.size;
    padding = px(em);
    const int inner = std::max(availableWidth, 4 * padding) - 2 * padding;
    const auto rows = content(s, g, expanded, entry);
    int width = 0;
    for (const auto& row : rows)
        width = std::max(width, qCeil(QFontMetricsF(row.font).horizontalAdvance(row.text)));
    width = std::min(inner, std::max(px(expanded ? 194 : 112), width + px(6)));
    int outer = width + 2 * padding, y = px(.68 * em), lineY = 0;
    for (int i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        if (i && row.field == CardField::Headword)
            lineY = y + px(em / 2 + 3);
        y += row.gap;
        auto layout = QSharedPointer<QTextLayout>::create(row.text, row.font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout->setTextOption(option);
        QTextCharFormat format;
        format.setForeground(row.color);
        QList<QTextLayout::FormatRange> ranges{{0, int(row.text.size()), format}};
        if (row.field == CardField::Phrase || row.field == CardField::Source)
            ranges.append(underline(g, row.field == CardField::Phrase, s.foreground));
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
    size = {outer, y + px(.8 * em)};
    radius = px(em * .32);
    if (lineY) {
        separator.setAlphaF(.24);
        divider = {padding, lineY, width, px(1)};
    }
}

void Card::Face::paint(QPainter& p) const {
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(background);
    p.drawRoundedRect(QRectF(QPointF(), size), radius, radius);
    if (!divider.isEmpty())
        p.fillRect(divider, separator);
    for (const auto& [y, text] : layouts)
        text->draw(&p, {qreal(padding), qreal(y)});
}

QImage Card::render(const Style& s, const Gloss& g, bool expanded, const Definition& entry, qreal ratio,
                    int availableWidth) {
    const Face layout(s, g, expanded, entry, cardWidth(s, expanded, availableWidth));
    QImage out(layout.size * ratio, QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(ratio);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    layout.paint(painter);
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
Card::~Card() = default;

void Card::paint(QPainter& painter) const {
    if (!face)
        return;
    painter.save();
    if (size() != face->size) {
        const auto factor =
            std::min(qreal(width()) / face->size.width(), qreal(height()) / face->size.height());
        painter.scale(factor, factor);
    }
    face->paint(painter);
    painter.restore();
}

void Card::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    paint(painter);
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
    auto bounds = screen->availableGeometry().adjusted(8, 8, -8, -8);
    const int limit = cardWidth(s, expanded, bounds.width());
    face = std::make_unique<Face>(s, g, expanded, entry, limit);
    // Reflow a long bilingual passage into spare horizontal space before shrinking the text.
    if (face->size.height() > bounds.height() && limit < bounds.width()) {
        const auto wider = qCeil(qreal(limit) * face->size.height() / bounds.height());
        face = std::make_unique<Face>(s, g, expanded, entry, std::min(wider, bounds.width()));
    }
    const auto extent = face->size.scaled(face->size.boundedTo(bounds.size()), Qt::KeepAspectRatio);
    setFixedSize(extent);
    const int margin = qRound(s.margin * s.scale);
    int above = pos.y() - height() - margin, below = pos.y() + margin + 6;
    bool up = (s.position == "above" || (s.position == "auto" && pos.y() > bounds.center().y()) ||
               below + height() > bounds.bottom()) &&
              above >= bounds.top();
    int left = pos.x() - width() / 3;
    if (above < bounds.top() && below + height() > bounds.bottom()) {
        if (pos.x() + margin + width() <= bounds.right())
            left = pos.x() + margin;
        else if (pos.x() - margin - width() >= bounds.left())
            left = pos.x() - margin - width();
    }
    spot = {QPoint(qBound(bounds.left(), left, bounds.right() - width() + 1),
                   qBound(bounds.top(), up ? above : below, bounds.bottom() - height() + 1)),
            extent};
    winId();
    if (!Desktop::lay(*this, screen, spot.topLeft() - screen->geometry().topLeft()))
        move(spot.topLeft());
    if (covering)
        covering(spot);
    show();
    update();
}
} // namespace glim
