// console.h - tiny ANSI/UTF-8 terminal helper for Windows.
#pragma once

#include <algorithm>
#include <cstdio>
#include <string>
#include <windows.h>

namespace term {

inline void init() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(out, &mode)) {
        SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING |
                                 ENABLE_PROCESSED_OUTPUT);
    }
}

inline void write(const std::string& s) {
    if (!s.empty()) {
        std::fwrite(s.data(), 1, s.size(), stdout);
        std::fflush(stdout);
    }
}

// 24-bit foreground colour, e.g. rgb(255, 105, 180) = hot pink.
inline void fg(int r, int g, int b) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "\x1b[38;2;%d;%d;%dm", r, g, b);
    write(buf);
}

inline void reset() { write("\x1b[0m"); }
inline void bold() { write("\x1b[1m"); }
inline void dim() { write("\x1b[2m"); }
inline void italic() { write("\x1b[3m"); }

inline void pink() { fg(255, 105, 180); }
inline void rose() { fg(255, 150, 175); }
inline void blood() { fg(200, 40, 70); }
inline void grey() { fg(140, 140, 150); }
inline void lavender() { fg(200, 170, 255); }
inline void mint() { fg(140, 230, 190); }

inline int width() {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        return static_cast<int>(info.srWindow.Right - info.srWindow.Left + 1);
    }
    return 80;
}

inline void rule(char ch = '-') {
    int n = std::min(width() - 1, 64);
    for (int i = 0; i < n; ++i) write(std::string(1, ch));
    write("\n");
}

// Prints text character-by-character so replies feel "typed".
inline void typeOut(const std::string& s, int delayMs) {
    if (delayMs <= 0) {
        write(s);
        return;
    }
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len = 1;
        if ((c >> 5) == 0x6) len = 2;
        else if ((c >> 4) == 0xE) len = 3;
        else if ((c >> 3) == 0x1E) len = 4;
        if (i + len > s.size()) len = 1;
        std::fwrite(s.data() + i, 1, len, stdout);
        std::fflush(stdout);
        i += len;
        if (c != '\n') Sleep(static_cast<DWORD>(delayMs));
    }
}

// A 10-cell meter like "####......" using block glyphs.
inline std::string meter(int value, int cells = 10) {
    value = std::max(0, std::min(100, value));
    int filled = (value * cells + 50) / 100;
    std::string out;
    for (int i = 0; i < cells; ++i)
        out += (i < filled) ? "\xE2\x96\x88" : "\xE2\x96\x91";  // full / light block
    return out;
}

}  // namespace term
