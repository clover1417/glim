#include "desktop/macos.h"
#include "reader.h"
#import <AppKit/AppKit.h>
#include <QApplication>
#include <QPainter>
#include <QProcess>
#include <QTextStream>
#include <QTimer>
#include <QWidget>

namespace {
class Fixture final : public QWidget {
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        painter.fillRect(0, 0, 80, 80, Qt::red);
        painter.fillRect(width() - 80, height() - 80, 80, 80, Qt::blue);
        QFont font("Noto Sans");
        font.setPixelSize(36);
        painter.setFont(font);
        painter.setPen(Qt::black);
        painter.drawText(rect(), Qt::AlignCenter, "evidence");
    }
};
int settings(int pid, const QString& file) {
    @autoreleasepool {
        if (!CGPreflightScreenCaptureAccess()) {
            QTextStream(stderr) << "No permission to capture Glim settings." << Qt::endl;
            return 11;
        }
        NSArray* windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
        for (NSDictionary* info in windows) {
            if ([info[(__bridge NSString*)kCGWindowOwnerPID] intValue] != pid ||
                [info[(__bridge NSString*)kCGWindowLayer] intValue] != 0)
                continue;
            CGRect rect;
            if (!CGRectMakeWithDictionaryRepresentation(
                    (__bridge CFDictionaryRef)info[(__bridge NSString*)kCGWindowBounds], &rect))
                continue;
            const auto id = [info[(__bridge NSString*)kCGWindowNumber] unsignedIntValue];
            const auto frame =
                QRectF(rect.origin.x, rect.origin.y, rect.size.width, rect.size.height).toAlignedRect();
            if (!id || frame.isEmpty())
                continue;
            QString error;
            const auto image = glim::macSnapshot(id, pid, frame, error);
            QTextStream(stderr) << "Glim settings: " << image.width() << 'x' << image.height() << ' '
                                << error << Qt::endl;
            return image.save(file) && !image.isNull() ? 0 : 9;
        }
        QTextStream(stderr) << "Glim has no visible settings window." << Qt::endl;
        return 10;
    }
}
int capture(quint32 id, int pid, QRect frame, const QString& file) {
    @autoreleasepool {
        QString error;
        const auto image = glim::macSnapshot(id, pid, frame, error);
        QTextStream log(stderr);
        if (image.isNull()) {
            log << "ScreenCaptureKit: " << error << Qt::endl;
            return 1;
        }
        if (image.size() != frame.size() || !image.save(file))
            return 2;
        const auto red = image.pixelColor(40, 40);
        const auto blue = image.pixelColor(image.width() - 40, image.height() - 40);
        log << "ScreenCaptureKit " << image.width() << 'x' << image.height()
            << " markers: " << red.name() << ' ' << blue.name() << Qt::endl;
        if (red.red() < 180 || red.blue() > 100 || blue.blue() < 180 || blue.red() > 100)
            return 3;
        glim::Reader reader;
        auto block = reader.read({image, {}, image.rect().center(), false, true, true});
        log << "OCR: " << block.text << Qt::endl;
        return block.text.contains("evidence", Qt::CaseInsensitive) ? 0 : 4;
    }
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (argc == 4 && app.arguments().at(1) == "--settings")
        return settings(app.arguments().at(2).toInt(), app.arguments().at(3));
    if (app.platformName() != "cocoa" || argc != 2)
        return 5;
    const auto file = app.arguments().at(1);
    const bool child = file == "--fixture";
    if (!child) {
        if (!CGPreflightScreenCaptureAccess()) {
            QTextStream(stderr) << "Screen Recording permission required." << Qt::endl;
            return 11;
        }
        QTextStream(stderr) << "Screen Recording granted. Capturing another process." << Qt::endl;
        QProcess fixture;
        fixture.start(app.applicationFilePath(), {"--fixture"});
        if (!fixture.waitForReadyRead(10000))
            return 6;
        auto fields = fixture.readLine().trimmed().split(' ');
        if (fields.size() != 5)
            return 7;
        int result =
            capture(fields[0].toUInt(), fixture.processId(),
                    {fields[1].toInt(), fields[2].toInt(), fields[3].toInt(), fields[4].toInt()}, file);
        fixture.terminate();
        fixture.waitForFinished();
        return result;
    }
    Fixture window;
    window.setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    window.setGeometry(80, 80, 640, 280);
    window.show();
    QTimer::singleShot(30000, &app, [&] { app.exit(12); });
    QTimer::singleShot(1000, &window, [&] {
        NSView* view = (__bridge NSView*)reinterpret_cast<void*>(window.winId());
        const auto frame = window.frameGeometry();
        if (!view.window.isVisible || !view.window.windowNumber) {
            app.exit(8);
            return;
        }
        const quint32 id = view.window.windowNumber;
        QTextStream(stdout) << id << ' ' << frame.x() << ' ' << frame.y() << ' ' << frame.width() << ' '
                            << frame.height() << Qt::endl;
    });
    return app.exec();
}
