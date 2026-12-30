#pragma once
#include "desktop.h"
#include <QLocalSocket>
#include <QTimer>
namespace glim {
// A desktop with much to do can leave a question unanswered. This is when to ask again, in
// milliseconds.
constexpr int busy = 100;
// Where a desktop announces its changes. Desktops hang up on a program that falls behind, for
// example after a pause or when titles change all the time, so this calls again.
class Events final : public QLocalSocket {
    QTimer retry;
    const QString path;

  public:
    explicit Events(const QString& path) : path(path) {
        retry.setInterval(50);
        retry.setSingleShot(true);
        connect(this, &QLocalSocket::disconnected, &retry, qOverload<>(&QTimer::start));
        connect(&retry, &QTimer::timeout, this, &Events::call);
    }
    ~Events() override {
        disconnect();
    }
    bool start(Desktop& desktop, bool& running) {
        connect(this, &QLocalSocket::disconnected, &desktop, [&desktop, &running] {
            running = false;
            desktop.disconnected();
        });
        call();
        return waitForConnected(500);
    }

  private:
    void call() {
        connectToServer(path);
        if (state() == UnconnectedState)
            retry.start();
    }
};
} // namespace glim
