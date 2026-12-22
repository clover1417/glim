#include "engine.h"
#include "lexicon.h"
#include "phrases.h"
#include <QClipboard>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include <QStandardPaths>
#include <QtConcurrentRun>
namespace glim {
Engine::Slot* Engine::at(QPoint position) {
    if (visible && visible->block.indexAt(position) >= 0)
        return visible;
    if (subtitle.block.indexAt(position) >= 0)
        return &subtitle;
    for (auto& slot : hovers)
        if (slot.block.indexAt(position) >= 0)
            return &slot;
    return nullptr;
}
Engine::Slot& Engine::nextSlot() {
    if (auto current = at(pointer.pos); current && current != &subtitle)
        return *current;
    auto empty = std::min_element(hovers.begin(), hovers.end(),
                                  [](auto& a, auto& b) { return a.used < b.used; });
    if (!empty->block.words.empty())
        *empty = {};
    return *empty;
}
Change Engine::check(const Slot& slot) {
    const auto rect = slot.track.region();
    if (rect.isEmpty())
        return Change::Gone;
    auto image = screen.capture(target.id, rect);
    return image.isNull() ? Change::Altered : slot.track.compare(image, rect.topLeft());
}
Engine::Engine(Config cfg) : config(std::move(cfg)) {
    connect(&selector, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            keepUntil = 0;
            selection.reset();
            shotError = "Cannot open Spectacle";
        }
    });
    connect(&selector, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        keepUntil = 0;
        if (!selection)
            return;
        auto path = selection->filePath("region.png");
        if (status == QProcess::NormalExit && code == 0 && QFileInfo::exists(path)) {
            // Glim owns the clipboard after Spectacle exits, even without a clipboard manager.
            copyShot(QImage(path));
        }
        selection.reset();
    });
    pool.setMaxThreadCount(1);
    // The reader keeps connections that belong to its thread.
    pool.setExpiryTimeout(-1);
    pool.setThreadPriority(QThread::LowPriority);
    tick.setTimerType(Qt::PreciseTimer);
    connect(&tick, &QTimer::timeout, this, &Engine::step);
    connect(&files, &QFileSystemWatcher::fileChanged, this, [this] { debounce.start(120); });
    connect(&files, &QFileSystemWatcher::directoryChanged, this, [this] { debounce.start(120); });
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, [this] { reload(); });
    files.addPath(QFileInfo(configPath()).absolutePath());
    auto terms = QFileInfo(configPath()).dir().filePath("terminology.conf");
    if (QFile::exists(terms))
        files.addPath(terms);
    if (QFileInfo::exists(configPath()))
        files.addPath(configPath());
    // Load the font and underline layout before the first real hover.
    Card::render(config.style, sample(), false);
    clock.start();
    tick.start(15);
}
Engine::~Engine() {
    tick.stop();
    if (selector.state() != QProcess::NotRunning) {
        selection.reset();
        selector.kill();
        selector.waitForFinished(1000);
    }
    clear();
    pool.waitForDone();
}
// Keeps words the user stopped on, in memory only. Words passed on the way do not count.
void Engine::remember() {
    constexpr int glance = 400, capacity = 40;
    const auto lookup = std::exchange(shown, {});
    if (lookup.gloss.word.isEmpty() || clock.elapsed() - shownAt < glance)
        return;
    history.removeIf([&](const Lookup& old) {
        return old.gloss.word == lookup.gloss.word && old.gloss.phrase == lookup.gloss.phrase;
    });
    history.prepend(lookup);
    if (history.size() > capacity)
        history.removeLast();
    ++lookups;
}
void Engine::dismiss() {
    remember();
    keepUntil = 0;
    screen.release();
    card.hide();
    visible = nullptr;
    selected = -1;
    expanded = false;
    early = false;
    review = {};
    detailKey.clear();
    detail = {};
    timing = false;
}
void Engine::clear() {
    reportDue = -1;
    retryReport = false;
    dismiss();
    ++generation;
    hovers = {};
    subtitle = {};
    target = {};
    pointer = {};
    nextVerify = nextHover = nextPrefetch = 0;
    logOpen = false;
    headerStamp = 0;
    lastMove = 0;
    pressedAt = -1;
}
QString Engine::reload() {
    if (!files.files().contains(configPath()) && QFileInfo::exists(configPath()))
        files.addPath(configPath());
    auto terms = QFileInfo(configPath()).dir().filePath("terminology.conf");
    if (QFile::exists(terms) && !files.files().contains(terms))
        files.addPath(terms);
    QString msg;
    auto updated = parseConfig(configText(), msg);
    if (!updated) {
        warning = msg;
        return msg;
    }
    clear();
    screen.suspend();
    web.invalidatePages();
    config = *updated;
    warning.clear();
    return {};
}
void Engine::setEnabled(bool on) {
    if (on == enabled)
        return;
    enabled = on;
    clear();
    if (on)
        tick.start(15);
    else {
        tick.stop();
        screen.suspend();
    }
}
QJsonObject Engine::status() const {
    return {{"enabled", enabled},
            {"app", target.name},
            {"wayland", screen.plasma && config.native},
            {"backend", !target.id                                       ? "idle"
                        : target.wayland                                 ? "KWin Wayland"
                        : qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") ? "X11"
                                                                         : "XWayland"},
            {"mode", !target.id    ? "idle"
                     : target.game ? "game"
                                   : "document"},
            {"hold", target.id ? target.keys.hold : QString{}},
            {"expand", target.id ? target.keys.expand : QString{}},
            {"ocr", reader.available()},
            {"phrases", taggerReady()},
            {"dictionary", dictionaryReady()},
            {"ready", !subtitle.page.glosses.isEmpty() ||
                          std::any_of(hovers.begin(), hovers.end(),
                                      [](const auto& s) { return !s.page.glosses.isEmpty(); })},
            {"visible", card.isVisible()},
            {"screenshots", copies},
            {"screenshot", target.id ? target.keys.screenshot : QString{}},
            {"screenshot_error", shotError},
            {"expanded", expanded},
            {"lookups", lookups},
            {"requests", web.requests},
            {"blocks", web.size()},
            {"scans", qint64(scans)},
            {"translation_ms", lastPrep},
            {"first_meaning_ms", firstPaint},
            {"card_ready_ms", lastPaint},
            {"warning", warning.isEmpty() ? screen.warning : warning}};
}
QStringList Engine::apps() const {
    auto result = screen.apps() + screen.nativeApps;
    result.removeDuplicates();
    result.removeIf([](const auto& name) {
        return !validName(name) || name.compare("glim", Qt::CaseInsensitive) == 0;
    });
    result.sort(Qt::CaseInsensitive);
    return result;
}
void Engine::draw() {
    if (!visible || selected < 0 || !pointer.held)
        return;
    auto& s = *visible;
    Gloss g;
    if (s.settleUntil) {
        const auto& token = s.block.words[selected];
        g.word = g.phrase = token.text;
        g.length = token.text.size();
        g.original = g.contextual = localEntry(token.key()).original;
        g.provisional = true;
    } else if (selected < s.page.glosses.size())
        g = s.page.glosses.at(selected);
    else {
        g = s.preview.glosses.value(selected);
        if (s.retry && g.contextual.isEmpty())
            g.contextual = "Chưa có bản dịch";
    }
    const auto word = g.expansion.isEmpty() ? s.block.words[selected].key() : g.expansion;
    if ((expanded || g.original.isEmpty()) && detailKey != word)
        detail = localEntry(word, g.part);
    if (!expanded && g.provisional && g.contextual.isEmpty() && detail.original.isEmpty()) {
        card.hide();
        return;
    }
    card.present(config.style, g, expanded, detail,
                 target.wayland ? std::optional<QPoint>(pointer.global) : std::nullopt);
    if (!g.provisional && !g.contextual.isEmpty() && !s.page.glosses.isEmpty()) {
        if (shown.gloss.word != g.word || shown.gloss.before != g.before) {
            remember();
            shownAt = clock.elapsed();
        }
        shown = {g, detail};
    }
    if (timing && !firstMeaning && (!g.contextual.isEmpty() || !detail.original.isEmpty())) {
        firstPaint = (clock.nsecsElapsed() - heldAt) / 1e6;
        firstMeaning = true;
    }
    if (timing && !s.page.glosses.isEmpty()) {
        lastPaint = (clock.nsecsElapsed() - heldAt) / 1e6;
        timing = false;
    }
    const bool missing = selected < s.page.glosses.size() && g.original.isEmpty();
    if (!missing && !expanded)
        return;
    if (word.isEmpty() || detailKey == word)
        return;
    detailKey = word;
    web.define(word, [this, word](const Definition& d) {
        if (!visible || word != detailKey || screen.active(config).id != target.id)
            return;
        detail = d;
        if (detail.original.isEmpty())
            detail.original = "Chưa có bản dịch";
        draw();
    });
}
void Engine::expand() {
    if (!visible) {
        early = true;
        return;
    }
    expanded = !expanded;
    if (visible->settleUntil)
        translate(*visible);
    draw();
}
void Engine::showAtPointer(Slot* fresh) {
    if (!pointer.held || expanded)
        return;
    auto slot = at(pointer.pos);
    if (slot && slot != visible && slot != fresh) {
        const auto change = check(*slot);
        const bool recent = clock.elapsed() - slot->reviewed < 1500;
        if (change != Change::Stable &&
            !(recent && (change == Change::Supported || change == Change::Growth))) {
            *slot = {};
            slot = nullptr;
            nextHover = 0;
        }
    }
    if (!slot) {
        if (visible)
            dismiss();
        return;
    }
    int index = slot->block.indexAt(pointer.pos);
    if (visible == slot && selected == index)
        return;
    if (slot != fresh && index != slot->checkedWord &&
        readRisk(slot->block, index) != ReadRisk::Normal) {
        if (visible)
            dismiss();
        *slot = {};
        nextHover = 0;
        return;
    }
    if (visible || !timing)
        heldAt = clock.nsecsElapsed();
    timing = true;
    firstMeaning = false;
    slot->used = clock.nsecsElapsed();
    visible = slot;
    selected = index;
    detailKey.clear();
    detail = {};
    screen.arm(target);
    draw();
    if (early) {
        early = false;
        expand();
    }
}
void Engine::translate(Slot& slot) {
    slot.settleUntil = 0;
    slot.retry = 0;
    auto key = slot.block.text;
    auto start = clock.nsecsElapsed();
    web.translate(
        slot.block,
        [this, gen = generation, s = &slot, key, start](const Page& page) {
            if (gen != generation || s->block.text != key)
                return;
            s->page = page;
            if (page.glosses.isEmpty()) {
                s->retry = clock.elapsed() + web.pause();
            } else {
                lastPrep = (clock.nsecsElapsed() - start) / 1e6;
                s->preview = {};
            }
            if (visible == s && screen.active(config).id == target.id)
                draw();
        },
        &slot.preview);
}
void Engine::prefetch() {
    // The log has many speakers. Use only the paragraph under a stationary pointer.
    int w = target.size.width(), h = target.size.height();
    QRect header(0, 0, w / 5, h / 10);
    auto img = screen.capture(target.id, header);
    quint64 stamp = signature(img);
    if (stamp != headerStamp) {
        headerStamp = stamp;
        if (!stamp)
            logOpen = false;
        else {
            busy = true;
            connect(
                &task, &QFutureWatcher<Block>::finished, this,
                [this, gen = generation] {
                    busy = false;
                    if (gen != generation)
                        return;
                    bool found = task.result().text.contains("Interaction Log", Qt::CaseInsensitive);
                    if (pointer.held)
                        return;
                    if (found != logOpen) {
                        logOpen = found;
                        subtitle = {};
                        hovers = {};
                    }
                    if (screen.active(config).id == target.id)
                        prepareGameText();
                },
                Qt::SingleShotConnection);
            Frame probe{img, {}, QPoint(w * 8 / 100, h * 6 / 100), false, false};
            task.setFuture(QtConcurrent::run(&pool, [this, probe] { return reader.read(probe); }));
            return;
        }
    }
    prepareGameText();
}
void Engine::prepareGameText() {
    int w = target.size.width(), h = target.size.height();
    if (!logOpen)
        prepare(true, true);
    else if (clock.elapsed() - lastMove >= 75 && pointer.pos.x() > w / 5 && pointer.pos.y() > h / 10 &&
             pointer.pos.y() < h * 94 / 100)
        prepare(false, true);
}
void Engine::requestReview() {
    auto due = clock.elapsed() + 60;
    nextHover = nextVerify = nextPrefetch = due;
}
bool Engine::holdThroughGap(Slot& slot, Change change) {
    if (visible != &slot || !pointer.held)
        return false;
    const auto now = clock.elapsed();
    if (!slot.uncertainSince)
        slot.uncertainSince = now;
    // Total loss gets a short recheck. Partial changes can be a typewriter effect.
    return now - slot.uncertainSince < (change == Change::Gone ? 90 : 320);
}
void Engine::prepare(bool band, bool automatic) {
    if (busy || !target.id)
        return;
    if (!automatic && !band && review.attempt) {
        if ((review.point - pointer.pos).manhattanLength() > 4)
            review = {};
        else if (!review.pixels.isNull()) {
            if (screen.capture(target.id, review.area) == review.pixels)
                return;
            review = {};
        }
    }
    auto& slot = band ? subtitle : nextSlot();
    bool tracking = !slot.block.words.empty();
    auto change = tracking ? check(slot) : Change::Gone;
    const auto elapsed = clock.elapsed();
    if (slot.settleUntil && elapsed >= slot.settleUntil &&
        (change == Change::Stable || change == Change::Supported || change == Change::Growth)) {
        translate(slot);
        if (visible == &slot)
            draw();
    }
    const bool covered = (change == Change::Supported || change == Change::Growth) &&
                         slot.pending.words.empty() && elapsed - slot.reviewed < 240;
    if (tracking && (change == Change::Stable || covered) && !slot.settleUntil) {
        slot.uncertainSince = 0;
        slot.pending = {};
        if (slot.retry && slot.retry < clock.elapsed())
            translate(slot);
        return;
    }
    QRect area = band ? subtitleArea(target.size) : searchArea(target.size, pointer.pos);
    if (tracking && !band && slot.region.contains(pointer.pos))
        area = slot.region;
    auto image = screen.capture(target.id, area);
    if (image.isNull())
        return;
    auto hash = band ? signature(image) : 0;
    if (band && !tracking && slot.signature == hash && slot.region == area &&
        slot.pending.words.isEmpty())
        return;
    if (band && !hash) {
        if (holdThroughGap(slot, Change::Gone)) {
            requestReview();
            return;
        }
        if (visible == &slot)
            dismiss();
        slot = {};
        return;
    }
    const auto pt = band ? QPoint(area.center().x(), area.top() + area.height() * 2 / 3) : pointer.pos;
    if (!band && !automatic && !visible && target.silver) {
        auto center = pt - area.topLeft();
        if (signature(image.copy(QRect(center - QPoint(10, 9), QSize(21, 19)))))
            screen.arm(target);
    }
    busy = true;
    ++scans;
    connect(
        &task, &QFutureWatcher<Block>::finished, this,
        [this, gen = generation, area, pt, hash, image, automatic, band, change, s = &slot] {
            busy = false;
            if (gen != generation || !target.id || (!automatic && !pointer.held))
                return;
            if (screen.active(config).id != target.id) {
                clear();
                return;
            }
            auto b = task.result();
            if (!band && !s->block.words.empty())
                s->track.separate(b, image, area.topLeft());
            if (!band && b.indexAt(pt) < 0)
                b = {};
            if (!band && b.indexAt(pointer.pos) < 0 && (pointer.pos - pt).manhattanLength() > 5) {
                nextHover = 0;
                return;
            }
            b.game = target.game;
            TextTrack track(b, image, area.topLeft());
            auto state = Change::Stable;
            if (target.game && !b.words.empty()) {
                auto r = track.region();
                auto current = screen.capture(target.id, r);
                state = current.isNull() ? Change::Gone : track.compare(current, r.topLeft());
            }
            auto now = clock.elapsed();
            bool replacing = !s->block.words.empty() && s->block.text != b.text;
            const int hit = b.indexAt(pointer.pos);
            const bool sameWord = visible == s && hit >= 0 && selected >= 0 &&
                                  b.words[hit].key() == s->block.words[selected].key() &&
                                  b.words[hit].box.intersects(s->block.words[selected].box);
            const bool supported = change == Change::Supported || change == Change::Growth;
            const bool reliable = b.quality >= 78 && !b.partial;
            const bool improving = sameWord && reliable && (s->block.partial || s->block.quality < 78);
            if (now < s->settleUntil && sameWord && !reliable && change != Change::Gone) {
                requestReview();
                return;
            }
            if (supported && !s->block.partial && s->block.quality >= 70 && !s->settleUntil &&
                (b.words.empty() || !reliable || b.isWeakReadOf(s->block))) {
                s->uncertainSince = 0;
                s->pending = {};
                s->reviewed = now;
                return;
            }
            bool uncertain =
                b.quality < 78 || state == Change::Altered ||
                (replacing && !improving &&
                 (sameWord || (change != Change::Gone && b.quality < s->block.quality - 5)));
            bool agrees =
                !b.words.empty() && s->pending.text == b.text && s->pending.bounds.intersects(b.bounds);
            if (!automatic && !band && !visible && s->block.words.empty()) {
                const auto risk = readRisk(b, hit);
                // A stationary obstruction gives the same wrong spelling on
                // consecutive frames. Re-segment before accepting agreement.
                if (risk != ReadRisk::Normal || (review.attempt && hit < 0)) {
                    if (!review.attempt)
                        review.point = pt;
                    if (review.attempt < 3) {
                        ++review.attempt;
                        s->pending = b;
                        requestReview();
                        return;
                    }
                    if (risk == ReadRisk::Clipped || hit < 0 || !agrees) {
                        auto box = hit >= 0 ? b.words[hit].box : QRect(pt, QSize(1, 1));
                        int pad = std::max(24, box.height() * 2);
                        review.area = box.adjusted(-pad, -pad, pad, pad).intersected(area);
                        review.pixels = image.copy(review.area.translated(-area.topLeft()));
                        s->pending = {};
                        return;
                    }
                }
                review = {};
            }
            // A moving background can change the neighbouring words on every pass.
            // A stationary pointer only needs the common, spatially verified phrase.
            if (!band && !agrees && s->block.words.empty() && !s->pending.words.empty() &&
                (uncertain || state == Change::Growth) && state != Change::Gone) {
                auto confirmed = b.confirmedBy(s->pending, pointer.pos);
                if (!confirmed.words.empty()) {
                    b = std::move(confirmed);
                    track = TextTrack(b, image, area.topLeft());
                    agrees = true;
                }
            }
            if (b.words.empty() || state == Change::Gone ||
                ((state == Change::Growth || uncertain) && !agrees)) {
                s->pending = b;
                if (sameWord && state != Change::Gone)
                    s->uncertainSince = 0;
                else if (replacing && !holdThroughGap(*s, change)) {
                    if (visible == s)
                        dismiss();
                    *s = {};
                }
                if (b.words.empty() && !visible)
                    early = false;
                if (band && b.words.empty() && s->block.words.empty()) {
                    s->signature = hash;
                    s->region = area;
                } else if (!b.words.empty() || replacing)
                    requestReview();
                return;
            }
            const bool same = s->block.text == b.text && s->block.words.size() == b.words.size();
            const bool resolving = s->settleUntil && (reliable || now >= s->settleUntil);
            const bool provisional = !band && s->block.words.isEmpty() &&
                                     (b.partial || (b.quality < 78 && state == Change::Supported));
            if (!same) {
                if (visible == s) {
                    selected = -1;
                    detailKey.clear();
                    detail = {};
                }
                *s = {};
            }
            s->reviewed = now;
            s->region = area;
            s->signature = hash;
            s->track = std::move(track);
            s->block = std::move(b);
            s->checkedWord = band || automatic ? -1 : s->block.indexAt(pointer.pos);
            s->pending = {};
            s->uncertainSince = 0;
            s->used = clock.nsecsElapsed();
            if (provisional) {
                // Only the shared words were legible. Give the full line a
                // bounded chance to recover before translating a fragment.
                s->settleUntil = now + 800;
                requestReview();
            } else if (!same || resolving || (s->retry && s->retry < now)) {
                translate(*s);
                if (same && resolving && visible == s)
                    draw();
            }
            if (visible == s && s->block.indexAt(pointer.pos) < 0)
                dismiss();
            showAtPointer(s);
        },
        Qt::SingleShotConnection);
    Frame frame{image, area.topLeft(), pt, band, !target.game, !band && target.keys.mode == "auto"};
    if (!automatic && !band && review.attempt < 3)
        frame.review = review.attempt;
    if (!target.game)
        frame.surface = target.surface;
    task.setFuture(QtConcurrent::run(&pool, [this, frame] { return reader.read(frame); }));
}
void Engine::report(Shot type) {
    shotError.clear();
    if (type == Shot::Region) {
        if (selection)
            return;
        const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        selection = std::make_unique<QTemporaryDir>(runtime + "/glim-shot-XXXXXX");
        if (!selection->isValid()) {
            selection.reset();
            shotError = "Cannot create a private screenshot directory";
            return;
        }
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("QT_QPA_PLATFORM");
        selector.setProcessEnvironment(env);
        keepUntil = clock.elapsed() + 800;
        selector.start("spectacle", {"--new-instance", "--background", "--region", "--nonotify",
                                     "--output", selection->filePath("region.png")});
        return;
    }
    auto anchor = card.isVisible() ? card.frameGeometry().center() : QCursor::pos();
    auto image = screen.screenshot(anchor, shotError);
    if (!image.isNull() && card.isVisible()) {
        // A compositor can hand back the preceding frame before a new overlay
        // has been presented. Include the exact card raster in the report.
        auto output = QGuiApplication::screenAt(anchor);
        if (output) {
            const auto geometry = output->geometry();
            const auto bounds = card.frameGeometry().translated(-geometry.topLeft());
            const auto size = image.deviceIndependentSize();
            QPainter painter(&image);
            painter.scale(size.width() / geometry.width(), size.height() / geometry.height());
            painter.drawPixmap(bounds, card.grab());
        }
    }
    copyShot(image);
}
void Engine::copyShot(const QImage& image) {
    if (image.isNull()) {
        if (shotError.isEmpty())
            shotError = "Could not capture the active screen";
        return;
    }
    QGuiApplication::clipboard()->setImage(image);
    ++copies;
}
void Engine::step() {
    auto current = screen.active(config);
    if (current.id != target.id || current.size != target.size || current.name != target.name ||
        current.silver != target.silver || current.game != target.game) {
        clear();
        target = current;
    }
    if (!target.id) {
        tick.setInterval(150);
        return;
    }
    auto now = clock.elapsed();
    auto next = screen.poll(target);
    const bool pressed = next.held;
    if (!pressed)
        pressedAt = -1;
    else if (pressedAt < 0)
        pressedAt = now;
    // Alt+Tab and similar shortcuts end within the delay. F6 and F8 ask for Glim at once.
    if (next.toggle || next.shot != Shot::NoneRequested)
        pressedAt = std::min(pressedAt, now - target.keys.delay);
    if (pressed && now - pressedAt < target.keys.delay)
        next.held = false;
    // KDE delivers the complete modifier chord even if the key-state poll
    // sees both keys released. A separate trigger key still requires a hold.
    if (next.shot == Shot::Screen &&
        (pressed || pointer.held || visible || triggerOf(target.keys.hold).isEmpty())) {
        reportDue = now + (card.isVisible() ? 0 : 1200);
        retryReport = false;
    }
    const bool prepared = visible && card.isVisible() && !visible->page.glosses.empty();
    if (reportDue >= 0 && (!pressed || now >= reportDue || (!retryReport && prepared))) {
        reportDue = -1;
        report(Shot::Screen);
        if (!shotError.isEmpty() && !retryReport && pressed) {
            retryReport = true;
            reportDue = clock.elapsed() + 60;
        }
    }
    if (visible && next.shot == Shot::Region)
        report(Shot::Region);
    if (visible && now < keepUntil)
        return;
    if (!next.held) {
        if (pointer.held || review.attempt)
            dismiss();
        if ((next.pos - pointer.pos).manhattanLength() > 5) {
            lastMove = now;
            if (logOpen && !at(next.pos))
                nextPrefetch = now + 85;
        }
        pointer = next;
        tick.setInterval(14);
        if (config.prefetch && target.silver && target.game && !busy && now >= nextPrefetch) {
            nextPrefetch = now + config.interval;
            prefetch();
        }
        return;
    }
    tick.setInterval(7);
    const bool first = !pointer.held;
    bool moved = (next.pos - pointer.pos).manhattanLength() > 5;
    const auto sampled = clock.nsecsElapsed();
    if (first || moved) {
        if (!visible) {
            heldAt = sampled;
            timing = true;
        }
        nextHover = now;
        if (first || !visible)
            nextVerify = now + (target.game ? 88 : 180);
    }
    pointer = next;
    if (pointer.toggle)
        expand();
    if (expanded)
        return;
    showAtPointer();
    if (busy)
        return;
    if (!visible && now >= nextHover) {
        nextHover = now + (first || moved ? 70 : 210);
        prepare(false);
    } else if (visible && now >= nextVerify) {
        nextVerify = now + (target.game ? 120 : 250);
        prepare(visible == &subtitle);
    }
}
} // namespace glim
