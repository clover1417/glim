#include "card.h"
#include "explanation.h"
#include "offline.h"
#include "reader.h"
#include "translation.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QTimer>
#include <algorithm>
#include <csignal>
#include <memory>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif
using namespace glim;
// One reader and one deadline for the entire corpus, including the synchronous model pass.
static int cases(const QString& path, Translation& api) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !Offline::shared().available())
        return 2;
    QTextStream out(stdout);
    int hits = 0, total = 0;
    while (!file.atEnd()) {
        const auto fields = QString::fromUtf8(file.readLine()).trimmed().split('\t');
        if (fields.size() != 3)
            return 2;
        Block block;
        int index = -1;
        for (const auto& word : fields[2].split(' ')) {
            if (wordKey(word) == fields[0]) {
                if (index >= 0)
                    return 2;
                index = block.words.size();
            }
            block.append(word, {});
        }
        if (index < 0)
            return 2;
        Gloss selected;
        QElapsedTimer timer;
        timer.start();
        api.translate(block, [&](const Page& page) { selected = page.glosses.value(index); });
        const auto us = timer.nsecsElapsed() / 1000;
        if (selected.word.isEmpty() || api.requests)
            return 1;
        const auto correct = fields[1].split('|').contains(selected.contextual, Qt::CaseInsensitive);
        hits += correct;
        ++total;
        out << (correct ? "hit" : "miss") << '\t' << us << '\t' << fields[0] << '\t' << selected.part
            << '\t' << selected.contextual << '\t' << selected.sentence << Qt::endl;
    }
    out << hits << '/' << total << ", " << api.requests << " request(s)" << Qt::endl;
    return total ? 0 : 2;
}
int main(int argc, char** argv) {
    std::signal(SIGTERM, SIG_DFL);
    std::signal(SIGINT, SIG_DFL);
#ifdef Q_OS_UNIX
    alarm(45);
#endif
    const auto has = [&](const char* flag) {
        return std::any_of(argv + 1, argv + argc,
                           [&](const char* arg) { return QByteArrayView(arg) == flag; });
    };
    std::unique_ptr<QCoreApplication> runtime;
    if (has("--offline") && !has("--card"))
        runtime = std::make_unique<QCoreApplication>(argc, argv);
    else {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        runtime = std::make_unique<QApplication>(argc, argv);
    }
    auto& app = *runtime;
    auto args = app.arguments();
    if (args.size() < 4)
        return 2;
    Translation api;
    if (args[1] == "--cases") {
        api.setOnline(false);
        return args.size() == 4 && args[3] == "--offline" ? cases(args[2], api) : 2;
    }
    Block b;
    QTextStream log(stdout);
    QElapsedTimer time;
    time.start();
    int index = -1;
    if (args[1] == "--text") {
        for (auto word : args[2].simplified().split(' ', Qt::SkipEmptyParts))
            b.append(word, {});
        bool valid = false;
        index = args[3].toInt(&valid);
        if (!valid)
            return 2;
    } else {
        QImage image = QImage(args[1]).convertToFormat(QImage::Format_RGB32);
        QPoint p{args[2].toInt(), args[3].toInt()};
        if (!image.rect().contains(p))
            return 2;
        bool sub = args.contains("--sub");
        auto rect = sub ? subtitleArea(image.size()) : searchArea(image.size(), p);
        Reader reader;
        time.restart();
        Frame frame{image.copy(rect), rect.topLeft(), p, sub, args.contains("--desktop"), true};
        b = reader.read(frame, image.size(), [&](QRect area) { return image.copy(area); });
        log << "OCR " << time.elapsed() << " ms: " << b.text << Qt::endl;
        for (auto& word : b.words)
            log << word.text << ":" << word.box.x() << " (" << word.confidence << ") ";
        log << Qt::endl;
        index = b.indexAt(p);
    }
    if (index < 0 || index >= b.words.size())
        return 3;
    b.game = !args.contains("--desktop");
    const bool offline = args.contains("--offline");
    api.setOnline(!offline);
    if (offline && !Offline::shared().available()) {
        QTextStream(stderr) << "Missing offline model" << Qt::endl;
        return 1;
    }
    int status = 1;
    auto finish = [&](int code) {
        status = code;
        if (!offline)
            app.exit(code);
    };
    Page preview;
    api.translate(
        b,
        [&](const Page& result) {
            log << "Cold " << time.elapsed() << " ms: " << result.translated << Qt::endl;
            for (auto& g : result.glosses)
                log << g.word << " / " << g.contextual << " / " << g.usage << " / " << g.original
                    << " / " << g.phrase << Qt::endl;
            log << Qt::flush;
            if (index >= result.glosses.size()) {
                finish(1);
                return;
            }
            const auto& selected = result.glosses[index];
            log << "Selected " << index << ": " << selected.word;
            if (!selected.expansion.isEmpty())
                log << " = " << selected.expansion;
            log << " / " << selected.contextual << " / " << explain(selected).meaning << Qt::endl;
            if (args.contains("--card")) {
                auto dest = args.value(args.indexOf("--card") + 1);
                if (dest.isEmpty() || QFile::exists(dest) ||
                    !Card::render(Style{}, result.glosses.at(index), false, {}, 1.25).save(dest)) {
                    finish(5);
                    return;
                }
            }
            if (offline) {
                log << api.requests << " request(s)" << Qt::endl;
                finish(api.requests == 0 ? 0 : 1);
                return;
            }
            time.restart();
            for (int i = 0; i < 1000; ++i)
                api.translate(b, [&](const Page& page) {
                    auto g = page.glosses.at(i % b.words.size());
                    if (g.word.isEmpty())
                        abort();
                });
            log << "1000 cached " << time.nsecsElapsed() / 1000 << " us; " << api.requests
                << " request(s)" << Qt::endl;
            QVector<qint64> samples;
            for (int i = 0; i < 100; ++i) {
                time.start();
                auto face =
                    Card::render(Style{}, result.glosses.at(i % b.words.size()), false, {}, 1.25);
                if (face.isNull())
                    abort();
                samples.append(time.nsecsElapsed());
            }
            std::sort(samples.begin(), samples.end());
            log << "Prepared raster: median " << samples[49] / 1e6 << " ms, p95 " << samples[94] / 1e6
                << " ms" << Qt::endl;
            app.quit();
        },
        &preview);
    if (offline)
        return status;
    auto pending = preview.glosses.value(index);
    if (!pending.original.isEmpty()) {
        auto face = Card::render(Style{}, pending, false, {}, 1.25);
        log << "Local card " << time.elapsed() << " ms: " << pending.original << " / " << pending.phrase
            << Qt::endl;
    }
    QTimer::singleShot(9500, &app, [&app] { app.exit(4); });
    return app.exec();
}
