#include "screen.h"
#include "desktop/x11.h"
#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>
namespace glim {
Screen::Screen() : x(std::make_unique<X11>()) {}
Screen::~Screen() = default;
Desktop* Screen::running() const {
    return desktop && desktop->available() ? desktop.get() : nullptr;
}
QStringList Screen::apps() const {
    const bool complete = running() && desktop->complete();
    return (complete ? QStringList{} : x->apps()) + (desktop ? desktop->apps : QStringList{});
}
QString Screen::source(const Target& target) const {
    if (!target.id)
        return "idle";
    if (target.native)
        return desktop->name();
    return qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") ? "X11" : "XWayland";
}
bool Screen::native() const {
    return running();
}
Target Screen::active(const Config& cfg) {
    auto app = resolve(cfg);
    if (running()) {
        desktop->reportProfile(app);
        if (const auto trouble = desktop->trouble(); !trouble.isEmpty())
            warning = trouble;
    }
    return app;
}
Target Screen::resolve(const Config& cfg) {
    if (!cfg.native && desktop)
        suspend();
    if (cfg.native && !opened) {
        opened = true;
        desktop = Desktop::open([this] {
            if (changed)
                changed();
        });
    }
    if (running() && desktop->complete()) {
        warning.clear();
        return desktop->target(cfg, false);
    }
    const auto own = desktop ? x->focused(cfg) : x->pointed(cfg);
    if (own)
        warning.clear();
    if (!desktop) {
        if (!own && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
            warning = cfg.native ? "This desktop does not tell Glim about its windows"
                                 : "Only X11 windows are read. Turn on Native Wayland.";
        return own.value_or(Target{});
    }
    // A game keeps the pointer to itself, so the desktop has nothing to add.
    if (own && own->game) {
        desktop->suspend();
        return *own;
    }
    const auto native = desktop->target(cfg, own.has_value());
    if (!own)
        warning = desktop->trouble();
    return native.id || desktop->elsewhere() ? native : own.value_or(Target{});
}
Camera Screen::camera(const Target& t) const {
    if (t.id && !t.native)
        return x->camera(t.id);
    if (t.id && desktop)
        return desktop->camera();
    return [](QRect) { return QImage{}; };
}
bool Screen::eventful() const {
    return running() && desktop->reportsKeys();
}
void Screen::rebind() {
    if (desktop) {
        desktop->reportProfile({});
        desktop->suspend();
    }
}
QImage Screen::screenshot(QPoint anchor, QString& error) {
    auto output = QGuiApplication::screenAt(anchor);
    if (!output)
        output = QGuiApplication::primaryScreen();
    if (desktop)
        return desktop->screenshot(output ? output->name() : QString{}, error);
    return output ? output->grabWindow(0).toImage() : QImage{};
}
Pointer Screen::poll(const Target& t) {
    return t.native ? desktop->poll(t) : x->poll(t, running());
}
void Screen::arm(const Target& t) {
    if (!t.native)
        return x->arm(t, running());
    desktop->details(&t);
    desktop->reports(&t);
}
void Screen::cover(QRect card) {
    if (desktop)
        desktop->cover(card);
}
void Screen::suspend() {
    desktop.reset();
    opened = false;
    warning.clear();
}
void Screen::release() {
    if (desktop) {
        desktop->reports(nullptr);
        desktop->details(nullptr);
    }
    x->release();
}
} // namespace glim
