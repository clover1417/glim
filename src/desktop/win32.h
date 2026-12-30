#pragma once
#include "desktop.h"
#include <QTimer>
struct HWND__;
namespace glim {
// Microsoft Windows tells about keys and windows without any preparation.
class Win32 final : public Desktop {
    HWND__* listener = nullptr;
    QTimer pace;
    int trigger = 0;     // The letter of the hold shortcut while it is down.
    bool masked = false; // Whether Windows was told that Alt is not meant for a menu.
    static long long __stdcall hear(HWND__* window, unsigned message, unsigned long long word,
                                    long long value);
    void key(int code, bool down);
    void survey();
    void check();
    bool grab(Chord chord, const QString& keys) override;
    void drop(Chord chord) override;
    void watch(bool on) override;
    bool supportsIdlePointer() const override {
        return true;
    }
    Capture capture(const Window& window) const override;
    QPoint logical(QPoint position) const override;

  public:
    explicit Win32(std::function<void()> changed);
    ~Win32() override;
    QString name() const override;
    bool available() const override;
    bool reportsKeys() const override;
    void cover(QRect card) override;
    QImage screenshot(const QString& output, QString& error) const override;
};
} // namespace glim
