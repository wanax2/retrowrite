// win31.cpp - Windows 3.1 (1992): the Program Manager and File Manager on the Windows desktop
// (pmdesk.h, drawn in pmui's Windows 3.1 style: white menus, black sizing borders, navy title bars).
//
//  Program Manager   group windows (Main, Accessories, DOS Applications) holding program icons;
//                    StartUp waits minimized at the bottom. Double-click (or Enter) starts one:
//                    Notepad and Write are RetroWrite's Windows 3.1 looks, the DOS programs are its
//                    DOS looks, Control Panel is RetroWrite's settings, Windows Setup its look
//                    picker, Print Manager the Retro Printer, MS-DOS Prompt a real command prompt.
//  File Manager      the drive bar, the directory tree and the file list of the real disks; Enter
//                    on a text file opens it in Notepad, a .WRI / .DOC / .RTF in Write, anything
//                    else with its Windows program. Ctrl+letter changes drive, as it did.
//  Clock             analog or digital.
// Built from memory of the programs, "after" Windows 3.1; not affiliated with Microsoft.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "looks.h"
#include "pmdesk.h"
#include "pmui.h"
#include "util.h"
#include "winfs.h"

void openRetroPrinter();  // shell/retroprint.cpp

namespace {

const uint32_t TEAL = 0x008080, NAVY = 0x000080, YELLOW = 0xFFFF00, DKYELLOW = 0x808000, CYAN = 0x00FFFF, LTGRAY = 0xC0C0C0,
               DKGRAY = 0x808080, RED = 0xFF0000, GREEN = 0x008000, BLUE = 0x0000FF;

enum Ic {
    I_GROUP = 1, I_FILEMAN, I_CONTROL, I_PRINTMAN, I_SETUP, I_DOSPROMPT, I_NOTEPAD, I_WRITE, I_CLOCK, I_DOSAPP, I_PROGMAN,
    I_LOOKS, I_HELP,
};

// ---------------------------------------------------------------- 32x32 icons, drawn
void drawIcon(Canvas& c, int ic, int x, int y, int size) {
    double u = size / 32.0;
    auto R = [&](double a, double b, double w, double h, uint32_t col) {
        c.fill(x + (int)(a * u), y + (int)(b * u), std::max(1, (int)std::lround(w * u)), std::max(1, (int)std::lround(h * u)), col);
    };
    auto F = [&](double a, double b, double w, double h, uint32_t col) {  // 1-pixel outline
        int X = x + (int)(a * u), Y = y + (int)(b * u), W = std::max(2, (int)std::lround(w * u)), H = std::max(2, (int)std::lround(h * u));
        c.frame(X, Y, W, H, col);
    };
    auto L = [&](double a, double b, double a2, double b2, uint32_t col) {
        c.line(x + (int)(a * u), y + (int)(b * u), x + (int)(a2 * u), y + (int)(b2 * u), col);
    };
    auto window = [&](double a, double b, double w, double h, uint32_t bar) {
        R(a, b, w, h, PM_WHITE);
        F(a, b, w, h, PM_BLACK);
        R(a + 1, b + 1, w - 2, 4, bar);
        L(a, b + 5, a + w - 1, b + 5, PM_BLACK);
    };
    switch (ic) {
        case I_GROUP:
        case I_PROGMAN:
            window(2, 4, 28, 24, NAVY);
            R(6, 12, 6, 5, ic == I_PROGMAN ? RED : DKYELLOW);
            R(14, 12, 6, 5, GREEN);
            R(22, 12, 5, 5, BLUE);
            R(6, 20, 6, 5, TEAL);
            R(14, 20, 6, 5, DKGRAY);
            break;
        case I_FILEMAN:
            R(5, 4, 22, 26, LTGRAY);
            F(5, 4, 22, 26, PM_BLACK);
            for (int d = 0; d < 3; ++d) {
                F(8, 7 + d * 8, 16, 6, PM_BLACK);
                R(14, 9 + d * 8, 4, 2, PM_BLACK);
            }
            R(11, 1, 14, 6, YELLOW);
            F(11, 1, 14, 6, PM_BLACK);
            break;
        case I_CONTROL:
            R(3, 3, 22, 18, LTGRAY);
            F(3, 3, 22, 18, PM_BLACK);
            R(6, 6, 16, 12, TEAL);
            R(10, 21, 8, 3, DKGRAY);
            R(6, 24, 16, 3, LTGRAY);
            F(6, 24, 16, 3, PM_BLACK);
            R(24, 16, 6, 9, PM_WHITE);  // the mouse
            F(24, 16, 6, 9, PM_BLACK);
            L(27, 16, 27, 12, PM_BLACK);
            break;
        case I_PRINTMAN:
            R(9, 2, 14, 12, PM_WHITE);
            F(9, 2, 14, 12, PM_BLACK);
            for (int i = 0; i < 3; ++i) L(11, 5 + i * 3, 21, 5 + i * 3, DKGRAY);
            R(3, 12, 26, 12, LTGRAY);
            F(3, 12, 26, 12, PM_BLACK);
            R(6, 24, 20, 4, DKGRAY);
            R(23, 15, 3, 2, GREEN);
            break;
        case I_SETUP:
            R(4, 3, 24, 19, LTGRAY);
            F(4, 3, 24, 19, PM_BLACK);
            R(7, 6, 18, 13, NAVY);
            R(10, 9, 5, 4, RED);
            R(16, 9, 5, 4, GREEN);
            R(10, 14, 5, 4, BLUE);
            R(16, 14, 5, 4, YELLOW);
            R(8, 24, 16, 5, LTGRAY);
            F(8, 24, 16, 5, PM_BLACK);
            break;
        case I_DOSPROMPT:
            R(2, 5, 28, 22, PM_BLACK);
            F(2, 5, 28, 22, DKGRAY);
            c.text(x + (int)(4 * u), y + (int)(9 * u), U"C:\\>", PMF_SMALL, LTGRAY);
            R(20, 21, 4, 2, LTGRAY);
            break;
        case I_NOTEPAD:
            R(6, 4, 20, 26, PM_WHITE);
            F(6, 4, 20, 26, PM_BLACK);
            R(6, 4, 20, 4, CYAN);
            for (int i = 0; i < 5; ++i) R(8 + i * 4, 2, 2, 4, PM_BLACK);
            for (int i = 0; i < 5; ++i) L(9, 12 + i * 4, 23, 12 + i * 4, BLUE);
            break;
        case I_WRITE:
            R(4, 4, 20, 26, PM_WHITE);
            F(4, 4, 20, 26, PM_BLACK);
            c.text(x + (int)(7 * u), y + (int)(7 * u), U"A", PMF_SYSTEM_BOLD, PM_BLACK);
            for (int i = 0; i < 3; ++i) L(7, 19 + i * 3, 20, 19 + i * 3, DKGRAY);
            for (int i = 0; i < 4; ++i) L(18 + i, 26 - i, 30 + i - 2, 4 + i, i < 2 ? NAVY : BLUE);  // the pen
            R(17, 25, 3, 3, PM_BLACK);
            break;
        case I_CLOCK: {
            int cx = x + (int)(16 * u), cy = y + (int)(16 * u), r = (int)(13 * u);
            for (int dy = -r; dy <= r; ++dy) {
                int dx = (int)std::sqrt((double)r * r - dy * dy);
                c.fill(cx - dx, cy + dy, 2 * dx + 1, 1, PM_WHITE);
                c.fill(cx - dx, cy + dy, 1, 1, PM_BLACK);
                c.fill(cx + dx, cy + dy, 1, 1, PM_BLACK);
            }
            c.fill(cx - (int)std::sqrt(r * r * 0.1), cy - r, 2 * (int)std::sqrt(r * r * 0.1) + 1, 1, PM_BLACK);
            c.fill(cx - (int)std::sqrt(r * r * 0.1), cy + r, 2 * (int)std::sqrt(r * r * 0.1) + 1, 1, PM_BLACK);
            for (int i = 0; i < 12; ++i) {
                double a = i * 3.14159265 / 6;
                c.fill(cx + (int)(std::sin(a) * r * 0.82), cy - (int)(std::cos(a) * r * 0.82), std::max(1, (int)u), std::max(1, (int)u), TEAL);
            }
            c.line(cx, cy, cx, cy - (int)(r * 0.7), PM_BLACK);
            c.line(cx, cy, cx + (int)(r * 0.5), cy, PM_BLACK);
            break;
        }
        case I_DOSAPP:
            window(2, 4, 28, 24, NAVY);
            c.text(x + (int)(6 * u), y + (int)(13 * u), U"DOS", PMF_SMALL, PM_BLACK);
            break;
        case I_LOOKS:
            R(3, 3, 12, 12, RED);
            R(17, 3, 12, 12, GREEN);
            R(3, 17, 12, 12, BLUE);
            R(17, 17, 12, 12, YELLOW);
            for (double a : {3.0, 17.0})
                for (double b : {3.0, 17.0}) F(a, b, 12, 12, PM_BLACK);
            break;
        case I_HELP:
            R(5, 3, 22, 26, YELLOW);
            F(5, 3, 22, 26, PM_BLACK);
            c.text(x + (int)(12 * u), y + (int)(8 * u), U"?", PMF_SYSTEM_BOLD, NAVY);
            break;
        default: break;
    }
}

// small (16 x 16) File Manager glyphs
enum Sm { S_FOLDER, S_OPENFOLDER, S_FILE, S_EXE, S_DOC, S_DRIVE, S_CDROM };
void drawSmall(Canvas& c, int k, int x, int y, int sz) {
    double u = sz / 16.0;
    auto R = [&](double a, double b, double w, double h, uint32_t col) {
        c.fill(x + (int)(a * u), y + (int)(b * u), std::max(1, (int)std::lround(w * u)), std::max(1, (int)std::lround(h * u)), col);
    };
    auto F = [&](double a, double b, double w, double h, uint32_t col) {
        c.frame(x + (int)(a * u), y + (int)(b * u), std::max(2, (int)std::lround(w * u)), std::max(2, (int)std::lround(h * u)), col);
    };
    switch (k) {
        case S_FOLDER:
        case S_OPENFOLDER:
            R(1, 4, 6, 2, k == S_OPENFOLDER ? PM_WHITE : YELLOW);
            R(1, 5, 14, 9, k == S_OPENFOLDER ? PM_WHITE : YELLOW);
            F(1, 5, 14, 9, PM_BLACK);
            if (k == S_OPENFOLDER) {
                R(3, 8, 13, 6, YELLOW);
                F(3, 8, 13, 6, PM_BLACK);
            }
            break;
        case S_FILE:
        case S_DOC:
            R(3, 1, 10, 14, PM_WHITE);
            F(3, 1, 10, 14, PM_BLACK);
            if (k == S_DOC)
                for (int i = 0; i < 4; ++i) R(5, 4 + i * 3, 6, 1, PM_BLACK);
            break;
        case S_EXE:
            R(1, 3, 14, 11, PM_WHITE);
            F(1, 3, 14, 11, PM_BLACK);
            R(2, 4, 12, 2, NAVY);
            break;
        case S_DRIVE:
        case S_CDROM:
            R(1, 6, 14, 6, LTGRAY);
            F(1, 6, 14, 6, PM_BLACK);
            R(10, 9, 3, 1, k == S_CDROM ? RED : GREEN);
            break;
    }
}

// ---------------------------------------------------------------- the shared context
struct Ctx {
    App& A;
    PmDesk& desk;
    std::function<void(int look)> look;          // switch to another RetroWrite look
    std::function<void(const std::string&)> open;  // open one of this look's windows
};

std::unique_ptr<PmDialog> msgBox(const std::u32string& t, const std::u32string& s) { return pmMessageBox(t, s, {U"OK"}, nullptr); }

PmMenuItem mi(const char32_t* l, int id, const char32_t* acc = U"") {
    PmMenuItem m;
    m.label = l;
    m.id = id;
    m.accel = acc;
    return m;
}
PmMenuItem sepItem() {
    PmMenuItem m;
    m.sep = true;
    return m;
}

// ---------------------------------------------------------------- Program Manager
struct Item {
    std::u32string label;
    int icon;
    std::function<void()> run;
};
struct Group {
    std::u32string title;
    std::vector<Item> items;
    PmRect r;              // scale 1, from the client corner (w == 0: not placed yet)
    bool minimized = false, maximized = false;
    int sel = 0;
};

enum PmCmd {
    P_OPEN = 1, P_RUN, P_EXIT, P_AUTO, P_MINUSE, P_CASCADE, P_TILE, P_ARRANGE, P_HELP, P_ABOUT, P_LOOKS, P_GROUP0 = 100,
};

class ProgMan : public PmWin {
public:
    explicit ProgMan(Ctx& x) : X(x) {
        title = U"Program Manager";
        icon = I_PROGMAN;
        kind = "progman";
        minW = 260;
        minH = 200;
        autoArrange = X.A.opt("w31.autoarrange", 1) != 0;
        minOnUse = X.A.opt("w31.minonuse", 0) != 0;
        auto L = [this](int id) { return [this, id] { X.look(id); }; };
        groups.push_back({U"Main",
                          {{U"File Manager", I_FILEMAN, [this] { X.open("winfile"); }},
                           {U"Control Panel", I_CONTROL, [this] { X.A.openSettings(); }},
                           {U"Print Manager", I_PRINTMAN, [] { openRetroPrinter(); }},
                           {U"MS-DOS Prompt", I_DOSPROMPT, [this] { X.A.runCommand(L"ver"); }},
                           {U"Windows Setup", I_SETUP, [this] { X.A.openLookPicker(); }},
                           {U"Help", I_HELP, [this] { X.A.openHelp(); }}}});
        groups.push_back({U"Accessories",
                          {{U"Write", I_WRITE, L(TH_WRITE31)},
                           {U"Notepad", I_NOTEPAD, L(TH_NOTEPAD)},
                           {U"Clock", I_CLOCK, [this] { X.open("clock"); }}}});
        groups.push_back({U"DOS Applications",
                          {{U"WordPerfect 5.1", I_DOSAPP, L(TH_WP51)},
                           {U"Lotus 1-2-3", I_DOSAPP, L(TH_LOTUS)},
                           {U"dBASE IV", I_DOSAPP, L(TH_DBASE4)},
                           {U"MS-DOS Editor", I_DOSAPP, L(TH_DOSEDIT)},
                           {U"QBasic", I_DOSAPP, L(TH_QBASIC)},
                           {U"Norton Commander", I_DOSAPP, L(TH_NORTON)},
                           {U"PROCOMM PLUS", I_DOSAPP, L(TH_PCPLUS)},
                           {U"XTree Gold", I_DOSAPP, L(TH_XTREE)}}});
        groups.push_back({U"StartUp", {}});
        groups.back().minimized = true;
        order = {3, 2, 1, 0};  // back to front: Main is active
        buildMenus();
    }

    void paint(Canvas& c, PmRect cl, bool active) override {
        client = cl;
        S1 = c.scale;
        cw1 = (int)(cl.w / c.scale);
        ch1 = (int)(cl.h / c.scale);
        if (groups[0].r.w == 0) tile();
        c.fill(cl.x, cl.y, cl.w, cl.h, PM_WHITE);
        int isz = c.S(32), fh = c.fontHeight(PMF_SYSTEM);
        // the minimized groups along the bottom
        minRects.assign(groups.size(), PmRect{});
        int mx = cl.x + c.S(10);
        for (int gi : order) {
            Group& g = groups[gi];
            if (!g.minimized) continue;
            int tw = c.textWidth(g.title, PMF_SYSTEM), cell = std::max(isz, tw) + c.S(14);
            int y = cl.y + cl.h - isz - fh - c.S(8);
            drawIcon(c, I_GROUP, mx + (cell - isz) / 2, y, isz);
            bool sel = active && gi == order.back();
            int lx = mx + (cell - tw) / 2, ly = y + isz + c.S(2);
            if (sel) c.fill(lx - c.S(2), ly, tw + c.S(4), fh, NAVY);
            c.text(lx, ly, g.title, PMF_SYSTEM, sel ? PM_WHITE : PM_BLACK);
            minRects[gi] = {mx, y, cell, isz + fh + c.S(4)};
            mx += cell + c.S(4);
        }
        // the open groups, back to front
        frames.assign(groups.size(), PmFrame{});
        for (int gi : order) {
            Group& g = groups[gi];
            if (g.minimized) continue;
            PmRect fr = g.maximized ? cl : PmRect{cl.x + c.S(g.r.x), cl.y + c.S(g.r.y), c.S(g.r.w), c.S(g.r.h)};
            c.clip(cl.x, cl.y, cl.w, cl.h);
            bool act = active && gi == order.back();
            PmFrame f = pmDrawFrame(c, fr, g.title, act);
            frames[gi] = f;
            PmRect in = f.client;
            c.fill(in.x, in.y, in.w, in.h, PM_WHITE);
            c.clip(in.x, in.y, in.w, in.h);
            g.sel = std::clamp(g.sel, 0, std::max(0, (int)g.items.size() - 1));
            int cellW = c.S(cellW1), cellH = c.S(cellH1), perRow = std::max(1, in.w / cellW);
            for (int i = 0; i < (int)g.items.size(); ++i) {
                Item& it = g.items[i];
                int x0 = in.x + (i % perRow) * cellW, y0 = in.y + c.S(6) + (i / perRow) * cellH;
                drawIcon(c, it.icon, x0 + (cellW - isz) / 2, y0, isz);
                // a label too wide for its cell wraps at a space onto a second line, as Windows did
                std::vector<std::u32string> lines{it.label};
                if (c.textWidth(it.label, PMF_SYSTEM) > cellW - c.S(6)) {
                    size_t sp = it.label.rfind(U' ');
                    while (sp != std::u32string::npos && sp > 0 && c.textWidth(it.label.substr(0, sp), PMF_SYSTEM) > cellW - c.S(6))
                        sp = it.label.rfind(U' ', sp - 1);
                    if (sp != std::u32string::npos && sp > 0) lines = {it.label.substr(0, sp), it.label.substr(sp + 1)};
                }
                bool sel = i == g.sel && act;
                for (int ln = 0; ln < (int)lines.size(); ++ln) {
                    int tw = std::min(cellW - c.S(4), c.textWidth(lines[ln], PMF_SYSTEM)), lx = x0 + (cellW - tw) / 2,
                        ly = y0 + isz + c.S(2) + ln * fh;
                    if (sel) c.fill(lx - c.S(2), ly, tw + c.S(4), fh, NAVY);
                    c.text(lx, ly, lines[ln], PMF_SYSTEM, sel ? PM_WHITE : PM_BLACK, tw);
                    if (i == g.sel && !act) c.frame(lx - c.S(2), ly, tw + c.S(4), fh, DKGRAY);
                }
            }
            c.unclip();
        }
    }

    bool key(const Key& k) override {
        int gi = order.back();
        Group& g = groups[gi];
        if (k.ctrl && (k.vk == VK_TAB || k.vk == VK_F6)) {
            // the next group (open or minimized)
            if (!k.shift) {
                int last = order.back();
                order.pop_back();
                order.insert(order.begin(), last);
            } else {
                int first = order.front();
                order.erase(order.begin());
                order.push_back(first);
            }
            return true;
        }
        if (k.ctrl && k.vk == VK_F4) {
            if (!g.minimized) g.minimized = true;
            return true;
        }
        if (k.shift && !k.ctrl && k.vk == VK_F5) { command(P_CASCADE); return true; }
        if (k.shift && !k.ctrl && k.vk == VK_F4) { command(P_TILE); return true; }
        if (k.vk == VK_F1 && !k.ctrl && !k.alt) { command(P_HELP); return true; }
        if (k.ctrl || k.alt) return false;
        if (g.minimized) {
            if (k.vk == VK_RETURN) restoreGroup(gi);
            return k.vk == VK_RETURN;
        }
        int cwPx = gi < (int)frames.size() ? frames[gi].client.w : (int)(cw1 * S1);
        int n = (int)g.items.size(), per = std::max(1, cwPx / std::max(1, (int)(cellW1 * S1)));
        switch (k.vk) {
            case VK_LEFT: g.sel = std::max(0, g.sel - 1); return true;
            case VK_RIGHT: g.sel = std::min(n - 1, g.sel + 1); return true;
            case VK_UP: if (g.sel - per >= 0) g.sel -= per; return true;
            case VK_DOWN: if (g.sel + per < n) g.sel += per; return true;
            case VK_HOME: g.sel = 0; return true;
            case VK_END: g.sel = std::max(0, n - 1); return true;
            case VK_RETURN: launch(gi, g.sel); return true;
        }
        return false;
    }
    bool ch(char32_t c) override {
        // a letter selects the next icon starting with it
        Group& g = groups[order.back()];
        if (g.minimized || g.items.empty() || c < U' ') return false;
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        for (int i = 1; i <= (int)g.items.size(); ++i) {
            int j = (g.sel + i) % (int)g.items.size();
            char32_t f = g.items[j].label[0];
            if ((f >= U'a' && f <= U'z' ? f - 32 : f) == u) {
                g.sel = j;
                return true;
            }
        }
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        // the open groups, front to back
        for (int k = (int)order.size() - 1; k >= 0; --k) {
            int gi = order[k];
            Group& g = groups[gi];
            if (g.minimized) continue;
            PmRect fr = g.maximized ? client : PmRect{client.x + (int)(g.r.x * S1), client.y + (int)(g.r.y * S1), (int)(g.r.w * S1), (int)(g.r.h * S1)};
            if (!fr.in(x, y)) continue;
            front(gi);
            const PmFrame& f = frames[gi];
            if (f.minBtn.in(x, y)) { g.minimized = true; g.maximized = false; return; }
            if (f.maxBtn.in(x, y)) { g.maximized = !g.maximized; return; }
            if (f.sysMenu.in(x, y) && ev == ME_DBL) { g.minimized = true; return; }
            if (!f.client.in(x, y)) return;
            int cellW = (int)(cellW1 * S1), cellH = (int)(cellH1 * S1), per = std::max(1, f.client.w / cellW);
            int col = (x - f.client.x) / cellW, row = (y - f.client.y - (int)(6 * S1)) / cellH;
            int i = row * per + col;
            if (col < per && row >= 0 && i < (int)g.items.size()) {
                g.sel = i;
                if (ev == ME_DBL) launch(gi, i);
            }
            return;
        }
        for (int gi = 0; gi < (int)groups.size(); ++gi)
            if (groups[gi].minimized && minRects[gi].in(x, y)) {
                front(gi);
                if (ev == ME_DBL) restoreGroup(gi);
                return;
            }
    }
    void command(int id) override {
        if (id >= P_GROUP0 && id < P_GROUP0 + (int)groups.size()) {
            int gi = id - P_GROUP0;
            front(gi);
            if (groups[gi].minimized) restoreGroup(gi);
            return;
        }
        switch (id) {
            case P_OPEN: {
                Group& g = groups[order.back()];
                if (g.minimized) restoreGroup(order.back());
                else launch(order.back(), g.sel);
                break;
            }
            case P_RUN: runDialog(); break;
            case P_EXIT:
                dlg = pmMessageBox(U"Exit Windows", U"This will end your Windows session.", {U"OK", U"Cancel"}, [this](int b) {
                    if (b == 0) X.A.quit();
                });
                break;
            case P_AUTO: autoArrange = !autoArrange; X.A.setOpt("w31.autoarrange", autoArrange); break;
            case P_MINUSE: minOnUse = !minOnUse; X.A.setOpt("w31.minonuse", minOnUse); break;
            case P_CASCADE: cascade(); break;
            case P_TILE: tile(); break;
            case P_ARRANGE: break;  // the icons are always arranged here
            case P_LOOKS: X.A.openLookPicker(); break;
            case P_HELP:
                dlg = msgBox(U"Program Manager Help",
                             U"Double-click an icon (or select it and press Enter) to start the program.\n"
                             U"Ctrl+F6  next group      Ctrl+F4  minimize the group\n"
                             U"Shift+F5  cascade     Shift+F4  tile     Arrows  select an icon\n"
                             U"Alt+Tab / Ctrl+Tab  next window      Alt+F4  close it (Program Manager: exit Windows)\n"
                             U"Ctrl+Shift+L  other RetroWrite looks       Ctrl+Shift+F1  RetroWrite help");
                break;
            case P_ABOUT:
                dlg = msgBox(U"About Program Manager", U"Windows 3.1 - a RetroWrite look\n\nThe Program Manager and File Manager,"
                                                       U" after Windows 3.1 (1992).\nNot affiliated with Microsoft.");
                break;
        }
    }
    bool canClose() override {
        command(P_EXIT);
        return false;
    }

private:
    Ctx& X;
    std::vector<Group> groups;
    std::vector<int> order;    // back to front
    std::vector<PmFrame> frames;
    std::vector<PmRect> minRects;
    PmRect client;
    double S1 = 1;
    int cw1 = 600, ch1 = 400;
    const int cellW1 = 84, cellH1 = 74;
    bool autoArrange = true, minOnUse = false;

    void buildMenus() {
        mb.menus = {
            {U"~File", {mi(U"~Open", P_OPEN, U"Enter"), sepItem(), mi(U"~Run...", P_RUN), sepItem(), mi(U"E~xit Windows...", P_EXIT)}},
            {U"~Options", {mi(U"~Auto Arrange", P_AUTO), mi(U"~Minimize on Use", P_MINUSE), sepItem(), mi(U"RetroWrite ~looks...", P_LOOKS, U"Ctrl+Shift+L")}},
            {U"~Window", {}},
            {U"~Help", {mi(U"~Contents", P_HELP, U"F1"), sepItem(), mi(U"~About Program Manager...", P_ABOUT)}},
        };
        mb.onOpen = [this](int m) {
            for (auto& it : mb.menus[1].items) {
                if (it.id == P_AUTO) it.checked = autoArrange;
                if (it.id == P_MINUSE) it.checked = minOnUse;
            }
            PmMenu& w = mb.menus[2];
            w.items = {mi(U"~Cascade", P_CASCADE, U"Shift+F5"), mi(U"~Tile", P_TILE, U"Shift+F4"), mi(U"~Arrange Icons", P_ARRANGE), sepItem()};
            for (int i = 0; i < (int)groups.size(); ++i) {
                PmMenuItem g = mi(U"", P_GROUP0 + i);
                g.label = U"~" + itou(i + 1) + U" " + groups[i].title;
                g.checked = i == order.back();
                w.items.push_back(g);
            }
            (void)m;
        };
    }
    void front(int gi) {
        order.erase(std::find(order.begin(), order.end(), gi));
        order.push_back(gi);
    }
    void restoreGroup(int gi) {
        groups[gi].minimized = false;
        front(gi);
        if (groups[gi].r.w == 0) groups[gi].r = {20, 20, std::max(200, cw1 / 2), std::max(120, ch1 / 2)};
    }
    std::vector<int> openGroups() const {
        std::vector<int> v;
        for (int i = 0; i < (int)groups.size(); ++i)
            if (!groups[i].minimized) v.push_back(i);
        return v;
    }
    int iconRowH() const { return 32 + 20 + 12; }
    void tile() {
        std::vector<int> v = openGroups();
        if (v.empty()) return;
        int avail = std::max(120, ch1 - iconRowH());
        // Main and Accessories side by side on top, the rest below
        int n = (int)v.size(), top = std::min(2, n), rest = n - top;
        int hTop = rest ? avail / 2 : avail;
        for (int i = 0; i < top; ++i) groups[v[i]].r = {i * cw1 / top, 0, cw1 / top, hTop};
        for (int i = 0; i < rest; ++i) groups[v[top + i]].r = {i * cw1 / rest, hTop, cw1 / rest, avail - hTop};
        for (int i : v) groups[i].maximized = false;
    }
    void cascade() {
        std::vector<int> v = openGroups();
        int step = 22, w = std::max(220, cw1 * 2 / 3), h = std::max(140, (ch1 - iconRowH()) * 2 / 3);
        for (int i = 0; i < (int)v.size(); ++i) {
            groups[v[i]].r = {i * step, i * step, w, h};
            groups[v[i]].maximized = false;
            front(v[i]);
        }
    }
    void launch(int gi, int i) {
        Group& g = groups[gi];
        if (i < 0 || i >= (int)g.items.size()) return;
        if (minOnUse && desk) desk->minimize(this);
        g.items[i].run();
    }
    void runDialog() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"Run";
        d->w = 320;
        d->h = 96;
        PmCtl l;
        l.kind = PmCtl::STATIC;
        l.r = {12, 12, 296, 16};
        l.text = U"Command Line:";
        d->add(l);
        PmCtl e;
        e.kind = PmCtl::ENTRY;
        e.id = 1;
        e.r = {12, 30, 296, 22};
        d->add(e);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.r = {12, 60, 80, 28};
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
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            std::u32string cmd = dd.byId(1)->text;
            if (cmd.empty()) return;
            // a RetroWrite look by its name (WP51, 123, NOTEPAD ...) or a program for Windows
            std::u32string lc = cmd;
            for (auto& q : lc) q = q >= U'A' && q <= U'Z' ? q + 32 : q;
            if (lc.size() > 4 && lc.substr(lc.size() - 4) == U".exe") lc.resize(lc.size() - 4);
            if (const LookInfo* li = lookByKey(toW(lc))) {
                X.look(li->id);
                return;
            }
            X.A.runCommand(toW(cmd));
        };
        d->focusFirst();
        dlg = std::move(d);
    }
};

// ---------------------------------------------------------------- File Manager
enum FmCmd {
    F_OPEN = 1, F_MKDIR, F_EXIT, F_REFRESH, F_NAME, F_DETAILS, F_SORTNAME, F_SORTTYPE, F_SORTSIZE, F_SORTDATE, F_DRIVE, F_UP,
    F_HELP, F_ABOUT,
};

class FileMan : public PmWin {
public:
    explicit FileMan(Ctx& x) : X(x) {
        title = U"File Manager";
        icon = I_FILEMAN;
        kind = "winfile";
        minW = 320;
        minH = 220;
        details = X.A.opt("w31.fmdetails", 1) != 0;
        sortBy = std::clamp(X.A.opt("w31.fmsort", 0), 0, 3);
        std::wstring d = X.A.cwd();
        if (d.empty()) d = L"C:\\";
        go(wToUtf8(d));
        mb.menus = {
            {U"~File", {mi(U"~Open", F_OPEN, U"Enter"), mi(U"Create Directory...", F_MKDIR), sepItem(), mi(U"E~xit", F_EXIT)}},
            {U"~Disk", {mi(U"~Select Drive...", F_DRIVE)}},
            {U"~Tree", {mi(U"~Up One Level", F_UP, U"Backspace")}},
            {U"~View", {mi(U"~Name", F_NAME), mi(U"~All File Details", F_DETAILS), sepItem(), mi(U"Sort by N~ame", F_SORTNAME),
                        mi(U"Sort ~by Type", F_SORTTYPE), mi(U"Sort by Si~ze", F_SORTSIZE), mi(U"Sort by ~Date", F_SORTDATE)}},
            {U"~Window", {mi(U"~Refresh", F_REFRESH, U"F5")}},
            {U"~Help", {mi(U"~Contents", F_HELP, U"F1"), sepItem(), mi(U"~About File Manager...", F_ABOUT)}},
        };
        mb.onOpen = [this](int) {
            for (auto& it : mb.menus[3].items) {
                if (it.id == F_NAME) it.checked = !details;
                if (it.id == F_DETAILS) it.checked = details;
                if (it.id >= F_SORTNAME && it.id <= F_SORTDATE) it.checked = it.id - F_SORTNAME == sortBy;
            }
        };
    }

    void paint(Canvas& c, PmRect cl, bool active) override {
        fh = c.fontHeight(PMF_SYSTEM);
        rowH = std::max(fh, c.S(16)) + c.S(1);
        int pad = c.S(4);
        c.fill(cl.x, cl.y, cl.w, cl.h, LTGRAY);
        // the drive bar
        driveR.clear();
        int dx = cl.x + pad, barH = c.S(22);
        DWORD mask = GetLogicalDrives();
        for (int d = 0; d < 26; ++d) {
            if (!(mask >> d & 1)) continue;
            std::u32string lab = std::u32string(1, (char32_t)(U'a' + d));
            int w = c.S(20) + c.textWidth(lab, PMF_SYSTEM) + c.S(6);
            bool cur = !path.empty() && toupper(path[0]) == 'A' + d;
            if (cur) c.frame(dx - c.S(1), cl.y + c.S(2), w, barH - c.S(2), PM_BLACK);
            wchar_t root[] = {(wchar_t)(L'A' + d), L':', L'\\', 0};
            UINT t = GetDriveTypeW(root);
            drawSmall(c, t == DRIVE_CDROM ? S_CDROM : S_DRIVE, dx + c.S(2), cl.y + c.S(4), c.S(16));
            c.text(dx + c.S(20), cl.y + (barH - fh) / 2 + c.S(1), lab, PMF_SYSTEM, PM_BLACK);
            driveR.push_back({{dx, cl.y, w, barH}, (char)('A' + d)});
            dx += w + c.S(4);
        }
        // the drive's label and free space on the right of the bar
        std::u32string info = U"[" + fromUtf8(os2cmd::winFs().label(path.empty() ? 'C' : path[0])) + U"]";
        if (info == U"[]") info.clear();
        c.text(cl.x + cl.w - c.textWidth(info, PMF_SYSTEM) - pad, cl.y + (barH - fh) / 2, info, PMF_SYSTEM, PM_BLACK);
        int y = cl.y + barH + c.S(2);
        c.fill(cl.x, y - c.S(1), cl.w, 1, PM_BLACK);
        // the panes: tree on the left, files on the right; the status line below
        int stH = fh + c.S(6);
        int ph = cl.y + cl.h - stH - y;
        int tw = std::max(c.S(120), cl.w * 2 / 5);
        treeR = {cl.x, y, tw, ph};
        listR = {cl.x + tw + c.S(3), y, cl.w - tw - c.S(3), ph};
        c.fill(cl.x + tw, y, c.S(3), ph, LTGRAY);
        paintTree(c, active);
        paintList(c, active);
        // status
        PmRect st{cl.x, cl.y + cl.h - stH, cl.w, stH};
        c.fill(st.x, st.y, st.w, 1, PM_BLACK);
        char b[128];
        uint64_t freeB = path.empty() ? 0 : os2cmd::winFs().freeBytes(path[0]);
        std::snprintf(b, sizeof b, "%c: %sKB free", path.empty() ? 'C' : path[0], group(freeB / 1024).c_str());
        c.text(st.x + pad, st.y + c.S(3), fromUtf8(b), PMF_SYSTEM, PM_BLACK, st.w / 2 - pad);
        uint64_t tot = 0;
        for (auto& e : files) tot += e.size;
        std::snprintf(b, sizeof b, "Total %d file(s) (%s bytes)", (int)files.size(), group(tot).c_str());
        if (!msg.empty()) c.text(st.x + st.w / 2, st.y + c.S(3), msg, PMF_SYSTEM, PM_BLACK, st.w / 2 - pad);
        else c.text(st.x + st.w / 2, st.y + c.S(3), fromUtf8(b), PMF_SYSTEM, PM_BLACK, st.w / 2 - pad);
    }

    bool key(const Key& k) override {
        msg.clear();
        if (k.ctrl && !k.alt && !k.shift && k.vk >= 'A' && k.vk <= 'Z') {
            if (os2cmd::winFs().driveExists((char)k.vk)) go(std::string(1, (char)k.vk) + ":\\");
            return true;
        }
        if (k.alt || k.ctrl) return false;
        if (k.vk == VK_TAB) { inTree = !inTree; return true; }
        if (k.vk == VK_F5) { command(F_REFRESH); return true; }
        if (k.vk == VK_F1) { command(F_HELP); return true; }
        if (k.vk == VK_BACK) { command(F_UP); return true; }
        int& sel = inTree ? tsel : fsel;
        int n = inTree ? (int)tree.size() : (int)files.size();
        int page = std::max(1, (inTree ? treeR.h : listR.h) / std::max(1, rowH) - 1);
        switch (k.vk) {
            case VK_UP: sel = std::max(0, sel - 1); break;
            case VK_DOWN: sel = std::min(n - 1, sel + 1); break;
            case VK_PRIOR: sel = std::max(0, sel - page); break;
            case VK_NEXT: sel = std::min(n - 1, sel + page); break;
            case VK_HOME: sel = 0; break;
            case VK_END: sel = n - 1; break;
            case VK_RETURN: command(F_OPEN); return true;
            default: return false;
        }
        if (inTree && sel >= 0 && sel < (int)tree.size()) go(tree[sel].path, false);
        return true;
    }
    bool ch(char32_t c) override {
        if (inTree || c <= U' ' || files.empty()) return false;
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        for (int i = 1; i <= (int)files.size(); ++i) {
            int j = (fsel + i) % (int)files.size();
            char32_t f = files[j].name.empty() ? 0 : (char32_t)(unsigned char)files[j].name[0];
            if ((f >= U'a' && f <= U'z' ? f - 32 : f) == u) {
                fsel = j;
                break;
            }
        }
        return true;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        msg.clear();
        for (auto& d : driveR)
            if (d.first.in(x, y)) {
                go(std::string(1, d.second) + ":\\");
                return;
            }
        if (treeR.in(x, y)) {
            inTree = true;
            int i = ttop + (y - treeR.y - 2) / std::max(1, rowH);
            if (i >= 0 && i < (int)tree.size()) {
                tsel = i;
                go(tree[i].path, false);
            }
        } else if (listR.in(x, y)) {
            inTree = false;
            int i = ftop + (y - listR.y - hdrH - 2) / std::max(1, rowH);
            if (i >= 0 && i < (int)files.size()) {
                fsel = i;
                if (ev == ME_DBL) command(F_OPEN);
            }
        }
    }
    void wheel(int lines) override {
        int& sel = inTree ? tsel : fsel;
        int n = inTree ? (int)tree.size() : (int)files.size();
        sel = std::clamp(sel + lines, 0, std::max(0, n - 1));
    }
    void command(int id) override {
        switch (id) {
            case F_OPEN: openSel(); break;
            case F_UP: {
                if (path.size() <= 3) break;
                std::string p = path;
                if (p.back() == '\\') p.pop_back();
                std::string child = p.substr(p.rfind('\\') + 1);
                p = p.substr(0, p.rfind('\\') + 1);
                go(p);
                for (int i = 0; i < (int)files.size(); ++i)
                    if (files[i].name == child) fsel = i;
                break;
            }
            case F_MKDIR: mkdirDialog(); break;
            case F_EXIT: wantClose = true; break;
            case F_REFRESH: go(path, false); break;
            case F_NAME: details = false; X.A.setOpt("w31.fmdetails", 0); break;
            case F_DETAILS: details = true; X.A.setOpt("w31.fmdetails", 1); break;
            case F_SORTNAME: case F_SORTTYPE: case F_SORTSIZE: case F_SORTDATE:
                sortBy = id - F_SORTNAME;
                X.A.setOpt("w31.fmsort", sortBy);
                go(path, false);
                break;
            case F_DRIVE: dlg = msgBox(U"Select Drive", U"Click a drive in the drive bar, or press Ctrl and the drive letter (Ctrl+C for C:)."); break;
            case F_HELP:
                dlg = msgBox(U"File Manager Help",
                             U"Tab  between the tree and the file list      Backspace  up one level\n"
                             U"Enter  open: a folder, a text file in Notepad, a .WRI / .DOC / .RTF in Write,\n"
                             U"         anything else with its Windows program\n"
                             U"Ctrl+letter  change drive      F5  refresh      a letter  the next name with it");
                break;
            case F_ABOUT: dlg = msgBox(U"About File Manager", U"File Manager - a RetroWrite look after Windows 3.1 (1992).\nNot affiliated with Microsoft."); break;
        }
    }
    std::u32string frameTitle() const override { return U"File Manager - [" + fromUtf8(upper(path)) + U"*.*]"; }

private:
    Ctx& X;
    std::string path;  // with the trailing backslash
    struct Node {
        std::string name, path;
        int depth;
        bool open;
    };
    std::vector<Node> tree;
    std::vector<os2cmd::FsEntry> files;
    int tsel = 0, fsel = 0, ttop = 0, ftop = 0;
    bool inTree = false, details = true;
    int sortBy = 0;
    PmRect treeR, listR;
    std::vector<std::pair<PmRect, char>> driveR;
    int fh = 16, rowH = 17, hdrH = 0;
    std::u32string msg;

    static std::string upper(std::string s) {
        for (auto& q : s) q = (char)toupper((unsigned char)q);
        return s;
    }
    static std::string group(uint64_t v) {
        std::string s = std::to_string(v), o;
        for (int i = 0; i < (int)s.size(); ++i) {
            if (i && (s.size() - i) % 3 == 0) o += ',';
            o += s[i];
        }
        return o;
    }
    static std::string extOfName(const std::string& n) {
        size_t d = n.rfind('.');
        return d == std::string::npos ? "" : upper(n.substr(d + 1));
    }
    // show a folder: the tree is its ancestors, it, and its subfolders
    void go(std::string p, bool rebuildTree = true) {
        if (p.size() == 2 && p[1] == ':') p += '\\';
        if (p.empty() || p.back() != '\\') p += '\\';
        std::vector<os2cmd::FsEntry> list;
        if (!os2cmd::winFs().list(p, list)) {
            msg = U"Cannot read " + fromUtf8(p);
            return;
        }
        path = p;
        files = list;
        std::stable_sort(files.begin(), files.end(), [this](const os2cmd::FsEntry& a, const os2cmd::FsEntry& b) {
            if (a.dir != b.dir) return a.dir;
            std::string an = upper(a.name), bn = upper(b.name);
            switch (sortBy) {
                case 1: if (extOfName(an) != extOfName(bn)) return extOfName(an) < extOfName(bn); break;
                case 2: if (a.size != b.size) return a.size > b.size; break;
                case 3: if (a.date != b.date || a.minutes != b.minutes) return a.date != b.date ? a.date > b.date : a.minutes > b.minutes; break;
            }
            return an < bn;
        });
        fsel = 0;
        ftop = 0;
        if (rebuildTree) {
            tree.clear();
            std::string acc = path.substr(0, 3);
            tree.push_back({upper(acc), acc, 0, true});
            size_t a = 3;
            int depth = 1;
            while (a < path.size()) {
                size_t b = path.find('\\', a);
                std::string part = path.substr(a, b - a);
                acc += part + "\\";
                tree.push_back({part, acc, depth++, true});
                a = b + 1;
            }
            int cur = (int)tree.size() - 1;
            for (auto& e : files)
                if (e.dir) tree.push_back({e.name, path + e.name + "\\", depth, false});
            tsel = cur;
        }
    }
    void openSel() {
        if (inTree) {
            inTree = false;
            return;
        }
        if (fsel < 0 || fsel >= (int)files.size()) return;
        const os2cmd::FsEntry& e = files[fsel];
        std::string full = path + e.name;
        if (e.dir) {
            go(full);
            return;
        }
        std::string ext = extOfName(e.name);
        static const char* text[] = {"TXT", "INI", "BAT", "LOG", "CFG", "SYS", "MD", "C", "CPP", "H", "PAS", "BAS", "PRG", "ASM", "CSV", "XML", "JSON", "HTM", "HTML"};
        static const char* doc[] = {"WRI", "DOC", "DOCX", "RTF", "ODT"};
        int target = -1;
        for (const char* t : text)
            if (ext == t) target = TH_NOTEPAD;
        for (const char* t : doc)
            if (ext == t) target = TH_WRITE31;
        if (target < 0) {
            X.A.openWithShell(utf8ToW(full));
            msg = U"Opened " + fromUtf8(e.name) + U" with its program";
            return;
        }
        std::wstring err;
        if (!X.A.open(utf8ToW(full), 0, err)) {
            dlg = msgBox(U"File Manager", U"Cannot open " + fromUtf8(e.name) + U"\n" + fromW(err));
            return;
        }
        X.look(target);
    }
    void mkdirDialog() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"Create Directory";
        d->w = 320;
        d->h = 96;
        PmCtl l;
        l.r = {12, 12, 296, 16};
        l.text = U"Current directory: " + fromUtf8(upper(path));
        d->add(l);
        PmCtl e;
        e.kind = PmCtl::ENTRY;
        e.id = 1;
        e.r = {12, 30, 296, 22};
        d->add(e);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.r = {12, 60, 80, 28};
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
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            std::string n = toUtf8(dd.byId(1)->text);
            if (n.empty() || n.find_first_of("\\/:*?\"<>|") != std::string::npos) return;
            if (!os2cmd::winFs().mkdir(path + n)) msg = U"Could not create the directory";
            go(path);
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    void paintTree(Canvas& c, bool active) {
        PmRect r = treeR;
        c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
        int vis = std::max(1, (r.h - 4) / rowH);
        if (tsel < ttop) ttop = tsel;
        if (tsel >= ttop + vis) ttop = tsel - vis + 1;
        ttop = std::clamp(ttop, 0, std::max(0, (int)tree.size() - vis));
        c.clip(r.x, r.y, r.w, r.h);
        int ind = c.S(14);
        for (int i = ttop; i < (int)tree.size() && i < ttop + vis; ++i) {
            const Node& n = tree[i];
            int y = r.y + 2 + (i - ttop) * rowH, x = r.x + c.S(4) + n.depth * ind;
            // the tree's lines
            if (n.depth > 0) {
                int px = x - ind + c.S(7);
                c.fill(px, y - rowH / 2, 1, rowH, DKGRAY);
                c.fill(px, y + rowH / 2, ind - c.S(8), 1, DKGRAY);
            }
            bool cur = n.path == path;
            drawSmall(c, cur ? S_OPENFOLDER : S_FOLDER, x, y, c.S(16));
            std::u32string t = fromUtf8(n.depth == 0 ? n.name : upper(n.name));
            int tw = c.textWidth(t, PMF_SYSTEM);
            bool sel = i == tsel;
            if (sel && inTree && active) c.fill(x + c.S(18), y, tw + c.S(4), rowH - 1, NAVY);
            c.text(x + c.S(20), y + (rowH - fh) / 2, t, PMF_SYSTEM, sel && inTree && active ? PM_WHITE : PM_BLACK);
            if (sel && !(inTree && active)) c.frame(x + c.S(18), y, tw + c.S(4), rowH - 1, PM_BLACK);
        }
        c.unclip();
    }
    void paintList(Canvas& c, bool active) {
        PmRect r = listR;
        c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
        hdrH = 0;
        int vis = std::max(1, (r.h - 4) / rowH);
        if (fsel < ftop) ftop = fsel;
        if (fsel >= ftop + vis) ftop = fsel - vis + 1;
        ftop = std::clamp(ftop, 0, std::max(0, (int)files.size() - vis));
        c.clip(r.x, r.y, r.w, r.h);
        int nameW = std::min(r.w / 2, c.S(180));
        for (int i = ftop; i < (int)files.size() && i < ftop + vis; ++i) {
            const os2cmd::FsEntry& e = files[i];
            int y = r.y + 2 + (i - ftop) * rowH, x = r.x + c.S(4);
            std::string ext = extOfName(e.name);
            int k = e.dir ? S_FOLDER : (ext == "EXE" || ext == "COM" || ext == "BAT" || ext == "PIF") ? S_EXE
                                     : (ext == "TXT" || ext == "WRI" || ext == "DOC" || ext == "INI" || ext == "RTF") ? S_DOC : S_FILE;
            drawSmall(c, k, x, y, c.S(16));
            std::u32string t = fromUtf8(e.dir ? upper(e.name) : e.name);
            int tw = std::min(nameW - c.S(24), c.textWidth(t, PMF_SYSTEM));
            bool sel = i == fsel;
            bool hi = sel && !inTree && active;
            if (hi) c.fill(x + c.S(18), y, tw + c.S(4), rowH - 1, NAVY);
            c.text(x + c.S(20), y + (rowH - fh) / 2, t, PMF_SYSTEM, hi ? PM_WHITE : PM_BLACK, tw);
            if (sel && !hi) c.frame(x + c.S(18), y, tw + c.S(4), rowH - 1, PM_BLACK);
            if (details) {
                char b[64];
                int tx = r.x + nameW;
                if (!e.dir) {
                    std::u32string sz = fromUtf8(group(e.size));
                    c.text(tx + c.S(70) - c.textWidth(sz, PMF_SYSTEM), y + (rowH - fh) / 2, sz, PMF_SYSTEM, PM_BLACK);
                }
                std::snprintf(b, sizeof b, "%d/%d/%02d", e.date / 100 % 100, e.date % 100, e.date / 10000 % 100);
                c.text(tx + c.S(84), y + (rowH - fh) / 2, fromUtf8(b), PMF_SYSTEM, PM_BLACK);
                int h = e.minutes / 60;
                std::snprintf(b, sizeof b, "%d:%02d:00%s", h % 12 == 0 ? 12 : h % 12, e.minutes % 60, h < 12 ? "am" : "pm");
                c.text(tx + c.S(160), y + (rowH - fh) / 2, fromUtf8(b), PMF_SYSTEM, PM_BLACK);
            }
        }
        c.unclip();
    }
};

// ---------------------------------------------------------------- Clock
class ClockWin : public PmWin {
public:
    explicit ClockWin(Ctx& x) : X(x) {
        title = U"Clock";
        icon = I_CLOCK;
        kind = "clock";
        minW = 140;
        minH = 140;
        digital = X.A.opt("w31.clockdigital", 0) != 0;
        r = {420, 40, 200, 220};
        mb.menus = {{U"~Settings", {mi(U"~Analog", 1), mi(U"~Digital", 2)}}};
        mb.onOpen = [this](int) {
            mb.menus[0].items[0].checked = !digital;
            mb.menus[0].items[1].checked = digital;
        };
    }
    void command(int id) override {
        digital = id == 2;
        X.A.setOpt("w31.clockdigital", digital);
    }
    std::u32string frameTitle() const override {
        if (!minimized) return U"Clock";
        SYSTEMTIME t;
        GetLocalTime(&t);
        char b[16];
        std::snprintf(b, sizeof b, "%d:%02d", t.wHour % 12 == 0 ? 12 : t.wHour % 12, t.wMinute);
        return fromUtf8(b);
    }
    void paint(Canvas& c, PmRect cl, bool) override {
        SYSTEMTIME t;
        GetLocalTime(&t);
        c.fill(cl.x, cl.y, cl.w, cl.h, LTGRAY);
        if (digital) {
            char b[32];
            std::snprintf(b, sizeof b, "%d:%02d:%02d %s", t.wHour % 12 == 0 ? 12 : t.wHour % 12, t.wMinute, t.wSecond, t.wHour < 12 ? "AM" : "PM");
            int f = c.createFont(L"Arial", std::max(10.0, cl.w / c.scale / 9.0), true, false, false);
            std::u32string s = fromUtf8(b);
            c.text(cl.x + (cl.w - c.textWidth(s, f)) / 2, cl.y + (cl.h - c.fontHeight(f)) / 2, s, f, NAVY);
            return;
        }
        int cx = cl.x + cl.w / 2, cy = cl.y + cl.h / 2, rad = std::min(cl.w, cl.h) / 2 - c.S(8);
        if (rad < 10) return;
        for (int i = 0; i < 60; ++i) {
            double a = i * 3.14159265 / 30;
            int x = cx + (int)std::lround(std::sin(a) * rad), y = cy - (int)std::lround(std::cos(a) * rad);
            int s = i % 5 == 0 ? c.S(4) : c.S(1) + 1;
            c.fill(x - s / 2, y - s / 2, s, s, i % 5 == 0 ? TEAL : PM_BLACK);
        }
        auto hand = [&](double frac, double len, int width, uint32_t col) {
            double a = frac * 2 * 3.14159265;
            int x2 = cx + (int)(std::sin(a) * rad * len), y2 = cy - (int)(std::cos(a) * rad * len);
            for (int d = -width / 2; d <= width / 2; ++d) {
                c.line(cx + d, cy, x2 + d, y2, col);
                c.line(cx, cy + d, x2, y2 + d, col);
            }
        };
        hand((t.wHour % 12 + t.wMinute / 60.0) / 12.0, 0.5, c.S(3), TEAL);
        hand((t.wMinute + t.wSecond / 60.0) / 60.0, 0.78, c.S(2), TEAL);
        hand(t.wSecond / 60.0, 0.85, 0, PM_BLACK);
    }

private:
    Ctx& X;
    bool digital = false;
};

// ---------------------------------------------------------------- the look
class Win31 : public Theme {
public:
    explicit Win31(App& a) : A(a), X{a, desk, nullptr, nullptr} {
        X.look = [this](int id) { pendingLook = id; };
        X.open = [this](const std::string& k) { open(k); };
        desk.drawIcon = drawIcon;
        desk.color = TEAL;
        open("progman");
        if (A.opt("w31.fmopen", 0)) open("winfile");
        if (A.opt("w31.clockopen", 0)) open("clock");
        if (PmWin* pm = desk.find("progman")) desk.activate(pm);
    }
    ~Win31() override {
        A.setOpt("w31.fmopen", desk.find("winfile") != nullptr);
        A.setOpt("w31.clockopen", desk.find("clock") != nullptr);
        pmStyle = PMS_OS2;
    }
    const wchar_t* name() const override { return L"Windows 3.1"; }
    bool idle() const override { return desk.idle(); }
    void paint(Canvas& c) override {
        pmStyle = PMS_WIN31;
        if (PmWin* pm = desk.find("progman"))
            if (pm->r.w == 0) {
                int W = (int)(c.w / c.scale), H = (int)(c.h / c.scale);
                pm->r = {std::max(0, W / 40), std::max(0, H / 40), W - 2 * std::max(0, W / 40), H - H / 40 - std::min(90, H / 6)};
            }
        if (PmWin* fm = desk.find("winfile"))
            if (fm->r.w == 0) {
                int W = (int)(c.w / c.scale), H = (int)(c.h / c.scale);
                fm->r = {W / 8, H / 10, W * 3 / 4, H * 2 / 3};
            }
        if (!A.notice.empty()) {
            desk.statusText = A.notice;
            A.notice.clear();
        }
        desk.paint(c);
    }
    void onKey(const Key& k) override {
        if (k.alt && !k.ctrl && k.vk == VK_TAB) {
            desk.nextWindow(k.shift ? -1 : 1);
            return;
        }
        desk.key(k);
        afterEvent();
    }
    void onChar(char32_t c) override {
        desk.ch(c);
        afterEvent();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        desk.mouse(x, y, ev);
        afterEvent();
    }
    void onWheel(int lines) override { desk.wheel(lines); }

private:
    App& A;
    PmDesk desk;
    Ctx X;
    int pendingLook = -1;

    void afterEvent() {
        if (pendingLook >= 0) {
            int id = pendingLook;
            pendingLook = -1;
            A.switchTheme(id);  // this look is gone after this
        }
    }
    void open(const std::string& k) {
        if (PmWin* w = desk.find(k)) {
            if (w->minimized) desk.restore(w);
            desk.activate(w);
            return;
        }
        std::unique_ptr<PmWin> w;
        if (k == "progman") w = std::make_unique<ProgMan>(X);
        else if (k == "winfile") w = std::make_unique<FileMan>(X);
        else if (k == "clock") w = std::make_unique<ClockWin>(X);
        if (w) desk.add(std::move(w), true);
    }
};

}  // namespace

Theme* makeWin31Theme(App& a) { return new Win31(a); }
