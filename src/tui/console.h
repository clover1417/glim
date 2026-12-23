#pragma once
#include <QByteArray>
#include <QSize>
#include <csignal>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif
namespace glim::tui {
inline volatile sig_atomic_t interrupted = 0;
// What a terminal view needs from the system: raw keys in, bytes out.
#ifdef Q_OS_WIN
class Console {
    HANDLE keys = GetStdHandle(STD_INPUT_HANDLE), screen = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD keysBefore = 0, screenBefore = 0;
    UINT pageBefore = 0;

  public:
    static constexpr int gone = SIGTERM;
    // Windows has no way to put a program in the background.
    static bool paused() {
        return false;
    }
    static void pause() {}
    static bool attached() {
        DWORD mode;
        return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) &&
               GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode);
    }
    bool open() {
        if (!GetConsoleMode(keys, &keysBefore) || !GetConsoleMode(screen, &screenBefore))
            return false;
        pageBefore = GetConsoleOutputCP();
        SetConsoleOutputCP(CP_UTF8);
        return SetConsoleMode(keys, ENABLE_PROCESSED_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT) &&
               SetConsoleMode(screen, ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT |
                                          ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
    void close() {
        SetConsoleMode(keys, keysBefore);
        SetConsoleMode(screen, screenBefore);
        SetConsoleOutputCP(pageBefore);
    }
    qint64 write(QByteArrayView bytes) {
        DWORD written = 0;
        return WriteFile(screen, bytes.data(), DWORD(bytes.size()), &written, nullptr) ? written : -1;
    }
    // Returns nothing when the time is over.
    QByteArray read(int timeout) {
        if (WaitForSingleObject(keys, timeout) != WAIT_OBJECT_0)
            return {};
        INPUT_RECORD records[64];
        DWORD count = 0;
        if (!ReadConsoleInputW(keys, records, std::size(records), &count)) {
            interrupted = gone;
            return {};
        }
        for (DWORD i = 0; i < count; ++i)
            if (const auto& key = records[i].Event.KeyEvent;
                records[i].EventType == KEY_EVENT && key.bKeyDown && key.uChar.UnicodeChar)
                text += QChar(key.uChar.UnicodeChar);
        if (!text.isEmpty() && text.back().isHighSurrogate())
            return {};
        return std::exchange(text, {}).toUtf8();
    }
    static QSize size() {
        CONSOLE_SCREEN_BUFFER_INFO info;
        if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info))
            return {80, 24};
        return {info.srWindow.Right - info.srWindow.Left + 1,
                info.srWindow.Bottom - info.srWindow.Top + 1};
    }

  private:
    QString text;
};
#else
class Console {
    termios before{};
    static constexpr int caught[] = {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGTSTP};
    struct sigaction original[std::size(caught)]{};

  public:
    static constexpr int gone = SIGHUP;
    Console() {
        struct sigaction action{};
        sigemptyset(&action.sa_mask);
        action.sa_handler = [](int signal) { interrupted = signal; };
        for (size_t i = 0; i < std::size(caught); ++i)
            sigaction(caught[i], &action, &original[i]);
    }
    ~Console() {
        for (size_t i = 0; i < std::size(caught); ++i)
            sigaction(caught[i], &original[i], nullptr);
    }
    static bool paused() {
        return interrupted == SIGTSTP;
    }
    static void pause() {
        interrupted = 0;
        raise(SIGSTOP);
    }
    static bool attached() {
        return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
    }
    bool open() {
        if (tcgetattr(STDIN_FILENO, &before))
            return false;
        auto mode = before;
        mode.c_iflag &= ~(IXON | ICRNL);
        mode.c_lflag &= ~(ECHO | ICANON | IEXTEN);
        mode.c_cc[VMIN] = 1;
        mode.c_cc[VTIME] = 0;
        return !tcsetattr(STDIN_FILENO, TCSANOW, &mode);
    }
    void close() {
        tcsetattr(STDIN_FILENO, TCSANOW, &before);
    }
    qint64 write(QByteArrayView bytes) {
        ssize_t count;
        while ((count = ::write(STDOUT_FILENO, bytes.data(), bytes.size())) < 0 && errno == EINTR &&
               !interrupted)
            ;
        return count;
    }
    // Returns nothing when the time is over.
    QByteArray read(int timeout) {
        pollfd input{STDIN_FILENO, POLLIN, 0};
        const int ready = poll(&input, 1, timeout);
        if (!ready || (ready < 0 && errno == EINTR))
            return {};
        char bytes[512];
        const auto count = ::read(STDIN_FILENO, bytes, sizeof bytes);
        if (count <= 0)
            interrupted = gone;
        return {bytes, std::max<ssize_t>(count, 0)};
    }
    static QSize size() {
        winsize ws{};
        ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);
        return {ws.ws_col ? ws.ws_col : 80, ws.ws_row ? ws.ws_row : 24};
    }
};
#endif
} // namespace glim::tui
