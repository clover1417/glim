#include "engine.h"
#include "explanation.h"
#include "lexicon.h"
#include "offline.h"
#include "phrases.h"
#include <KSystemClipboard>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QScreen>
#include <QStandardPaths>
#include <QtConcurrentRun>
#ifdef Q_OS_LINUX
#include <sys/resource.h>
#include <unistd.h>
#endif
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
namespace {
// On a scaled screen the edges of letters depend on where the picture begins, so this needs the
// rectangle that the text was read from.
Change compare(const TextTrack& track, QRect area, const Camera& camera) {
    const auto image = camera(area);
    return image.isNull() ? Change::Altered : track.compare(image, area.topLeft());
}
bool supports(Change change) {
    return change == Change::Supported || change == Change::Growth;
}
} // namespace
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
    card.covering = [this](QRect place) { screen.cover(place); };
    pool.setMaxThreadCount(1);
    glance.setMaxThreadCount(1);
    // The reader keeps connections that belong to its thread.
    pool.setExpiryTimeout(-1);
    gentle.setMaxThreadCount(1);
    gentle.setExpiryTimeout(-1);
#ifdef Q_OS_LINUX
    // Qt leaves the priority of a thread alone here.
    gentle.start([] { setpriority(PRIO_PROCESS, gettid(), 8); });
#else
    gentle.setThreadPriority(QThread::LowPriority);
#endif
    tick.setTimerType(Qt::PreciseTimer);
    tick.setSingleShot(true);
    connect(&tick, &QTimer::timeout, this, [this] { tick.start(step()); });
    screen.changed = [this] { wake(); };
    connect(&files, &QFileSystemWatcher::fileChanged, this, [this] { debounce.start(120); });
    connect(&files, &QFileSystemWatcher::directoryChanged, this, [this] { debounce.start(120); });
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, [this] { reload(); });
    files.addPath(QFileInfo(configPath()).absolutePath());
    terms = watchFiles();
    // Load the font and underline layout before the first real hover.
    Card::render(config.style, sample().gloss, false);
    clock.start();
    tick.start(0);
}
Engine::~Engine() {
    tick.stop();
    if (selector.state() != QProcess::NotRunning) {
        selection.reset();
        selector.kill();
        selector.waitForFinished(1000);
    }
    clear();
    glance.waitForDone();
    gentle.waitForDone();
    pool.waitForDone();
}
// Keeps words the user stopped on, in memory only. Words passed on the way do not count.
void Engine::remember() {
    constexpr int glance = 400, capacity = 40;
    auto lookup = std::exchange(shown, {});
    if (lookup.gloss.word.isEmpty() || clock.elapsed() - shownAt < glance)
        return;
    history.removeIf([&](const Lookup& old) {
        return old.gloss.word == lookup.gloss.word && old.gloss.phrase == lookup.gloss.phrase;
    });
    if (lookup.entry.meaning.isEmpty())
        lookup.entry = explain(lookup.gloss);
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
    ahead.reset();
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
QDateTime Engine::watchFiles() {
    const QFileInfo settings(configPath()), terminology(settings.dir().filePath("terminology.conf"));
    for (const auto& file : {settings, terminology})
        if (file.exists() && !files.files().contains(file.filePath()))
            files.addPath(file.filePath());
    return terminology.lastModified();
}
QString Engine::reload() {
    const auto edited = watchFiles();
    QString msg;
    const auto updated = parseConfig(configText(), msg);
    if (!updated) {
        warning = msg;
        return msg;
    }
    warning.clear();
    auto behaviour = *updated;
    behaviour.style = config.style;
    const bool rebind = !(behaviour == config), retranslate = edited != terms;
    config = *updated;
    terms = edited;
    if (retranslate)
        web.invalidatePages();
    if (rebind || retranslate)
        clear();
    if (rebind)
        screen.rebind();
    draw();
    wake();
    return {};
}
void Engine::setEnabled(bool on) {
    if (on == enabled)
        return;
    enabled = on;
    clear();
    if (on)
        tick.start(0);
    else {
        tick.stop();
        screen.suspend();
    }
}
void Engine::shareText(std::function<void(const QString&)> told) {
    QtConcurrent::run(&pool, [this] {
        return reader.shareText();
    }).then(this, [this, told = std::move(told)](bool switchedOn) {
        if (!switchedOn)
            return;
        notice = "Restart your browser once. Glim can then read its exact text.";
        told(notice);
    });
}
QJsonObject Engine::status() const {
    return {{"enabled", enabled},
            {"app", target.name},
            {"wayland", screen.native() && config.native},
            {"backend", screen.source(target)},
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
            {"scans", qint64(scans.load())},
            {"word", visible && selected >= 0 ? visible->block.words[selected].text : QString{}},
            {"source", !visible               ? QString{}
                       : visible->block.exact ? "application"
                                              : "screen"},
            {"translation_ms", lastPrep},
            {"card_open_ms", firstCard},
            {"first_meaning_ms", firstPaint},
            {"card_ready_ms", lastPaint},
            {"notice", notice},
            {"warning", warning.isEmpty() ? screen.warning : warning}};
}
QStringList Engine::apps() const {
    auto result = screen.apps();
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
    if (expanded || g.original.isEmpty()) {
        detail = explain(g);
        if (detail.meaning.isEmpty() && detailKey == word)
            detail = answer;
    }
    card.present(config.style, g, expanded, detail,
                 target.native ? std::optional<QPoint>(pointer.global) : std::nullopt);
    if (timing && !opened) {
        firstCard = (clock.nsecsElapsed() - heldAt) / 1e6;
        opened = true;
    }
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
    if (word.isEmpty() || detailKey == word || !detail.meaning.isEmpty())
        return;
    detailKey = word;
    answer = {};
    web.define(word, [this, word](const Definition& d) {
        if (!visible || word != detailKey || screen.active(config).id != target.id)
            return;
        answer = d;
        if (answer.original.isEmpty())
            answer.original = "Chưa có bản dịch";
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
    if (slot && slot != visible && slot != fresh && outdated(*slot)) {
        verify(*slot);
        return;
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
    opened = firstMeaning = false;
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
// Text read earlier is shown again only after a fresh look at its pixels.
bool Engine::outdated(const Slot& slot) const {
    return slot.confirmed < 0 || clock.elapsed() - slot.confirmed > 100;
}
void Engine::verify(Slot& slot) {
    if (verifying)
        return;
    verifying = true;
    QtConcurrent::run(&glance, compare, slot.track, slot.region, screen.camera(target))
        .then(this, [this, gen = generation, s = &slot, text = slot.block.text](Change change) {
            verifying = false;
            if (gen != generation || s == visible || s->block.text != text)
                return;
            const auto now = clock.elapsed();
            if (change == Change::Stable || (supports(change) && now - s->reviewed < 1500))
                s->confirmed = now;
            else {
                *s = {};
                nextHover = 0;
            }
            showAtPointer();
        });
}
void Engine::prefetch() {
    // The log has many speakers. Use only the paragraph under a stationary pointer.
    struct Header {
        quint64 stamp = 0;
        bool log = false;
    };
    const int w = target.size.width(), h = target.size.height();
    busy = true;
    QtConcurrent::run(&readers(), [this, w, h, camera = screen.camera(target), last = headerStamp] {
        const auto image = camera(QRect(0, 0, w / 5, h / 10));
        Header header{signature(image)};
        if (header.stamp && header.stamp != last)
            header.log = reader.read({image, {}, QPoint(w * 8 / 100, h * 6 / 100)})
                             .text.contains("Interaction Log", Qt::CaseInsensitive);
        return header;
    }).then(this, [this, gen = generation](Header header) {
        busy = false;
        if (gen != generation || pointer.held)
            return;
        if (header.stamp != headerStamp) {
            headerStamp = header.stamp;
            if (header.log != logOpen) {
                logOpen = header.log;
                subtitle = {};
                hovers = {};
            }
        }
        if (screen.active(config).id == target.id)
            prepareGameText();
    });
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
Engine::Look Engine::inspect(Look look, const Camera& camera) {
    if (!look.cover.isNull()) {
        if (camera(look.covered) == look.cover)
            return look;
        look.uncovered = true;
        look.frame.review = 0;
    }
    const auto image = camera(look.area);
    if (image.isNull())
        return look;
    if (look.tracking) {
        look.change = look.known.compare(image, look.area.topLeft());
        if (!look.settling &&
            (look.change == Change::Stable || (supports(look.change) && look.recent))) {
            look.outcome = Look::Outcome::Kept;
            return look;
        }
    }
    if (look.band) {
        look.hash = signature(image);
        if (look.seen == look.hash)
            return look;
        if (!look.hash) {
            look.outcome = Look::Outcome::Blank;
            return look;
        }
    }
    const auto origin = look.area.topLeft(), point = look.frame.point;
    if (!look.band && !look.automatic && look.game &&
        signature(image.copy(QRect(point - origin - QPoint(10, 9), QSize(21, 19)))))
        // The game must not receive the expand key while the text is being read.
        QMetaObject::invokeMethod(
            this,
            [this, gen = look.generation] {
                if (gen == generation && pointer.held && !visible && target.silver)
                    screen.arm(target);
            },
            Qt::QueuedConnection);
    ++scans;
    look.image = look.frame.image = image;
    look.block = reader.read(look.frame);
    if (look.tracking && !look.band)
        look.known.separate(look.block, image, origin);
    if (!look.band && look.block.indexAt(point) < 0)
        look.block = {};
    look.block.game = look.game;
    look.track = TextTrack(look.block, image, origin);
    if (look.game && !look.block.words.empty()) {
        const auto rect = look.track.region();
        const auto current = camera(rect);
        look.state = current.isNull() ? Change::Gone : look.track.compare(current, rect.topLeft());
    }
    // The card can then open with the meaning in this sentence.
    if (look.block.indexAt(point) >= 0)
        Offline::shared().prepare(look.block);
    look.outcome = Look::Outcome::Read;
    return look;
}
void Engine::prepare(bool band, bool automatic) {
    if (busy || !target.id)
        return;
    const bool manual = !automatic && !band;
    if (manual && review.attempt && (review.point - pointer.pos).manhattanLength() > 4)
        review = {};
    auto& slot = band ? subtitle : nextSlot();
    const auto now = clock.elapsed();
    Look look;
    look.band = band;
    look.automatic = automatic;
    look.game = target.game;
    look.generation = generation;
    look.tracking = !slot.block.words.empty();
    look.known = slot.track;
    look.settling = slot.settleUntil && now < slot.settleUntil;
    look.recent = slot.pending.words.empty() && now - slot.reviewed < 240;
    look.area = band ? subtitleArea(target.size) : searchArea(target.size, pointer.pos);
    if (look.tracking && !band && slot.region.contains(pointer.pos))
        look.area = slot.region;
    if (band && !look.tracking && slot.region == look.area && slot.pending.words.isEmpty())
        look.seen = slot.signature;
    if (manual && review.attempt) {
        look.covered = review.area;
        look.cover = review.pixels;
    }
    const auto& area = look.area;
    look.frame = {.image = {},
                  .origin = area.topLeft(),
                  .point = band ? QPoint(area.center().x(), area.top() + area.height() * 2 / 3)
                                : pointer.pos,
                  .subtitle = band,
                  .desktop = !target.game,
                  .fallback = !band && target.keys.mode == "auto",
                  .review = manual && review.attempt < 3 ? review.attempt : 0};
    if (!target.game)
        look.frame.surface = target.surface;
    busy = true;
    QtConcurrent::run(&readers(), [this, look = std::move(look), camera = screen.camera(target)] {
        return inspect(look, camera);
    }).then(this, [this, gen = generation, s = &slot](const Look& look) {
        busy = false;
        if (gen != generation || !target.id)
            return;
        if (look.automatic || pointer.held)
            finish(*s, look);
        else if (pressedAt >= 0)
            ahead = look;
    });
}
void Engine::finish(Slot& slot, const Look& look) {
    if (look.uncovered)
        review = {};
    const auto now = clock.elapsed();
    if (look.tracking && slot.settleUntil && now >= slot.settleUntil &&
        (look.change == Change::Stable || supports(look.change))) {
        translate(slot);
        if (visible == &slot)
            draw();
    }
    switch (look.outcome) {
    case Look::Outcome::Nothing:
        return;
    case Look::Outcome::Kept:
        slot.uncertainSince = 0;
        slot.pending = {};
        slot.confirmed = now;
        if (slot.retry && slot.retry < now)
            translate(slot);
        if (pointer.held)
            showAtPointer();
        return;
    case Look::Outcome::Blank:
        if (holdThroughGap(slot, Change::Gone)) {
            requestReview();
            return;
        }
        if (visible == &slot)
            dismiss();
        slot = {};
        return;
    case Look::Outcome::Read:
        misses = look.block.words.empty() ? misses + 1 : 0;
        if (screen.active(config).id == target.id)
            accept(slot, look);
        else
            clear();
    }
}
void Engine::accept(Slot& slot, const Look& look) {
    const bool band = look.band, automatic = look.automatic;
    const auto& area = look.area;
    const auto pt = look.frame.point;
    const auto change = look.change, state = look.state;
    auto b = look.block;
    auto track = look.track;
    if (!band && b.indexAt(pointer.pos) < 0 && (pointer.pos - pt).manhattanLength() > 5) {
        nextHover = 0;
        return;
    }
    auto now = clock.elapsed();
    bool replacing = !slot.block.words.empty() && slot.block.text != b.text;
    const int hit = b.indexAt(pointer.pos);
    const bool sameWord = visible == &slot && hit >= 0 && selected >= 0 &&
                          b.words[hit].key() == slot.block.words[selected].key() &&
                          b.words[hit].box.intersects(slot.block.words[selected].box);
    const bool supported = supports(change);
    const bool reliable = b.quality >= 78 && !b.partial;
    const bool improving = sameWord && reliable && (slot.block.partial || slot.block.quality < 78);
    if (now < slot.settleUntil && sameWord && !reliable && change != Change::Gone) {
        requestReview();
        return;
    }
    if (supported && !slot.block.partial && slot.block.quality >= 70 && !slot.settleUntil &&
        (b.words.empty() || !reliable || b.isWeakReadOf(slot.block))) {
        slot.uncertainSince = 0;
        slot.pending = {};
        slot.reviewed = now;
        return;
    }
    bool uncertain = b.quality < 78 || state == Change::Altered ||
                     (replacing && !improving &&
                      (sameWord || (change != Change::Gone && b.quality < slot.block.quality - 5)));
    bool agrees =
        !b.words.empty() && slot.pending.text == b.text && slot.pending.bounds.intersects(b.bounds);
    if (!automatic && !band && !visible && slot.block.words.empty()) {
        const auto risk = readRisk(b, hit);
        // A stationary obstruction gives the same wrong spelling on
        // consecutive frames. Re-segment before accepting agreement.
        if (risk != ReadRisk::Normal || (review.attempt && hit < 0)) {
            if (!review.attempt)
                review.point = pt;
            if (review.attempt < 3) {
                ++review.attempt;
                slot.pending = b;
                requestReview();
                return;
            }
            if (risk == ReadRisk::Clipped || hit < 0 || !agrees) {
                auto box = hit >= 0 ? b.words[hit].box : QRect(pt, QSize(1, 1));
                int pad = std::max(24, box.height() * 2);
                review.area = box.adjusted(-pad, -pad, pad, pad).intersected(area);
                review.pixels = look.image.copy(review.area.translated(-area.topLeft()));
                slot.pending = {};
                return;
            }
        }
        review = {};
    }
    // A moving background can change the neighbouring words on every pass.
    // A stationary pointer only needs the common, spatially verified phrase.
    if (!band && !agrees && slot.block.words.empty() && !slot.pending.words.empty() &&
        (uncertain || state == Change::Growth) && state != Change::Gone) {
        auto confirmed = b.confirmedBy(slot.pending, pointer.pos);
        if (!confirmed.words.empty()) {
            b = std::move(confirmed);
            track = TextTrack(b, look.image, area.topLeft());
            agrees = true;
        }
    }
    if (b.words.empty() || state == Change::Gone ||
        ((state == Change::Growth || uncertain) && !agrees)) {
        slot.pending = b;
        if (sameWord && state != Change::Gone)
            slot.uncertainSince = 0;
        else if (replacing && !holdThroughGap(slot, change)) {
            if (visible == &slot)
                dismiss();
            slot = {};
        }
        if (b.words.empty() && !visible)
            early = false;
        if (band && b.words.empty() && slot.block.words.empty()) {
            slot.signature = look.hash;
            slot.region = area;
        } else if (!b.words.empty() || replacing)
            requestReview();
        return;
    }
    const bool same = slot.block.text == b.text && slot.block.words.size() == b.words.size();
    const bool resolving = slot.settleUntil && (reliable || now >= slot.settleUntil);
    const bool provisional = !band && slot.block.words.isEmpty() &&
                             (b.partial || (b.quality < 78 && state == Change::Supported));
    if (!same) {
        if (visible == &slot) {
            selected = -1;
            detailKey.clear();
            detail = {};
        }
        slot = {};
    }
    slot.reviewed = slot.confirmed = now;
    slot.region = area;
    slot.signature = look.hash;
    slot.track = std::move(track);
    slot.block = std::move(b);
    slot.checkedWord = band || automatic ? -1 : slot.block.indexAt(pointer.pos);
    slot.pending = {};
    slot.uncertainSince = 0;
    slot.used = clock.nsecsElapsed();
    if (provisional) {
        // Only the shared words were legible. Give the full line a
        // bounded chance to recover before translating a fragment.
        slot.settleUntil = now + 800;
        requestReview();
    } else if (!same || resolving || (slot.retry && slot.retry < now)) {
        translate(slot);
        if (same && resolving && visible == &slot)
            draw();
    }
    if (visible == &slot && slot.block.indexAt(pointer.pos) < 0)
        dismiss();
    showAtPointer(&slot);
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
    auto anchor = card.isVisible()  ? card.place().center()
                  : target.native ? pointer.global
                                  : QCursor::pos();
    auto image = screen.screenshot(anchor, shotError);
    if (!image.isNull() && card.isVisible()) {
        // A compositor can hand back the preceding frame before a new overlay
        // has been presented. Include the exact card raster in the report.
        auto output = QGuiApplication::screenAt(anchor);
        if (output) {
            const auto geometry = output->geometry();
            const auto bounds = card.place().translated(-geometry.topLeft());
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
    auto* data = new QMimeData;
    data->setImageData(image);
    KSystemClipboard::instance()->setMimeData(data, QClipboard::Clipboard);
    ++copies;
}
void Engine::wake() {
    if (!enabled)
        return;
    // The window system can lag behind the announcement for a moment.
    alertUntil = clock.elapsed() + 300;
    tick.start(0);
}
int Engine::idle() const {
    constexpr int polling = 14, unfocused = 150, watching = 50, heartbeat = 1000;
    if (!screen.eventful())
        return target.id ? polling : unfocused;
    if (target.id && !target.native && !triggerOf(target.keys.hold).isEmpty())
        return polling;
    if ((target.id && target.silver && config.prefetch) || clock.elapsed() < alertUntil)
        return watching;
    return heartbeat;
}
// Returns the milliseconds until the next step, unless something wakes the engine earlier.
int Engine::step() {
    constexpr int following = 7, pressing = 14;
    auto current = screen.active(config);
    if (current.id != target.id || current.size != target.size || current.name != target.name ||
        current.silver != target.silver || current.game != target.game) {
        // Another window came under the pointer. The keys have been down since before that.
        const bool crossed = !target.surface.focused || !current.surface.focused;
        const auto since = crossed ? pressedAt : -1;
        clear();
        target = current;
        pressedAt = since;
    }
    if (!target.id)
        return idle();
    auto now = clock.elapsed();
    auto next = screen.poll(target);
    const bool pressed = next.held;
    if (!pressed && !next.waiting) {
        pressedAt = -1;
        ahead.reset();
    } else if (pressedAt < 0)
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
        return pressing;
    if (!next.held) {
        if (pointer.held || review.attempt)
            dismiss();
        if ((next.pos - pointer.pos).manhattanLength() > 5) {
            lastMove = now;
            if (logOpen && !at(next.pos))
                nextPrefetch = now + 85;
        }
        pointer = next;
        if (auto* known = pressed ? at(next.pos) : nullptr) {
            if (outdated(*known))
                verify(*known);
        } else if (pressed && !busy &&
                   (!ahead || (ahead->frame.point - next.pos).manhattanLength() > 5)) {
            web.connect();
            prepare(false);
        }
        if (config.prefetch && target.silver && target.game && !busy && now >= nextPrefetch) {
            nextPrefetch = now + config.interval;
            prefetch();
        }
        return pressed || next.waiting ? pressing : idle();
    }
    const bool first = !pointer.held;
    bool moved = (next.pos - pointer.pos).manhattanLength() > 5;
    const auto sampled = clock.nsecsElapsed();
    if (first || moved) {
        if (!visible) {
            // The wait before a lookup counts, because the user feels it.
            heldAt = first ? pressedAt * 1000000 : sampled;
            timing = true;
        }
        nextHover = now;
        misses = 0;
        if (first || !visible)
            nextVerify = now + (target.game ? 88 : 180);
    }
    pointer = next;
    if (pointer.toggle)
        expand();
    if (expanded)
        return following;
    if (const auto look = std::exchange(ahead, {});
        look && look->generation == generation &&
        (look->frame.point - pointer.pos).manhattanLength() <= 5) {
        if (target.silver)
            screen.arm(target);
        finish(nextSlot(), *look);
        if (visible)
            return following;
    }
    showAtPointer();
    if (busy || verifying)
        return following;
    if (!visible && now >= nextHover) {
        // Empty space on a page stays empty. A game can bring text under the pointer at any time.
        nextHover = now + (first || moved ? 70 : 210 << (target.game ? 0 : std::min(misses, 3)));
        prepare(false);
    } else if (visible && now >= nextVerify) {
        nextVerify = now + (target.game ? 120 : 250);
        prepare(visible == &subtitle);
    }
    return following;
}
} // namespace glim
