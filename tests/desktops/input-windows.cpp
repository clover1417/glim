// A keyboard and a pointer that follow the lines on standard input, like input.cpp does on Linux.
#include <iostream>
#include <sstream>
#include <string>
#include <windows.h>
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
                if (word == "wait")
                    Sleep(number);
                else
                    std::cout << "done" << std::endl;
                continue;
            }
            SendInput(1, &input, sizeof input);
        }
    }
}
