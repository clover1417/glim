#include "engine.h"
#include "meaning.h"

#include "phrases.h"
#include <QApplication>
#include <QDir>
#include <QMutex>
#include <QPainter>
#include <QProcess>
#include <QTextStream>
#include <QThread>
#include <cmath>
using namespace glim;

QVector<QImage> background;
bool decode(const QString& path) {
    QProcess video;
    QSize size(480, 200);
    QStringList args{"-nostdin", "-loglevel", "error", "-threads", "1", "-filter_threads", "1"};
    if (path == "--synthetic")
        args << "-f" << "lavfi" << "-i" << "testsrc2=size=480x200:rate=6/5";
    else
        args << "-i" << path;
    args << "-vf" << "fps=6/5,crop=480:200" << "-frames:v" << "25" << "-pix_fmt" << "bgra"
         << "-f" << "rawvideo" << "pipe:1";
    video.start("ffmpeg", args);
    if (!video.waitForFinished(30000) || video.exitCode() != 0)
        return false;
    auto data = video.readAllStandardOutput();
    int stride = size.width() * size.height() * 4;
    if (data.size() != stride * 25)
        return false;
    for (int i = 0; i < 25; i++)
        background.append(QImage(reinterpret_cast<const uchar*>(data.constData()) + i * stride,
                                 size.width(), size.height(), QImage::Format_RGB32)
                              .copy());
    return true;
}
QTextStream logmsg(stdout);
QPoint pick[2] = {{207, 201}, {199, 238}};
QImage render(int mode, int phase, QString title = "All Becomes Clear",
              QString action = "Reconstruct the scene with") {
    QImage im(1920, 420, QImage::Format_RGB32);
    im.fill(QColor("#303b42"));
    QPainter p(&im);
    p.setRenderHint(QPainter::Antialiasing);
    if (mode == 7)
        p.drawImage(60, 136, background[phase]);
    if (mode == 1 || mode == 2 || mode == 5) {
        int r = phase + 12, x = mode == 1 ? 97 : mode == 5 ? 84 : 107;
        p.setPen(QPen(QColor(220, 225, 220, 190), 2.1));
        p.drawEllipse(QPoint(x, 201), r, r);
        p.setPen(QPen(QColor(195, 195, 195, 120), 1.4));
        p.drawEllipse(QPoint(x, 201), r + 9, r + 9);
        p.setPen(QPen(Qt::white, 2));
        p.drawPolygon(QPolygon({{x - 11, 201}, {x, 190}, {x + 11, 201}, {x, 212}}));
    }
    if (mode == 3 || mode == 4 || mode == 6) {
        p.save();
        p.translate(mode == 4 ? 780 : mode == 6 ? 155 : 168, mode == 6 ? 298 : 252);
        p.setPen(QPen(QColor(164, 170, 188), 4));
        for (int k = 0; k < 10; k++) {
            double wave = std::sin((phase + k) * 0.32);
            p.drawLine(QPointF(k * 8 + wave * 5, -42), QPointF(k * 8 + wave * 14, 36));
        }
        p.restore();
    }
    p.setPen(QColor(247, 247, 244));
    QFont f("DejaVu Serif");
    f.setPixelSize(23);
    p.setFont(f);
    auto write = [&](int y, const QString& line) {
        if (mode == 7) {
            p.save();
            p.setPen(QColor(0, 0, 0, 180));
            for (auto v : {QPoint(1, 0), QPoint(-1, 0), QPoint(0, 1), QPoint(0, -1)})
                p.drawText(QPoint(145, y) + v, line);
            p.restore();
        }
        p.drawText(145, y, line);
    };
    write(209, title);
    f = QFont("Noto Sans");
    f.setPixelSize(23);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    write(246, action);
    write(275, "Cognito");
    f.setPixelSize(17);
    p.setFont(f);
    p.drawText(145, 300, "5m");
    p.end();
    return im;
}
QImage frame;
Pointer pointer;
QString prepared, cue;
int sent = 0;
class glim::X11 {};
// The engine captures on its own threads, so they get a copy taken between two events.
QMutex lock;
QImage presented;
Screen::Screen() = default;
Screen::~Screen() = default;
Target Screen::active(const Config& cfg) {
    const auto profile = cfg.profile("Replay");
    return {1, "Replay", frame.size(), profile, false, profile.game()};
}
Pointer Screen::poll(const Target&) {
    QMutexLocker guard(&lock);
    presented = frame;
    return pointer;
}
Camera Screen::camera(const Target&) const {
    return [](QRect area) {
        QMutexLocker guard(&lock);
        return presented.copy(area);
    };
}
bool Screen::eventful() const {
    return false;
}
QString Screen::source(const Target&) const {
    return {};
}
bool Screen::native() const {
    return false;
}
void Screen::rebind() {}
QImage Screen::screenshot(QPoint, QString&) {
    return {};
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
    sent++;
    prepared = b.text;
    const int hit = b.indexAt(pointer.pos);
    cue = hit < 0 ? QString{} : phrases(b)[hit].text;
    done(interpret(b, {},
                   {{"becomes", "trở thành"}, {"reconstruct", "phục dựng"}, {"inspect", "kiểm tra"}}));
}
void Translation::define(const QString&, std::function<void(const Definition&)> done) {
    done({});
}
struct Monitor : QObject {
    int hides = 0;
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (event->type() == QEvent::Hide && dynamic_cast<Card*>(obj))
            hides++;
        return false;
    }
};

static int failures = 0;
void check(bool ok, const char* why) {
    if (!ok) {
        logmsg << "FAIL: " << why << Qt::endl;
        failures++;
    }
}
void waitms(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
}
// A busy machine only makes this take longer.
bool until(std::function<bool()> test) {
    QElapsedTimer t;
    t.start();
    while (!test() && t.elapsed() < 10000)
        waitms(1);
    return test();
}
// Feed real, unmodified HUD pixels into the event loop. Only screen capture
// and translation transport are substituted. Count every request, even when
// two different OCR strings happen to generate the same selected phrase.
int replay(const QStringList& args, Monitor& monitor) {
    if (args.size() != 8 || (args[5] != "game" && args[5] != "document"))
        return 2;
    QDir folder(args[2]);
    auto files = folder.entryList({"*.png", "*.jpg"}, QDir::Files, QDir::Name);
    int ms = args[6].toInt();
    if (files.size() < 2 || ms < 1)
        return 2;
    pointer = {{args[3].toInt(), args[4].toInt()}, true};
    Config cfg;
    cfg.standard.mode = args[5];
    const QString expected = args[7];
    frame = QImage(1920, 1080, QImage::Format_RGB32);
    frame.fill(Qt::black);
    const auto area = searchArea(frame.size(), pointer.pos);
    QList<QImage> strips;
    for (const auto& name : files) {
        QImage src(folder.filePath(name));
        if (!src.rect().contains(pointer.pos) || !frame.rect().contains(pointer.pos))
            return 2;
        strips.append(src.copy(area).convertToFormat(QImage::Format_RGB32));
    }
    Engine engine(cfg);
    QElapsedTimer clock;
    clock.start();
    int misses = 0, first = -1, wrong = 0;
    for (int i = 0; i < strips.size() * 2; ++i) {
        QPainter painter(&frame);
        painter.drawImage(area.topLeft(), strips[i % strips.size()]);
        painter.end();
        waitms(std::max(1, int((i + 1) * ms - clock.elapsed())));
        if (!engine.status()["visible"].toBool()) {
            if (first >= 0)
                ++misses;
        } else {
            if (first < 0)
                first = i;
            if (sent && cue != expected)
                ++wrong;
        }
    }
    logmsg << "samples=" << 2 * strips.size() << " first=" << first << " missing=" << misses
           << " wrong=" << wrong << " hides=" << monitor.hides << " requests=" << sent
           << " scans=" << engine.status()["scans"].toInt() << " cue=" << cue << Qt::endl;
    return first < 0 || first >= strips.size() || misses || wrong || monitor.hides || sent != 1 ||
           cue != expected;
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    Monitor monitor;
    app.installEventFilter(&monitor);
    if (app.arguments().value(1) == "--frames")
        return replay(app.arguments(), monitor);
    Config cfg;
    cfg.standard.mode = "game";
    QList<QPair<int, int>> cases{{2, 0}, {3, 1}, {4, 1}};
    if (argc == 2) {
        if (!decode(app.arguments()[1]))
            return 2;
        cases = {{7, 0}, {7, 1}};
    }
    for (auto [mode, label] : cases) {
        frame = render(mode == 7 ? 7 : 0, 0);
        monitor.hides = 0;
        sent = 0;
        prepared.clear();
        pointer = {pick[label], true};
        Engine engine(cfg);
        QString expected = label ? "Reconstruct the scene with Cognito" : "All Becomes Clear";
        check(until([&] { return prepared == expected && engine.status()["visible"].toBool(); }),
              "initial block");
        waitms(200);
        auto first = engine.status()["scans"].toInt();
        int missing = 0;
        for (int i = 1; i <= 24; i++) {
            frame = render(mode, i);
            waitms(121);
            if (!engine.status()["visible"].toBool())
                ++missing;
        }
        auto stats = engine.status();
        logmsg << "motion=" << mode << " extra scans=" << stats["scans"].toInt() - first
               << " hides=" << monitor.hides << " missing=" << missing << " sends=" << sent
               << " last=" << prepared << Qt::endl;
        check(!monitor.hides && !missing && sent == 1 && expected == prepared,
              "continuous stable word");
        if (mode != 7)
            check(stats["scans"].toInt() == first, "static glyphs need no OCR");
        auto reference = render(mode == 7 ? 7 : 0, 0);
        auto area = searchArea(reference.size(), pointer.pos);
        Reader probe;
        auto read = [&](const QImage& im) {
            return probe.read({im.copy(area), area.topLeft(), pointer.pos, false, false, true});
        };
        auto base = read(reference);
        TextTrack track(base, reference.copy(area), area.topLeft());
        if (mode == 4 && !base.words.isEmpty()) {
            auto faded = reference;
            QPainter composite(&faded);
            composite.fillRect(faded.rect(), QColor("#303b42"));
            composite.setOpacity(.68);
            composite.drawImage(2, 1, reference);
            composite.end();
            check(track.compare(faded, {}) == Change::Supported,
                  "faded strokes with a common displacement still support the same line");
            QPainter erase(&faded);
            erase.fillRect(base.words.first().box.adjusted(-2, -2, 3, 3), QColor("#303b42"));
            erase.end();
            const auto gone = track.compare(faded, {});
            check(gone == Change::Gone || gone == Change::Altered,
                  "support for the remaining words cannot conceal a removed word");
        }
        frame = label ? render(0, 0, "All Becomes Clear", "Inspect the evidence using")
                      : render(0, 0, "All Becomes Clean");
        auto replacement = read(frame);
        auto verdict = track.compare(frame, {});
        logmsg << "direct: " << replacement.text << " (" << replacement.quality
               << "), change=" << int(verdict) << " bounds: " << base.bounds.right() << " -> "
               << replacement.bounds.right() << Qt::endl;
        check(verdict != Change::Stable, "changed letters invalidate even at the end of a word");
        const QString next = label ? "Inspect the evidence using Cognito" : "All Becomes Clean";
        const bool replaced = until([&] { return prepared == next; });
        logmsg << "replacement: " << prepared << Qt::endl;
        check(replaced, "changed line, no title leakage");
        waitms(200);
        check(engine.status()["visible"].toBool() && !monitor.hides, "replace card in place");
        // Restore the label just after the first blank capture. This must not
        // tear down the existing card or start another translation.
        auto restored = frame;
        const int translated = sent;
        const int scanned = engine.status()["scans"].toInt();
        frame.fill(QColor("#282930"));
        check(until([&] { return engine.status()["scans"].toInt() > scanned; }),
              "sample one blank frame");
        frame = restored;
        waitms(215);
        check(engine.status()["visible"].toBool() && !monitor.hides && sent == translated,
              "one missing frame must not flicker or retranslate");
        frame.fill(QColor("#282930"));
        check(until([&] { return !engine.status()["visible"].toBool(); }),
              "disappearance clears stale text");
        if (mode == 7) {
            int correct = 0;
            for (int i = 0; i < background.size(); ++i) {
                auto result = read(render(mode, i));
                if (result.text == expected && result.indexAt(pointer.pos) >= 0)
                    ++correct;
                else
                    logmsg << "frame " << i << " quality=" << result.quality << " read=" << result.text
                           << Qt::endl;
            }
            logmsg << "independent reads: " << correct << "/" << background.size() << Qt::endl;
            check(correct == background.size(), "cold recognition across different backgrounds");
        }
    }
    // Keep the noun at a fixed position. Replacing the surrounding verb must
    // change its context even if that noun never moves or disappears.
    frame = render(0, 0);
    pointer = {{365, 238}, true};
    prepared.clear();
    {
        Engine engine(cfg);
        check(until([] { return prepared.startsWith("Reconstruct the scene"); }),
              "initial context at the noun");
        frame = render(0, 0, "All Becomes Clear", "Photograph the scene with");
        check(until([] { return prepared.startsWith("Photograph the scene"); }),
              "same noun with a new verb");
    }
    return failures ? 1 : 0;
}
