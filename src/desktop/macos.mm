#include "macos.h"
#include "accessible.h"
#include "desktop.h"
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <QCursor>
#include <QGuiApplication>
#include <QScreen>
#include <QSemaphore>
#include <QTimer>
#include <QWidget>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <algorithm>

namespace glim {
namespace {
QRect rectOf(CGRect rect) {
    return QRectF(rect.origin.x, rect.origin.y, rect.size.width, rect.size.height).toAlignedRect();
}

QImage pixels(CGImageRef image) {
    if (!image)
        return {};
    QImage result(int(CGImageGetWidth(image)), int(CGImageGetHeight(image)), QImage::Format_RGB32);
    if (result.isNull())
        return {};
    auto color = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    auto context =
        CGBitmapContextCreate(result.bits(), result.width(), result.height(), 8, result.bytesPerLine(),
                              color, kCGBitmapByteOrder32Host | kCGImageAlphaNoneSkipFirst);
    CGColorSpaceRelease(color);
    if (!context)
        return {};
    CGContextDrawImage(context, CGRectMake(0, 0, result.width(), result.height()), image);
    CGContextRelease(context);
    return result;
}

// A late completion owns its result even if the caller has timed out or switched desktops.
struct Snapshot {
    QImage image;
    QString error;
    QSemaphore ready;
};
} // namespace

QImage macSnapshot(quint32 window, int pid, QRect frame, QString& error) {
    const bool own = window && pid == QCoreApplication::applicationPid();
    if (!own && !CGPreflightScreenCaptureAccess()) {
        error = "Allow Screen Recording in System Settings > Privacy & Security, then restart Glim";
        return {};
    }
    auto result = std::make_shared<Snapshot>();
    auto capture = ^(SCShareableContent* content, NSError* failure) {
      SCContentFilter* filter = nil;
      if (window) {
          for (SCWindow* candidate in content.windows) {
              if (candidate.windowID != window || candidate.owningApplication.processID != pid ||
                  rectOf(candidate.frame) != frame)
                  continue;
              filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:candidate];
              break;
          }
      } else {
          for (SCDisplay* display in content.displays) {
              if (rectOf(display.frame) != frame)
                  continue;
              filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]];
              break;
          }
      }
      if (!filter) {
          result->error = failure ? QString::fromNSString(failure.localizedDescription)
                                  : QStringLiteral("The selected window or screen changed");
          result->ready.release();
          return;
      }
      SCStreamConfiguration* settings = [[SCStreamConfiguration alloc] init];
      const auto scale = window ? 1.0 : filter.pointPixelScale;
      settings.width = qRound(frame.width() * scale);
      settings.height = qRound(frame.height() * scale);
      settings.showsCursor = NO;
      settings.ignoreShadowsSingleWindow = YES;
      [SCScreenshotManager captureImageWithFilter:filter
                                    configuration:settings
                                completionHandler:^(CGImageRef image, NSError* problem) {
                                  if (problem)
                                      result->error =
                                          QString::fromNSString(problem.localizedDescription);
                                  else
                                      result->image = pixels(image);
                                  result->ready.release();
                                }];
    };
    if (own) {
        if (@available(macOS 14.4, *)) {
            [SCShareableContent getCurrentProcessShareableContentWithCompletionHandler:capture];
        } else {
            error = "Current-process capture requires macOS 14.4";
            return {};
        }
    } else {
        [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                                   onScreenWindowsOnly:YES
                                                     completionHandler:capture];
    }
    if (!result->ready.tryAcquire(1, screenshotLimit)) {
        error = "ScreenCaptureKit timed out";
        return {};
    }
    error = result->error;
    return result->image;
}

namespace {
int keyCode(const QString& name) {
    if (name == "Space")
        return kVK_Space;
    constexpr int functions[] = {kVK_F1, kVK_F2, kVK_F3, kVK_F4,  kVK_F5,  kVK_F6,
                                 kVK_F7, kVK_F8, kVK_F9, kVK_F10, kVK_F11, kVK_F12};
    if (name.startsWith('F') && name.size() > 1) {
        const int number = name.mid(1).toInt();
        if (number >= 1 && number <= int(std::size(functions)))
            return functions[number - 1];
    }
    if (name.size() != 1)
        return -1;
    auto source = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
    if (!source)
        return -1;
    auto data =
        static_cast<CFDataRef>(TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData));
    int found = -1;
    if (data) {
        auto layout = reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(data));
        for (UInt16 code = 0; code < 128; ++code) {
            UInt32 state = 0;
            UniChar chars[4];
            UniCharCount count = 0;
            if (UCKeyTranslate(layout, code, kUCKeyActionDisplay, 0, LMGetKbdType(),
                               kUCKeyTranslateNoDeadKeysMask, &state, 4, &count, chars) == noErr &&
                count == 1 && QChar(chars[0]).toUpper() == name.front()) {
                found = code;
                break;
            }
        }
    }
    CFRelease(source);
    return found;
}
class MacDesktop final : public Desktop {
    QTimer timer;
    QElapsedTimer surveyed;
    pid_t front = -1;
    mutable bool requested = false;
    EventHandlerRef handler = nullptr;
    std::array<EventHotKeyRef, Chords> hotkeys{};
    static constexpr OSType signature = 0x476c696d; // Glim

    static OSStatus hotkey(EventHandlerCallRef, EventRef event, void* self) {
        EventHotKeyID key{};
        if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof(key),
                              nullptr, &key) != noErr ||
            key.signature != signature || key.id >= Chords)
            return eventNotHandledErr;
        static_cast<MacDesktop*>(self)->fired(Chord(key.id),
                                              GetEventKind(event) == kEventHotKeyPressed);
        return noErr;
    }
    bool grab(Chord chord, const QString& keys) override {
        if (!handler)
            return false;
        auto parts = keys.split('+');
        const int code = keyCode(parts.takeLast());
        if (code < 0)
            return false;
        UInt32 flags = 0;
        for (const auto& part : parts)
            flags |= part == "Ctrl"    ? controlKey
                     : part == "Alt"   ? optionKey
                     : part == "Shift" ? shiftKey
                                       : cmdKey;
        return RegisterEventHotKey(code, flags, {signature, UInt32(chord)}, GetApplicationEventTarget(),
                                   0, &hotkeys[chord]) == noErr;
    }
    void drop(Chord chord) override {
        if (auto key = std::exchange(hotkeys[chord], nullptr))
            UnregisterEventHotKey(key);
    }
    void survey(pid_t active) {
        front = active;
        surveyed.start();
        NSArray* windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
        QVector<Window> visible;
        apps.clear();
        bool focused = false;
        for (NSDictionary* info in windows) {
            auto pid = [info[(__bridge NSString*)kCGWindowOwnerPID] intValue];
            if (!pid || pid == QCoreApplication::applicationPid() ||
                [info[(__bridge NSString*)kCGWindowLayer] intValue] != 0)
                continue;
            CGRect rect;
            if (!CGRectMakeWithDictionaryRepresentation(
                    (__bridge CFDictionaryRef)info[(__bridge NSString*)kCGWindowBounds], &rect))
                continue;
            const auto frame = rectOf(rect);
            auto app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
            const auto name =
                QString::fromNSString(app.bundleIdentifier ? app.bundleIdentifier : app.localizedName);
            const auto id = [info[(__bridge NSString*)kCGWindowNumber] unsignedIntValue];
            if (!id || frame.isEmpty())
                continue;
            const bool key = pid == front && !focused;
            focused |= key;
            auto screen = QGuiApplication::screenAt(frame.center());
            const double scale = screen ? screen->devicePixelRatio() : 1;
            visible.prepend(
                Window{QString::number(id), name, frame, {pid, frame, frame, frame, scale, key}, {}});
            apps << name;
        }
        arrange(std::move(visible));
    }
    void check() {
        const auto active = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
        const auto flags = CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState);
        const int keys = (flags & kCGEventFlagMaskAlternate ? Alt : 0) |
                         (flags & kCGEventFlagMaskControl ? Control : 0) |
                         (flags & kCGEventFlagMaskShift ? Shift : 0) |
                         (flags & kCGEventFlagMaskCommand ? Meta : 0);
        if (!surveyed.isValid() || front != active || surveyed.elapsed() >= (looking() ? 200 : 1000) ||
            (keys && !modifiers))
            survey(active);
        look(keys, QCursor::pos());
        const auto interval = looking() ? pointerInterval() : 32;
        if (timer.interval() != interval)
            timer.setInterval(interval);
    }
    bool supportsIdlePointer() const override {
        return true;
    }
    void watch(bool on) override {
        if (on)
            find(QCursor::pos());
    }
    Capture capture(const Window& window) const override {
        if (looking() && modifiers && !requested && !CGPreflightScreenCaptureAccess()) {
            requested = true;
            CGRequestScreenCaptureAccess();
        }
        return [id = window.id.toUInt(), pid = window.surface.pid,
                frame = window.rect](QRect area, QString& error) {
            @autoreleasepool {
                if (!id || !pid)
                    return QImage{};
                return macSnapshot(id, pid, frame, error).copy(area);
            }
        };
    }

  public:
    explicit MacDesktop(std::function<void()> changed) : Desktop(std::move(changed)) {
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        const EventTypeSpec events[] = {{kEventClassKeyboard, kEventHotKeyPressed},
                                        {kEventClassKeyboard, kEventHotKeyReleased}};
        InstallEventHandler(GetApplicationEventTarget(), hotkey, std::size(events), events, this,
                            &handler);
        connect(&timer, &QTimer::timeout, this, &MacDesktop::check);
        check();
        timer.start();
    }
    ~MacDesktop() override {
        close();
        if (handler)
            RemoveEventHandler(handler);
    }
    bool available() const override {
        return true;
    }
    bool reportsKeys() const override {
        return true;
    }
    QString name() const override {
        return "ScreenCaptureKit";
    }
    QImage screenshot(const QString& output, QString& error) const override {
        for (auto* screen : QGuiApplication::screens())
            if (screen->name() == output)
                return macSnapshot(0, 0, screen->geometry(), error);
        error = "Unknown screen " + output;
        return {};
    }
};
} // namespace
std::unique_ptr<Desktop> Desktop::open(std::function<void()> changed) {
    return std::make_unique<MacDesktop>(std::move(changed));
}
bool Desktop::layered() {
    return false;
}
bool Desktop::lay(QWidget& card, QScreen*, QPoint) {
    if (QGuiApplication::platformName() != "cocoa")
        return false;
    NSView* view = (__bridge NSView*)reinterpret_cast<void*>(card.winId());
    view.window.collectionBehavior =
        NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    return false;
}
} // namespace glim
