// Opens the settings from the Start menu. Windows would show a console window for glim.exe itself.
#include <string>
#include <windows.h>
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    wchar_t path[MAX_PATH];
    const std::wstring folder(path, GetModuleFileNameW(nullptr, path, MAX_PATH));
    const auto program = folder.substr(0, folder.rfind(L'\\') + 1) + L"glim.exe";
    auto command = L'"' + program + L"\" " + (*arguments ? arguments : L"gui");
    STARTUPINFOW start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION child;
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &start, &child))
        return 1;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return 0;
}
