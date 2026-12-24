#include "console.h"

#include <iostream>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

void setupConsole() { SetConsoleOutputCP(CP_UTF8); }

bool inputIsConsole() {
    DWORD mode;
    return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
}

// std::cin does not reliably return non-ASCII letters from the Windows console, so read UTF-16 and convert.
static std::optional<std::string> readConsoleLine() {
    std::wstring wide;
    while (wide.empty() || wide.back() != L'\n') {
        wchar_t buffer[1024];
        DWORD count = 0;
        if (!ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), buffer, 1024, &count, nullptr) || count == 0) break;
        wide.append(buffer, count);
    }
    if (wide.empty() || wide[0] == L'\x1A') return std::nullopt;  // Ctrl+Z
    while (!wide.empty() && (wide.back() == L'\n' || wide.back() == L'\r')) wide.pop_back();
    if (wide.empty()) return std::string();
    const int length = static_cast<int>(wide.size());
    std::string text(WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, text.data(), static_cast<int>(text.size()), nullptr,
                        nullptr);
    return text;
}
#else
#include <unistd.h>

void setupConsole() {}
bool inputIsConsole() { return isatty(STDIN_FILENO) != 0; }
#endif

std::optional<std::string> readLine() {
#ifdef _WIN32
    if (inputIsConsole()) return readConsoleLine();
#endif
    static bool firstLine = true;
    std::string line;
    if (!std::getline(std::cin, line)) return std::nullopt;
    if (firstLine && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);  // UTF-8 BOM
    firstLine = false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return line;
}
