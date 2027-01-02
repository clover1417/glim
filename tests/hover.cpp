#include "engine.h"
#include "meaning.h"
#include "textlines.h"
#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QMutex>
#include <QPainter>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <algorithm>
using namespace glim;
namespace {
QImage frame(1920, 1080, QImage::Format_RGB32);
Pointer pointer;
QString prepared;
int sent = 0;
bool transientFailure = false;
bool localOnly = false;
void check(bool ok, const char* msg) {
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << msg << Qt::endl;
        std::exit(1);
    }
}
bool until(std::function<bool()> test, int timeout = 10000) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < timeout) {
        QCoreApplication::processEvents();
        if (test())
            return true;
        QThread::msleep(1);
    }
    return false;
}
QImage visibleCard() {
    for (auto* window : QApplication::topLevelWidgets())
        if (auto* card = dynamic_cast<Card*>(window); card && card->isVisible())
            return card->grab().toImage();
    return {};
}
bool capturedCard() {
    const auto image = QApplication::clipboard()->image().convertToFormat(QImage::Format_RGB32);
    if (image.size() != frame.size())
        return false;
    int background = 0, accent = 0;
    const Style style;
    for (int y = 0; y < image.height(); ++y) {
        auto pixels = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            background += pixels[x] == style.background.rgb();
            accent += pixels[x] == style.accent.rgb();
        }
    }
    return background > 500 && accent > 2;
}
void draw(bool complete) {
    frame.fill(QColor("#191927"));
    QPainter p(&frame);
    QFont font("Noto Sans");
    font.setPixelSize(24);
    p.setFont(font);
    p.setPen(Qt::white);
    p.drawText(650, 893, "It must be identified on a proper laboratory table.");
    if (complete)
        p.drawText(650, 926, "Alas, this humble clinic of mine is not furnished for this task.");
}
void checkPaddedRuns() {
    QImage line(96, 40, QImage::Format_RGB32);
    line.fill(Qt::black);
    QPainter ink(&line);
    for (int x : {10, 16, 22})
        ink.fillRect(x, 17, 3, 6, Qt::white);
    ink.fillRect(28, 15, 3, 10, Qt::white);
    ink.fillRect(33, 13, 14, 14, Qt::white);
    for (int x : {49, 80, 86})
        ink.fillRect(x, 13, 3, 14, Qt::white);
    ink.end();
    const auto rows = textLines(line, {28, 19}).lines;
    auto complete = [](QRect row) {
        return row.contains(10, 19) && row.contains(51, 19) && !row.contains(80, 19);
    };
    check(rows.size() == 2 && std::ranges::any_of(rows, complete),
          "join overlapping glyph padding without reading the next column");
}
struct TestDesktop final : Desktop {
    TestDesktop() : Desktop([] {}) {}
    using Desktop::arrange;
    using Desktop::find;
    using Desktop::focus;
    using Desktop::modifiers;
    bool region = false;
    bool idle = false;
    bool supportsIdlePointer() const override {
        return idle;
    }
    QString name() const override {
        return "Replay";
    }
    bool available() const override {
        return true;
    }
    bool reportsKeys() const override {
        return true;
    }
    bool grab(Chord chord, const QString&) override {
        region |= chord == Region;
        return true;
    }
    void drop(Chord) override {}
    void watch(bool on) override {
        if (on)
            point({20, 20}, std::nullopt);
    }
    Capture capture(const Window&) const override {
        return [](QRect area, QString&) { return frame.copy(area); };
    }
    QImage screenshot(const QString&, QString&) const override {
        return {};
    }
};
void checkDesktop() {
    TestDesktop desktop;
    Config cfg;
    cfg.apps["private"].enabled = false;
    cfg.apps["replay"].hold = "Ctrl+Shift";
    cfg.apps["replay"].mode = "game";
    Window window{"1", "Replay", frame.rect()};
    desktop.focus(window);
    desktop.modifiers = Qt::ControlModifier | Qt::ShiftModifier;
    const auto game = desktop.target(cfg, false);
    check(game.game && desktop.poll(game).held, "the app's own modifier chord starts tracking");
    desktop.modifiers = {};
    window.surface.scale = 1.25;
    desktop.focus(window);
    const auto scaled = desktop.target(cfg, false);
    check(scaled.id != game.id && scaled.surface.scale == 1.25,
          "changing scale invalidates captures even when the frame is unchanged");
    window.others << "private";
    desktop.focus(window);
    check(!desktop.target(cfg, false).id, "a newly overlapping excluded application blocks reading");
    window.others.clear();
    const QRect region(640, 860, 300, 50);
    window.covers = {{640, 860, 100, 50}, {740, 860, 200, 50}};
    desktop.focus(window);
    const auto updated = desktop.target(cfg, false);
    check(updated.id && updated.id != game.id, "changing occlusion invalidates previous captures");
    auto image = desktop.camera()(region);
    check(!image.isNull() && !signature(image), "a fully covered region exposes no foreground text");
    window.covers.removeLast();
    desktop.focus(window);
    image = desktop.camera()(region);
    check(!signature(image.copy(0, 0, 100, 50)) && signature(image.copy(100, 0, 200, 50)),
          "only unobstructed text remains visible after a window moves");

    Window other{"2", "Another", frame.rect()};
    other.surface.focused = false;
    desktop.arrange({window, other});
    desktop.modifiers = Qt::AltModifier;
    desktop.target(cfg, false);
    desktop.find({20, 20});
    const auto automatic = desktop.target(cfg, false);
    check(automatic.id && !automatic.game && desktop.poll(automatic).held && !desktop.region,
          "automatic mode follows the pointer without grabbing unsupported region shortcuts");
    other.others << "Private";
    desktop.arrange({window, other});
    check(!desktop.target(cfg, false).id,
          "updated exclusions apply to a stationary pointer over an unfocused window");

    TestDesktop background;
    cfg.apps["replay"].mode = "auto";
    cfg.apps["replay"].prefetch = true;
    window.covers.clear();
    background.arrange({window});
    check(!background.target(cfg, false).keys.prefetch && !background.trouble().isEmpty(),
          "a backend without idle pointer access explains why it cannot read in advance");
    background.idle = true;
    const auto idle = background.target(cfg, false);
    check(idle.keys.prefetch && background.poll(idle).known && background.trouble().isEmpty(),
          "advance reading tracks only an opted-in focused application");
    background.arrange({window, other});
    const auto covered = background.target(cfg, false);
    check(covered.name == window.name && !background.poll(covered).known,
          "the idle pointer cannot select a different application");
    window.others << "Another";
    background.arrange({window});
    const auto grouped = background.target(cfg, false);
    check(grouped.id && !grouped.keys.prefetch && !background.poll(grouped).known,
          "ambiguous window ownership prevents advance reading");
}
} // namespace
// Link-time screen and translation doubles: no X server, game input, network or screenshot files.
class glim::X11 {};
Screen* screen = nullptr;
bool announces = false;
bool armed = false;
bool focused = true, stallCapture = false;
QSemaphore captured, resumeCapture;
int polls = 0;
// The engine captures on its own threads, so they get a copy taken between two events.
QMutex lock;
QImage presented;
// A desktop with a scale cuts at whole pixels of the screen, so that letters depend on the cut.
double scale = 1;
Screen::Screen() {
    screen = this;
}
Screen::~Screen() = default;
Target Screen::active(const Config& cfg) {
    const auto profile = cfg.profile("Replay");
    Target target{1, "Replay", frame.size(), profile, false, profile.game()};
    target.surface.focused = focused;
    return target;
}
Pointer Screen::poll(const Target&) {
    ++polls;
    if (pointer.held)
        armed = true;
    QMutexLocker guard(&lock);
    static qint64 shown = 0;
    if (std::exchange(shown, frame.cacheKey()) != frame.cacheKey())
        presented =
            scale == 1 ? frame : frame.scaled(frame.size() * scale, {}, Qt::SmoothTransformation);
    const auto next = pointer;
    pointer.toggle = false;
    pointer.shot = Shot::NoneRequested;
    return next;
}
Camera Screen::camera(const Target&) const {
    if (std::exchange(stallCapture, false))
        return [fixed = presented, first = true](QRect area) mutable {
            if (std::exchange(first, false)) {
                captured.release();
                resumeCapture.acquire();
            }
            return fixed.copy(area);
        };
    return [](QRect area) {
        QMutexLocker guard(&lock);
        const QRect pixels(area.topLeft() * scale, area.size() * scale);
        return scale == 1 ? presented.copy(area)
                          : presented.copy(pixels).scaled(area.size(), {}, Qt::SmoothTransformation);
    };
}
bool Screen::eventful() const {
    return announces;
}
QString Screen::source(const Target&) const {
    return {};
}
bool Screen::native() const {
    return false;
}
void Screen::rebind() {}
QImage Screen::screenshot(QPoint, QString& error) {
    if (std::exchange(transientFailure, false)) {
        error = "Temporary capture failure";
        return {};
    }
    return frame;
}
void Screen::arm(const Target&) {}
void Screen::release() {
    armed = false;
}
void Screen::cover(QRect) {}
void Screen::suspend() {}
QStringList Screen::apps() const {
    return {};
}
const QString translation =
    "Nó phải được xác định trên một bàn thí nghiệm thích hợp. Than ôi, phòng khám khiêm tốn này "
    "của tôi không được trang bị cho nhiệm vụ này.";
Translation::Translation() = default;
void Translation::connect() {}
void Translation::translate(const Block& b, std::function<void(const Page&)> done, Page* preview) {
    ++sent;
    prepared = b.text;
    if (localOnly) {
        *preview = interpret(b, {}, {{"humble", "khiêm tốn"}});
        for (auto& gloss : preview->glosses)
            gloss.draft = true;
        done({});
        return;
    }
    done(interpret(b, Rendering::read(translation),
                   {{"humble", "khiêm tốn"},
                    {"clinic", "phòng khám"},
                    {"task", "nhiệm vụ"},
                    {"this", "cái này"}}));
}
void Translation::define(const QString&, std::function<void(const Definition&)> done) {
    done({});
}
void testReload() {
    QString error;
    const QString source = "[general]\nonline=false\n[app:Replay]\nhold=Alt+K\n";
    Config cfg;
    check(commit({}, source, error, &cfg), "write private reader settings");
    Engine reader(cfg);
    const auto kept = [&] {
        const auto status = reader.status();
        return !status["online"].toBool() && status["hold"] == "Alt+K" && status["mode"] == "auto";
    };
    check(until(kept), "start with private settings and an application shortcut");
    const auto path = configPath();
    const auto backup = path + ".saved";
    check(QFile::rename(path, backup), "simulate replacement of the configuration file");
    auto warned = [&] { return !reader.status()["warning"].toString().isEmpty(); };
    check(until(warned, 3000) && kept(), "a missing file keeps the offline policy and shortcut");
    QFile empty(path);
    check(empty.open(QIODevice::WriteOnly), "simulate an incomplete replacement");
    empty.close();
    check(!reader.reload().isEmpty() && kept(), "an empty replacement cannot reset privacy settings");
    check(QFile::remove(path) && QFile::rename(backup, path), "restore the original configuration");
    check(until([&] { return !warned(); }, 3000) && kept(), "restore and rewatch the settings file");
    check(commit(source, source + "mode=document\n", error), "save a new profile atomically");
    check(until([&] { return reader.status()["mode"] == "document"; }, 3000) &&
              !reader.status()["online"].toBool(),
          "the next atomic save takes effect without a restart");
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTemporaryDir settings;
    check(settings.isValid() && qputenv("XDG_CONFIG_HOME", settings.path().toUtf8()),
          "isolate the test configuration");
    testReload();
    checkPaddedRuns();
    QString error;
    const QString settingsText =
        "[app:Replay]\nmode=game\ndelay_ms=0\nprefetch=true\ninterval_ms=200\n";
    Config cfg;
    const auto previous = configText(error);
    check(previous && commit(*previous, settingsText, error, &cfg), "write replay profile");
    auto& profile = cfg.apps["Replay"];
    draw(false);
    checkDesktop();
    focused = false;
    Engine engine(cfg);
    until([] { return !prepared.isEmpty(); }, 450);
    check(!sent && !engine.status()["scans"].toInt(), "no prefetch outside the focused game");
    focused = true;
    check(until([] { return prepared.contains("laboratory"); }), "first line is prefetched");
    draw(true);
    check(until([] { return prepared.contains("task"); }),
          "new line outside old bounds is prefetched before Alt");
    auto scans = engine.status().value("scans");
    pointer = {{790, 917}, true};
    check(until([&] { return engine.status()["visible"].toBool(); }), "hover without a new scan");
    pointer.shot = Shot::Screen;
    check(until([&] { return engine.status()["screenshots"].toInt() == 1; }),
          "screenshot while holding lookup");
    check(capturedCard() && engine.status()["visible"].toBool(),
          "F8 copies the actual lookup, including when the compositor omits its surface");
    pointer.toggle = true;
    check(until([&] { return engine.status()["expanded"].toBool(); }), "toggle opens details");
    const auto expandedCard = visibleCard();
    const auto custom = settingsText + "[widget]\ncompact=translation,source\ndetails=word\n";
    Config arranged;
    check(commit(settingsText, custom, error, &arranged) && engine.reload().isEmpty(),
          "customize both cards while the shortcut is held");
    const auto wordCard = visibleCard();
    pointer.toggle = true;
    check(until([&] { return !engine.status()["expanded"].toBool(); }), "return to quick lookup");
    const auto quickCard = visibleCard();
    check(commit(custom, settingsText, error) && engine.reload().isEmpty(),
          "restore the default cards");
    QThread::msleep(420);
    pointer.held = false;
    check(until([&] { return !engine.status()["visible"].toBool(); }), "release dismisses");
    check(engine.recent().size() == 1 && engine.recent().first().gloss.word == "humble",
          "a word the user stopped on is available to the preview");
    const auto lookup = engine.recent().first();
    auto passage = lookup.gloss;
    const auto offset = prepared.indexOf(passage.word);
    check(offset > passage.before.size() && prepared.contains("laboratory"),
          "the hovered word keeps its own sentence for dictionary ranking");
    passage.before = prepared.left(offset);
    passage.after = prepared.mid(offset + passage.word.size());
    passage.sentence = translation;
    {
        // Match the live popup's wrapping and scaling on small or high-DPI screens.
        Card expected;
        expected.present(cfg.style, passage, true, lookup.entry);
        check(!expandedCard.isNull() && expandedCard == expected.grab().toImage(),
              "F6 shows both sentences in both languages and underlines the selected word");
        expected.present(arranged.style, passage, true, lookup.entry);
        check(wordCard == expected.grab().toImage(), "live layout can reduce details to just the word");
        expected.present(arranged.style, passage, false, lookup.entry);
        check(quickCard == expected.grab().toImage(), "quick lookup can show the whole translation");
    }
    check(engine.status()["scans"] == scans && sent == 2,
          "prepared hover never rescans or retranslates");
    frame.fill(QColor("#191927"));
    auto changeLabel = [](bool nextLine) {
        QPainter p(&frame);
        QFont font("Noto Sans");
        font.setPixelSize(19);
        p.setFont(font);
        p.setPen(QColor("#878C91"));
        p.drawText(300, 273, "They have plenty of");
        if (nextLine)
            p.drawText(300, 299, "time to investigate.");
    };
    changeLabel(false);
    pointer = {{420, 266}, true};
    pointer.shot = Shot::Screen;
    check(until([&] { return engine.status()["screenshots"].toInt() == 2; }),
          "F8 during first held lookup survives OCR");
    check(capturedCard() && engine.status()["visible"].toBool(),
          "pending report waits for card, then captures");
    check(until([] { return prepared.contains("plenty"); }), "manual gray text lookup");
    changeLabel(true);
    check(until([] { return prepared.contains("investigate"); }),
          "wrapped context grows while the shortcut stays held");
    pointer.held = false;
    check(until([&] { return !engine.status()["visible"].toBool(); }), "dismiss gray paragraph");
    auto simpleLabel = [] {
        QPainter painter(&frame);
        QFont font("Noto Sans");
        font.setPixelSize(22);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(300, 533, "Simple evidence");
        return QPoint(330, 525);
    };
    pointer = {simpleLabel(), true};
    check(until([&] { return prepared == "Simple evidence" && engine.status()["visible"].toBool(); }),
          "a second independent label is recognized");
    int before = engine.status()["scans"].toInt();
    int translations = sent;
    pointer.held = false;
    check(until([&] { return !engine.status()["visible"].toBool(); }), "release second label");
    pointer = {{420, 266}, true};
    check(until([&] { return engine.status()["visible"].toBool(); }), "resume previous label");
    check(engine.status()["scans"].toInt() == before && sent == translations,
          "reuse a verified block after switching labels");
    transientFailure = true;
    pointer.shot = Shot::Screen;
    check(until([&] { return engine.status()["screenshots"].toInt() == 3; }) &&
              engine.status()["screenshot_error"].toString().isEmpty(),
          "transient capture failure retries once");
    pointer.held = false;
    check(until([&] { return !engine.status()["visible"].toBool(); }), "dismiss before tap");
    pointer.shot = Shot::Screen;
    check(until([&] { return engine.status()["screenshots"].toInt() == 4; }),
          "a full Alt+F8 chord survives release between two polls");
    auto paragraph = [](bool covered) {
        frame.fill(QColor("#212121"));
        QPainter p(&frame);
        QFont font("Noto Sans");
        font.setPixelSize(18);
        p.setFont(font);
        p.setPen(QColor("#f0f0f0"));
        const QString start = "A hypothetical reality generated ";
        const QString ending = "entirely within consciousness could still contain things its observer "
                               "desperately wishes to";
        const int x = 70 + QFontMetrics(font).horizontalAdvance(start + "enti");
        p.drawText(70, 720, start + ending);
        p.drawText(70, 746, "escape.");
        if (covered)
            p.fillRect(x, 700, 38, 24, QColor("#212121"));
        return QPoint(x - 4, 714);
    };
    auto count = engine.status()["scans"].toInt();
    auto prior = sent;
    pointer = {paragraph(true), true};
    check(until([&] { return engine.status()["scans"].toInt() >= count + 3 || sent > prior; }) &&
              sent == prior && !engine.status()["visible"].toBool(),
          "re-read a covered word instead of teaching a clipped prefix from the next line");
    pointer.toggle = true;
    check(until([&] { return engine.status()["scans"].toInt() >= count + 4; }),
          "try a fresh crop before giving up");
    QElapsedTimer quiet;
    quiet.start();
    until([&] { return quiet.elapsed() > 650; }, 800);
    check(sent == prior && engine.status()["scans"].toInt() == count + 4,
          "stable obstruction does not spin or trigger expanded detail");
    paragraph(false);
    check(until([&] { return sent > prior && engine.status()["expanded"].toBool(); }) &&
              sent == prior + 1 && prepared.contains("entirely within consciousness") &&
              prepared.endsWith("escape."),
          "recover the full wrapped line without pointer motion, including queued detail");
    pointer.held = false;
    check(until([&] { return !engine.status()["visible"].toBool(); }), "dismiss recovered paragraph");
    const auto speed = engine.status()["card_ready_ms"].toDouble();
    engine.setEnabled(false);
    profile.delay = 260;
    profile.prefetch = false;
    Engine patient(cfg);
    frame.fill(QColor("#191927"));
    const QPoint timing = simpleLabel();
    const int translated = sent;
    pointer = {timing, true};
    bool shown = false;
    until([&] { return shown |= patient.status()["visible"].toBool(); }, 150);
    pointer.held = false;
    until([&] { return shown |= patient.status()["visible"].toBool(); }, 400);
    check(!shown && sent == translated, "a quick press shows nothing and sends nothing");
    check(!armed, "a quick press releases the shortcuts taken during the hold delay");
    QElapsedTimer hold;
    hold.start();
    pointer = {timing, true};
    until([] { return false; }, 200);
    const int read = patient.status()["scans"].toInt();
    check(read > 0 && sent == translated, "the text is read while the delay runs");
    check(until([&] { return patient.status()["visible"].toBool(); }) && hold.elapsed() >= 260 &&
              patient.status()["scans"].toInt() == read,
          "a longer press shows that reading");
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }), "release after the delay");
    hold.restart();
    pointer = {timing, true};
    pointer.shot = Shot::Screen;
    check(until([&] { return patient.status()["screenshots"].toInt() == 1; }) && capturedCard(),
          "F8 does not wait for the delay");
    check(patient.status()["card_open_ms"].toDouble() <= hold.elapsed() + 1,
          "the measured opening time excludes the delay bypassed by F8");
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }), "release after the report");
    patient.setEnabled(false);
    patient.setEnabled(true);
    scale = 1.25;
    const QPoint word(150, 714);
    paragraph(true);
    pointer = {word, true};
    check(until([&] { return patient.status()["visible"].toBool(); }), "a word on a scaled screen");
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }), "release on a scaled screen");
    until([] { return false; }, 1600);
    const int known = patient.status()["scans"].toInt();
    pointer = {word, true};
    check(until([&] { return patient.status()["visible"].toBool(); }) &&
              patient.status()["scans"].toInt() == known,
          "the same word later is not read again");
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }), "release the same word");
    announces = true;
    until([] { return false; }, 450);
    polls = 0;
    until([] { return false; }, 700);
    check(polls <= 1, "nothing is polled while the desktop announces changes");
    hold.restart();
    pointer = {word, true};
    screen->changed();
    check(until([&] { return patient.status()["visible"].toBool(); }, 700),
          "a key press wakes the reader at once");
    patient.setEnabled(false);
    announces = false;
    scale = 1;
    draw(true);
    pointer = {{790, 917}, true};
    stallCapture = true;
    const auto priorReads = patient.status()["scans"].toInt(), priorSends = sent;
    patient.setEnabled(true);
    check(until([] { return captured.tryAcquire(); }), "start reading before the delay");
    pointer.held = false;
    check(until([] { return !armed; }), "release while capture is pending");
    frame.fill(Qt::black);
    pointer.held = true;
    check(until([] { return armed; }), "start a new hold over blank space");
    resumeCapture.release();
    check(until([&] {
              return patient.status()["scans"].toInt() >= priorReads + 2 || sent > priorSends;
          }) &&
              sent == priorSends,
          "a new hold cannot send the delayed capture from a cancelled tap");
    patient.setEnabled(false);
    localOnly = true;
    draw(true);
    patient.setEnabled(true);
    check(until([&] { return patient.status()["visible"].toBool(); }), "show the local translation");
    const auto local = patient.status();
    check(local["first_meaning_ms"].toDouble() > 0 &&
              local["card_ready_ms"] == local["first_meaning_ms"],
          "an offline lookup reports its own readiness time");
    QThread::msleep(420);
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }),
          "dismiss the local translation");
    const auto latest = patient.recent().value(0).gloss;
    check(latest.word == "humble" && latest.contextual == "khiêm tốn" && latest.draft,
          "recent words keep a local meaning even when the web service fails");
    patient.setEnabled(false);
    profile.mode = "auto";
    profile.prefetch = true;
    Engine automatic(cfg);
    pointer = {{790, 917}};
    until([&] { return automatic.status()["scans"].toInt() > 0; }, 450);
    check(automatic.status()["scans"].toInt() == 0, "no advance reading at an unknown pointer");
    pointer.known = true;
    check(until([&] { return automatic.status()["scans"].toInt() > 0; }) &&
              !automatic.status()["visible"].toBool(),
          "an opted-in automatic profile reads at a known pointer without showing a card");
    QTextStream(stdout) << "PASS: " << speed << " ms from input sample to Qt" << Qt::endl;
}
