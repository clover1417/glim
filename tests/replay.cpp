#include "card.h"
#include "reader.h"
#include "terminology.h"
#include "translation.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QTimer>
using namespace glim;
int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    auto args = app.arguments();
    if (args.size() < 4)
        return 2;
    Translation api;
    Card::render(Style{}, sample().gloss, false);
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
        b = reader.read({image.copy(rect), rect.topLeft(), p, sub, args.contains("--desktop"), true});
        log << "OCR " << time.elapsed() << " ms: " << b.text << Qt::endl;
        for (auto& word : b.words)
            log << word.text << ":" << word.box.x() << " (" << word.confidence << ") ";
        log << Qt::endl;
        index = b.indexAt(p);
    }
    if (index < 0 || index >= b.words.size())
        return 3;
    b.game = !args.contains("--desktop");
    if (args.contains("--offline")) {
        auto item = Terminology(b).resolve(b, {}, {}).glosses[index];
        if (!item.expansion.isEmpty())
            log << item.word << " = " << item.expansion << " / " << item.contextual << Qt::endl;
        return 0;
    }
    Page preview;
    api.translate(
        b,
        [&](const Page& result) {
            log << "Cold " << time.elapsed() << " ms: " << result.translated << Qt::endl;
            for (auto& g : result.glosses)
                log << g.word << " / " << g.contextual << " / " << g.usage << " / " << g.original
                    << " / " << g.phrase << Qt::endl;
            log << Qt::flush;
            if (result.glosses.isEmpty()) {
                app.exit(1);
                return;
            }
            if (args.contains("--card")) {
                auto dest = args.value(args.indexOf("--card") + 1);
                if (dest.isEmpty() || QFile::exists(dest) ||
                    !Card::render(Style{}, result.glosses.at(index), false, {}, 1.25).save(dest)) {
                    app.exit(5);
                    return;
                }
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
    auto pending = preview.glosses.value(index);
    if (!pending.original.isEmpty()) {
        auto face = Card::render(Style{}, pending, false, {}, 1.25);
        log << "Local card " << time.elapsed() << " ms: " << pending.original << " / " << pending.phrase
            << Qt::endl;
    }
    QTimer::singleShot(9500, &app, [&app] { app.exit(4); });
    return app.exec();
}
