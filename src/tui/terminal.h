#pragma once
#include "banner.h"
#include "paint.h"
#include <QSize>
#include <csignal>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace glim::tui {
inline volatile sig_atomic_t interrupted = 0;
inline void interrupt(int signal) {
    interrupted = signal;
}

class Terminal {
    termios saved{};
    bool active = false;
    QSize lastSize;
    QVector<QByteArray> previous;
    Banner banner;
    QByteArray pending;
    bool pasting = false;
    bool focused = true;
    int shown = 0, paused = 0;
    static constexpr int signalsToCatch[] = {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGTSTP};
    struct sigaction original[std::size(signalsToCatch)]{};

    static void send(QByteArrayView bytes) {
        while (!bytes.empty()) {
            const auto n = ::write(STDOUT_FILENO, bytes.data(), bytes.size());
            if (n < 0 && errno == EINTR && !interrupted)
                continue;
            if (n <= 0) {
                interrupted = SIGHUP;
                return;
            }
            bytes = bytes.sliced(n);
        }
    }
    bool readMore(int timeout) {
        pollfd input{STDIN_FILENO, POLLIN, 0};
        int ready = poll(&input, 1, timeout);
        if (!ready || (ready < 0 && errno == EINTR))
            return false;
        char buf[512];
        auto n = ::read(STDIN_FILENO, buf, sizeof buf);
        if (n <= 0) {
            interrupted = SIGHUP;
            return false;
        }
        pending.append(buf, n);
        return true;
    }

  public:
    const bool colors = !qEnvironmentVariableIsSet("NO_COLOR");
    const bool motion = colors && !qEnvironmentVariableIsSet("GLIM_NO_MOTION");

    Terminal() {
        struct sigaction action{};
        sigemptyset(&action.sa_mask);
        action.sa_handler = interrupt;
        for (size_t i = 0; i < std::size(signalsToCatch); ++i)
            sigaction(signalsToCatch[i], &action, &original[i]);
    }
    ~Terminal() {
        leave();
        for (size_t i = 0; i < std::size(signalsToCatch); ++i)
            sigaction(signalsToCatch[i], &original[i], nullptr);
    }
    bool enter() {
        if (tcgetattr(STDIN_FILENO, &saved))
            return false;
        auto mode = saved;
        mode.c_iflag &= ~(IXON | ICRNL);
        mode.c_lflag &= ~(ECHO | ICANON | IEXTEN);
        mode.c_cc[VMIN] = 1;
        mode.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &mode))
            return false;
        active = true;
        send("\033[?1049h\033[?25l\033[?2004h\033[?1004h");
        focused = true;
        return true;
    }
    void leave() {
        if (!active)
            return;
        send(banner.reset() + "\033[0m\033[?1004l\033[?2004l\033[?25h\033[?1049l");
        tcsetattr(STDIN_FILENO, TCSANOW, &saved);
        active = false;
        previous.clear();
        pending.clear();
        pasting = false;
    }
    static QSize size() {
        winsize ws{};
        ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);
        return {ws.ws_col ? ws.ws_col : 80, ws.ws_row ? ws.ws_row : 24};
    }
    bool attended() const {
        return focused;
    }
    void invalidate() {
        previous.clear();
    }
    void draw(QSize size, const QVector<QByteArray>& rows, bool art, bool on, int frame) {
        QByteArray buf;
        if (lastSize != size || previous.isEmpty()) {
            buf = banner.reset() + "\033[0m\033[2J";
            previous.clear();
            lastSize = size;
        }
        for (int i = 0; i < rows.size(); ++i) {
            if (!previous.isEmpty() && previous[i] == rows[i])
                continue;
            buf += moveTo(i) + "\033[0m";
            if (colors)
                buf += color(Night, true);
            buf += rows[i] + "\033[K";
        }
        previous = rows;
        if (focused)
            shown = frame - paused;
        else
            paused = frame - shown;
        if (art)
            buf += banner.draw(size.width(), on, motion ? shown : 0);
        if (!buf.isEmpty())
            send(buf + "\033[0m");
    }

    // Consume a complete key even when an escape sequence or UTF-8 character spans reads.
    QString key(int wait) {
        if (pending.isEmpty() && !readMore(wait))
            return {};
        const uchar c = pending.front();
        int n = 1;
        if (c == 27) {
            if (pending.size() == 1)
                readMore(35);
            if (pending.size() >= 2 && (pending[1] == '[' || pending[1] == 'O')) {
                n = 2;
                while (n < 64) {
                    if (n == pending.size() && !readMore(35))
                        break;
                    char ch = pending[n++];
                    if (ch >= '@' && ch <= '~')
                        break;
                }
            }
        } else if (c >= 0xc2) {
            const int count = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
            while (pending.size() < count && readMore(35))
                ;
            n = std::min<int>(pending.size(), count);
        }
        auto k = QString::fromUtf8(pending.first(n));
        pending.remove(0, n);
        if (k == "\033[200~" || k == "\033[201~") {
            pasting = k == "\033[200~";
            return {};
        }
        if (k == "\033[I" || k == "\033[O") {
            focused = k.endsWith('I');
            return {};
        }
        if (pasting)
            return k.front().isPrint() ? "paste:" + k : QString{};
        if (k.startsWith("\033O"))
            k[1] = '[';
        return k;
    }
};
} // namespace glim::tui
