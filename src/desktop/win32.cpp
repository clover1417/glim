#include "win32.h"
#include "x11.h"
#include <QCursor>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>
#include <QWidget>
#include <dwmapi.h>
#include <windows.h>
namespace glim {
namespace {
Win32* desktop = nullptr;
HWND cardWindow = nullptr;
// The card stays out of the pictures that Glim reads.
void hideCard(bool hidden) {
    constexpr DWORD excluded = 0x11;
    SetWindowDisplayAffinity(cardWindow, hidden ? excluded : WDA_NONE);
}
constexpr int menuMask = 0xE8; // A key code without a key.
QRect rectOf(const RECT& rect) {
    return {QPoint(rect.left, rect.top), QPoint(rect.right - 1, rect.bottom - 1)};
}
bool down(int code) {
    return GetAsyncKeyState(code) < 0;
}
QString programOf(DWORD process) {
    const auto handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    wchar_t path[1024];
    DWORD size = std::size(path);
    const bool known = handle && QueryFullProcessImageNameW(handle, 0, path, &size);
    if (handle)
        CloseHandle(handle);
    return known ? QFileInfo(QString::fromWCharArray(path, size)).completeBaseName() : QString{};
}
// Store apps live in a window of another program.
DWORD guestOf(HWND window, DWORD host) {
    for (HWND child = nullptr; (child = FindWindowExW(window, child, nullptr, nullptr));) {
        DWORD process = 0;
        GetWindowThreadProcessId(child, &process);
        if (process && process != host)
            return process;
    }
    return host;
}
BOOL CALLBACK collect(HWND handle, LPARAM result) {
    int cloaked = 0;
    DwmGetWindowAttribute(handle, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (!IsWindowVisible(handle) || IsIconic(handle) || cloaked ||
        GetWindowLongW(handle, GWL_EXSTYLE) & WS_EX_TRANSPARENT)
        return TRUE;
    RECT frame, client;
    POINT corner{};
    if (FAILED(DwmGetWindowAttribute(handle, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame)))
        GetWindowRect(handle, &frame);
    GetClientRect(handle, &client);
    ClientToScreen(handle, &corner);
    DWORD process = 0;
    GetWindowThreadProcessId(handle, &process);
    if (process == GetCurrentProcessId() || rectOf(frame).isEmpty())
        return TRUE;
    auto name = programOf(process);
    if (name.compare("ApplicationFrameHost", Qt::CaseInsensitive) == 0)
        name = programOf(process = guestOf(handle, process));
    wchar_t title[512];
    const int length = GetWindowTextW(handle, title, std::size(title));
    Window window{QString::number(quintptr(handle)),
                  name,
                  QString::fromWCharArray(title, length),
                  rectOf(frame),
                  {},
                  {}};
    window.surface = {int(process),
                      window.rect,
                      rectOf(client).translated(corner.x, corner.y),
                      window.rect,
                      GetDpiForWindow(handle) / 96.,
                      handle == GetForegroundWindow()};
    reinterpret_cast<QVector<Window>*>(result)->prepend(window);
    return TRUE;
}
QImage copyScreen(QRect region) {
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof header;
    header.biWidth = region.width();
    header.biHeight = -region.height();
    header.biPlanes = 1;
    header.biBitCount = 32;
    const auto screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    void* pixels = nullptr;
    const auto bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    QImage image;
    if (bitmap) {
        const auto previous = SelectObject(memory, bitmap);
        if (BitBlt(memory, 0, 0, region.width(), region.height(), screen, region.x(), region.y(),
                   SRCCOPY)) {
            GdiFlush();
            image = QImage(static_cast<const uchar*>(pixels), region.width(), region.height(),
                           QImage::Format_RGB32)
                        .copy();
        }
        SelectObject(memory, previous);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return image;
}
int codeOf(const QString& key) {
    return key == "Print"    ? VK_SNAPSHOT
           : key == "Space"  ? VK_SPACE
           : key.size() == 1 ? key.front().toUpper().unicode()
                             : VK_F1 + key.mid(1).toInt() - 1;
}
void CALLBACK focusMoved(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (desktop)
        PostMessageW(FindWindowExW(HWND_MESSAGE, nullptr, L"glim", nullptr), WM_APP, 0, 0);
}
} // namespace
std::unique_ptr<Desktop> Desktop::open(std::function<void()> changed) {
    return std::make_unique<Win32>(std::move(changed));
}
bool Desktop::layered() {
    return false;
}
bool Desktop::lay(QWidget& card, QScreen*, QPoint) {
    if (const auto window = HWND(card.winId()); std::exchange(cardWindow, window) != window)
        hideCard(true);
    return false;
}
LRESULT CALLBACK Win32::hear(HWND window, UINT message, WPARAM word, LPARAM value) {
    if (desktop && message == WM_INPUT) {
        RAWINPUT input;
        UINT size = sizeof input;
        if (GetRawInputData(HRAWINPUT(value), RID_INPUT, &input, &size, sizeof input.header) !=
                UINT(-1) &&
            input.header.dwType == RIM_TYPEKEYBOARD)
            desktop->key(input.data.keyboard.VKey, !(input.data.keyboard.Flags & RI_KEY_BREAK));
    } else if (desktop && message == WM_HOTKEY) {
        if (word == Hold) {
            desktop->trigger = HIWORD(value);
            desktop->pace.start();
        }
        desktop->fired(Chord(word), true);
    } else if (desktop && message == WM_APP)
        desktop->survey();
    return DefWindowProcW(window, message, word, value);
}
Win32::Win32(std::function<void()> changed) : Desktop(std::move(changed)) {
    desktop = this;
    pace.setInterval(8);
    pace.setTimerType(Qt::PreciseTimer);
    connect(&pace, &QTimer::timeout, this, &Win32::check);
    WNDCLASSW type{};
    type.lpfnWndProc = hear;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"glim";
    RegisterClassW(&type);
    listener = CreateWindowExW(0, type.lpszClassName, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                               type.hInstance, nullptr);
    // Keys keep going to the application. Only the modifiers are looked at.
    RAWINPUTDEVICE keyboard{1, 6, RIDEV_INPUTSINK, listener};
    if (!RegisterRawInputDevices(&keyboard, 1, sizeof keyboard))
        fail("Windows does not share its keyboard");
    static const auto focus = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                              focusMoved, 0, 0, WINEVENT_OUTOFCONTEXT);
    Q_UNUSED(focus)
    survey();
}
Win32::~Win32() {
    close();
    desktop = nullptr;
    RAWINPUTDEVICE keyboard{1, 6, RIDEV_REMOVE, nullptr};
    RegisterRawInputDevices(&keyboard, 1, sizeof keyboard);
    DestroyWindow(listener);
}
QString Win32::name() const {
    return "Windows";
}
bool Win32::available() const {
    return listener;
}
bool Win32::reportsKeys() const {
    return listener;
}
void Win32::key(int code, bool pressed) {
    static constexpr std::pair<int, Qt::KeyboardModifier> known[] = {{VK_MENU, Qt::AltModifier},
                                                                     {VK_CONTROL, Qt::ControlModifier},
                                                                     {VK_SHIFT, Qt::ShiftModifier},
                                                                     {VK_LWIN, Qt::MetaModifier},
                                                                     {VK_RWIN, Qt::MetaModifier}};
    Qt::KeyboardModifiers now;
    for (const auto& [modifier, flag] : known)
        if (modifier == code ? pressed : down(modifier))
            now |= flag;
    if (std::exchange(modifiers, now) == now)
        return;
    if (!now)
        masked = false;
    this->changed();
}
void Win32::survey() {
    QVector<Window> windows;
    EnumWindows(collect, LPARAM(&windows));
    area = {};
    apps.clear();
    for (const auto& window : windows)
        if (validName(window.name) && !apps.contains(window.name))
            apps << window.name;
    arrange(std::move(windows), true);
}
void Win32::check() {
    if (trigger && !down(trigger)) {
        trigger = 0;
        fired(Hold, false);
    }
    key(0, false);
    POINT position;
    if (looking() && GetCursorPos(&position))
        find({position.x, position.y});
    if (!looking() && !trigger)
        pace.stop();
}
void Win32::watch(bool on) {
    if (!on)
        return;
    survey();
    if (!looking())
        return;
    pace.start();
    QMetaObject::invokeMethod(this, &Win32::check, Qt::QueuedConnection);
}
bool Win32::grab(Chord chord, const QString& keys) {
    if (chord == Region)
        return false;
    UINT flags = MOD_NOREPEAT;
    auto parts = keys.split('+');
    const auto last = parts.takeLast();
    for (const auto& part : parts)
        flags |= part == "Alt"     ? MOD_ALT
                 : part == "Ctrl"  ? MOD_CONTROL
                 : part == "Shift" ? MOD_SHIFT
                                   : MOD_WIN;
    return RegisterHotKey(listener, chord, flags, codeOf(last));
}
void Win32::drop(Chord chord) {
    UnregisterHotKey(listener, chord);
}
void Win32::cover(QRect card) {
    // Alt that is released alone opens the menu of the application. Another key prevents that.
    if (card.isEmpty() || std::exchange(masked, true))
        return;
    INPUT keys[2]{};
    for (auto& key : keys) {
        key.type = INPUT_KEYBOARD;
        key.ki.wVk = menuMask;
    }
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, keys, sizeof *keys);
}
QPoint Win32::logical(QPoint) const {
    return QCursor::pos();
}
Capture Win32::capture(const Window& window) const {
    return [corner = window.rect.topLeft()](QRect region, QString& error) {
        auto image = copyScreen(region.translated(corner));
        if (image.isNull())
            error = "Windows did not share its picture";
        return image;
    };
}
QImage Win32::screenshot(const QString& output, QString& error) const {
    const auto screens = QGuiApplication::screens();
    const auto screen = std::ranges::find(screens, output, &QScreen::name);
    if (screen == screens.end()) {
        error = "Unknown screen " + output;
        return {};
    }
    // A copy for the user has the card in it.
    hideCard(false);
    for (int frame = 0; frame < 2; ++frame)
        DwmFlush();
    const auto image = (*screen)->grabWindow(0).toImage();
    hideCard(true);
    return image;
}
// There are no X11 windows here.
struct X11::Connection {};
X11::X11() = default;
X11::~X11() = default;
QStringList X11::apps() const {
    return {};
}
std::optional<Target> X11::focused(const Config&) {
    return {};
}
std::optional<Target> X11::pointed(const Config&) {
    return {};
}
Pointer X11::poll(const Target&, Desktop*) {
    return {};
}
Camera X11::camera(quint32) const {
    return {};
}
void X11::arm(const Target&, Desktop*) {}
void X11::release() {}
} // namespace glim
