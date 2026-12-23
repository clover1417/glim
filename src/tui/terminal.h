#pragma once
#include "banner.h"
#include "console.h"
#include "paint.h"

namespace glim::tui {
class Terminal {
    Console console;
    bool active = false;
    QSize lastSize;
    QVector<QByteArray> previous;
    Banner banner;
    QByteArray pending;
    bool pasting = false;
    bool focused = true;
    int shown = 0, paused = 0;

    void send(QByteArrayView bytes) {
        while (!bytes.empty()) {
            const auto count = console.write(bytes);
            if (count <= 0) {
                interrupted = Console::gone;
                return;
            }
            bytes = bytes.sliced(count);
        }
    }
    bool readMore(int timeout) {
        const auto bytes = console.read(timeout);
        pending += bytes;
        return !bytes.isEmpty();
    }

  public:
    const bool colors = !qEnvironmentVariableIsSet("NO_COLOR");
    const bool motion = colors && !qEnvironmentVariableIsSet("GLIM_NO_MOTION");

    ~Terminal() {
        leave();
    }
    bool enter() {
        if (!console.open())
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
        console.close();
        active = false;
        previous.clear();
        pending.clear();
        pasting = false;
    }
    static QSize size() {
        return Console::size();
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
