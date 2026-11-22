// pdxos2.cpp - Paradox for OS/2 (Borland, 1990): Paradox ran under OS/2 as a character-mode
// program - in a full screen session, or in a window on the Presentation Manager desktop. This
// is the windowed way: the OS/2 2.x desktop with its icons, and a PM text (VIO) window holding the
// Paradox screen of the /paradox look, with the same tables, queries, forms, reports and scripts.
//
// VioWindow is the general part: any text-screen look inside a PM window. The window's maximize
// button switches between the 80 x 25 window and one filling the desktop (bigger characters when
// they fit); minimize minimizes RetroWrite; a double-click on the system menu closes.
#include <algorithm>
#include <cmath>
#include <memory>
#include "app.h"
#include "gem.h"
#include "pmui.h"
#include "screen.h"
#include "util.h"

Theme* makeParadoxTheme(App& a);   // apps/pdx/dos/paradox.cpp

namespace {

const uint32_t kVga[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                           0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};

class VioWindow : public Theme {
public:
    VioWindow(App& a, Theme* inner, const std::u32string& title, const wchar_t* name) : A(a), in(inner), title(title), nm(name) {
        maxed = A.opt("vio.max", 0) != 0;
    }
    const wchar_t* name() const override { return nm; }
    bool idle() const override { return in->idle(); }
    bool requestClose() override { return in->requestClose(); }
    void onActivate() override { in->onActivate(); }
    void onDiskChanged(int e) override { in->onDiskChanged(e); }

    void paint(Canvas& c) override {
        int W = c.w, H = c.h;
        c.fill(0, 0, W, H, PM_DESKTOP);
        drawIcons(c);
        // the window: 80 x 25 characters of 8 x 16 pixels, as big as fits
        int b = c.S(4), th = std::max(c.S(20), c.fontHeight(PMF_SYSTEM) + c.S(6));
        int left = c.S(110);   // room for the icons
        int availW = W - left - c.S(16) - 2 * b, availH = H - c.S(16) - 2 * b - th;
        cols = 80;
        rows = 25;
        int px = std::max(1, std::min(availW / (cols * 8), availH / (rows * 16)));
        if (!maxed) px = std::min(px, std::max(1, (int)std::lround(c.scale)));
        int cw = 8 * px, ch = 16 * px;
        if (maxed) {
            // a maximized text window gets more rows and columns (like MODE CO80,50)
            cols = std::max(80, std::min(200, availW / cw));
            rows = std::max(25, std::min(100, availH / ch));
        }
        int clientW = cols * cw, clientH = rows * ch;
        PmRect r;
        if (maxed) {
            r = {left, c.S(8), W - left - c.S(8), H - c.S(16)};
        } else {
            r.w = clientW + 2 * b;
            r.h = clientH + 2 * b + th;
            r.x = std::max(left, left + (W - left - r.w) / 2);
            r.y = std::max(c.S(8), (H - r.h) / 2);
        }
        frame = pmDrawFrame(c, r, title, true);
        c.fill(frame.client.x, frame.client.y, frame.client.w, frame.client.h, 0x000000);
        // the text screen, centred in the client area
        ox = frame.client.x + std::max(0, (frame.client.w - clientW) / 2);
        oy = frame.client.y + std::max(0, (frame.client.h - clientH) / 2);
        cellW = cw;
        cellH = ch;
        scr.resize(cols, rows);
        in->draw(scr);
        c.clip(frame.client.x, frame.client.y, frame.client.w, frame.client.h);
        for (int y = 0; y < rows; ++y) {
            // backgrounds in runs
            int x = 0;
            while (x < cols) {
                uint8_t bg = scr.c[(size_t)y * cols + x].at >> 4;
                int e = x;
                while (e < cols && (scr.c[(size_t)y * cols + e].at >> 4) == bg) ++e;
                c.fill(ox + x * cw, oy + y * ch, (e - x) * cw, ch, kVga[bg & 15]);
                x = e;
            }
            for (x = 0; x < cols; ++x) {
                const Cell& k = scr.c[(size_t)y * cols + x];
                uint32_t fg = kVga[k.at & 15];
                gem::glyph(c, ox + x * cw, oy + y * ch, k.ch, fg, px);
                if (k.fx & FX_UNDER) c.fill(ox + x * cw, oy + y * ch + 14 * px, cw, px, fg);
            }
        }
        if (scr.curOn && c.caretOn && scr.curX >= 0 && scr.curX < cols && scr.curY >= 0 && scr.curY < rows) {
            uint32_t fg = kVga[scr.c[(size_t)scr.curY * cols + scr.curX].at & 15];
            if (scr.curBlock) c.fill(ox + scr.curX * cw, oy + scr.curY * ch, cw, ch, fg);
            else c.fill(ox + scr.curX * cw, oy + scr.curY * ch + 13 * px, cw, 2 * px, fg);
        }
        c.unclip();
    }
    void onKey(const Key& k) override { in->onKey(k); }
    void onChar(char32_t ch) override { in->onChar(ch); }
    void onWheel(int lines) override { in->onWheel(lines); }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (frame.maxBtn.in(x, y)) {
                maxed = !maxed;
                A.setOpt("vio.max", maxed);
                return;
            }
            if (frame.minBtn.in(x, y)) {
                A.minimize();
                return;
            }
            if (frame.sysMenu.in(x, y)) {
                if (ev == ME_DBL && in->requestClose()) A.quit();
                return;
            }
            if (frame.title.in(x, y)) {
                if (ev == ME_DBL) {
                    maxed = !maxed;
                    A.setOpt("vio.max", maxed);
                }
                return;
            }
        }
        int cx = (x - ox) / std::max(1, cellW), cy = (y - oy) / std::max(1, cellH);
        if (x < ox || y < oy || cx >= cols || cy >= rows) return;
        in->onMouse(cx, cy, ev);
    }

private:
    App& A;
    std::unique_ptr<Theme> in;
    std::u32string title;
    const wchar_t* nm;
    Screen scr;
    PmFrame frame;
    bool maxed = false;
    int cols = 80, rows = 25;
    int ox = 0, oy = 0, cellW = 8, cellH = 16;

    // the desktop's icons, as OS/2 2.x set them out
    void drawIcons(Canvas& c) {
        static const char32_t* names[] = {U"OS/2 System", U"Information", U"Templates", U"Paradox OS/2", U"Drives"};
        int x = c.S(20), y = c.S(16);
        for (int i = 0; i < 5; ++i) {
            int s = c.S(32);
            int ix = x + c.S(14), iy = y;
            if (i == 4) {   // a drive
                c.fill(ix, iy + s / 4, s, s / 2, PM_PALEGRAY);
                c.frame(ix, iy + s / 4, s, s / 2, PM_BLACK);
                c.fill(ix + s - c.S(8), iy + s / 2 - c.S(1), c.S(4), c.S(3), 0x00C000);
            } else if (i == 3) {   // a table: a grid
                c.fill(ix, iy, s, s, PM_WHITE);
                c.frame(ix, iy, s, s, PM_BLACK);
                c.fill(ix, iy, s, s / 4, 0x000080);
                for (int g = 1; g < 4; ++g) c.fill(ix, iy + g * s / 4, s, 1, PM_GRAY);
                c.fill(ix + s / 3, iy, 1, s, PM_GRAY);
            } else {   // a folder
                c.fill(ix, iy + c.S(4), s / 2, c.S(4), 0xE8C060);
                c.fill(ix, iy + c.S(8), s, s - c.S(8), 0xE8C060);
                c.frame(ix, iy + c.S(8), s, s - c.S(8), PM_BLACK);
                if (i == 1) c.textCentered(ix, iy + c.S(12), s, U"i", PMF_SYSTEM_BOLD, 0x000080);
            }
            c.textCentered(x - c.S(10), iy + s + c.S(4), c.S(80), names[i], PMF_SMALL, PM_WHITE);
            y += c.S(72);
        }
    }
};

}  // namespace

Theme* makeParadoxOS2Theme(App& a) {
    return new VioWindow(a, makeParadoxTheme(a), U"Paradox OS/2", L"Paradox for OS/2");
}
