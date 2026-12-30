// A keyboard and a pointer that follow the lines on standard input, like input.cpp does on Linux.
#include <iostream>
#include <sstream>
#include <string>
#include <windows.h>
static DWORD owner(HWND window) {
    DWORD pid = 0;
    if (window)
        GetWindowThreadProcessId(window, &pid);
    return pid;
}

static void activateWindow(DWORD pid, bool caption) {
    HWND page = nullptr;
    while ((page = FindWindowExW(nullptr, page, nullptr, nullptr))) {
        if (owner(page) != pid || !IsWindowVisible(page) ||
            !(GetWindowLongW(page, GWL_STYLE) & WS_CAPTION))
            continue;
        RECT rect{};
        if (!GetClientRect(page, &rect))
            return;
        POINT center{rect.right / 2, rect.bottom / 2};
        if (caption)
            center.y = -GetSystemMetricsForDpi(SM_CYCAPTION, GetDpiForWindow(page)) / 2;
        if (!ClientToScreen(page, &center))
            return;
        if (caption) {
            DWORD_PTR hit = 0;
            if (!SendMessageTimeoutW(page, WM_NCHITTEST, 0, MAKELPARAM(center.x, center.y),
                                     SMTO_ABORTIFHUNG, 500, &hit) ||
                hit != HTCAPTION)
                continue;
        }
        // A new test page can open behind the maximized one. Click only the requested page.
        constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
        SetWindowPos(page, HWND_TOPMOST, 0, 0, 0, 0, flags);
        GUITHREADINFO gui{};
        gui.cbSize = sizeof gui;
        if (SetCursorPos(center.x, center.y) && WindowFromPoint(center) == page &&
            GetGUIThreadInfo(0, &gui) && !gui.hwndCapture) {
            INPUT buttons[2]{};
            buttons[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            buttons[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(2, buttons, sizeof *buttons);
            Sleep(100);
        }
        SetWindowPos(page, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
        return;
    }
}

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const double width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
    std::cout << "ready" << std::endl;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream words(line);
        for (std::string word; words >> word;) {
            int number = 0;
            words >> number;
            INPUT input{};
            if (word == "move") {
                int y = 0;
                words >> y;
                input.type = INPUT_MOUSE;
                input.mi.dx = LONG((number + .5) * 65536 / width);
                input.mi.dy = LONG((y + .5) * 65536 / height);
                input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
            } else if (word == "down" || word == "up") {
                // Linux numbers these keys like the keyboard itself does.
                input.type = INPUT_KEYBOARD;
                input.ki.wScan = WORD(number);
                input.ki.dwFlags = KEYEVENTF_SCANCODE | (word == "up" ? KEYEVENTF_KEYUP : 0);
            } else {
                if (word == "activate" || word == "caption")
                    activateWindow(DWORD(number), word == "caption");
                else if (word == "wait")
                    Sleep(number);
                else
                    std::cout << owner(GetForegroundWindow()) << std::endl;
                continue;
            }
            SendInput(1, &input, sizeof input);
        }
    }
}
