// console.h - tiny ANSI/UTF-8 terminal helper for Windows.
#pragma once

#include <algorithm>
#include <cctype>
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

// ---- palette (config.txt: theme=...) ----
struct Rgb {
    int r, g, b;
};

inline Rgb c_pink{255, 105, 180};
inline Rgb c_rose{255, 150, 175};
inline Rgb c_blood{200, 40, 70};
inline Rgb c_grey{140, 140, 150};
inline Rgb c_lavender{200, 170, 255};
inline Rgb c_mint{140, 230, 190};

inline void applyTheme(const std::string& theme) {
    std::string t;
    for (char ch : theme) t += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

    if (t == "violet" || t == "purple") {
        c_pink = {190, 120, 255};
        c_rose = {215, 160, 255};
        c_blood = {180, 60, 140};
        c_grey = {150, 145, 165};
        c_lavender = {160, 190, 255};
        c_mint = {180, 220, 255};
    } else if (t == "mint" || t == "green") {
        c_pink = {90, 205, 165};
        c_rose = {150, 230, 195};
        c_blood = {200, 80, 90};
        c_grey = {135, 150, 145};
        c_lavender = {140, 205, 220};
        c_mint = {120, 225, 190};
    } else if (t == "mono" || t == "gray" || t == "grey") {
        c_pink = {235, 235, 240};
        c_rose = {200, 200, 205};
        c_blood = {170, 90, 100};
        c_grey = {130, 130, 135};
        c_lavender = {215, 215, 220};
        c_mint = {245, 245, 250};
    } else if (t == "ocean" || t == "blue") {
        c_pink = {90, 180, 255};
        c_rose = {150, 210, 255};
        c_blood = {200, 80, 120};
        c_grey = {140, 150, 170};
        c_lavender = {130, 220, 230};
        c_mint = {140, 240, 220};
    } else {  // rose (default)
        c_pink = {255, 105, 180};
        c_rose = {255, 150, 175};
        c_blood = {200, 40, 70};
        c_grey = {140, 140, 150};
        c_lavender = {200, 170, 255};
        c_mint = {140, 230, 190};
    }
}

inline void pink() { fg(c_pink.r, c_pink.g, c_pink.b); }
inline void rose() { fg(c_rose.r, c_rose.g, c_rose.b); }
inline void blood() { fg(c_blood.r, c_blood.g, c_blood.b); }
inline void grey() { fg(c_grey.r, c_grey.g, c_grey.b); }
inline void lavender() { fg(c_lavender.r, c_lavender.g, c_lavender.b); }
inline void mint() { fg(c_mint.r, c_mint.g, c_mint.b); }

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
