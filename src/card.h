#pragma once
#include "config.h"
#include "lookups.h"
#include <QWidget>
#include <functional>
#include <memory>
namespace glim {
class Card final : public QWidget {
    struct Face;
    std::unique_ptr<Face> face;
    QRect spot;
    void paintEvent(QPaintEvent*) override;
    void hideEvent(QHideEvent*) override;

  public:
    // Hears where the card opens just before it does, and an empty place when it closes.
    std::function<void(QRect)> covering;
    explicit Card(QWidget* parent = nullptr);
    ~Card() override;
    void paint(QPainter& painter) const;
    static QString description(const Style& style, const Lookup& lookup, bool expanded);
    static QImage render(const Style& style, const Gloss& gloss, bool expanded,
                         const Definition& entry = {}, qreal ratio = 1.0, int availableWidth = 0);
    void present(const Style& style, const Gloss& gloss, bool expanded, const Definition& entry,
                 std::optional<QPoint> anchor = {});
    // Where the card is on the desktop.
    QRect place() const {
        return spot;
    }
};
Lookup sample();
} // namespace glim
