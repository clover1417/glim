#include "engine.h"
#include "meaning.h"
#include <QApplication>
#include <QClipboard>
#include <QMutex>
#include <QPainter>
#include <QTextStream>
#include <QThread>
using namespace glim;
namespace {
QImage frame(1920, 1080, QImage::Format_RGB32);
Pointer pointer;
QString prepared;
int sent = 0;
bool transientFailure = false;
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
} // namespace
// Link-time screen and translation doubles: no X server, game input, network or screenshot files.
class glim::X11 {};
Screen* screen = nullptr;
bool announces = false;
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
    return {1, "Replay", true, frame.size(), cfg.silver, false, true};
}
Pointer Screen::poll(const Target&) {
    ++polls;
    QMutexLocker guard(&lock);
    static qint64 shown = 0;
    if (std::exchange(shown, frame.cacheKey()) != frame.cacheKey())
        presented =
            scale == 1 ? frame : frame.scaled(frame.size() * scale, {}, Qt::SmoothTransformation);
    return std::exchange(pointer, {pointer.pos, pointer.held, false});
}
Camera Screen::camera(const Target&) const {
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
void Screen::release() {}
void Screen::cover(QRect) {}
void Screen::suspend() {}
QStringList Screen::apps() const {
    return {};
}
Translation::Translation() = default;
void Translation::connect() {}
void Translation::translate(const Block& b, std::function<void(const Page&)> done, Page*) {
    ++sent;
    prepared = b.text;
    done(interpret(b,
                   Rendering::read("Nó phải được xác định trên một bàn thí nghiệm thích hợp. Than ôi, "
                                   "phòng khám khiêm tốn này của tôi không được trang bị cho nhiệm vụ "
                                   "này."),
                   {{"humble", "khiêm tốn"},
                    {"clinic", "phòng khám"},
                    {"task", "nhiệm vụ"},
                    {"this", "cái này"}}));
}
void Translation::define(const QString&, std::function<void(const Definition&)> done) {
    done({});
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    Config cfg;
    cfg.interval = 200;
    draw(false);
    Engine engine(cfg);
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
    QThread::msleep(420);
    pointer.held = false;
    check(until([&] { return !engine.status()["visible"].toBool(); }), "release dismisses");
    check(engine.recent().size() == 1 && engine.recent().first().gloss.word == "humble",
          "a word the user stopped on is available to the preview");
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
    {
        QPainter painter(&frame);
        QFont font("Noto Sans");
        font.setPixelSize(22);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(300, 533, "Simple evidence");
    }
    pointer = {{330, 525}, true};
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
    cfg.silver.delay = 260;
    cfg.prefetch = false;
    Engine patient(cfg);
    const QPoint word(150, 714);
    const int translated = sent;
    pointer = {word, true};
    bool shown = false;
    until([&] { return shown |= patient.status()["visible"].toBool(); }, 150);
    pointer.held = false;
    until([&] { return shown |= patient.status()["visible"].toBool(); }, 400);
    check(!shown && sent == translated, "a quick press shows nothing and sends nothing");
    QElapsedTimer hold;
    hold.start();
    pointer = {word, true};
    until([] { return false; }, 200);
    const int read = patient.status()["scans"].toInt();
    check(read > 0 && sent == translated, "the text is read while the delay runs");
    check(until([&] { return patient.status()["visible"].toBool(); }) && hold.elapsed() >= 260 &&
              patient.status()["scans"].toInt() == read,
          "a longer press shows that reading");
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }), "release after the delay");
    hold.restart();
    pointer = {word, true};
    pointer.shot = Shot::Screen;
    check(until([&] { return patient.status()["screenshots"].toInt() == 1; }) && capturedCard(),
          "F8 does not wait for the delay");
    pointer.held = false;
    check(until([&] { return !patient.status()["visible"].toBool(); }), "release after the report");
    patient.setEnabled(false);
    patient.setEnabled(true);
    scale = 1.25;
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
    pointer.held = false;
    QTextStream(stdout) << "PASS: " << speed << " ms from input sample to Qt" << Qt::endl;
}
