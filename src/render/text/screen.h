// screen.h - text-mode character grid (80x25 and up), VGA attributes
#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

// VGA colours
enum : uint8_t {
    BLACK = 0, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LIGHTGRAY,
    DARKGRAY, LIGHTBLUE, LIGHTGREEN, LIGHTCYAN, LIGHTRED, LIGHTMAGENTA, YELLOW, WHITE
};
constexpr uint8_t AT(uint8_t fg, uint8_t bg) { return (uint8_t)((bg << 4) | fg); }

enum : uint8_t { FX_UNDER = 1, FX_STRIKE = 2, FX_WAVY = 4 };  // underline, strikeout, dotted underline (spelling)

struct Cell {
    char32_t ch = U' ';
    uint8_t at = AT(LIGHTGRAY, BLACK);
    uint8_t fx = 0;
};

class Screen {
public:
    int w = 80, h = 25;
    std::vector<Cell> c;
    int curX = 0, curY = 0;
    bool curOn = false, curBlock = false;

    Screen() { resize(80, 25); }

    void resize(int W, int H) {
        w = W;
        h = H;
        c.assign((size_t)w * h, Cell{});
    }
    Cell* at(int x, int y) { return (x < 0 || y < 0 || x >= w || y >= h) ? nullptr : &c[(size_t)y * w + x]; }
    void put(int x, int y, char32_t ch, uint8_t a, uint8_t fx = 0) {
        if (Cell* p = at(x, y)) { p->ch = ch; p->at = a; p->fx = fx; }
    }
    void attr(int x, int y, uint8_t a) {
        if (Cell* p = at(x, y)) p->at = a;
    }
    void fill(int x, int y, int ww, int hh, char32_t ch, uint8_t a) {
        for (int j = y; j < y + hh; ++j)
            for (int i = x; i < x + ww; ++i) put(i, j, ch, a);
    }
    void clear(uint8_t a, char32_t ch = U' ') { fill(0, 0, w, h, ch, a); }
    // returns columns written
    int text(int x, int y, const std::u32string& s, uint8_t a, int maxw = -1) {
        int n = 0;
        for (char32_t ch : s) {
            if (maxw >= 0 && n >= maxw) break;
            put(x + n, y, ch, a);
            ++n;
        }
        return n;
    }
    int text(int x, int y, const char* s, uint8_t a, int maxw = -1) {
        std::u32string u;
        while (*s) u += (char32_t)(unsigned char)*s++;
        return text(x, y, u, a, maxw);
    }
    // "~F~ile" style: chars between tildes use the hot attribute
    int hot(int x, int y, const char* s, uint8_t a, uint8_t hotA) {
        int n = 0;
        bool h = false;
        for (; *s; ++s) {
            if (*s == '~') { h = !h; continue; }
            put(x + n++, y, (char32_t)(unsigned char)*s, h ? hotA : a);
        }
        return n;
    }
    static int hotLen(const char* s) {
        int n = 0;
        for (; *s; ++s) if (*s != '~') ++n;
        return n;
    }
    void box(int x, int y, int ww, int hh, uint8_t a, bool dbl) {
        char32_t H = dbl ? 0x2550 : 0x2500, V = dbl ? 0x2551 : 0x2502;
        char32_t TL = dbl ? 0x2554 : 0x250C, TR = dbl ? 0x2557 : 0x2510;
        char32_t BL = dbl ? 0x255A : 0x2514, BR = dbl ? 0x255D : 0x2518;
        for (int i = x + 1; i < x + ww - 1; ++i) { put(i, y, H, a); put(i, y + hh - 1, H, a); }
        for (int j = y + 1; j < y + hh - 1; ++j) { put(x, j, V, a); put(x + ww - 1, j, V, a); }
        put(x, y, TL, a); put(x + ww - 1, y, TR, a);
        put(x, y + hh - 1, BL, a); put(x + ww - 1, y + hh - 1, BR, a);
    }
    // Turbo Vision drop shadow: 2 columns right, 1 row below
    void shadow(int x, int y, int ww, int hh) {
        for (int j = y + 1; j <= y + hh; ++j)
            for (int i = x + ww; i < x + ww + 2; ++i) attr(i, j, AT(DARKGRAY, BLACK));
        for (int i = x + 2; i < x + ww; ++i) attr(i, y + hh, AT(DARKGRAY, BLACK));
    }
};

// A message wider than its line: shown a part at a time, each part ending in a right arrow when
// more follows, the parts taking turns every three seconds (looks redraw at least that often).
inline std::u32string fitMsg(const std::u32string& m, int w) {
    if (w <= 4 || (int)m.size() <= w) return m;
    std::vector<std::u32string> parts;
    size_t i = 0;
    while (i < m.size()) {
        size_t room = (size_t)w - 2;
        if (m.size() - i <= (size_t)w) {
            parts.push_back(m.substr(i));
            break;
        }
        size_t cut = m.rfind(U' ', i + room);
        if (cut == std::u32string::npos || cut <= i) cut = i + room;
        parts.push_back(m.substr(i, cut - i) + U" \x2192");
        i = cut;
        while (i < m.size() && m[i] == U' ') ++i;
    }
    unsigned long long t = (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now().time_since_epoch()).count();
    return parts[(size_t)(t / 3000) % parts.size()];
}

// the quoted thread of an e-mail reply (read-only): the same colours, the text dimmed
inline uint8_t quoteDim(uint8_t at) {
    int bg = (at >> 4) & 7;
    int fg = bg == BLACK ? DARKGRAY : bg == BLUE ? LIGHTBLUE : DARKGRAY;
    if (fg == (at & 15)) fg = bg == BLACK ? LIGHTGRAY : (bg == BLUE ? CYAN : BLACK);
    return (uint8_t)((at & 0xF0) | fg);
}
