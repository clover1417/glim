#pragma once
#include "config.h"
#include "dialogue.h"
#include <QWidget>
namespace glim {
class Card final : public QWidget {
    QImage face;
    QRect spot;
    void paintEvent(QPaintEvent*) override;

  public:
    explicit Card(QWidget* parent = nullptr);
    static QImage render(const Style& style, const Gloss& gloss, bool expanded,
                         const Definition& entry = {}, qreal ratio = 1.0);
    void present(const Style& style, const Gloss& gloss, bool expanded, const Definition& entry,
                 std::optional<QPoint> anchor = {});
    // Where the card is on the desktop.
    QRect place() const {
        return spot;
    }
};
Gloss sample();
} // namespace glim
