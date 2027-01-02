// Hovers words on a page rendered by Chrome and compares the reading with the DOM.
// Each .tsv row holds a word, its box in CSS pixels and the index of its element.
#include "reader.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <algorithm>
using namespace glim;
namespace {
struct Word {
    QString text;
    QRectF box;
    int element;
};
QString letters(const QString& text) {
    QString result;
    for (auto c : text.toLower())
        if (c.isLetterOrNumber())
            result += c;
    return result;
}
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTextStream out(stdout);
    const auto args = app.arguments();
    const auto path = args.value(1);
    const int step = args.contains("--sample") ? 3 : 1;
    QFile file(path + ".tsv");
    if (!file.open(QIODevice::ReadOnly))
        return 1;
    QVector<Word> words;
    while (!file.atEnd()) {
        const auto cells = QString::fromUtf8(file.readLine()).trimmed().split('\t');
        if (cells.size() == 6)
            words.append(
                {cells[0],
                 {cells[1].toDouble(), cells[2].toDouble(), cells[3].toDouble(), cells[4].toDouble()},
                 cells[5].toInt()});
    }
    // Glim receives Wayland captures in logical pixels.
    const auto image = QImage(path + ".png")
                           .scaled(1536, 864, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGB32);
    if (words.isEmpty() || image.isNull())
        return 1;
    auto row = [&](const Word& word, bool whole = false) {
        QString text;
        for (const auto& other : words)
            if (other.element == word.element &&
                (whole || std::abs(other.box.center().y() - word.box.center().y()) < 5))
                text += letters(other.text);
        return text;
    };
    Reader reader;
    int count = 0, exact = 0, complete = 0, blocks = 0, mixed = 0, shortcutErrors = 0;
    QVector<double> times;
    for (int i = 0; i < words.size(); i += step) {
        const auto& word = words[i];
        if (letters(word.text).isEmpty())
            continue;
        const auto point = word.box.center().toPoint();
        const auto area = searchArea(image.size(), point);
        QElapsedTimer clock;
        clock.start();
        Frame frame{image.copy(area), area.topLeft(), point, false, true, true};
        const auto block =
            reader.read(frame, image.size(), [&](QRect rect) { return image.copy(rect); });
        times << clock.nsecsElapsed() / 1e6;
        const int hit = block.indexAt(point);
        const auto read = hit < 0 ? QString{} : block.words[hit].text;
        const auto text = letters(block.text);
        ++count;
        const bool shortcut = word.text.contains('+');
        const bool right = shortcut ? read == word.text : letters(read) == letters(word.text);
        const bool whole = text.contains(row(word));
        shortcutErrors += shortcut && !right;
        exact += right;
        complete += whole;
        const bool full = text.contains(row(word, true));
        blocks += full;
        const auto captured = frame.image.rect().translated(frame.origin);
        for (const auto& other : std::as_const(words)) {
            const auto center = other.box.center().toPoint();
            if (other.element == word.element || !captured.contains(center))
                continue;
            if (std::ranges::any_of(block.words, [&](const Token& token) {
                    return token.box.contains(center) || token.continuation.contains(center);
                })) {
                ++mixed;
                if (args.contains("--verbose"))
                    out << "mixed " << word.text << " with " << other.text << Qt::endl;
                break;
            }
        }
        if (args.contains("--verbose") && (!right || !full))
            out << (right ? "line  " : "word  ") << word.text << " -> " << read << " | " << block.text
                << Qt::endl;
    }
    if (!count)
        return 1;
    std::sort(times.begin(), times.end());
    out << "words " << exact << "/" << count << ", full lines " << complete << "/" << count
        << ", full blocks " << blocks << "/" << count << ", mixed with other elements " << mixed
        << ", median " << times[times.size() / 2] << " ms" << Qt::endl;
    const bool accurate =
        exact * 100 >= count * 99 && complete * 100 >= count * 98 && blocks * 100 >= count * 99;
    return accurate && !mixed && !shortcutErrors ? 0 : 1;
}
