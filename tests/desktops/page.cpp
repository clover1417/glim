// A page of text that tells which of its words is under the pointer. With --copied FILE or
// --screen FILE it saves the picture in the clipboard or on the screen instead. With --titles COUNT
// it changes its title that often, like a terminal with a progress display does all day.
#include <QApplication>
#include <QClipboard>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTextStream>
#include <QTimer>
#include <QWidget>
class Page : public QWidget {
    QList<std::pair<QRect, QString>> words;
    bool shown = false;

  public:
    Page() {
        setMouseTracking(true);
        setAttribute(Qt::WA_OpaquePaintEvent);
        QFont text("Noto Sans");
        text.setPixelSize(24);
        setFont(text);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        static const auto lines =
            QString("The museum keeps a remarkable collection of ancient manuscripts and maps.\n"
                    "Scientists discovered that the enzyme breaks down plastic very quickly.\n"
                    "Her stubborn attitude made every negotiation far more difficult than before.\n"
                    "Farmers in the valley harvest their rice before the heavy rain begins.\n"
                    "The engineer repaired the broken bridge with surprisingly simple tools.")
                .split('\n');
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        painter.setPen(Qt::black);
        words.clear();
        const QFontMetrics metrics(font());
        const int step = metrics.height() * 3 / 2, space = metrics.horizontalAdvance(' ');
        for (int row = 0; (row + 1) * step < height(); ++row) {
            int x = 16;
            for (int i = 0; x < width(); ++i)
                for (const auto& word : lines[(row + i) % lines.size()].split(' ')) {
                    const QRect box(x, row * step + 8, metrics.horizontalAdvance(word),
                                    metrics.height());
                    if (box.right() > width() - 16) {
                        x = width();
                        break;
                    }
                    painter.drawText(box.left(), box.top() + metrics.ascent(), word);
                    words.append({box, word});
                    x += box.width() + space;
                }
        }
        if (!std::exchange(shown, true))
            QTextStream(stdout) << "-" << Qt::endl;
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        QString found = "-";
        for (const auto& [box, word] : words)
            if (box.adjusted(3, 3, -3, -3).contains(event->position().toPoint()))
                found = word;
        QTextStream(stdout) << found << Qt::endl;
    }
};
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const auto what = app.arguments().value(1), file = app.arguments().value(2);
    if (what == "--copied")
        return !app.clipboard()->image().save(file);
    if (what == "--screen")
        return !app.primaryScreen()->grabWindow(0).save(file);
    if (what == "--titles") {
        QWidget window;
        window.show();
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &window, [&, left = file.toInt()]() mutable {
            for (int i = 0; i < 50; ++i)
                window.setWindowTitle(QString("Working on step %1").arg(--left));
            if (left <= 0)
                app.quit();
        });
        timer.start(0);
        return app.exec();
    }
    app.setApplicationName(app.arguments().value(1));
    app.setDesktopFileName(app.arguments().value(1));
    Page page;
    page.setWindowTitle("Glim test page");
    page.resize(app.arguments().value(2, "1000").toInt(), app.arguments().value(3, "640").toInt());
#ifdef Q_OS_WIN
    if (app.arguments().size() == 2)
        page.showMaximized();
#endif
    page.show();
    return app.exec();
}
