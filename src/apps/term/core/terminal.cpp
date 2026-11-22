// terminal.cpp - see terminal.h
#include "terminal.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace {
const uint16_t kCp437[256] = {
    0, 9786, 9787, 9829, 9830, 9827, 9824, 8226, 9688, 9675, 9689, 9794, 9792, 9834, 9835, 9788, 9658, 9668, 8597, 8252,
    182, 167, 9644, 8616, 8593, 8595, 8594, 8592, 8735, 8596, 9650, 9660, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43,
    44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72,
    73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101,
    102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124,
    125, 126, 8962, 199, 252, 233, 226, 228, 224, 229, 231, 234, 235, 232, 239, 238, 236, 196, 197, 201, 230, 198, 244,
    246, 242, 251, 249, 255, 214, 220, 162, 163, 165, 8359, 402, 225, 237, 243, 250, 241, 209, 170, 186, 191, 8976, 172,
    189, 188, 161, 171, 187, 9617, 9618, 9619, 9474, 9508, 9569, 9570, 9558, 9557, 9571, 9553, 9559, 9565, 9564, 9563,
    9488, 9492, 9524, 9516, 9500, 9472, 9532, 9566, 9567, 9562, 9556, 9577, 9574, 9568, 9552, 9580, 9575, 9576, 9572,
    9573, 9561, 9560, 9554, 9555, 9579, 9578, 9496, 9484, 9608, 9604, 9612, 9616, 9600, 945, 223, 915, 960, 931, 963,
    181, 964, 934, 920, 937, 948, 8734, 966, 949, 8745, 8801, 177, 8805, 8804, 8992, 8993, 247, 8776, 176, 8729, 183,
    8730, 8319, 178, 9632, 160};

const uint8_t kAnsiToVga[8] = {0, 4, 2, 6, 1, 5, 3, 7};

// DEC special graphics for 0x5F..0x7E (only glyphs the VGA font has)
const char32_t kDecLine[32] = {U' ', 0x2666, 0x2592, U'\t', U'\f', U'\r', U'\n', 0x00B0, 0x00B1, U'\n', U'\v',
                               0x2518, 0x2510, 0x250C, 0x2514, 0x253C, 0x2500, 0x2500, 0x2500, 0x2500, 0x2500,
                               0x251C, 0x2524, 0x2534, 0x252C, 0x2502, 0x2264, 0x2265, 0x03C0, U'=', 0x00A3, 0x00B7};

int uniToCp437(char32_t c) {
    if (c < 0x80) return (int)c;
    for (int i = 128; i < 256; ++i)
        if (kCp437[i] == c) return i;
    return -1;
}
}  // namespace

const char* emuName(int emu) {
    switch (emu) {
        case EM_ANSI: return "ANSI";
        case EM_VT100: return "VT100";
        case EM_VT102: return "VT102";
        case EM_AVATAR: return "AVATAR";
        case EM_TTY: return "TTY";
        default: return "?";
    }
}

int emuByName(const std::string& s0) {
    std::string s;
    for (char c : s0) s += (char)std::toupper((unsigned char)c);
    if (s == "ANSI" || s == "ANSI-BBS" || s == "BBS") return EM_ANSI;
    if (s == "VT100" || s == "VT-100") return EM_VT100;
    if (s == "VT102" || s == "VT-102" || s == "VT220") return EM_VT102;
    if (s == "AVATAR" || s == "AVT" || s == "AVT/0+") return EM_AVATAR;
    if (s == "TTY" || s == "DUMB") return EM_TTY;
    return -1;
}

uint8_t nearestVga(int r, int g, int b) {
    static const int pal[16][3] = {{0, 0, 0},       {0, 0, 170},     {0, 170, 0},     {0, 170, 170},
                                   {170, 0, 0},     {170, 0, 170},   {170, 85, 0},    {170, 170, 170},
                                   {85, 85, 85},    {85, 85, 255},   {85, 255, 85},   {85, 255, 255},
                                   {255, 85, 85},   {255, 85, 255},  {255, 255, 85},  {255, 255, 255}};
    int best = 0, bd = 1 << 30;
    for (int i = 0; i < 16; ++i) {
        int d = (r - pal[i][0]) * (r - pal[i][0]) + (g - pal[i][1]) * (g - pal[i][1]) + (b - pal[i][2]) * (b - pal[i][2]);
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return (uint8_t)best;
}

static uint8_t xterm256(int n) {
    if (n < 8) return kAnsiToVga[n];
    if (n < 16) return (uint8_t)(kAnsiToVga[n - 8] | 8);
    if (n < 232) {
        n -= 16;
        int r = n / 36, g = (n / 6) % 6, b = n % 6;
        auto v = [](int x) { return x ? 55 + x * 40 : 0; };
        return nearestVga(v(r), v(g), v(b));
    }
    int l = 8 + (n - 232) * 10;
    return nearestVga(l, l, l);
}

Terminal::Terminal() { resize(80, 24); }

void Terminal::resize(int c, int r) {
    c = std::clamp(c, 20, 255);
    r = std::clamp(r, 5, 200);
    std::vector<TCell> g((size_t)c * r);
    if (!grid.empty()) {
        // keep the bottom of the old screen
        int off = std::max(0, rows - r);
        for (int y = 0; y < std::min(rows, r); ++y)
            for (int x = 0; x < std::min(cols, c); ++x) g[(size_t)y * c + x] = grid[(size_t)(y + off) * cols + x];
        cy = std::max(0, cy - off);
    }
    grid.swap(g);
    cols = c;
    rows = r;
    cx = std::min(cx, cols - 1);
    cy = std::min(cy, rows - 1);
    top = 0;
    bot = rows - 1;
    tabs.assign(cols, false);
    for (int i = 8; i < cols; i += 8) tabs[i] = true;
    wrapPending = false;
    touch();
}

void Terminal::setEmu(int e) {
    emu = std::clamp(e, 0, EM_COUNT - 1);
    charset = (emu == EM_VT100 || emu == EM_VT102) ? CS_UTF8 : CS_CP437;
    st = S_GROUND;
    touch();
}

void Terminal::reset() {
    st = S_GROUND;
    fg = 7;
    bg = 0;
    bold = blink = reverse = under = conceal = false;
    originMode = insertMode = false;
    appCursor = appKeypad = false;
    g0Line = g1Line = shiftOut = false;
    top = 0;
    bot = rows - 1;
    cursorOn = true;
    lineWrap = true;
    tabs.assign(cols, false);
    for (int i = 8; i < cols; i += 8) tabs[i] = true;
    clear();
}

void Terminal::clear() {
    uint8_t a = attr();
    for (TCell& c : grid) {
        c.ch = U' ';
        c.at = (uint8_t)((a & 0xF0) | 0x07);
        c.fx = 0;
    }
    cx = cy = 0;
    wrapPending = false;
    touch();
}

uint8_t Terminal::attr() const {
    int f = fg | (bold ? 8 : 0), b = bg | (blink && iceColors ? 8 : 0);
    if (reverse) std::swap(f, b);
    if (conceal) f = b;
    return (uint8_t)(((b & 15) << 4) | (f & 15));
}

std::u32string Terminal::lineText(int y) const {
    std::u32string s;
    if (y < 0 || y >= rows) return s;
    for (int x = 0; x < cols; ++x) s += at(x, y).ch;
    while (!s.empty() && s.back() == U' ') s.pop_back();
    return s;
}

std::vector<int> Terminal::nums() const {
    std::vector<int> v;
    int cur = -1;
    for (char c : params) {
        if (c >= '0' && c <= '9') cur = (cur < 0 ? 0 : cur) * 10 + (c - '0');
        else if (c == ';' || c == ':') {
            v.push_back(cur);
            cur = -1;
        }
    }
    v.push_back(cur);
    return v;
}

void Terminal::gotoXY(int x, int y) {
    int t = originMode ? top : 0, b = originMode ? bot : rows - 1;
    cx = std::clamp(x, 0, cols - 1);
    cy = std::clamp(y + t, t, b);
    wrapPending = false;
}

void Terminal::scrollUp(int t, int b, int n) {
    n = std::min(n, b - t + 1);
    for (int i = 0; i < n; ++i) {
        if (t == 0 && keepBack) {
            back.emplace_back(grid.begin(), grid.begin() + cols);
            while (back.size() > maxBack) back.pop_front();
        }
        std::move(grid.begin() + (size_t)(t + 1) * cols, grid.begin() + (size_t)(b + 1) * cols, grid.begin() + (size_t)t * cols);
        eraseLine(b, 0, cols);
    }
    touch();
}

void Terminal::scrollDown(int t, int b, int n) {
    n = std::min(n, b - t + 1);
    for (int i = 0; i < n; ++i) {
        std::move_backward(grid.begin() + (size_t)t * cols, grid.begin() + (size_t)b * cols, grid.begin() + (size_t)(b + 1) * cols);
        eraseLine(t, 0, cols);
    }
    touch();
}

void Terminal::eraseLine(int y, int x0, int x1) {
    if (y < 0 || y >= rows) return;
    uint8_t a = (uint8_t)((attr() & 0xF0) | 0x07);
    if (reverse) a = 0x07;  // erasing uses the background only
    a = (uint8_t)((bg & 15) << 4 | 7);
    for (int x = std::max(0, x0); x < std::min(cols, x1); ++x) at(x, y) = TCell{U' ', a, 0};
}

void Terminal::lineFeed() {
    wrapPending = false;
    if (cy == bot) scrollUp(top, bot, 1);
    else if (cy < rows - 1) ++cy;
    if (onText) onText(U'\n');
}

void Terminal::put(char32_t c) {
    if (onText) onText(c);
    if (wrapPending) {
        wrapPending = false;
        if (lineWrap) {
            cx = 0;
            if (cy == bot) scrollUp(top, bot, 1);
            else if (cy < rows - 1) ++cy;
        }
    }
    if (insertMode) {
        for (int x = cols - 1; x > cx; --x) at(x, cy) = at(x - 1, cy);
    }
    TCell& cell = at(cx, cy);
    cell.ch = c;
    cell.at = attr();
    cell.fx = under ? 1 : 0;
    if (cx == cols - 1) wrapPending = true;
    else ++cx;
    touch();
}

void Terminal::control(unsigned char c) {
    switch (c) {
        case 7:
            if (onBell) onBell();
            break;
        case 8:
            if (cx > 0) --cx;
            wrapPending = false;
            break;
        case 9: {
            int x = cx + 1;
            while (x < cols - 1 && !tabs[x]) ++x;
            cx = std::min(x, cols - 1);
            wrapPending = false;
            break;
        }
        case 10:
        case 11:
            lineFeed();
            if (newlineMode && (emu == EM_VT100 || emu == EM_VT102)) cx = 0;
            break;
        case 12:
            if (emu == EM_VT100 || emu == EM_VT102) lineFeed();
            else {  // BBS: form feed clears the screen (Avatar: and resets the colour)
                if (emu == EM_AVATAR) {
                    fg = 3;
                    bg = 0;
                    bold = blink = reverse = under = false;
                }
                clear();
            }
            break;
        case 13:
            cx = 0;
            wrapPending = false;
            if (crImpliesLf) lineFeed();
            break;
        case 14: shiftOut = true; break;
        case 15: shiftOut = false; break;
        case 5:  // ENQ: answerback (none)
            break;
        default: break;
    }
    touch();
}

void Terminal::feed(const char* data, size_t n) {
    for (size_t i = 0; i < n; ++i) decode((unsigned char)data[i]);
}

void Terminal::decode(unsigned char b) {
    // states that take raw bytes
    switch (st) {
        case S_MUSIC:
            if (b == 0x0E || b == 0x1B || music_.size() > 1024) {  // ^N ends the string
                if (onMusic && music) onMusic(music_);
                music_.clear();
                st = S_GROUND;
                if (b == 0x1B) st = S_ESC;
            } else music_ += (char)b;
            return;
        case S_OSC:
            if (b == 7 || b == 0x9C) st = S_GROUND;
            else if (b == 0x1B) st = S_ESC;  // ESC \ ends it
            return;
        case S_DCS:
            if (b == 0x1B || b == 0x9C) st = b == 0x1B ? S_ESC : S_GROUND;
            return;
        case S_AVT:
            avtCmd = b;
            avtArgs.clear();
            switch (b) {
                case 1: avtNeed = 1; break;    // attribute
                case 8: avtNeed = 2; break;    // goto row col
                case 10: case 11: avtNeed = 5; break;  // scroll area: n t l b r
                case 12: avtNeed = 3; break;   // clear area: a rows cols
                case 13: avtNeed = 4; break;   // init area: a ch rows cols
                case 25: avtNeed = 1; break;   // repeat pattern: n, then n bytes, then count
                default: avtNeed = 0; break;
            }
            if (avtNeed == 0) {
                avatar(avtCmd, avtArgs);
                st = S_GROUND;
            } else st = S_AVTARGS;
            return;
        case S_AVTARGS:
            avtArgs += (char)b;
            if (avtCmd == 25 && avtArgs.size() == 1) avtNeed = 1 + (unsigned char)b + 1;
            if ((int)avtArgs.size() >= avtNeed) {
                avatar(avtCmd, avtArgs);
                st = S_GROUND;
            }
            return;
        case S_REP1:  // ^Y char count
            repCh = b;
            st = S_REP2;
            return;
        case S_REP2: {
            int k = b;
            st = S_GROUND;
            for (int i = 0; i < k; ++i) {
                if (repCh < 32) control((unsigned char)repCh);
                else put(charset == CS_CP437 ? (char32_t)kCp437[repCh & 0xFF] : (char32_t)repCh);
            }
            return;
        }
        default: break;
    }
    if (st == S_GROUND) {
        // text, with the charset
        if (charset == CS_UTF8) {
            if (u8left) {
                if ((b & 0xC0) == 0x80) {
                    u8 = (u8 << 6) | (b & 0x3F);
                    if (--u8left == 0) put((char32_t)u8);
                    return;
                }
                u8left = 0;  // broken sequence: fall through and treat as a new byte
            }
            if (b >= 0xC0 && b < 0xF8) {
                u8left = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1;
                u8 = b & (b >= 0xF0 ? 0x07 : b >= 0xE0 ? 0x0F : 0x1F);
                return;
            }
        }
        if (b == 0x1B) {
            st = S_ESC;
            return;
        }
        if (emu == EM_AVATAR && b == 0x16) {
            st = S_AVT;
            return;
        }
        if (emu == EM_AVATAR && b == 0x19) {
            st = S_REP1;
            return;
        }
        if (b < 32) {
            control(b);
            return;
        }
        if (b == 0x7F) return;
        char32_t c;
        if (charset == CS_CP437) c = kCp437[b];
        else c = b;  // Latin-1 or ASCII (UTF-8 multibyte handled above)
        if (charset == CS_UTF8 && b >= 0x80) c = 0xFFFD;
        bool line = shiftOut ? g1Line : g0Line;
        if (line && b >= 0x5F && b <= 0x7E) c = kDecLine[b - 0x5F];
        put(c);
        return;
    }
    if (st == S_ESC) {
        if (b == '[') {
            st = S_CSI;
            params.clear();
            csiPriv = 0;
            csiInter = 0;
            return;
        }
        if (b == ']' || b == 'P' || b == '_' || b == '^') {
            st = b == ']' ? S_OSC : S_DCS;
            return;
        }
        if (b == '(' || b == ')') {
            charsetSlot = (char)b;
            st = S_CHARSET;
            return;
        }
        if (b == '#') {
            st = S_HASH;
            return;
        }
        st = S_GROUND;
        escFinal(b);
        return;
    }
    if (st == S_CHARSET) {
        bool line = b == '0';
        if (charsetSlot == '(') g0Line = line;
        else g1Line = line;
        st = S_GROUND;
        return;
    }
    if (st == S_HASH) {
        st = S_GROUND;
        if (b == '8') {  // DECALN: fill with E
            for (TCell& c : grid) c = TCell{U'E', 0x07, 0};
            touch();
        }
        return;
    }
    if (st == S_CSI) {
        if (b >= '0' && b <= '9') params += (char)b;
        else if (b == ';' || b == ':') params += (char)b;
        else if (b == '?' || b == '>' || b == '=' || b == '<') csiPriv = (char)b;
        else if (b >= 0x20 && b <= 0x2F) csiInter = (char)b;
        else if (b >= 0x40 && b <= 0x7E) {
            st = S_GROUND;
            csi((char)b);
        } else if (b == 0x1B) st = S_ESC;
        else if (b < 32) control(b);  // controls inside a sequence act immediately
        else st = S_GROUND;
        return;
    }
}

void Terminal::escFinal(unsigned char c) {
    switch (c) {
        case '7':
            sx = cx; sy = cy; sfg = fg; sbg = bg; sbold = bold; sblink = blink; sreverse = reverse; sunder = under;
            break;
        case '8':
            cx = sx; cy = sy; fg = sfg; bg = sbg; bold = sbold; blink = sblink; reverse = sreverse; under = sunder;
            wrapPending = false;
            break;
        case 'D': lineFeed(); break;
        case 'E':
            cx = 0;
            lineFeed();
            break;
        case 'M':
            wrapPending = false;
            if (cy == top) scrollDown(top, bot, 1);
            else if (cy > 0) --cy;
            break;
        case 'H': tabs[cx] = true; break;
        case 'c':
            reset();
            break;
        case '=': appKeypad = true; break;
        case '>': appKeypad = false; break;
        default: break;
    }
    touch();
}

void Terminal::csi(char f) {
    std::vector<int> p = nums();
    auto P = [&](size_t i, int def) { return i < p.size() && p[i] > 0 ? p[i] : def; };
    auto P0 = [&](size_t i) { return i < p.size() && p[i] >= 0 ? p[i] : 0; };
    if (csiPriv == '?' && (f == 'h' || f == 'l')) {
        bool on = f == 'h';
        for (int m : p) {
            switch (m) {
                case 1: appCursor = on; break;
                case 6:
                    originMode = on;
                    gotoXY(0, 0);
                    break;
                case 7: lineWrap = on; break;
                case 25: cursorOn = on; break;
                default: break;
            }
        }
        touch();
        return;
    }
    if (csiPriv == '=' || csiPriv == '>' || csiInter) {  // SyncTERM / xterm extras: ignore
        if (f == 'c' && csiPriv == '>' && send) send("\x1b[>0;95;0c");
        return;
    }
    switch (f) {
        case 'A': cy = std::max(cy < top ? 0 : top, cy - P(0, 1)); wrapPending = false; break;
        case 'B': cy = std::min(cy > bot ? rows - 1 : bot, cy + P(0, 1)); wrapPending = false; break;
        case 'C': cx = std::min(cols - 1, cx + P(0, 1)); wrapPending = false; break;
        case 'D': cx = std::max(0, cx - P(0, 1)); wrapPending = false; break;
        case 'E': cx = 0; cy = std::min(bot, cy + P(0, 1)); wrapPending = false; break;
        case 'F': cx = 0; cy = std::max(top, cy - P(0, 1)); wrapPending = false; break;
        case 'G':
        case '`': cx = std::clamp(P(0, 1) - 1, 0, cols - 1); wrapPending = false; break;
        case 'd': gotoXY(cx, P(0, 1) - 1); break;
        case 'H':
        case 'f': gotoXY(P(1, 1) - 1, P(0, 1) - 1); break;
        case 'J': {
            int m = P0(0);
            if (m == 0) {
                eraseLine(cy, cx, cols);
                for (int y = cy + 1; y < rows; ++y) eraseLine(y, 0, cols);
            } else if (m == 1) {
                for (int y = 0; y < cy; ++y) eraseLine(y, 0, cols);
                eraseLine(cy, 0, cx + 1);
            } else {
                for (int y = 0; y < rows; ++y) eraseLine(y, 0, cols);
                if (emu == EM_ANSI || emu == EM_AVATAR) cx = cy = 0;  // ANSI.SYS homes the cursor
            }
            wrapPending = false;
            break;
        }
        case 'K': {
            int m = P0(0);
            if (m == 0) eraseLine(cy, cx, cols);
            else if (m == 1) eraseLine(cy, 0, cx + 1);
            else eraseLine(cy, 0, cols);
            break;
        }
        case 'L':
            if (cy >= top && cy <= bot) scrollDown(cy, bot, P(0, 1));
            break;
        case 'M':
            // ANSI music: ESC [ M (no parameters) starts an MML string in ANSI-BBS
            if (emu == EM_ANSI && params.empty() && music) {
                st = S_MUSIC;
                music_.clear();
                return;
            }
            if (cy >= top && cy <= bot) scrollUp(cy, bot, P(0, 1));
            break;
        case 'N':
            if (emu == EM_ANSI) {
                st = S_MUSIC;
                music_.clear();
                return;
            }
            break;
        case 'P': {
            int n = std::min(P(0, 1), cols - cx);
            for (int x = cx; x < cols; ++x) at(x, cy) = x + n < cols ? at(x + n, cy) : TCell{U' ', (uint8_t)((bg << 4) | 7), 0};
            break;
        }
        case '@': {
            int n = std::min(P(0, 1), cols - cx);
            for (int x = cols - 1; x >= cx; --x) at(x, cy) = x - n >= cx ? at(x - n, cy) : TCell{U' ', (uint8_t)((bg << 4) | 7), 0};
            break;
        }
        case 'X': eraseLine(cy, cx, cx + P(0, 1)); break;
        case 'S': scrollUp(top, bot, P(0, 1)); break;
        case 'T': scrollDown(top, bot, P(0, 1)); break;
        case 'r': {
            int t = P(0, 1) - 1, b = P(1, rows) - 1;
            if (t < b && b < rows) {
                top = t;
                bot = b;
            } else {
                top = 0;
                bot = rows - 1;
            }
            gotoXY(0, 0);
            break;
        }
        case 's':
            sx = cx;
            sy = cy;
            break;
        case 'u':
            cx = sx;
            cy = sy;
            wrapPending = false;
            break;
        case 'm': sgr(p); break;
        case 'n':
            if (!send) break;
            if (P0(0) == 5) send("\x1b[0n");
            else if (P0(0) == 6) {
                int y = cy + 1 - (originMode ? top : 0);
                send("\x1b[" + std::to_string(y) + ";" + std::to_string(cx + 1) + "R");
            }
            break;
        case 'c':
            if (send && P0(0) == 0) send(emu == EM_VT100 ? "\x1b[?1;2c" : emu == EM_VT102 ? "\x1b[?6c" : "\x1b[?1;0c");
            break;
        case 'g':
            if (P0(0) == 0) tabs[cx] = false;
            else if (P0(0) == 3) tabs.assign(cols, false);
            break;
        case 'h':
        case 'l':
            for (int m : p) {
                if (m == 4) insertMode = f == 'h';
                if (m == 20) newlineMode = f == 'h';
            }
            break;
        case 'b': break;  // REP: rare; ignored
        default: break;
    }
    touch();
}

void Terminal::sgr(const std::vector<int>& p) {
    for (size_t i = 0; i < p.size(); ++i) {
        int v = p[i] < 0 ? 0 : p[i];
        switch (v) {
            case 0:
                fg = 7; bg = 0;
                bold = blink = reverse = under = conceal = false;
                break;
            case 1: bold = true; break;
            case 2: bold = false; break;
            case 4: under = true; break;
            case 5: case 6: blink = true; break;
            case 7: reverse = true; break;
            case 8: conceal = true; break;
            case 21: case 22: bold = false; break;
            case 24: under = false; break;
            case 25: blink = false; break;
            case 27: reverse = false; break;
            case 28: conceal = false; break;
            case 39: fg = 7; break;
            case 49: bg = 0; break;
            case 38:
            case 48: {
                uint8_t c = 7;
                if (i + 1 < p.size() && p[i + 1] == 5 && i + 2 < p.size()) {
                    c = xterm256(std::max(0, p[i + 2]));
                    i += 2;
                } else if (i + 1 < p.size() && p[i + 1] == 2 && i + 4 < p.size()) {
                    c = nearestVga(std::max(0, p[i + 2]), std::max(0, p[i + 3]), std::max(0, p[i + 4]));
                    i += 4;
                } else break;
                if (v == 38) {
                    fg = c & 7;
                    bold = (c & 8) != 0;
                } else bg = c & 7;
                break;
            }
            default:
                if (v >= 30 && v <= 37) fg = kAnsiToVga[v - 30];
                else if (v >= 40 && v <= 47) bg = kAnsiToVga[v - 40];
                else if (v >= 90 && v <= 97) {
                    fg = kAnsiToVga[v - 90];
                    bold = true;
                } else if (v >= 100 && v <= 107) bg = kAnsiToVga[v - 100];
                break;
        }
    }
}

void Terminal::avatar(int cmd, const std::string& a) {
    auto u = [&](size_t i) { return i < a.size() ? (unsigned char)a[i] : 0; };
    switch (cmd) {
        case 1: {  // set attribute (VGA attribute byte)
            int at = u(0);
            fg = at & 7;
            bold = (at & 8) != 0;
            bg = (at >> 4) & 7;
            blink = (at & 0x80) != 0;
            reverse = under = conceal = false;
            break;
        }
        case 2: blink = true; break;
        case 3: if (cy > 0) --cy; break;
        case 4: if (cy < rows - 1) ++cy; break;
        case 5: if (cx > 0) --cx; break;
        case 6: if (cx < cols - 1) ++cx; break;
        case 7: eraseLine(cy, cx, cols); break;
        case 8: gotoXY(u(1) - 1, u(0) - 1); break;
        case 9: insertMode = true; break;
        case 10:
        case 11: {  // scroll area n lines: top left bottom right (1-based)
            int n = u(0), t = std::max(1, (int)u(1)) - 1, l = std::max(1, (int)u(2)) - 1, b = std::min((int)u(3), rows) - 1,
                r = std::min((int)u(4), cols) - 1;
            for (int k = 0; k < n; ++k) {
                if (cmd == 10)
                    for (int y = t; y < b; ++y)
                        for (int x = l; x <= r; ++x) at(x, y) = at(x, y + 1);
                else
                    for (int y = b; y > t; --y)
                        for (int x = l; x <= r; ++x) at(x, y) = at(x, y - 1);
                int y = cmd == 10 ? b : t;
                for (int x = l; x <= r; ++x) at(x, y) = TCell{U' ', attr(), 0};
            }
            break;
        }
        case 12:
        case 13: {  // clear / init area from the cursor: attribute, [char], rows, cols
            int at0 = u(0);
            char32_t ch = cmd == 13 ? (charset == CS_CP437 ? (char32_t)kCp437[u(1)] : (char32_t)u(1)) : U' ';
            int nr = cmd == 13 ? u(2) : u(1), nc = cmd == 13 ? u(3) : u(2);
            fg = at0 & 7;
            bold = (at0 & 8) != 0;
            bg = (at0 >> 4) & 7;
            for (int y = cy; y < std::min(rows, cy + nr + 1); ++y)
                for (int x = cx; x < std::min(cols, cx + nc + 1); ++x) at(x, y) = TCell{ch, attr(), 0};
            break;
        }
        case 14:  // delete character
            for (int x = cx; x < cols - 1; ++x) at(x, cy) = at(x + 1, cy);
            at(cols - 1, cy) = TCell{U' ', attr(), 0};
            break;
        case 25: {  // repeat pattern: n, n bytes, count
            int n = u(0);
            std::string pat = a.substr(1, n);
            int times = u(1 + n);
            for (int k = 0; k < times; ++k) feed(pat);
            break;
        }
        default: break;
    }
    insertMode = cmd == 9 ? true : (cmd == 1 || cmd == 7 || cmd == 8 ? false : insertMode);
    wrapPending = false;
    touch();
}

std::string Terminal::charBytes(char32_t c) const {
    std::string s;
    if (c < 0x80) {
        s += (char)c;
        return s;
    }
    if (charset == CS_UTF8) {
        if (c < 0x800) {
            s += (char)(0xC0 | (c >> 6));
            s += (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            s += (char)(0xE0 | (c >> 12));
            s += (char)(0x80 | ((c >> 6) & 0x3F));
            s += (char)(0x80 | (c & 0x3F));
        } else {
            s += (char)(0xF0 | (c >> 18));
            s += (char)(0x80 | ((c >> 12) & 0x3F));
            s += (char)(0x80 | ((c >> 6) & 0x3F));
            s += (char)(0x80 | (c & 0x3F));
        }
        return s;
    }
    if (charset == CS_CP437) {
        int b = uniToCp437(c);
        if (b >= 0) s += (char)b;
        return s;
    }
    if (c < 0x100) s += (char)c;
    return s;
}

std::string Terminal::keyBytes(int vk, bool shift, bool ctrl, bool alt) const {
    const bool vt = emu == EM_VT100 || emu == EM_VT102;
    const char* cur = appCursor ? "\x1bO" : "\x1b[";
    auto arrow = [&](char c) { return std::string(cur) + c; };
    if (emu == EM_TTY) {
        switch (vk) {
            case 0x0D: return newlineMode ? "\r\n" : "\r";
            case 0x08: return backspaceDel ? "\x7f" : "\b";
            case 0x09: return "\t";
            case 0x1B: return "\x1b";
            default: return "";
        }
    }
    switch (vk) {
        case 0x26: return arrow('A');  // up
        case 0x28: return arrow('B');
        case 0x27: return arrow('C');
        case 0x25: return arrow('D');
        case 0x24: return vt ? "\x1b[1~" : "\x1b[H";   // Home
        case 0x23: return vt ? "\x1b[4~" : "\x1b[K";   // End (SyncTERM / BBS convention)
        case 0x21: return vt ? "\x1b[5~" : "\x1b[V";   // PgUp (local QModem keys take these first)
        case 0x22: return vt ? "\x1b[6~" : "\x1b[U";
        case 0x2D: return vt ? "\x1b[2~" : "\x1b[@";   // Ins
        case 0x2E: return vt ? "\x1b[3~" : "\x7f";     // Del
        case 0x0D: return newlineMode ? "\r\n" : "\r";
        case 0x08: return backspaceDel ? "\x7f" : "\b";
        case 0x09: return shift ? "\x1b[Z" : "\t";
        case 0x1B: return "\x1b";
        default: break;
    }
    if (vk >= 0x70 && vk <= 0x7B) {  // F1..F12
        int f = vk - 0x70 + 1;
        static const char* pf[4] = {"\x1bOP", "\x1bOQ", "\x1bOR", "\x1bOS"};
        if (f <= 4) return pf[f - 1];
        static const int codes[] = {15, 17, 18, 19, 20, 21, 23, 24};
        return "\x1b[" + std::to_string(codes[f - 5]) + "~";
    }
    (void)ctrl;
    (void)alt;
    return "";
}
