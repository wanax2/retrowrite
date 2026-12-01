// iconedit.cpp - the OS/2 Icon Editor (IBM, OS/2 2.x): the program in the System Setup folder that
// drew the desktop's icons a pixel at a time. The colour palette on the left - the sixteen
// colours plus "Screen" (transparent: the desktop shows through) and "Inverse screen" - the icon
// enlarged in the middle, and the icon at its real size on the right. Left button paints with the
// current colour; tools for lines, rectangles, filled rectangles and flood fill; Edit has undo,
// clear, flip and shift. Icons are saved as Windows .ICO files (32 x 32 or 16 x 16, sixteen
// colours, Screen kept as transparent) and as .BMP. Built from memory of the program, "after" it.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "fileio.h"
#include "pmui.h"
#include "util.h"

namespace {

const uint32_t kVga[16] = {0x000000, 0x000080, 0x008000, 0x008080, 0x800000, 0x800080, 0x808000, 0xC0C0C0,
                           0x808080, 0x0000FF, 0x00FF00, 0x00FFFF, 0xFF0000, 0xFF00FF, 0xFFFF00, 0xFFFFFF};
const char* kColorNames[18] = {"Black", "Dark blue", "Dark green", "Dark cyan", "Dark red", "Dark pink", "Brown", "Pale gray",
                               "Dark gray", "Blue", "Green", "Cyan", "Red", "Pink", "Yellow", "White", "Screen", "Inverse screen"};
const int SCREEN = 16, INVERSE = 17;

enum Tool { T_PENCIL, T_LINE, T_RECT, T_FRECT, T_FILL, T_COUNT };
const char32_t* kToolNames[T_COUNT] = {U"Pencil", U"Line", U"Rectangle", U"Filled rectangle", U"Fill"};

enum Cmd {
    C_NEW = 1, C_OPEN, C_SAVE, C_SAVEAS, C_SAVEBMP, C_EXIT,
    C_UNDO, C_CLEAR, C_FLIPH, C_FLIPV, C_SHL, C_SHR, C_SHU, C_SHD,
    C_TOOL0 = 50,
    C_SIZE32 = 70, C_SIZE16, C_GRID,
    C_KEYS = 90, C_ABOUT, C_LOOK,
};

struct Icon {
    int n = 32;
    std::vector<uint8_t> px = std::vector<uint8_t>(32 * 32, SCREEN);
    uint8_t& at(int x, int y) { return px[(size_t)y * n + x]; }
    uint8_t get(int x, int y) const { return x >= 0 && y >= 0 && x < n && y < n ? px[(size_t)y * n + x] : SCREEN; }
};

struct State {
    bool init = false;
    Icon ic, undo;
    bool hasUndo = false, dirty = false;
    std::wstring path;
    int color = 0, tool = T_PENCIL;
    bool grid = true;
};
State& ST() {
    static State s;
    return s;
}
std::wstring iconDir() {
    wchar_t buf[MAX_PATH];
    std::wstring d;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, 0, buf))) d = buf;
    else d = L"C:\\";
    return d;
}

// ---------------------------------------------------------------- files
void put16(std::string& s, int v) {
    s += (char)(v & 255);
    s += (char)((v >> 8) & 255);
}
void put32(std::string& s, uint32_t v) {
    for (int i = 0; i < 4; ++i) s += (char)((v >> (8 * i)) & 255);
}
// the 16-colour DIB of the icon: XOR bits (4 per pixel) and the AND mask (1 = the screen shows)
std::string dib(const Icon& ic, bool forIcon) {
    int n = ic.n, xorRow = ((n * 4 + 31) / 32) * 4, andRow = ((n + 31) / 32) * 4;
    std::string s;
    put32(s, 40);
    put32(s, n);
    put32(s, forIcon ? 2 * n : n);
    put16(s, 1);
    put16(s, 4);
    put32(s, 0);
    put32(s, (uint32_t)(xorRow * n + (forIcon ? andRow * n : 0)));
    put32(s, 0);
    put32(s, 0);
    put32(s, 16);
    put32(s, 0);
    for (uint32_t c : kVga) put32(s, c);  // the palette is stored blue, green, red: 0xRRGGBB written low byte first
    for (int y = n - 1; y >= 0; --y) {
        std::string row((size_t)xorRow, '\0');
        for (int x = 0; x < n; ++x) {
            uint8_t v = ic.get(x, y);
            int idx = v == SCREEN ? (forIcon ? 0 : 15) : v == INVERSE ? 15 : v;
            row[x / 2] |= (char)(x % 2 ? idx : idx << 4);
        }
        s += row;
    }
    if (forIcon)
        for (int y = n - 1; y >= 0; --y) {
            std::string row((size_t)andRow, '\0');
            for (int x = 0; x < n; ++x) {
                uint8_t v = ic.get(x, y);
                if (v == SCREEN || v == INVERSE) row[x / 8] |= (char)(0x80 >> (x % 8));
            }
            s += row;
        }
    return s;
}
std::string saveICO(const Icon& ic) {
    std::string body = dib(ic, true), s;
    put16(s, 0);
    put16(s, 1);
    put16(s, 1);
    s += (char)ic.n;
    s += (char)ic.n;
    s += (char)16;
    s += (char)0;
    put16(s, 1);
    put16(s, 4);
    put32(s, (uint32_t)body.size());
    put32(s, 22);
    return s + body;
}
std::string saveBMP(const Icon& ic) {
    std::string body = dib(ic, false), s = "BM";
    put32(s, (uint32_t)(14 + body.size()));
    put32(s, 0);
    put32(s, 14 + 40 + 64);
    return s + body;
}
int nearest(uint32_t rgb) {
    int best = 0;
    long bd = 1L << 30;
    for (int i = 0; i < 16; ++i) {
        long dr = (long)((rgb >> 16) & 255) - ((kVga[i] >> 16) & 255), dg = (long)((rgb >> 8) & 255) - ((kVga[i] >> 8) & 255),
             db = (long)(rgb & 255) - (kVga[i] & 255);
        long d = dr * dr + dg * dg + db * db;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}
uint32_t rd32(const std::string& d, size_t o) {
    return o + 4 <= d.size() ? (uint32_t)(uint8_t)d[o] | (uint32_t)(uint8_t)d[o + 1] << 8 | (uint32_t)(uint8_t)d[o + 2] << 16 |
                                   (uint32_t)(uint8_t)d[o + 3] << 24
                             : 0;
}
int rd16(const std::string& d, size_t o) { return o + 2 <= d.size() ? (uint8_t)d[o] | (uint8_t)d[o + 1] << 8 : 0; }
// a DIB at off (an icon's: height doubled, the AND mask after the colours); 1, 4, 8, 24 and 32 bits
bool readDib(const std::string& d, size_t off, bool icon, Icon& out, std::string& err) {
    int hs = (int)rd32(d, off), w = (int)rd32(d, off + 4), h = (int)rd32(d, off + 8), bpp = rd16(d, off + 14);
    if (icon) h /= 2;
    bool flip = h > 0;
    h = std::abs(h);
    if (hs < 40 || w != h || (w != 16 && w != 32)) {
        err = "only square 16 x 16 and 32 x 32 pictures";
        return false;
    }
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) {
        err = "unsupported colour depth";
        return false;
    }
    int used = (int)rd32(d, off + 32);
    int pal = bpp <= 8 ? (used ? used : 1 << bpp) : 0;
    size_t palOff = off + hs, bits = palOff + 4 * (size_t)pal;
    int row = ((w * bpp + 31) / 32) * 4, andRow = ((w + 31) / 32) * 4;
    size_t andOff = bits + (size_t)row * h;
    if (bits + (size_t)row * h > d.size()) {
        err = "the file is cut short";
        return false;
    }
    Icon ic;
    ic.n = w;
    ic.px.assign((size_t)w * w, SCREEN);
    for (int y = 0; y < h; ++y) {
        int sy = flip ? h - 1 - y : y;
        for (int x = 0; x < w; ++x) {
            size_t p = bits + (size_t)sy * row;
            uint32_t rgb = 0;
            bool transparent = false;
            if (bpp <= 8) {
                int idx = bpp == 8 ? (uint8_t)d[p + x] : bpp == 4 ? ((uint8_t)d[p + x / 2] >> (x % 2 ? 0 : 4)) & 15 : ((uint8_t)d[p + x / 8] >> (7 - x % 8)) & 1;
                uint32_t c = rd32(d, palOff + 4 * (size_t)idx);
                rgb = c & 0xFFFFFF;
            } else {
                size_t q = p + (size_t)x * (bpp / 8);
                rgb = (uint32_t)(uint8_t)d[q] | (uint32_t)(uint8_t)d[q + 1] << 8 | (uint32_t)(uint8_t)d[q + 2] << 16;
                if (bpp == 32) transparent = (uint8_t)d[q + 3] < 128;
            }
            if (icon && bpp != 32 && andOff + (size_t)sy * andRow + x / 8 < d.size())
                transparent = ((uint8_t)d[andOff + (size_t)sy * andRow + x / 8] >> (7 - x % 8)) & 1;
            // (stored blue, green, red, which read low byte first is 0xRRGGBB)
            ic.at(x, y) = transparent ? (icon && bpp != 32 && rgb ? INVERSE : SCREEN) : (uint8_t)nearest(rgb);
        }
    }
    out = ic;
    return true;
}
bool loadIcon(const std::string& d, Icon& out, std::string& err) {
    if (d.size() > 54 && d[0] == 'B' && d[1] == 'M') return readDib(d, 14, false, out, err);
    if (d.size() < 22 || rd16(d, 0) != 0 || rd16(d, 2) != 1 || rd16(d, 4) < 1) {
        err = "not an icon";
        return false;
    }
    // the 32 x 32 image if there is one, else the first
    int n = rd16(d, 4), pick = 0;
    for (int i = 0; i < n; ++i)
        if ((uint8_t)d[6 + 16 * i] == 32) pick = i;
    size_t off = rd32(d, 6 + 16 * pick + 12);
    if (off + 40 > d.size()) {
        err = "the file is cut short";
        return false;
    }
    if (d.compare(off, 4, "\x89PNG") == 0) {
        err = "PNG icons are not read here";
        return false;
    }
    return readDib(d, off, true, out, err);
}

// ---------------------------------------------------------------- the look
class IconEdit : public Theme {
public:
    explicit IconEdit(App& a) : A(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            sample();
        }
        buildMenus();
    }
    const wchar_t* name() const override { return L"OS/2 Icon Editor"; }
    bool idle() const override { return !dlg && !mb.isActive(); }
    bool requestClose() override {
        command(C_EXIT);
        return false;
    }

    void paint(Canvas& c) override {
        if (dlg && dlg->done) dlg.reset();
        c.fill(0, 0, c.w, c.h, PM_DESKTOP);
        std::u32string nm = S.path.empty() ? U"Untitled" : fromW(fileNameOf(S.path));
        frame = pmDrawFrame(c, {0, 0, c.w, c.h}, U"Icon Editor - " + nm + (S.dirty ? U" *" : U""));
        PmRect cl = frame.client;
        int mh = mb.height(c);
        bar = {cl.x, cl.y, cl.w, mh};
        PmRect body{cl.x, cl.y + mh, cl.w, cl.h - mh};
        c.fill(body.x, body.y, body.w, body.h, PM_PALEGRAY);
        int stH = c.fontHeight(PMF_SYSTEM) + c.S(8);
        PmRect status{body.x, body.y + body.h - stH, body.w, stH};
        int pad = c.S(10);
        // the palette: two columns of colour wells, Screen and Inverse screen under them
        int well = c.S(26);
        gap = c.S(4);
        palX = body.x + pad;
        palY = body.y + pad;
        wellS = well;
        for (int i = 0; i < 18; ++i) {
            int col = i < 16 ? i % 2 : i - 16, row = i < 16 ? i / 2 : 9;
            int x = palX + col * (well + gap), y = palY + row * (well + gap);
            drawWell(c, x, y, well, i);
            if (i == S.color) c.frame(x - c.S(3), y - c.S(3), well + c.S(6), well + c.S(6), PM_BLACK, c.S(2));
        }
        int textY = palY + 10 * (well + gap) + gap;
        c.text(palX, textY, U"Color:", PMF_SMALL, PM_BLACK);
        c.text(palX, textY + c.fontHeight(PMF_SMALL), U8(kColorNames[S.color]), PMF_SMALL, PM_BLACK);
        // the tools under it
        toolY = textY + 3 * c.fontHeight(PMF_SMALL);
        toolH = c.fontHeight(PMF_SYSTEM) + c.S(6);
        int tw = 2 * well + gap;
        toolW = tw;
        toolGap = c.S(2);
        for (int t = 0; t < T_COUNT; ++t) {
            int y = toolY + t * (toolH + toolGap);
            bool on = S.tool == t;
            c.fill(palX, y, tw, toolH, on ? PM_SELECTION : PM_PALEGRAY);
            c.bevel(palX, y, tw, toolH, !on, 1);
            static const char32_t* shortName[T_COUNT] = {U"Pencil", U"Line", U"Box", U"Filled box", U"Fill"};
            c.textCentered(palX, y + c.S(3), tw, shortName[t], PMF_SMALL, on ? PM_WHITE : PM_BLACK);
        }
        // the enlarged icon
        int areaX = palX + tw + 2 * pad, areaW = body.w - (areaX - body.x) - c.S(120), areaH = status.y - body.y - 2 * pad;
        int n = S.ic.n;
        cell = std::max(2, std::min(areaW, areaH) / n);
        gx = areaX;
        gy = body.y + pad;
        c.fill(gx - c.S(2), gy - c.S(2), n * cell + c.S(4), n * cell + c.S(4), PM_BLACK);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) drawPixel(c, gx + x * cell, gy + y * cell, cell, S.ic.get(x, y), x, y);
        if (S.grid && cell >= 6) {
            for (int i = 1; i < n; ++i) {
                c.fill(gx + i * cell, gy, 1, n * cell, 0x606060);
                c.fill(gx, gy + i * cell, n * cell, 1, 0x606060);
            }
        }
        // the rubber band of a line or rectangle being drawn
        if (dragging && S.tool != T_PENCIL && S.tool != T_FILL) {
            Icon prev = S.ic;
            shape(prev, x0, y0, x1, y1);
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    if (prev.get(x, y) != S.ic.get(x, y)) drawPixel(c, gx + x * cell, gy + y * cell, cell, prev.get(x, y), x, y);
        }
        // the icon at its real size (and twice that), on the desktop colour and on white
        int px0 = gx + n * cell + 2 * pad;
        int z = std::max(1, (int)(c.scale + 0.5));
        for (int k = 0; k < 2; ++k) {
            int sz = n * z * (k + 1);
            int bx = px0, by = gy + k * (sz / (k + 1) + c.S(20));
            for (int bg = 0; bg < 2; ++bg) {
                uint32_t back = bg ? PM_WHITE : PM_DESKTOP;
                int ox = bx + bg * (sz + c.S(8));
                c.fill(ox, by, sz, sz, back);
                int s1 = z * (k + 1);
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x) {
                        uint8_t v = S.ic.get(x, y);
                        if (v == SCREEN) continue;
                        uint32_t col = v == INVERSE ? (~back & 0xFFFFFF) : kVga[v];
                        c.fill(ox + x * s1, by + y * s1, s1, s1, col);
                    }
            }
        }
        // the status line
        c.fill(status.x, status.y, status.w, status.h, PM_PALEGRAY);
        c.bevel(status.x + c.S(4), status.y + c.S(3), status.w - c.S(8), status.h - c.S(6), false, 1);
        std::u32string st = U"Tool: " + std::u32string(kToolNames[S.tool]) + U"   Size: " + itou(n) + U" x " + itou(n);
        if (hx >= 0) st += U"   x " + itou(hx) + U"  y " + itou(hy);
        if (!msg.empty()) st = msg;
        c.text(status.x + c.S(10), status.y + (status.h - c.fontHeight(PMF_SYSTEM)) / 2, st, PMF_SYSTEM, PM_BLACK, status.w - c.S(20));
        mb.draw(c, bar);
        if (dlg) dlg->draw(c);
    }
    void onKey(const Key& k) override {
        msg.clear();
        if (dlg) {
            dlg->key(k);
            return;
        }
        if (int r = mb.key(k)) {
            if (r > 0) command(r);
            return;
        }
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            if (int r = mb.altLetter(k.vk); r > 0) command(r);
            return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'N': command(C_NEW); return;
                case 'O': command(C_OPEN); return;
                case 'S': command(C_SAVE); return;
                case 'Z': command(C_UNDO); return;
            }
            return;
        }
        switch (k.vk) {
            case VK_F1: command(C_KEYS); return;
            case VK_F3: command(C_EXIT); return;
            case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: {  // the keyboard cursor in the grid
                if (hx < 0) hx = hy = 0;
                hx = std::clamp(hx + (k.vk == VK_RIGHT) - (k.vk == VK_LEFT), 0, S.ic.n - 1);
                hy = std::clamp(hy + (k.vk == VK_DOWN) - (k.vk == VK_UP), 0, S.ic.n - 1);
                return;
            }
            case VK_SPACE:
                if (hx >= 0) {
                    snapshot();
                    if (S.tool == T_FILL) flood(hx, hy, (uint8_t)S.color);
                    else S.ic.at(hx, hy) = (uint8_t)S.color;
                    S.dirty = true;
                }
                return;
        }
        if (k.vk >= '0' && k.vk <= '9' && !k.shift) S.color = k.vk - '0';
    }
    void onChar(char32_t c) override {
        if (dlg) dlg->ch(c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (dlg) {
            dlg->mouse(x, y, ev);
            return;
        }
        if (int r = mb.mouse(x, y, ev)) {
            if (r > 0) command(r);
            return;
        }
        int n = S.ic.n;
        bool inGrid = x >= gx && y >= gy && x < gx + n * cell && y < gy + n * cell;
        int px = inGrid ? (x - gx) / cell : -1, py = inGrid ? (y - gy) / cell : -1;
        if (ev == ME_MOVE) {
            hx = px;
            hy = py;
            if (dragging && inGrid) {
                if (S.tool == T_PENCIL) {
                    S.ic.at(px, py) = paintColor;
                    S.dirty = true;
                } else {
                    x1 = px;
                    y1 = py;
                }
            }
            return;
        }
        if (ev == ME_DOWN || ev == ME_RDOWN || ev == ME_DBL) {
            if (int w = wellAt(x, y); w >= 0) {
                S.color = w;
                return;
            }
            if (int t = toolAt(x, y); t >= 0) {
                S.tool = t;
                return;
            }
            if (!inGrid) return;
            snapshot();
            paintColor = ev == ME_RDOWN ? (uint8_t)SCREEN : (uint8_t)S.color;
            if (S.tool == T_FILL) {
                flood(px, py, paintColor);
                S.dirty = true;
                return;
            }
            if (S.tool == T_PENCIL) {
                S.ic.at(px, py) = paintColor;
                S.dirty = true;
            }
            dragging = ev != ME_RDOWN || S.tool == T_PENCIL;
            x0 = x1 = px;
            y0 = y1 = py;
            return;
        }
        if (ev == ME_UP && dragging) {
            dragging = false;
            if (S.tool != T_PENCIL && S.tool != T_FILL) {
                shape(S.ic, x0, y0, x1, y1);
                S.dirty = true;
            }
        }
    }

private:
    App& A;
    State& S;
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg;
    PmFrame frame;
    PmRect bar;
    int palX = 0, palY = 0, wellS = 26, gap = 4, toolY = 0, toolH = 20, toolW = 56, toolGap = 2, gx = 0, gy = 0, cell = 10;
    int hx = -1, hy = -1;
    bool dragging = false;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint8_t paintColor = 0;
    std::u32string msg;
    Canvas* canvas = nullptr;

    static std::u32string U8(const char* s) { return fromUtf8(s); }
    void buildMenus() {
        PmMenuItem sep{U"", 0, U"", true};
        mb.menus = {
            {U"~File",
             {{U"~New", C_NEW, U"Ctrl+N"}, {U"~Open...", C_OPEN, U"Ctrl+O"}, {U"~Save", C_SAVE, U"Ctrl+S"}, {U"Save ~as...", C_SAVEAS},
              {U"Save as ~bitmap...", C_SAVEBMP}, sep, {U"E~xit", C_EXIT, U"F3"}}},
            {U"~Edit",
             {{U"~Undo", C_UNDO, U"Ctrl+Z"}, sep, {U"~Clear", C_CLEAR}, sep, {U"Flip ~horizontal", C_FLIPH}, {U"Flip ~vertical", C_FLIPV},
              sep, {U"Shift ~left", C_SHL}, {U"Shift ~right", C_SHR}, {U"Shift ~up", C_SHU}, {U"Shift ~down", C_SHD}}},
            {U"~Tools",
             {{U"~Pencil", C_TOOL0 + T_PENCIL}, {U"~Line", C_TOOL0 + T_LINE}, {U"~Rectangle", C_TOOL0 + T_RECT},
              {U"F~illed rectangle", C_TOOL0 + T_FRECT}, {U"~Fill", C_TOOL0 + T_FILL}}},
            {U"~Options",
             {{U"~32 x 32", C_SIZE32}, {U"~16 x 16", C_SIZE16}, sep, {U"~Grid", C_GRID}, sep,
              {U"RetroWrite ~looks...", C_LOOK, U"Ctrl+Shift+L"}}},
            {U"~Help", {{U"~Keys help", C_KEYS, U"F1"}, sep, {U"~Product information", C_ABOUT}}},
        };
        mb.onOpen = [this](int m) {
            for (auto& it : mb.menus[m].items) {
                if (it.id >= C_TOOL0 && it.id < C_TOOL0 + T_COUNT) it.checked = S.tool == it.id - C_TOOL0;
                if (it.id == C_SIZE32) it.checked = S.ic.n == 32;
                if (it.id == C_SIZE16) it.checked = S.ic.n == 16;
                if (it.id == C_GRID) it.checked = S.grid;
                if (it.id == C_UNDO) it.disabled = !S.hasUndo;
            }
        };
    }
    void drawWell(Canvas& c, int x, int y, int s, int i) {
        c.fill(x, y, s, s, PM_BLACK);
        if (i < 16) c.fill(x + 1, y + 1, s - 2, s - 2, kVga[i]);
        else {
            // Screen: the desktop's teal with an S; Inverse: half black, half white
            if (i == SCREEN) {
                c.fill(x + 1, y + 1, s - 2, s - 2, PM_DESKTOP);
                c.textCentered(x, y + (s - c.fontHeight(PMF_SMALL)) / 2, s, U"S", PMF_SMALL, PM_WHITE);
            } else {
                c.fill(x + 1, y + 1, s - 2, (s - 2) / 2, PM_WHITE);
                c.fill(x + 1, y + 1 + (s - 2) / 2, s - 2, s - 2 - (s - 2) / 2, PM_BLACK);
                c.textCentered(x, y + (s - c.fontHeight(PMF_SMALL)) / 2, s, U"I", PMF_SMALL, 0x808080);
            }
        }
    }
    void drawPixel(Canvas& c, int x, int y, int s, uint8_t v, int px, int py) {
        if (v < 16) {
            c.fill(x, y, s, s, kVga[v]);
            return;
        }
        // Screen: a light checker; Inverse screen: a dark one
        uint32_t a = v == SCREEN ? 0xE8E8E8 : 0x303030, b = v == SCREEN ? 0xC8C8C8 : 0x505050;
        c.fill(x, y, s, s, (px + py) % 2 ? a : b);
    }
    int wellAt(int x, int y) const {
        for (int i = 0; i < 18; ++i) {
            int col = i < 16 ? i % 2 : i - 16, row = i < 16 ? i / 2 : 9;
            int wx = palX + col * (wellS + gap), wy = palY + row * (wellS + gap);
            if (x >= wx && y >= wy && x < wx + wellS && y < wy + wellS) return i;
        }
        return -1;
    }
    int toolAt(int x, int y) const {
        if (x < palX || x >= palX + toolW || y < toolY) return -1;
        int t = (y - toolY) / (toolH + toolGap);
        return t < T_COUNT ? t : -1;
    }
    void snapshot() {
        S.undo = S.ic;
        S.hasUndo = true;
    }
    void shape(Icon& ic, int ax, int ay, int bx, int by) {
        uint8_t v = paintColor;
        if (S.tool == T_LINE) {
            int dx = std::abs(bx - ax), dy = -std::abs(by - ay), sx = ax < bx ? 1 : -1, sy = ay < by ? 1 : -1, err = dx + dy;
            for (;;) {
                if (ax >= 0 && ay >= 0 && ax < ic.n && ay < ic.n) ic.at(ax, ay) = v;
                if (ax == bx && ay == by) break;
                int e2 = 2 * err;
                if (e2 >= dy) {
                    err += dy;
                    ax += sx;
                }
                if (e2 <= dx) {
                    err += dx;
                    ay += sy;
                }
            }
            return;
        }
        int l = std::min(ax, bx), r = std::max(ax, bx), t = std::min(ay, by), b = std::max(ay, by);
        for (int y = t; y <= b; ++y)
            for (int x = l; x <= r; ++x)
                if (S.tool == T_FRECT || x == l || x == r || y == t || y == b) ic.at(x, y) = v;
    }
    void flood(int x, int y, uint8_t v) {
        uint8_t from = S.ic.get(x, y);
        if (from == v) return;
        std::vector<std::pair<int, int>> st{{x, y}};
        while (!st.empty()) {
            auto [cx, cy] = st.back();
            st.pop_back();
            if (cx < 0 || cy < 0 || cx >= S.ic.n || cy >= S.ic.n || S.ic.get(cx, cy) != from) continue;
            S.ic.at(cx, cy) = v;
            st.push_back({cx + 1, cy});
            st.push_back({cx - 1, cy});
            st.push_back({cx, cy + 1});
            st.push_back({cx, cy - 1});
        }
    }
    // a first icon: a folder
    void sample() {
        Icon& ic = S.ic;
        ic = Icon();
        for (int y = 8; y < 26; ++y)
            for (int x = 3; x < 29; ++x) ic.at(x, y) = (x == 3 || x == 28 || y == 8 || y == 25) ? 0 : 14;
        for (int y = 5; y < 9; ++y)
            for (int x = 3; x < 13; ++x) ic.at(x, y) = (x == 3 || x == 12 || y == 5) ? 0 : 14;
        for (int x = 4; x < 28; ++x) ic.at(x, 11) = 6;
    }
    void message(const std::u32string& t, const std::u32string& s) { dlg = pmMessageBox(t, s, {U"OK"}, nullptr); }
    void askSave(std::function<void()> then) {
        if (!S.dirty) {
            then();
            return;
        }
        dlg = pmMessageBox(U"Icon Editor", U"The icon has changed.\nSave it first?", {U"~Yes", U"~No", U"Cancel"}, [this, then](int b) {
            if (b == 0) {
                if (S.path.empty()) fileAsk(true, false, then);
                else if (saveTo(S.path, false)) then();
            } else if (b == 1) then();
        });
    }
    void fileAsk(bool save, bool bmp, std::function<void()> then = nullptr) {
        auto d = std::make_unique<PmDialog>();
        d->title = save ? (bmp ? U"Save as bitmap" : U"Save as") : U"Open";
        d->w = 420;
        d->h = 110;
        PmCtl l;
        l.r = {12, 12, 396, 16};
        l.text = save ? U"File name (.ICO):" : U"Icon or bitmap to open (.ICO .BMP):";
        if (bmp) l.text = U"File name (.BMP):";
        d->add(l);
        PmCtl e;
        e.kind = PmCtl::ENTRY;
        e.id = 1;
        e.r = {12, 32, 396, 22};
        std::wstring def = S.path.empty() ? iconDir() + L"\\ICON.ICO" : S.path;
        if (bmp) {
            size_t dot = def.rfind(L'.');
            def = (dot == std::wstring::npos ? def : def.substr(0, dot)) + L".BMP";
        }
        if (!save) def = S.path.empty() ? iconDir() + L"\\" : dirOf(S.path) + L"\\";
        e.text = fromW(def);
        e.cur = (int)e.text.size();
        d->add(e);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.r = {12, 66, 80, 28};
        ok.text = U"OK";
        ok.isDefault = true;
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.r.x = 102;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        d->add(ca);
        d->onCommand = [this, save, bmp, then](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            std::wstring p = toW(dd.byId(1)->text);
            if (p.empty()) return;
            if (save) {
                if (extOf(p).empty()) p += bmp ? L".BMP" : L".ICO";
                if (saveTo(p, bmp) && then) then();
            } else
                openPath(p);
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    bool saveTo(const std::wstring& p, bool bmp) {
        bool asBmp = bmp || extOf(p) == L".bmp";
        if (!writeFileBytes(p, asBmp ? saveBMP(S.ic) : saveICO(S.ic))) {
            message(U"Icon Editor", U"The file could not be written:\n" + fromW(p));
            return false;
        }
        if (!asBmp) {
            S.path = p;
            S.dirty = false;
        }
        msg = U"Saved " + fromW(fileNameOf(p));
        return true;
    }
    void openPath(const std::wstring& p) {
        std::string data, err;
        Icon ic;
        if (!readFileBytes(p, data) || !loadIcon(data, ic, err)) {
            message(U"Icon Editor", U"The icon could not be opened.\n" + fromUtf8(err.empty() ? std::string("The file could not be read.") : err));
            return;
        }
        S.ic = ic;
        S.path = extOf(p) == L".ico" ? p : L"";
        S.dirty = false;
        S.hasUndo = false;
    }
    void command(int id) {
        mb.close();
        switch (id) {
            case C_NEW:
                askSave([this] {
                    int n = S.ic.n;
                    S.ic = Icon();
                    S.ic.n = n;
                    S.ic.px.assign((size_t)n * n, SCREEN);
                    S.path.clear();
                    S.dirty = S.hasUndo = false;
                });
                return;
            case C_OPEN: askSave([this] { fileAsk(false, false); }); return;
            case C_SAVE:
                if (S.path.empty()) fileAsk(true, false);
                else saveTo(S.path, false);
                return;
            case C_SAVEAS: fileAsk(true, false); return;
            case C_SAVEBMP: fileAsk(true, true); return;
            case C_EXIT:
                askSave([this] { A.quit(); });
                return;
            case C_UNDO:
                if (S.hasUndo) std::swap(S.ic, S.undo);
                return;
            case C_CLEAR:
                snapshot();
                std::fill(S.ic.px.begin(), S.ic.px.end(), (uint8_t)SCREEN);
                S.dirty = true;
                return;
            case C_FLIPH: case C_FLIPV: case C_SHL: case C_SHR: case C_SHU: case C_SHD: {
                snapshot();
                Icon o = S.ic;
                int n = o.n;
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x) {
                        int sx = x, sy = y;
                        if (id == C_FLIPH) sx = n - 1 - x;
                        if (id == C_FLIPV) sy = n - 1 - y;
                        if (id == C_SHL) sx = (x + 1) % n;
                        if (id == C_SHR) sx = (x + n - 1) % n;
                        if (id == C_SHU) sy = (y + 1) % n;
                        if (id == C_SHD) sy = (y + n - 1) % n;
                        S.ic.at(x, y) = o.get(sx, sy);
                    }
                S.dirty = true;
                return;
            }
            case C_SIZE32: case C_SIZE16: {
                int n = id == C_SIZE32 ? 32 : 16;
                if (n == S.ic.n) return;
                snapshot();
                Icon o = S.ic;
                S.ic.n = n;
                S.ic.px.assign((size_t)n * n, SCREEN);
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x) S.ic.at(x, y) = o.get(x * o.n / n, y * o.n / n);
                S.dirty = true;
                return;
            }
            case C_GRID: S.grid = !S.grid; return;
            case C_LOOK: A.openLookPicker(); return;
            case C_KEYS:
                message(U"Icon Editor - Keys help",
                        U"Click a colour, then paint with the left button; the right button paints Screen.\n"
                        U"Tools: pencil, line, rectangle, filled rectangle, fill.\n"
                        U"Arrows move a cursor in the grid, Space paints there; 0-9 pick the first ten colours.\n"
                        U"Ctrl+N new   Ctrl+O open   Ctrl+S save   Ctrl+Z undo   F3 exit\n"
                        U"Screen lets the desktop show through; Inverse screen inverts it.");
                return;
            case C_ABOUT:
                message(U"Product information", U"Icon Editor look for RetroWrite\nModelled on the OS/2 2.x Icon Editor.\n"
                                                U"Icons are saved as Windows .ICO files.");
                return;
        }
        if (id >= C_TOOL0 && id < C_TOOL0 + T_COUNT) S.tool = id - C_TOOL0;
    }
};

}  // namespace

Theme* makeIconEditTheme(App& a) { return new IconEdit(a); }
