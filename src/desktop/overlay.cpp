#include "overlay.h"
#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>
namespace glim {
class Overlay::Sheet final : public QWidget {
    Overlay& desktop;
    bool event(QEvent* event) override {
        if (event->type() == QEvent::Enter || event->type() == QEvent::MouseMove)
            desktop.enter(this, static_cast<QSinglePointEvent*>(event)->position().toPoint());
        else if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
            static constexpr int modifiers[] = {Qt::Key_Alt,    Qt::Key_AltGr, Qt::Key_Control,
                                                Qt::Key_Shift,  Qt::Key_Meta,  Qt::Key_Super_L,
                                                Qt::Key_Super_R};
            const auto* key = static_cast<QKeyEvent*>(event);
            if (!key->isAutoRepeat() &&
                std::ranges::find(modifiers, key->key()) == std::end(modifiers))
                desktop.pressed(key->keyCombination(), event->type() == QEvent::KeyPress);
        }
        return QWidget::event(event);
    }

  public:
    LayerShellQt::Window* layer;
    QScreen* output;
    Sheet(Overlay& desktop, QScreen* output)
        : QWidget(nullptr, Qt::FramelessWindowHint), desktop(desktop), output(output) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setMouseTracking(true);
        setFixedSize(output->geometry().size());
        winId();
        windowHandle()->setScreen(output);
        using Layer = LayerShellQt::Window;
        layer = Layer::get(windowHandle());
        layer->setScope("glim-pointer");
        layer->setLayer(Layer::LayerOverlay);
        layer->setAnchors(
            {Layer::AnchorTop | Layer::AnchorBottom | Layer::AnchorLeft | Layer::AnchorRight});
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
    }
};
Overlay::Overlay(std::function<void()> changed) : Desktop(std::move(changed)) {
    patience.setSingleShot(true);
    connect(&patience, &QTimer::timeout, this, &Overlay::lend);
    pace.setInterval(8);
    connect(&pace, &QTimer::timeout, this, &Overlay::check);
}
Overlay::~Overlay() = default;
void Overlay::enter(Sheet* sheet, QPoint position) {
    current = sheet;
    find(sheet->output->geometry().topLeft() + position);
}
void Overlay::takeKeyboard(int after) {
    patience.start(after);
}
void Overlay::lend() {
    pace.start();
    if (sheets.empty())
        return;
    auto* sheet = current ? current : sheets.front().get();
    sheet->layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
    sheet->update();
}
bool Overlay::wantsKeyboard() const {
    return pace.isActive();
}
bool Overlay::hasKeyboard() const {
    return std::ranges::any_of(sheets, [window = QGuiApplication::focusWindow()](const auto& sheet) {
        return sheet->windowHandle() == window;
    });
}
void Overlay::check() {
    if (!hasKeyboard())
        return;
    const auto now = QGuiApplication::queryKeyboardModifiers() &
                     (Qt::AltModifier | Qt::ControlModifier | Qt::ShiftModifier | Qt::MetaModifier);
    if (std::exchange(modifiers, now) != now)
        changed();
}
bool Overlay::knowsPointer() const {
    return current;
}
void Overlay::watch(bool on) {
    patience.stop();
    pace.stop();
    current = nullptr;
    sheets.clear();
    if (!on)
        return;
    survey();
    // The window can have changed its size without an announcement.
    if (!looking())
        return;
    for (auto* screen : QGuiApplication::screens())
        sheets.push_back(std::make_unique<Sheet>(*this, screen));
    for (const auto& sheet : sheets)
        sheet->show();
}
void Overlay::place(QVector<Window> windows, bool ordered) {
    area = {};
    for (const auto* screen : QGuiApplication::screens())
        area |= screen->geometry();
    arrange(std::move(windows), ordered);
}
std::function<QImage(QRect, QString&)> Overlay::picture() const {
    struct Output {
        QString name;
        QRect area;
    };
    QVector<Output> outputs;
    for (const auto* screen : QGuiApplication::screens())
        outputs.append({screen->name(), screen->geometry()});
    return [pixels = pixels, shade = shade, outputs](QRect region, QString& error) {
        const auto output = std::ranges::find_if(
            outputs, [&](const auto& output) { return output.area.contains(region.center()); });
        if (output == outputs.end())
            return QImage{};
        const auto part = region & output->area;
        const auto copy = pixels->output(output->name, error, part.translated(-output->area.topLeft()),
                                         output->area.size());
        if (copy.isNull())
            return QImage{};
        QImage image(region.size(), QImage::Format_RGB32);
        image.fill(Qt::black);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(part.translated(-region.topLeft()), copy);
        const QMutexLocker lock(&shade->mutex);
        if (!shade->behind.isNull())
            painter.drawImage(shade->area.topLeft() - region.topLeft(), shade->behind);
        return image;
    };
}
// The card is part of the picture of the screen. What it hides is kept from before it opens.
void Overlay::cover(QRect card) {
    if (card.isEmpty()) {
        // The desktop needs a moment to take the card away.
        QTimer::singleShot(50, this, [this, area = shade->area] {
            const QMutexLocker lock(&shade->mutex);
            if (shade->area == area)
                shade->behind = {};
        });
        return;
    }
    if (card == shade->area && !shade->behind.isNull())
        return;
    QString error;
    auto behind = picture()(card, error);
    const QMutexLocker lock(&shade->mutex);
    shade->area = card;
    shade->behind = std::move(behind);
}
Capture Overlay::capture(const Window& window) const {
    return [picture = picture(), corner = window.rect.topLeft()](QRect region, QString& error) {
        return picture(region.translated(corner), error);
    };
}
QImage Overlay::screenshot(const QString& output, QString& error) const {
    return pixels->output(output, error);
}
} // namespace glim
