#include "desktop.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeySequence>
#include <QPainter>
#include <QRegion>
#include <QScreen>
namespace glim {
namespace {
Profile profileOf(const Config& config, const Window& window) {
    auto profile = config.profile(window.name);
    if (!window.others.isEmpty())
        profile.prefetch = false;
    for (const auto& name : window.others)
        profile.enabled &= config.profile(name).enabled;
    return profile;
}
bool readable(const Window& window, const Profile& profile) {
    return !window.id.isEmpty() && eligibleApp(window.name) && !window.rect.isEmpty() &&
           profile.enabled;
}
} // namespace
void hide(const QVector<QRect>& covers, QRect region, QImage& image) {
    QRegion covered;
    for (const auto& cover : covers)
        covered += cover.intersected(region).translated(-region.topLeft());
    if (covered.isEmpty() || image.isNull())
        return;
    QHash<QRgb, int> colours;
    constexpr int step = 5;
    for (const auto& part : QRegion(image.rect()) - covered)
        for (int y = part.top(); y <= part.bottom(); y += step)
            for (int x = part.left(); x <= part.right(); x += step)
                ++colours[image.pixel(x, y)];
    const auto common = std::ranges::max_element(colours);
    if (common == colours.end()) {
        image.fill(Qt::black);
        return;
    }
    QPainter painter(&image);
    for (const auto& part : covered)
        painter.fillRect(part, QColor(common.key()));
}
Desktop::Desktop(std::function<void()> changed) : changed(std::move(changed)) {}
void Desktop::close() {
    reportProfile({});
    reports(nullptr);
    suspend();
}
void Desktop::fail(const QString& problem) {
    issue = problem;
}
void Desktop::focus(Window next) {
    if (next != focused) {
        focused = window = std::move(next);
        ++serial;
        held = false;
        track(false);
    }
    changed();
}
void Desktop::arrange(QVector<Window> windows, bool shared) {
    if (shared)
        for (auto window = windows.begin(); window != windows.end(); ++window)
            for (auto above = window + 1; above != windows.end(); ++above)
                if (const auto common = window->rect & above->rect; !common.isEmpty())
                    window->covers << common.translated(-window->rect.topLeft());
    stack = std::move(windows);
    const auto active = std::ranges::find_if(stack, [](const auto& w) { return w.surface.focused; });
    focus(active == stack.end() ? Window{} : *active);
    if (tracking && positioned)
        find(pointer);
}
void Desktop::look(int keys, QPoint position) {
    Qt::KeyboardModifiers now;
    now.setFlag(Qt::AltModifier, keys & Alt);
    now.setFlag(Qt::ControlModifier, keys & Control);
    now.setFlag(Qt::ShiftModifier, keys & Shift);
    now.setFlag(Qt::MetaModifier, keys & Meta);
    if (std::exchange(modifiers, now) != now)
        changed();
    if (looking())
        find(position);
}
void Desktop::find(QPoint position) {
    const auto top = std::find_if(stack.crbegin(), stack.crend(),
                                  [&](const auto& window) { return window.rect.contains(position); });
    point(position, top == stack.crend() ? Window{} : *top);
}
void Desktop::point(QPoint position, std::optional<Window> under) {
    if (!tracking)
        return;
    bool moved = !positioned || pointer != position;
    if (under) {
        under->surface.focused = under->id == focused.id;
        moved |= *under != pointed;
        pointed = std::move(*under);
    }
    pointer = position;
    positioned = true;
    lost = false;
    if (moved)
        changed();
}
void Desktop::selectWindow(const Window& next) {
    if (window != next) {
        window = next;
        ++serial;
    }
}
void Desktop::fired(Chord chord, bool down) {
    if (chord == Hold)
        held = down;
    if (down && !bound[chord].isEmpty()) {
        if (chord == Copy || chord == Print)
            pending = Shot::Screen;
        if (chord == Region)
            pending = Shot::Region;
        if (chord == Expand)
            toggle = true;
    }
    changed();
}
void Desktop::unbind(Chord chord) {
    if (!bound[chord].isEmpty()) {
        drop(chord);
        bound[chord].clear();
    }
}
bool Desktop::bind(Chord chord, const QString& keys, bool optional) {
    if (bound[chord] == keys)
        return true;
    unbind(chord);
    if (keys.isEmpty() || !grab(chord, keys)) {
        if (!optional) {
            issue = keys + " is unavailable. Choose a different shortcut.";
            if (chord == Copy) {
                copyError = issue;
                retryCopy.start();
            }
        }
        return false;
    }
    if (chord == Copy) {
        if (issue == copyError)
            issue.clear();
        copyError.clear();
        retryCopy.invalidate();
    }
    bound[chord] = keys;
    return true;
}
void Desktop::track(bool active) {
    if (tracking == active)
        return;
    positioned = false;
    tracking = active;
    if (active) {
        pointed = focused;
        positionWait.start();
        captureError->clear();
    } else
        details(nullptr);
    watch(active);
}
void Desktop::release() {
    unbind(Hold);
    unbind(Expand);
    held = false;
    hold.clear();
}
void Desktop::suspend() {
    track(false);
    release();
    window = focused;
}
void Desktop::disconnected() {
    modifiers = {};
    stack.clear();
    apps.clear();
    focus({});
}
bool Desktop::pressing(const Config& cfg) const {
    if (held)
        return true;
    auto down = [this](const Profile& profile) {
        return profile.enabled && triggerOf(profile.hold).isEmpty() && modifiersDown(profile.hold);
    };
    return modifiers && (down(cfg.standard) || std::any_of(cfg.apps.cbegin(), cfg.apps.cend(), down));
}
bool Desktop::elsewhere() const {
    return window.id != focused.id;
}
bool Desktop::seeking() const {
    return tracking && !positioned && !lost;
}
void Desktop::follow(const Config& cfg) {
    const bool pressed = pressing(cfg);
    const auto mine = profileOf(cfg, focused);
    idlePointer =
        !pressed && supportsIdlePointer() && mine.prefetch && !mine.game() && readable(focused, mine);
    if (pressed && tracking && !positioned && positionWait.elapsed() > 250) {
        lost = true;
        track(false);
    }
    track(pressed || idlePointer);
    if (pressed) {
        if (positioned)
            selectWindow(pointed);
        return;
    }
    lost = false;
    if (mine.prefetch) {
        // An idle pointer can supply occlusion metadata but never switch application profiles.
        selectWindow(idlePointer && positioned && pointed.id == focused.id &&
                             pointed.name == focused.name
                         ? pointed
                         : focused);
    } else if (elsewhere()) {
        const auto other = profileOf(cfg, window);
        if (!readable(window, other) || mine.game() || mine.hold != other.hold)
            selectWindow(focused);
    }
}
Target Desktop::target(const Config& cfg, bool foreign) {
    unsupportedPrefetch = false;
    if (!available()) {
        suspend();
        return {};
    }
    follow(cfg);
    auto profile = profileOf(cfg, window);
    if ((foreign && !elsewhere()) || !readable(window, profile)) {
        release();
        return {};
    }
    patience = profile.delay;
    unsupportedPrefetch = profile.prefetch && !profile.game() && !supportsIdlePointer();
    if (unsupportedPrefetch)
        profile.prefetch = false;
    if (hold != profile.hold) {
        release();
        issue.clear();
        hold = profile.hold;
        if (!triggerOf(hold).isEmpty())
            bind(Hold, hold);
        else if (!reportsKeys())
            issue = "Choose a shortcut with a letter on this desktop";
    }
    return {.id = serial,
            .name = window.name,
            .size = window.rect.size(),
            .keys = profile,
            .native = true,
            .game = profile.game(),
            .surface = window.surface};
}
bool Desktop::modifiersDown(const QString& chord) const {
    if (!modifiers)
        return false;
    const auto seq = QKeySequence::fromString(chord + "+A", QKeySequence::PortableText);
    if (seq.isEmpty())
        return false;
    const auto wanted = seq[0].keyboardModifiers();
    const auto extra = modifiers & ~wanted;
    const bool composing =
        !bound[Region].isEmpty() && !(extra & ~(Qt::ShiftModifier | Qt::MetaModifier));
    return wanted && (modifiers == wanted || (composing && (modifiers & wanted) == wanted));
}
Pointer Desktop::poll(const Target& t) {
    const bool down = triggerOf(t.keys.hold).isEmpty() ? modifiersDown(t.keys.hold) : held;
    // Bind on the modifier edge, before pointer delivery, OCR or translation.
    if (down)
        reports(&t);
    const bool ready = positioned && pointed.id == window.id && pointed.name == window.name &&
                       window.rect.contains(pointer);
    auto shot = ready || !down ? takeShot() : Shot::NoneRequested;
    if (!down && !reportChord.isEmpty())
        reports(nullptr);
    return {pointer - window.rect.topLeft(),
            down && ready,
            std::exchange(toggle, false),
            logical(pointer),
            shot,
            down && !positioned,
            ready};
}
QPoint Desktop::logical(QPoint position) const {
    const auto* screen = QGuiApplication::primaryScreen();
    if (!screen || area.isEmpty())
        return position;
    const auto whole = screen->virtualGeometry();
    const auto inside = position - area.topLeft();
    return whole.topLeft() + QPoint(qRound(double(inside.x()) * whole.width() / area.width()),
                                    qRound(double(inside.y()) * whole.height() / area.height()));
}
void Desktop::details(const Target* app) {
    if (!app) {
        unbind(Expand);
        toggle = false;
    } else
        bind(Expand, modifiersOf(app->keys.hold) + "+" + app->keys.expand);
}
void Desktop::reportProfile(const Target& app) {
    if (app.id == reportTarget) {
        if (!profileChord.isEmpty() && retryCopy.isValid() && retryCopy.elapsed() >= 2000)
            bind(Copy, profileChord);
        return;
    }
    reportTarget = app.id;
    pending = Shot::NoneRequested;
    // With a modifier-only hold the report chord already includes the entire
    // trigger. Register it once for the focused profile, before the first press.
    QString chord;
    if (app.id && triggerOf(app.keys.hold).isEmpty())
        chord = modifiersOf(app.keys.hold) + "+" + app.keys.screenshot;
    if (chord == profileChord)
        return;
    profileChord = chord;
    if (chord.isEmpty()) {
        unbind(Copy);
        if (issue == copyError)
            issue.clear();
        copyError.clear();
        retryCopy.invalidate();
    } else
        bind(Copy, chord);
}
void Desktop::reports(const Target* app) {
    if (!app) {
        reportChord.clear();
        if (profileChord.isEmpty())
            unbind(Copy);
        unbind(Print);
        unbind(Region);
        return;
    }
    const auto chord = app->keys.hold + "+" + app->keys.screenshot;
    if (chord == reportChord)
        return;
    reportChord = chord;
    const auto mods = modifiersOf(app->keys.hold);
    if (profileChord.isEmpty())
        bind(Copy, mods + "+" + app->keys.screenshot);
    // Leave the normal shortcuts of the desktop in place. Only add free chords with the extra Alt.
    if (mods == "Alt") {
        bind(Print, "Alt+Print", true);
        if (supportsRegion())
            bind(Region, "Meta+Alt+Shift+S", true);
    }
}
Shot Desktop::takeShot() {
    return std::exchange(pending, Shot::NoneRequested);
}
Camera Desktop::camera() const {
    return
        [copy = capture(window), covers = window.covers, error = captureError](QRect region) -> QImage {
            if (region.isEmpty())
                return {};
            QString problem;
            auto image = copy(region, problem);
            if (!problem.isEmpty())
                QMetaObject::invokeMethod(
                    qApp, [error, problem] { *error = problem; }, Qt::QueuedConnection);
            else
                hide(covers, region, image);
            return image;
        };
}
QString Desktop::trouble() const {
    if (unsupportedPrefetch && issue.isEmpty() && captureError->isEmpty())
        return name() + " cannot track the pointer for advance reading. Hold the lookup shortcut.";
    return issue.isEmpty() ? *captureError : issue;
}
} // namespace glim
