#include "screen.h"
#ifdef Q_OS_LINUX
#include "desktop/x11.h"
#endif
#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>
#include <algorithm>
namespace glim {
Screen::Screen() {
#ifdef Q_OS_LINUX
    x = std::make_unique<X11>();
#endif
}
Screen::~Screen() = default;
Desktop* Screen::running() const {
    return desktop && desktop->available() ? desktop.get() : nullptr;
}
QStringList Screen::apps() const {
    auto list = desktop ? desktop->apps : QStringList{};
#ifdef Q_OS_LINUX
    if (!running() || !desktop->complete())
        list += x->apps();
#endif
    return eligibleApps(list);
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
    bool useDesktop = true;
#ifdef Q_OS_LINUX
    useDesktop = cfg.native;
    if (!useDesktop && desktop)
        suspend();
#endif
    if (useDesktop && !opened) {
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
#ifdef Q_OS_LINUX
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
#else
    warning = desktop ? desktop->trouble() : QString{};
    return {};
#endif
}
Camera Screen::camera(const Target& t) const {
#ifdef Q_OS_LINUX
    if (t.id && !t.native)
        return x->camera(t.id);
#endif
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
    if (!output) {
        error = "The selected screen is no longer available";
        return {};
    }
    if (!desktop)
        return output->grabWindow(0).toImage();
    const auto name = output->name();
    if (std::ranges::count(QGuiApplication::screens(), name, &QScreen::name) != 1) {
        error = "Multiple screens share the same name: " + name;
        return {};
    }
    return desktop->screenshot(name, error);
}
Pointer Screen::poll(const Target& t) {
#ifdef Q_OS_LINUX
    if (!t.native)
        return x->poll(t, running());
#endif
    return desktop->poll(t);
}
void Screen::arm(const Target& t) {
#ifdef Q_OS_LINUX
    if (!t.native)
        return x->arm(t, running());
#endif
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
#ifdef Q_OS_LINUX
    x->release();
#endif
}
} // namespace glim
