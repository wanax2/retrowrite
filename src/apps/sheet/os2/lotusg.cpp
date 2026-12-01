// lotusg.cpp - Lotus 1-2-3/G (1991), the Presentation Manager 1-2-3: a desktop of worksheet and
// graph windows inside one frame, the classic 1-2-3 menu as a PM menu bar (Worksheet Range Copy
// Move File Print Graph Data Utility Quit; "/" opens it as in 1-2-3), a control line with the
// address box, the contents box and the mode indicator, and dialog boxes where 1-2-3 prompted.
//
// The worksheets are the spreadsheet app's sheet::Sheet (apps/sheet/core): the same formulas,
// @functions, formats and .WK1 files as the 1-2-3, Quattro Pro and Symphony looks. Files save as
// .WG1 (1-2-3/G's extension; the records are 1-2-3's .WK1 ones), .WK1 or .CSV.
//
// Mesa 2 (Athena Design, 1994), the spreadsheet written for OS/2, is the same desktop with its own
// face (makeMesaTheme): Mesa's menus, a tool bar (Sum, number formats, alignment, sort, chart),
// the formula bar with its cancel and enter buttons, Excel-style formulas (=SUM(A1:A5), as IBM
// Works types them) and workbook windows that open maximized. Its files are 1-2-3's .WK1.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "pmsheet.h"
#include "pmui.h"
#include "sheet.h"
#include "util.h"

namespace {

using sheet::Range;
using sheet::Sheet;

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

enum Cmd {
    // Worksheet
    C_GLOBAL = 1, C_INSERT, C_DELETE, C_COLWIDTH, C_HIDECOL, C_SHOWCOL, C_ERASEWS, C_STATUS,
    // Range
    C_FORMAT, C_LABEL, C_ERASE, C_NAME, C_PROTECT, C_UNPROTECT, C_VALUE, C_TRANSPOSE, C_FILL,
    // Copy, Move, Quit (menus of their own)
    C_COPY, C_MOVE, C_QUIT,
    // File
    C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_CLOSE, C_IMPORT, C_EXPORT,
    // Print
    C_PRINTER, C_PRINTFILE,
    // Graph
    C_GTYPE, C_GRANGES, C_GTITLES, C_GOPTIONS, C_GVIEW, C_GRESET,
    // Data
    C_SORT, C_DFILL,
    // Utility
    C_CALC, C_RECALC, C_LOOKS, C_SETTINGS,
    // Window
    C_TILE, C_CASCADE, C_NEXTWIN, C_CLOSEWIN,
    // Help
    C_KEYS, C_ABOUT,
    // Mesa's tool bar
    C_AUTOSUM, C_FMTCUR, C_FMTPCT, C_FMTCOMMA, C_ALIGNL, C_ALIGNC, C_ALIGNR, C_SORTA, C_SORTD, C_EXIT,
    // clipboard and keys
    C_CLIPCOPY, C_CLIPCUT, C_CLIPPASTE, C_GOTO,
    C_WINLIST = 900,
};

// a worksheet file on the desktop
struct File {
    std::wstring path;
    Sheet sh;
    bool dirty = false;
    int number = 0;   // Untitled-n
};
// a window on the desktop: a worksheet view of a file, or a graph of its current graph settings
struct Win : pmsheet::View {
    int kind = 0;     // 0 worksheet, 1 graph
    int file = 0;
    double fx = 0, fy = 0, fw = 1, fh = 1;  // where it is, as fractions of the desktop
    bool max = false;
};

struct State {
    bool init = false;
    std::vector<std::unique_ptr<File>> files;
    std::vector<Win> wins;   // the last one is in front (the active window)
    int untitled = 0;
    std::wstring dir;
};
State& ST(bool mesa, bool excel = false) {
    static State s, m, x;  // 1-2-3/G's desktop, Mesa 2's and Excel's are separate
    return excel ? x : mesa ? m : s;
}

bool readAll(const std::wstring& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
bool writeAll(const std::wstring& p, const std::string& d) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}
bool isText(const std::wstring& p) {
    std::wstring e = extOf(p);
    return e == L".csv" || e == L".txt" || e == L".prn" || e == L".tsv";
}

// the clipboard as text (cells separated by tabs, rows by CRLF)
void setClipboardText(const std::u32string& t) {
    std::wstring w;
    for (char32_t c : t) {
        if (c == U'\n') w += L"\r\n";
        else if (c < 0x10000) w += (wchar_t)c;
    }
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (h) {
        memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        SetClipboardData(CF_UNICODETEXT, h);
    }
    CloseClipboard();
}

class LotusG : public Theme {
public:
    // excel: Microsoft Excel 2.2 for OS/2 - Mesa's way of typing formulas (=SUM(A1:A9)), Excel's menus, no tool bar
    explicit LotusG(App& a, bool mesa_ = false, bool excel_ = false) : A(a), S(ST(mesa_ || excel_, excel_)), mesa(mesa_ || excel_), excel(excel_) {
        if (!S.init) {
            S.init = true;
            S.dir = A.cwd();
            newFile();
        }
        buildMenus();
    }
    const wchar_t* name() const override { return excel ? L"Microsoft Excel" : mesa ? L"Mesa 2" : L"1-2-3/G"; }
    void onActivate() override {
        mb.close();
        dlg.reset();
    }
    bool idle() const override { return !dlg && !mb.isActive() && curMode() == pmsheet::M_READY; }
    bool requestClose() override {
        command(C_QUIT);
        return false;
    }

    // ================================================================ drawing
    void paint(Canvas& c) override {
        canvas = &c;
        if (!A.notice.empty()) {
            msg = A.notice;
            A.notice.clear();
        }
        adoptDocument();
        c.fill(0, 0, c.w, c.h, PM_DESKTOP);
        std::u32string ttl = U"1-2-3/G";
        if (mesa) {
            File* f = curFile();
            ttl = (excel ? U"Microsoft Excel" : U"Mesa 2") + (f && !excel ? U" - " + fileName(*f) : U"");
        }
        frame = pmDrawFrame(c, {0, 0, c.w, c.h}, ttl);
        PmRect cl = frame.client;
        int mh = mb.height(c);
        menuBar = {cl.x, cl.y, cl.w, mh};
        int top = cl.y + mh;
        tools.clear();
        if (mesa && !excel) {
            toolBar = {cl.x, top, cl.w, c.S(30)};
            drawToolBar(c);
            top += toolBar.h;
        }
        // the control line (Mesa: the formula bar)
        int lh = c.fontHeight(PMF_SYSTEM) + c.S(10);
        control = {cl.x, top, cl.w, lh};
        drawControl(c);
        // the status line
        int sh = c.fontHeight(PMF_SMALL) + c.S(6);
        status = {cl.x, cl.y + cl.h - sh, cl.w, sh};
        desk = {cl.x, control.y + control.h, cl.w, status.y - control.y - control.h};
        c.fill(desk.x, desk.y, desk.w, desk.h, 0x808080);
        // the windows, back to front
        for (int i = 0; i < (int)S.wins.size(); ++i) drawWin(c, i, i == (int)S.wins.size() - 1);
        drawStatus(c);
        mb.draw(c, menuBar);
        if (dlg) dlg->draw(c);
    }

private:
    App& A;
    State& S;
    bool mesa = false;
    bool excel = false;
    const char32_t* app() const { return excel ? U"Microsoft Excel" : mesa ? U"Mesa 2" : U"1-2-3/G"; }
    PmRect toolBar, xBtn, okBtn;
    struct Tool {
        PmRect r;
        int cmd;
    };
    std::vector<Tool> tools;
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg;
    PmFrame frame;
    PmRect menuBar, control, status, desk;
    Canvas* canvas = nullptr;
    std::u32string msg;
    // internal clipboard (cells keep their formulas)
    struct Clip { int file = -1; Range r; unsigned seq = 0; } clip;
    // geometry of the last draw, per window
    struct Geo {
        PmRect frame, title, client, maxBtn, closeBtn;
    };
    std::vector<Geo> geo;
    // dragging
    int dragWin = -1, dragMode = 0;   // 1 move window, 2 select cells
    int dragX = 0, dragY = 0;
    double dragFx = 0, dragFy = 0;

    // ---------------------------------------------------------------- the model
    Win* active() { return S.wins.empty() ? nullptr : &S.wins.back(); }
    File* fileOf(const Win& w) { return w.file >= 0 && w.file < (int)S.files.size() ? S.files[w.file].get() : nullptr; }
    File* curFile() {
        Win* w = active();
        return w ? fileOf(*w) : nullptr;
    }
    Sheet* sh() {
        File* f = curFile();
        return f ? &f->sh : nullptr;
    }
    std::u32string fileName(const File& f) {
        if (!f.path.empty()) return fromW(fileNameOf(f.path));
        if (excel) return U"Sheet" + itou(f.number);
        if (mesa) return U"UNTITLED" + itou(f.number) + U".WK1";
        return U"UNTITLD" + itou(f.number) + U".WG1";
    }
    int newFile() {
        auto f = std::make_unique<File>();
        f->number = ++S.untitled;
        S.files.push_back(std::move(f));
        Win w;
        w.file = (int)S.files.size() - 1;
        w.worksStyle = mesa;
        S.wins.push_back(w);
        cascadeLast();
        return w.file;
    }
    void cascadeLast() {
        int n = (int)S.wins.size() - 1;
        Win& w = S.wins.back();
        w.fx = 0.02 + 0.04 * (n % 6);
        w.fy = 0.02 + 0.05 * (n % 6);
        w.fw = 0.74;
        w.fh = 0.70;
        w.max = mesa && !excel;  // Mesa's workbooks fill the window; Excel's sheets are windows in its workspace
    }
    void activate(int i) {
        if (i < 0 || i >= (int)S.wins.size() || i == (int)S.wins.size() - 1) return;
        S.wins.back().cancel();
        Win w = S.wins[i];
        S.wins.erase(S.wins.begin() + i);
        S.wins.push_back(w);
    }
    Range selection(const Win& w) const { return w.selection(); }
    std::string selText() {
        Win* w = active();
        return w ? w->selText() : "";
    }
    int curMode() const { return S.wins.empty() ? pmsheet::M_READY : S.wins.back().mode; }
    void commitIfEntering() {
        Win* w = active();
        if (!w || w->kind != 0 || w->mode == pmsheet::M_READY) return;
        bool ch = false;
        w->commit(fileOf(*w)->sh, msg, ch);
        if (ch) touched();
    }
    void touched() {
        if (File* f = curFile()) {
            f->dirty = true;
            f->sh.changed();
        }
    }

    // ---------------------------------------------------------------- the control line, status line
    const char32_t* modeName() const {
        if (mb.isActive()) return U"Menu";
        if (dlg) return U"Wait";
        switch (curMode()) {
            case pmsheet::M_VALUE: return U"Value";
            case pmsheet::M_LABEL: return U"Label";
            case pmsheet::M_EDIT: return U"Edit";
            case pmsheet::M_POINT: return U"Point";
        }
        return U"Ready";
    }
    void drawControl(Canvas& c) {
        PmRect r = control;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
        int pad = c.S(4), bh = r.h - 2 * pad;
        Win* w = active();
        // the address box
        int aw = c.S(110);
        PmRect ab{r.x + pad, r.y + pad, aw, bh};
        c.fill(ab.x, ab.y, ab.w, ab.h, PM_WHITE);
        c.bevel(ab.x, ab.y, ab.w, ab.h, false);
        std::u32string addr;
        std::u32string sheetTag = mesa ? U"" : U"A:";
        if (w && w->kind == 0) {
            addr = sheetTag + U8(sheet::cellName(w->curC, w->curR));
            if (w->sel) addr = sheetTag + U8(mesa ? w->selText() : sheet::rangeName(selection(*w)));
        } else if (w)
            addr = mesa ? U"Chart" : U"Graph";
        c.text(ab.x + c.S(4), ab.y + (bh - c.fontHeight(PMF_SYSTEM)) / 2, addr, PMF_SYSTEM, PM_BLACK, ab.w - c.S(8));
        int cx0 = ab.x + ab.w + pad;
        xBtn = okBtn = PmRect{};
        if (mesa) {
            // Mesa's formula bar: cancel and enter buttons while a cell is being typed
            bool typing = w && w->kind == 0 && w->mode != pmsheet::M_READY;
            int bw = bh;
            xBtn = {cx0, r.y + pad, bw, bh};
            okBtn = {cx0 + bw + c.S(2), r.y + pad, bw, bh};
            for (int i = 0; i < 2; ++i) {
                PmRect q = i ? okBtn : xBtn;
                c.fill(q.x, q.y, q.w, q.h, PM_PALEGRAY);
                c.bevel(q.x, q.y, q.w, q.h, true);
                uint32_t col = !typing ? PM_GRAY : i ? 0x008000 : 0xC00000;
                int m = q.w / 4, n = q.w - 2 * m;
                for (int t = 0; t < n; ++t) {
                    if (i == 0) {  // an X
                        c.fill(q.x + m + t, q.y + m + t, c.S(2), c.S(2), col);
                        c.fill(q.x + m + t, q.y + q.h - m - t - c.S(2), c.S(2), c.S(2), col);
                    } else if (t < n / 3) {  // a check mark
                        c.fill(q.x + m + t, q.y + q.h / 2 + t - c.S(1), c.S(2), c.S(2), col);
                    } else {
                        c.fill(q.x + m + t, q.y + q.h / 2 + n / 3 - (t - n / 3) - c.S(1), c.S(2), c.S(2), col);
                    }
                }
            }
            if (!typing) xBtn = okBtn = PmRect{};
            cx0 += 2 * bw + c.S(2) + pad;
        }
        // the mode indicator (1-2-3/G)
        int mw = mesa ? 0 : c.S(70);
        PmRect mi{r.x + r.w - mw - pad, r.y + pad, mw, bh};
        if (!mesa) {
            c.fill(mi.x, mi.y, mi.w, mi.h, PM_PALEGRAY);
            c.bevel(mi.x, mi.y, mi.w, mi.h, false);
            c.textCentered(mi.x, mi.y + (bh - c.fontHeight(PMF_SYSTEM)) / 2, mi.w, modeName(), PMF_SYSTEM_BOLD, PM_BLACK);
        }
        // the contents box
        PmRect cb{cx0, r.y + pad, mi.x - pad - cx0, bh};
        c.fill(cb.x, cb.y, cb.w, cb.h, PM_WHITE);
        c.bevel(cb.x, cb.y, cb.w, cb.h, false);
        int ty = cb.y + (bh - c.fontHeight(PMF_SYSTEM)) / 2;
        if (w && w->kind == 0 && w->mode != pmsheet::M_READY) {
            const std::u32string& buf = w->buf;
            int caret = w->caret;
            std::u32string pre = buf.substr(0, caret);
            int scroll = 0, room = cb.w - c.S(12);
            while (c.textWidth(pre.substr(scroll), PMF_SYSTEM) > room && scroll < (int)pre.size()) ++scroll;
            std::u32string shown = buf.substr(scroll);
            c.clip(cb.x + 1, cb.y + 1, cb.w - 2, cb.h - 2);
            c.text(cb.x + c.S(4), ty, shown, PMF_SYSTEM, PM_BLACK);
            if (c.caretOn && !dlg && !mb.isActive()) {
                int cx = cb.x + c.S(4) + c.textWidth(buf.substr(scroll, caret - scroll), PMF_SYSTEM);
                c.fill(cx, cb.y + c.S(3), std::max(1, c.S(1)), cb.h - c.S(6), PM_BLACK);
            }
            c.unclip();
        } else if (w && w->kind == 0) {
            if (File* f = fileOf(*w)) {
                std::u32string t = w->contents(f->sh);
                c.text(cb.x + c.S(4), ty, t, PMF_SYSTEM, PM_BLACK, cb.w - c.S(8));
            }
        }
    }
    // Mesa's tool bar: buttons drawn as small pictures and labels
    void drawToolBar(Canvas& c) {
        PmRect r = toolBar;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
        int x = r.x + c.S(6), y = r.y + c.S(3), h = r.h - c.S(6);
        struct B {
            const char32_t* t;
            int cmd;
            int gap;
        };
        static const B bs[] = {{U"New", C_NEW, 0},     {U"Open", C_OPEN, 0},    {U"Save", C_SAVE, 0},     {U"Print", C_PRINTER, 8},
                               {U"Cut", C_CLIPCUT, 0}, {U"Copy", C_CLIPCOPY, 0}, {U"Paste", C_CLIPPASTE, 8},
                               {U"Sum", C_AUTOSUM, 8}, {U"$", C_FMTCUR, 0},    {U"%", C_FMTPCT, 0},      {U",", C_FMTCOMMA, 8},
                               {U"L", C_ALIGNL, 0},    {U"C", C_ALIGNC, 0},     {U"R", C_ALIGNR, 8},
                               {U"A-Z", C_SORTA, 0}, {U"Z-A", C_SORTD, 8}, {U"Chart", C_GVIEW, 0}};
        for (const B& b : bs) {
            int w = std::max(h, c.textWidth(b.t, PMF_SMALL) + c.S(10));
            if (x + w > r.x + r.w - c.S(4)) break;
            c.fill(x, y, w, h, PM_PALEGRAY);
            c.bevel(x, y, w, h, true);
            int f = b.t[1] == 0 ? PMF_SYSTEM_BOLD : PMF_SMALL;
            uint32_t col = b.cmd == C_AUTOSUM ? 0x000080 : b.cmd == C_FMTCUR ? 0x006000 : PM_BLACK;
            c.textCentered(x, y + (h - c.fontHeight(f)) / 2, w, b.t, f, col);
            if (b.cmd == C_ALIGNL || b.cmd == C_ALIGNC || b.cmd == C_ALIGNR) {
                // alignment: lines instead of the letter
                c.fill(x + 2, y + 2, w - 4, h - 4, PM_PALEGRAY);
                for (int i = 0; i < 3; ++i) {
                    int lw = i == 1 ? (w - 8) * 2 / 3 : w - 8;
                    int lx = b.cmd == C_ALIGNL ? x + 4 : b.cmd == C_ALIGNC ? x + (w - lw) / 2 : x + w - 4 - lw;
                    c.fill(lx, y + h / 2 - c.S(5) + i * c.S(4), lw, std::max(1, c.S(1)), PM_BLACK);
                }
            }
            tools.push_back({{x, y, w, h}, b.cmd});
            x += w + c.S(2) + c.S(b.gap);
        }
    }
    void drawStatus(Canvas& c) {
        PmRect r = status;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y, r.w, 1, PM_WHITE);
        int ty = r.y + (r.h - c.fontHeight(PMF_SMALL)) / 2;
        std::u32string left = msg;
        if (left.empty()) {
            File* f = curFile();
            if (f) left = fromW(f->path.empty() ? std::wstring() : f->path);
            if (f && f->path.empty()) left = fileName(*f);
        }
        c.text(r.x + c.S(6), ty, left, PMF_SMALL, msg.empty() ? PM_BLACK : 0x800000, r.w / 2);
        std::u32string ind;
        Sheet* s = sh();
        if (s && s->needCalc) ind += U"Calc   ";
        if (s && s->circular) ind += U"Circ   ";
        if (active() && active()->endMode) ind += U"End   ";
        if (A.capsLock()) ind += U"Caps   ";
        ind += fromW(A.dateTime(true, true));
        c.text(r.x + r.w - c.S(8) - c.textWidth(ind, PMF_SMALL), ty, ind, PMF_SMALL, PM_BLACK);
    }

    // ---------------------------------------------------------------- windows
    PmRect winRect(const Win& w) const {
        if (w.max) return desk;
        int x = desk.x + (int)(w.fx * desk.w), y = desk.y + (int)(w.fy * desk.h);
        int ww = std::max(120, (int)(w.fw * desk.w)), hh = std::max(90, (int)(w.fh * desk.h));
        return {x, y, std::min(ww, desk.x + desk.w - x), std::min(hh, desk.y + desk.h - y)};
    }
    void drawWin(Canvas& c, int i, bool isActive) {
        if ((int)geo.size() < (int)S.wins.size()) geo.resize(S.wins.size());
        Win& w = S.wins[i];
        Geo& g = geo[i];
        File* f = fileOf(w);
        if (!f) return;
        PmRect r = winRect(w);
        g.frame = r;
        c.clip(desk.x, desk.y, desk.w, desk.h);
        int b = c.S(3), th = c.fontHeight(PMF_SYSTEM) + c.S(6);
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.frame(r.x, r.y, r.w, r.h, PM_BLACK);
        c.bevel(r.x + 1, r.y + 1, r.w - 2, r.h - 2, true);
        g.title = {r.x + b, r.y + b, r.w - 2 * b, th};
        c.fill(g.title.x, g.title.y, g.title.w, g.title.h, isActive ? PM_ACTIVETITLE : PM_INACTIVETITLE);
        std::u32string title = fileName(*f) + (w.kind == 1 ? (mesa ? U" - Chart" : U" - Graph") : U"") + (f->dirty ? U" *" : U"");
        c.textCentered(g.title.x, g.title.y + c.S(3), g.title.w, title, PMF_SYSTEM, PM_WHITE);
        // maximize and close buttons at the right of the title
        int bw = th - c.S(2);
        g.maxBtn = {g.title.x + g.title.w - bw, g.title.y + 1, bw, th - 2};
        g.closeBtn = {g.maxBtn.x - bw - c.S(2), g.title.y + 1, bw, th - 2};
        for (PmRect* q : {&g.maxBtn, &g.closeBtn}) {
            c.fill(q->x, q->y, q->w, q->h, PM_PALEGRAY);
            c.bevel(q->x, q->y, q->w, q->h, true);
        }
        c.frame(g.maxBtn.x + bw / 4, g.maxBtn.y + bw / 4, bw / 2, bw / 2, PM_BLACK);
        c.fill(g.maxBtn.x + bw / 4, g.maxBtn.y + bw / 4, bw / 2, c.S(2), PM_BLACK);
        // the close button: an X
        for (int k = 0; k < bw / 2; ++k) {
            c.fill(g.closeBtn.x + bw / 4 + k, g.closeBtn.y + bw / 4 + k, c.S(2), c.S(1), PM_BLACK);
            c.fill(g.closeBtn.x + bw / 4 + k, g.closeBtn.y + bw / 4 + bw / 2 - k, c.S(2), c.S(1), PM_BLACK);
        }
        g.client = {r.x + b, g.title.y + th, r.w - 2 * b, r.h - 2 * b - th};
        if (w.kind == 1) pmsheet::drawChart(c, f->sh, g.client);
        else w.draw(c, f->sh, g.client, isActive);
        c.unclip();
    }
    // ================================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (dlg) {
            dlg->key(k);
            if (dlg && dlg->done) dlg.reset();
            return;
        }
        if (int r = mb.key(k)) {
            if (r > 0) command(r);
            return;
        }
        msg.clear();
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            int r = mb.altLetter(k.vk);
            if (r > 0) command(r);
            return;
        }
        Win* w = active();
        if (!w) return;
        if (k.ctrl && k.vk == VK_F6) {
            command(C_NEXTWIN);
            return;
        }
        if (w->kind == 1) {
            if (k.vk == VK_ESCAPE) command(C_CLOSEWIN);
            if (k.vk == VK_F1) command(C_KEYS);
            return;
        }
        File* f = fileOf(*w);
        bool ready = w->mode == pmsheet::M_READY;
        if (ready) {
            // the look's own keys first
            if (k.ctrl) {
                switch (k.vk) {
                    case VK_INSERT:
                    case 'C': command(C_CLIPCOPY); return;
                    case 'X': command(C_CLIPCUT); return;
                    case 'V': command(C_CLIPPASTE); return;
                    case 'S': command(C_SAVE); return;
                    case 'O': command(C_OPEN); return;
                    case 'N': command(C_NEW); return;
                    case 'P': command(C_PRINTER); return;
                }
            } else if (!k.alt) {
                switch (k.vk) {
                    case VK_DELETE:
                        if (k.shift) {
                            command(C_CLIPCUT);
                            return;
                        }
                        break;
                    case VK_INSERT:
                        if (k.shift) command(C_CLIPPASTE);
                        return;
                    case VK_F1: command(C_KEYS); return;
                    case VK_F3: command(mesa && !excel ? C_EXIT : C_NAME); return;
                    case VK_F12:
                        if (excel) {
                            command(k.shift ? C_SAVE : C_SAVEAS);
                            return;
                        }
                        break;
                    case VK_F5: command(C_GOTO); return;
                    case VK_F11: command(C_GVIEW); return;
                }
            }
        }
        bool changed = false;
        if (w->key(k, f->sh, msg, changed)) {
            if (changed) touched();
            if (!msg.empty()) A.beep();
        }
    }
    void onChar(char32_t ch) override {
        if (dlg) {
            dlg->ch(ch);
            return;
        }
        if (mb.isActive() || ch < 32) return;
        Win* w = active();
        if (!w || w->kind != 0) return;
        if (!mesa && w->mode == pmsheet::M_READY && !w->eatChar && (ch == U'/' || ch == U'<')) {   // the 1-2-3 menu key
            mb.focus = true;
            mb.sel = 0;
            return;
        }
        w->ch(ch, fileOf(*w)->sh);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (dlg) {
            dlg->mouse(x, y, ev);
            if (dlg && dlg->done) dlg.reset();
            return;
        }
        if (int r = mb.mouse(x, y, ev)) {
            if (r > 0) command(r);
            return;
        }
        if (!canvas) return;
        if (ev == ME_UP) {
            dragWin = -1;
            dragMode = 0;
            return;
        }
        if (ev == ME_MOVE) {
            if (dragMode == 1 && !S.wins.empty()) {
                Win& w = S.wins.back();
                w.fx = std::clamp(dragFx + (double)(x - dragX) / std::max(1, desk.w), 0.0, 0.9);
                w.fy = std::clamp(dragFy + (double)(y - dragY) / std::max(1, desk.h), 0.0, 0.9);
            } else if (dragMode == 2 && !S.wins.empty()) {
                bool changed = false;
                S.wins.back().mouse(x, y, true, fileOf(S.wins.back())->sh, msg, changed);
            }
            return;
        }
        if (frame.minBtn.in(x, y)) {
            A.minimize();
            return;
        }
        if (mesa && ev != ME_MOVE) {
            for (const Tool& t : tools)
                if (t.r.in(x, y)) {
                    command(t.cmd);
                    return;
                }
            if (Win* w = active()) {
                if (okBtn.in(x, y)) {
                    commitIfEntering();
                    return;
                }
                if (xBtn.in(x, y)) {
                    w->cancel();
                    return;
                }
            }
        }
        if (frame.maxBtn.in(x, y)) {
            A.toggleFullscreen();
            return;
        }
        for (int i = (int)S.wins.size() - 1; i >= 0; --i) {
            if (i >= (int)geo.size()) continue;
            if (!geo[i].frame.in(x, y)) continue;
            if (curMode() != pmsheet::M_READY && i != (int)S.wins.size() - 1) return;
            activate(i);
            Geo gg = geo[i];
            geo.erase(geo.begin() + i);
            geo.push_back(gg);
            Win& w = S.wins.back();
            if (gg.maxBtn.in(x, y)) {
                w.max = !w.max;
                return;
            }
            if (gg.closeBtn.in(x, y)) {
                command(C_CLOSEWIN);
                return;
            }
            if (gg.title.in(x, y)) {
                if (ev == ME_DBL) w.max = !w.max;
                else if (!w.max) {
                    dragMode = 1;
                    dragX = x;
                    dragY = y;
                    dragFx = w.fx;
                    dragFy = w.fy;
                }
                return;
            }
            if (w.kind != 0) return;
            if (w.scrollHit(*canvas, x, y)) return;
            bool changed = false;
            if (w.mouse(x, y, false, fileOf(w)->sh, msg, changed)) {
                if (changed) touched();
                if (w.mode == pmsheet::M_READY) dragMode = 2;
            }
            return;
        }
    }
    void onWheel(int lines) override {
        Win* w = active();
        if (w && w->kind == 0) w->wheel(lines);
    }

private:
    // ================================================================ menus
    void buildMenus() {
        if (excel) {
            buildExcelMenus();
            return;
        }
        if (mesa) {
            buildMesaMenus();
            return;
        }
        mb.menus = {
            {U"~Worksheet",
             {{U"~Global settings...", C_GLOBAL}, {U"", 0, U"", true}, {U"~Insert...", C_INSERT}, {U"~Delete...", C_DELETE},
              {U"~Column width...", C_COLWIDTH}, {U"~Hide columns", C_HIDECOL}, {U"~Show columns", C_SHOWCOL}, {U"", 0, U"", true},
              {U"~Erase...", C_ERASEWS}, {U"S~tatus...", C_STATUS}}},
            {U"~Range",
             {{U"~Format...", C_FORMAT}, {U"~Label alignment...", C_LABEL}, {U"~Erase", C_ERASE, U"Del"}, {U"~Name...", C_NAME, U"F3"},
              {U"", 0, U"", true}, {U"~Protect", C_PROTECT}, {U"~Unprotect", C_UNPROTECT}, {U"", 0, U"", true},
              {U"~Value...", C_VALUE}, {U"~Transpose...", C_TRANSPOSE}, {U"F~ill...", C_FILL}}},
            {U"~Copy", {}, C_COPY},
            {U"~Move", {}, C_MOVE},
            {U"~File",
             {{U"~New", C_NEW, U"Ctrl+N"}, {U"~Open...", C_OPEN, U"Ctrl+O"}, {U"~Save", C_SAVE, U"Ctrl+S"}, {U"Save ~as...", C_SAVEAS},
              {U"~Close", C_CLOSE}, {U"", 0, U"", true}, {U"~Import text...", C_IMPORT}, {U"~Export text...", C_EXPORT}}},
            {U"~Print", {{U"~Printer...", C_PRINTER, U"Ctrl+P"}, {U"~File...", C_PRINTFILE}}},
            {U"~Graph",
             {{U"~Type...", C_GTYPE}, {U"~Ranges...", C_GRANGES}, {U"T~itles...", C_GTITLES}, {U"~Options...", C_GOPTIONS},
              {U"", 0, U"", true}, {U"~View", C_GVIEW, U"F11"}, {U"R~eset", C_GRESET}}},
            {U"~Data", {{U"~Sort...", C_SORT}, {U"~Fill...", C_DFILL}}},
            {U"~Utility",
             {{U"~Calculate", C_CALC, U"F9"}, {U"~Recalculation...", C_RECALC}, {U"", 0, U"", true},
              {U"RetroWrite ~looks...", C_LOOKS, U"Ctrl+Shift+L"}, {U"RetroWrite ~settings...", C_SETTINGS, U"Ctrl+Shift+O"}}},
            {U"~Quit", {}, C_QUIT},
            {U"W~indow", {}},
            {U"~Help", {{U"~Keys help", C_KEYS, U"F1"}, {U"", 0, U"", true}, {U"~Product information", C_ABOUT}}},
        };
        mb.onOpen = [this](int m) {
            if (mb.menus[m].label == U"W~indow") {
                auto& it = mb.menus[m].items;
                it = {{U"~Tile", C_TILE}, {U"~Cascade", C_CASCADE}, {U"~Next window", C_NEXTWIN, U"Ctrl+F6"}, {U"C~lose window", C_CLOSEWIN},
                      {U"", 0, U"", true}};
                for (int i = 0; i < (int)S.wins.size(); ++i) {
                    File* f = fileOf(S.wins[i]);
                    if (!f) continue;
                    PmMenuItem mi{itou(i + 1) + U" " + fileName(*f) + (S.wins[i].kind ? U" - Graph" : U""), C_WINLIST + i};
                    mi.checked = i == (int)S.wins.size() - 1;
                    it.push_back(mi);
                }
            }
        };
        // the Window menu needs items to open
        mb.menus[10].items = {{U"~Tile", C_TILE}};
    }

    // Excel 2.2's menus: File Edit Formula Format Data Options Macro Window Help
    void buildExcelMenus() {
        PmMenuItem sep{U"", 0, U"", true};
        mb.menus = {
            {U"~File",
             {{U"~New...", C_NEW, U"Ctrl+N"}, {U"~Open...", C_OPEN, U"Ctrl+F12"}, {U"~Close", C_CLOSE}, sep, {U"~Save", C_SAVE, U"Shift+F12"},
              {U"Save ~As...", C_SAVEAS, U"F12"}, sep, {U"~Import Text...", C_IMPORT}, {U"E~xport Text...", C_EXPORT}, sep,
              {U"~Print...", C_PRINTER, U"Ctrl+Shift+F12"}, {U"Print to F~ile...", C_PRINTFILE}, sep, {U"E~xit", C_EXIT, U"Alt+F4"}}},
            {U"~Edit",
             {{U"Cu~t", C_CLIPCUT, U"Shift+Del"}, {U"~Copy", C_CLIPCOPY, U"Ctrl+Ins"}, {U"~Paste", C_CLIPPASTE, U"Shift+Ins"},
              {U"Cl~ear...", C_ERASE, U"Del"}, {U"Paste ~Special...", C_VALUE}, sep, {U"~Delete...", C_DELETE}, {U"~Insert...", C_INSERT},
              sep, {U"Copy ~To...", C_COPY}, {U"~Move To...", C_MOVE}, {U"T~ranspose...", C_TRANSPOSE}}},
            {U"Fo~rmula",
             {{U"~Define Name...", C_NAME}, {U"~Goto...", C_GOTO, U"F5"}, sep, {U"Calculate ~Now", C_CALC, U"F9"}}},
            {U"F~ormat",
             {{U"~Number...", C_FORMAT}, {U"~Alignment...", C_LABEL}, {U"~Column Width...", C_COLWIDTH}, sep, {U"~Hide Columns", C_HIDECOL},
              {U"~Unhide Columns", C_SHOWCOL}, sep, {U"Cell ~Protection: Locked", C_PROTECT}, {U"Cell Protection: Un~locked", C_UNPROTECT}}},
            {U"~Data", {{U"~Sort...", C_SORT}, {U"S~eries...", C_DFILL}}},
            {U"~Chart",
             {{U"~New Chart", C_GVIEW, U"F11"}, sep, {U"~Gallery...", C_GTYPE}, {U"~Ranges...", C_GRANGES}, {U"~Titles...", C_GTITLES},
              {U"~Legend and Axes...", C_GOPTIONS}, {U"~Clear Chart", C_GRESET}}},
            {U"O~ptions",
             {{U"~Calculation...", C_RECALC}, {U"~Workspace...", C_GLOBAL}, {U"Sheet ~Status...", C_STATUS}, {U"~Erase Sheet...", C_ERASEWS},
              sep, {U"RetroWrite ~looks...", C_LOOKS, U"Ctrl+Shift+L"}, {U"RetroWrite ~settings...", C_SETTINGS, U"Ctrl+Shift+O"}}},
            {U"~Window", {}},
            {U"~Help", {{U"~Keyboard...", C_KEYS, U"F1"}, sep, {U"~About Microsoft Excel...", C_ABOUT}}},
        };
        mb.onOpen = [this](int m) {
            if (mb.menus[m].label != U"~Window") return;
            auto& it = mb.menus[m].items;
            it = {{U"~Arrange All", C_TILE}, {U"~Cascade", C_CASCADE}, {U"~Next Window", C_NEXTWIN, U"Ctrl+F6"}, {U"C~lose Window", C_CLOSEWIN},
                  {U"", 0, U"", true}};
            for (int i = 0; i < (int)S.wins.size(); ++i) {
                File* f = fileOf(S.wins[i]);
                if (!f) continue;
                PmMenuItem mi{itou(i + 1) + U" " + fileName(*f) + (S.wins[i].kind ? U" - Chart" : U""), C_WINLIST + i};
                mi.checked = i == (int)S.wins.size() - 1;
                it.push_back(mi);
            }
        };
        mb.menus[7].items = {{U"~Arrange All", C_TILE}};
    }
    void buildMesaMenus() {
        PmMenuItem sep{U"", 0, U"", true};
        mb.menus = {
            {U"~File",
             {{U"~New", C_NEW, U"Ctrl+N"}, {U"~Open...", C_OPEN, U"Ctrl+O"}, {U"~Save", C_SAVE, U"Ctrl+S"}, {U"Save ~as...", C_SAVEAS},
              {U"~Close", C_CLOSE}, sep, {U"~Import text...", C_IMPORT}, {U"~Export text...", C_EXPORT}, sep,
              {U"~Print...", C_PRINTER, U"Ctrl+P"}, {U"Print to ~file...", C_PRINTFILE}, sep, {U"E~xit", C_EXIT, U"F3"}}},
            {U"~Edit",
             {{U"Cu~t", C_CLIPCUT, U"Shift+Del"}, {U"~Copy", C_CLIPCOPY, U"Ctrl+Ins"}, {U"~Paste", C_CLIPPASTE, U"Shift+Ins"},
              {U"Cl~ear", C_ERASE, U"Del"}, sep, {U"~Insert rows or columns...", C_INSERT}, {U"~Delete rows or columns...", C_DELETE}, sep,
              {U"Copy ~to...", C_COPY}, {U"~Move to...", C_MOVE}, {U"Paste ~values...", C_VALUE}, {U"T~ranspose...", C_TRANSPOSE}, sep,
              {U"~Go to...", C_GOTO, U"F5"}}},
            {U"F~ormat",
             {{U"~Number...", C_FORMAT}, {U"~Alignment...", C_LABEL}, {U"~Column width...", C_COLWIDTH}, sep,
              {U"~Hide columns", C_HIDECOL}, {U"~Show columns", C_SHOWCOL}, sep, {U"~Protect", C_PROTECT}, {U"~Unprotect", C_UNPROTECT},
              sep, {U"~Defaults...", C_GLOBAL}}},
            {U"~Data", {{U"~Sort...", C_SORT}, {U"~Fill series...", C_DFILL}, {U"~Names...", C_NAME}}},
            {U"~Chart",
             {{U"~View chart", C_GVIEW, U"F11"}, sep, {U"~Type...", C_GTYPE}, {U"~Ranges...", C_GRANGES}, {U"T~itles...", C_GTITLES},
              {U"~Options...", C_GOPTIONS}, {U"R~eset", C_GRESET}}},
            {U"~Tools",
             {{U"~Recalculate", C_CALC, U"F9"}, {U"Recalculation ~options...", C_RECALC}, {U"~Workbook status...", C_STATUS},
              {U"~Erase workbook...", C_ERASEWS}, sep, {U"RetroWrite ~looks...", C_LOOKS, U"Ctrl+Shift+L"},
              {U"RetroWrite ~settings...", C_SETTINGS, U"Ctrl+Shift+O"}}},
            {U"~Window", {}},
            {U"~Help", {{U"~Keys help", C_KEYS, U"F1"}, sep, {U"~About Mesa 2", C_ABOUT}}},
        };
        mb.onOpen = [this](int m) {
            if (mb.menus[m].label != U"~Window") return;
            auto& it = mb.menus[m].items;
            it = {{U"~Tile", C_TILE}, {U"~Cascade", C_CASCADE}, {U"~Next window", C_NEXTWIN, U"Ctrl+F6"}, {U"C~lose window", C_CLOSEWIN},
                  {U"", 0, U"", true}};
            for (int i = 0; i < (int)S.wins.size(); ++i) {
                File* f = fileOf(S.wins[i]);
                if (!f) continue;
                PmMenuItem mi{itou(i + 1) + U" " + fileName(*f) + (S.wins[i].kind ? U" - Chart" : U""), C_WINLIST + i};
                mi.checked = i == (int)S.wins.size() - 1;
                it.push_back(mi);
            }
        };
        mb.menus[6].items = {{U"~Tile", C_TILE}};
    }

    // ---------------------------------------------------------------- dialogs
    struct Field {
        int kind = 0;          // 0 entry, 1 check, 2 list
        std::u32string label, text;
        bool checked = false;
        std::vector<std::u32string> items;
        int sel = 0;
    };
    // a dialog of labelled fields; done(the dialog) on OK
    void form(const std::u32string& title, std::vector<Field> fields, std::function<void(PmDialog&)> done, int width = 380) {
        auto d = std::make_unique<PmDialog>();
        d->title = title;
        d->w = width;
        int y = 12, lw = 130;
        for (int i = 0; i < (int)fields.size(); ++i) {
            const Field& f = fields[i];
            if (f.kind == 1) {
                PmCtl c;
                c.kind = PmCtl::CHECK;
                c.id = 100 + i;
                c.text = f.label;
                c.checked = f.checked;
                c.r = {lw + 12, y, width - lw - 24, 20};
                d->add(c);
                y += 26;
                continue;
            }
            PmCtl l;
            l.kind = PmCtl::STATIC;
            l.text = f.label;
            l.r = {12, y + 3, lw, 16};
            d->add(l);
            PmCtl c;
            c.id = 100 + i;
            if (f.kind == 2) {
                c.kind = PmCtl::LIST;
                c.items = f.items;
                c.sel = f.sel;
                int h = std::min(150, (int)f.items.size() * 18 + 6);
                c.r = {lw + 12, y, width - lw - 24, h};
                d->add(c);
                y += h + 8;
            } else {
                c.kind = PmCtl::ENTRY;
                c.text = f.text;
                c.cur = (int)f.text.size();
                c.r = {lw + 12, y, width - lw - 24, 22};
                d->add(c);
                y += 30;
            }
        }
        y += 6;
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"OK";
        ok.isDefault = true;
        ok.r = {12, y, 80, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {102, y, 80, 28};
        d->add(ca);
        d->h = y + 40;
        d->onCommand = [done](PmDialog& dd, int id) {
            if (id >= 100) id = 10;   // Enter in a list: OK
            dd.done = true;
            if (id == 10) done(dd);
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    static std::string fld(PmDialog& d, int i) { return S8(d.byId(100 + i)->text); }
    static bool chk(PmDialog& d, int i) { return d.byId(100 + i)->checked; }
    static int lsel(PmDialog& d, int i) { return d.byId(100 + i)->sel; }
    void message(const std::u32string& title, const std::u32string& t) { dlg = pmMessageBox(title, t, {U"OK"}, nullptr); }
    bool range(const std::string& text, Range& r) {
        Sheet* s = sh();
        if (!s || !s->rangeOf(text, r)) {
            message(app(), U"Invalid range: " + U8(text));
            return false;
        }
        return true;
    }

    // ---------------------------------------------------------------- formats
    static const std::vector<std::u32string>& formatNames() {
        static const std::vector<std::u32string> v = {U"General", U"Fixed", U"Scientific", U"Currency", U",  (Comma)", U"Percent",
                                                      U"+/-", U"Date (DD-MMM-YY)", U"Date (DD-MMM)", U"Date (MMM-YY)",
                                                      U"Date (MM/DD/YY)", U"Time (HH:MM AM/PM)", U"Text", U"Hidden", U"Reset"};
        return v;
    }
    static uint8_t formatByte(int i, int dec) {
        dec = std::clamp(dec, 0, 15);
        switch (i) {
            case 0: return sheet::F_GENERAL;
            case 1: return (uint8_t)(sheet::F_FIXED | dec);
            case 2: return (uint8_t)(sheet::F_SCI | dec);
            case 3: return (uint8_t)(sheet::F_CURRENCY | dec);
            case 4: return (uint8_t)(sheet::F_COMMA | dec);
            case 5: return (uint8_t)(sheet::F_PERCENT | dec);
            case 6: return sheet::F_PLUSMINUS;
            case 7: return sheet::F_D1;
            case 8: return sheet::F_D2;
            case 9: return sheet::F_D3;
            case 10: return sheet::F_D4;
            case 11: return sheet::F_D7;
            case 12: return sheet::F_TEXT;
            case 13: return sheet::F_HIDDEN;
        }
        return sheet::F_DEFAULT;
    }

    // ---------------------------------------------------------------- files
    std::wstring dir;
    void fileDialog(bool saving, const std::wstring& suggest, std::function<void(const std::wstring&)> done) {
        if (dir.empty()) dir = S.dir;
        auto d = std::make_unique<PmDialog>();
        d->title = saving ? U"File Save As" : U"File Open";
        d->w = 460;
        d->h = 300;
        auto st = [&](int x, int y, int w, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {x, y, w, 16};
            d->add(c);
        };
        st(12, 10, 300, mesa ? U"File name (.WK1 .WKS .WQ1 .WG1 .CSV):" : U"File name (.WG1 .WK1 .WKS .WQ1 .CSV):");
        PmCtl en;
        en.kind = PmCtl::ENTRY;
        en.id = 1;
        en.r = {12, 28, 436, 22};
        en.text = fromW(suggest);
        en.cur = (int)en.text.size();
        d->add(en);
        PmCtl dl;
        dl.kind = PmCtl::STATIC;
        dl.id = 9;
        dl.r = {12, 58, 436, 16};
        d->add(dl);
        st(12, 80, 200, U"Directories:");
        st(236, 80, 200, U"Files:");
        PmCtl dirs;
        dirs.kind = PmCtl::LIST;
        dirs.id = 2;
        dirs.r = {12, 98, 212, 150};
        d->add(dirs);
        PmCtl files = dirs;
        files.id = 3;
        files.r = {236, 98, 212, 150};
        d->add(files);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"OK";
        ok.isDefault = true;
        ok.r = {12, 262, 80, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {102, 262, 80, 28};
        d->add(ca);
        auto fill = [this](PmDialog& dd) {
            dd.byId(9)->text = fromW(dir);
            PmCtl* ds = dd.byId(2);
            PmCtl* fs = dd.byId(3);
            ds->items.clear();
            fs->items.clear();
            ds->items.push_back(U"..");
            for (const std::wstring& dr : listDrives()) ds->items.push_back(U"[" + fromW(dr) + U"]");
            for (const DirEntry& de : listDir(dir, L"*")) {
                if (de.name == L"." || de.name == L"..") continue;
                if (de.dir) ds->items.push_back(fromW(de.name));
                else {
                    std::wstring e = extOf(de.name);
                    if (e == L".wg1" || e == L".wk1" || e == L".wks" || e == L".wq1" || e == L".csv" || e == L".prn")
                        fs->items.push_back(fromW(de.name));
                }
            }
            ds->sel = ds->top = fs->sel = fs->top = 0;
        };
        fill(*d);
        d->onChange = [](PmDialog& dd, int id) {
            if (id == 3 && !dd.byId(3)->items.empty()) {
                PmCtl* e = dd.byId(1);
                e->text = dd.byId(3)->items[dd.byId(3)->sel];
                e->cur = (int)e->text.size();
            }
        };
        d->onCommand = [this, fill, done](PmDialog& dd, int id) {
            if (id == 11) {
                dd.done = true;
                return;
            }
            if (id == 2) {
                PmCtl* ds = dd.byId(2);
                if (ds->items.empty()) return;
                std::u32string it = ds->items[ds->sel];
                if (it == U"..") dir = dirOf(dir).empty() ? dir : dirOf(dir);
                else if (it.size() > 2 && it[0] == U'[') dir = toW(it.substr(1, it.size() - 2));
                else dir = dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + toW(it);
                fill(dd);
                return;
            }
            std::u32string nm = dd.byId(1)->text;
            if (id == 3 && !dd.byId(3)->items.empty()) nm = dd.byId(3)->items[dd.byId(3)->sel];
            if (nm.empty()) return;
            std::wstring p = toW(nm);
            if (!(p.size() > 1 && (p[1] == L':' || p[0] == L'\\'))) p = dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + p;
            if (extOf(p).empty()) p += mesa ? L".WK1" : L".WG1";
            dd.done = true;
            done(p);
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    bool loadFile(const std::wstring& p, Sheet& s, std::string& err) {
        std::string bytes;
        if (!readAll(p, bytes)) {
            err = "File not found";
            return false;
        }
        if (isText(p)) {
            s = Sheet();
            s.loadCSV(bytes, 0, 0, false);
            return true;
        }
        return s.loadWK1(bytes, err);
    }
    void openPath(const std::wstring& p) {
        // already on the desktop: bring it forward
        for (int i = 0; i < (int)S.files.size(); ++i)
            if (S.files[i] && lowerW(S.files[i]->path) == lowerW(p))
                for (int k = 0; k < (int)S.wins.size(); ++k)
                    if (S.wins[k].file == i && S.wins[k].kind == 0) {
                        activate(k);
                        return;
                    }
        auto f = std::make_unique<File>();
        std::string err;
        if (!loadFile(p, f->sh, err)) {
            message(U"File Open", U"The file could not be opened.\n" + U8(err));
            return;
        }
        f->path = p;
        S.dir = dirOf(p);
        A.addRecent(p);
        // an empty untitled window is replaced
        Win* w = active();
        File* cf = curFile();
        if (w && w->kind == 0 && cf && cf->path.empty() && !cf->dirty && cf->sh.empty()) {
            int fi = w->file;
            S.files[fi] = std::move(f);
            w->curC = S.files[fi]->sh.curC;
            w->curR = S.files[fi]->sh.curR;
            w->topR = w->leftC = 0;
            w->sel = false;
            return;
        }
        S.files.push_back(std::move(f));
        Win nw;
        nw.file = (int)S.files.size() - 1;
        nw.worksStyle = mesa;
        S.wins.push_back(nw);
        cascadeLast();
    }
    bool saveFile(File& f, const std::wstring& p) {
        std::wstring e = extOf(p);
        std::string data = isText(p) ? f.sh.saveCSV(f.sh.extent()) : f.sh.saveWK1(e == L".wq1");
        if (!writeAll(p, data)) {
            message(U"File Save", U"The file could not be written:\n" + fromW(p));
            return false;
        }
        f.path = p;
        f.dirty = false;
        A.addRecent(p);
        msg = U"Saved " + fromW(p);
        return true;
    }
    void saveAs(File& f, std::function<void()> then = nullptr) {
        int fi = -1;
        for (int i = 0; i < (int)S.files.size(); ++i)
            if (S.files[i].get() == &f) fi = i;
        fileDialog(true, f.path.empty() ? toW(fileName(f)) : fileNameOf(f.path), [this, fi, then](const std::wstring& p) {
            if (fi < 0 || fi >= (int)S.files.size() || !S.files[fi]) return;
            if (saveFile(*S.files[fi], p) && then) then();
        });
    }
    // ask about one changed file; then() when it is saved or let go
    void askSave(File& f, std::function<void()> then) {
        if (!f.dirty) {
            then();
            return;
        }
        int fi = -1;
        for (int i = 0; i < (int)S.files.size(); ++i)
            if (S.files[i].get() == &f) fi = i;
        dlg = pmMessageBox(app(), U"The worksheet " + fileName(f) + U" has changed.\nSave the changes?", {U"~Yes", U"~No", U"Cancel"},
                           [this, fi, then](int b) {
                               if (fi < 0 || !S.files[fi]) return;
                               File& ff = *S.files[fi];
                               if (b == 0) {
                                   if (ff.path.empty()) saveAs(ff, then);
                                   else if (saveFile(ff, ff.path)) then();
                               } else if (b == 1) {
                                   ff.dirty = false;
                                   then();
                               }
                           });
    }
    void closeActive() {
        Win* w = active();
        if (!w) return;
        int fi = w->file;
        if (w->kind == 1) {
            S.wins.pop_back();
            if (!geo.empty()) geo.pop_back();
            return;
        }
        File* f = fileOf(*w);
        askSave(*f, [this, fi] {
            // the file's windows go, and the file
            for (int i = (int)S.wins.size() - 1; i >= 0; --i)
                if (S.wins[i].file == fi) S.wins.erase(S.wins.begin() + i);
            geo.clear();
            S.files[fi].reset();
            if (S.wins.empty()) newFile();
        });
    }
    void quitAll() {
        for (auto& f : S.files)
            if (f && f->dirty) {
                askSave(*f, [this] { quitAll(); });
                return;
            }
        A.quit();
    }
    void adoptDocument() {
        // a worksheet opened from Explorer / the command line comes onto the desktop
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastPath) return;
        lastDoc = e.doc.get();
        lastPath = e.doc->path;
        std::wstring x = extOf(e.doc->path);
        if (x != L".wg1" && x != L".wk1" && x != L".wks" && x != L".wq1") return;
        std::wstring p = e.doc->path;
        openPath(p);
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }
    const Document* lastDoc = nullptr;
    std::wstring lastPath;

    // ---------------------------------------------------------------- the commands
    void command(int id) {
        mb.close();
        if (id != C_GOTO && id != C_CLIPCOPY && id != C_CLIPPASTE) commitIfEntering();
        Win* w = active();
        Sheet* s = sh();
        if (id >= C_WINLIST) {
            activate(id - C_WINLIST);
            return;
        }
        switch (id) {
            // ---- Worksheet
            case C_GLOBAL: {
                if (!s) return;
                int fi = 0;
                uint8_t g = s->globalFmt;
                int dec = g & 0x0F;
                switch (g & 0x70) {
                    case sheet::F_FIXED: fi = 1; break;
                    case sheet::F_SCI: fi = 2; break;
                    case sheet::F_CURRENCY: fi = 3; break;
                    case sheet::F_COMMA: fi = 4; break;
                    case sheet::F_PERCENT: fi = 5; break;
                    default: fi = 0;
                }
                std::vector<std::u32string> fn(formatNames().begin(), formatNames().end() - 1);
                Field f1{2, U"Format:"};
                f1.items = fn;
                f1.sel = fi;
                Field f2{0, U"Decimal places:", itou(dec)};
                Field f3{0, U"Column width:", itou(s->globalWidth)};
                Field f4{2, U"Label alignment:"};
                f4.items = {U"Left", U"Right", U"Center"};
                f4.sel = s->labelPrefix == '"' ? 1 : s->labelPrefix == '^' ? 2 : 0;
                Field f5{1, U"Automatic recalculation"};
                f5.checked = s->autoCalc;
                Field f6{1, U"Zero suppression"};
                f6.checked = s->zeroBlank;
                Field f7{1, U"Protection"};
                f7.checked = s->protect;
                form(U"Worksheet Global Settings", {f1, f2, f3, f4, f5, f6, f7}, [this](PmDialog& d) {
                    Sheet* s2 = sh();
                    if (!s2) return;
                    s2->globalFmt = formatByte(lsel(d, 0), std::atoi(fld(d, 1).c_str()));
                    int cw = std::atoi(fld(d, 2).c_str());
                    if (cw >= 1 && cw <= 240) s2->globalWidth = cw;
                    s2->labelPrefix = "'\"^"[std::clamp(lsel(d, 3), 0, 2)];
                    s2->autoCalc = chk(d, 4);
                    s2->zeroBlank = chk(d, 5);
                    s2->protect = chk(d, 6);
                    touched();
                }, 400);
                return;
            }
            case C_INSERT:
            case C_DELETE: {
                if (!s) return;
                Field f1{2, U"Insert:"};
                if (id == C_DELETE) f1.label = U"Delete:";
                f1.items = {U"Rows", U"Columns"};
                Field f2{0, U"Range:", U8(selText())};
                form(id == C_INSERT ? U"Worksheet Insert" : U"Worksheet Delete", {f1, f2}, [this, id](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 1), r)) return;
                    Sheet* s2 = sh();
                    bool rows = lsel(d, 0) == 0;
                    if (id == C_INSERT) {
                        if (rows) s2->insertRows(r.r1, r.rows());
                        else s2->insertCols(r.c1, r.cols());
                    } else {
                        if (rows) s2->deleteRows(r.r1, r.rows());
                        else s2->deleteCols(r.c1, r.cols());
                    }
                    if (Win* w2 = active()) w2->sel = false;
                    touched();
                });
                return;
            }
            case C_COLWIDTH: {
                if (!s || !w) return;
                Field f1{0, U"Width (1-240):", itou(s->colWidth(w->curC) ? s->colWidth(w->curC) : s->globalWidth)};
                Field f2{0, U"Columns:", U8(selText())};
                Field f3{1, U"Reset to the global width"};
                form(U"Worksheet Column Width", {f1, f2, f3}, [this](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 1), r)) return;
                    int cw = chk(d, 2) ? 0 : std::atoi(fld(d, 0).c_str());
                    if (!chk(d, 2) && (cw < 1 || cw > 240)) return;
                    for (int col = r.c1; col <= r.c2; ++col) sh()->setWidth(col, cw);
                    touched();
                });
                return;
            }
            case C_HIDECOL:
                if (!s || !w) return;
                for (int col = selection(*w).c1; col <= selection(*w).c2; ++col) s->hidden[col] = true;
                w->sel = false;
                while (w->curC < sheet::MAXCOL - 1 && s->hidden[w->curC]) ++w->curC;
                touched();
                return;
            case C_SHOWCOL:
                if (!s) return;
                for (int col = 0; col < sheet::MAXCOL; ++col) s->hidden[col] = false;
                touched();
                return;
            case C_ERASEWS:
                if (!s) return;
                dlg = pmMessageBox(U"Worksheet Erase", U"Erase the whole worksheet?", {U"~No", U"~Yes"}, [this](int b) {
                    if (b != 1) return;
                    if (Sheet* s2 = sh()) {
                        s2->clear();
                        touched();
                    }
                    if (Win* w2 = active()) {
                        w2->curC = w2->curR = w2->topR = w2->leftC = 0;
                        w2->sel = false;
                    }
                });
                return;
            case C_STATUS: {
                if (!s) return;
                Range e = s->extent();
                MEMORYSTATUSEX ms{sizeof ms};
                GlobalMemoryStatusEx(&ms);
                message(U"Worksheet Status",
                        U"Recalculation: " + std::u32string(s->autoCalc ? U"Automatic, natural order" : U"Manual") + U"\n" +
                            U"Cells in use: " + itou((int)s->cells.size()) + U"   last cell " + U8(sheet::cellName(e.c2, e.r2)) + U"\n" +
                            U"Circular reference: " + (s->circular ? U"yes" : U"none") + U"\n" + U"Global format: " +
                            U8(sheet::formatTag(s->globalFmt)) + U"   column width " + itou(s->globalWidth) + U"\n" +
                            U"Available memory: " + itou((int)(ms.ullAvailPhys / (1024 * 1024))) + U" MB");
                return;
            }
            // ---- Range
            case C_FORMAT: {
                if (!s) return;
                Field f1{2, U"Format:"};
                f1.items = formatNames();
                Field f2{0, U"Decimal places:", U"2"};
                Field f3{0, U"Range:", U8(selText())};
                form(U"Range Format", {f1, f2, f3}, [this](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 2), r)) return;
                    sh()->formatRange(r, formatByte(lsel(d, 0), std::atoi(fld(d, 1).c_str())));
                    touched();
                }, 400);
                return;
            }
            case C_LABEL: {
                Field f1{2, U"Alignment:"};
                f1.items = {U"Left", U"Right", U"Center"};
                Field f2{0, U"Range:", U8(selText())};
                form(U"Range Label Alignment", {f1, f2}, [this](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 1), r)) return;
                    sh()->labelRange(r, "'\"^"[std::clamp(lsel(d, 0), 0, 2)]);
                    touched();
                });
                return;
            }
            case C_ERASE:
                if (!s || !w) return;
                s->eraseRange(selection(*w));
                touched();
                return;
            case C_NAME: {
                if (!s) return;
                Field f1{0, U"Name:"};
                Field f2{0, U"Range:", U8(selText())};
                Field f3{2, U"Names:"};
                for (auto& n : s->names) f3.items.push_back(U8(n.name + "   " + sheet::rangeName(n.r)));
                if (f3.items.empty()) f3.items.push_back(U"(none)");
                Field f4{1, U"Delete the name instead"};
                form(U"Range Name", {f1, f2, f3, f4}, [this](PmDialog& d) {
                    Sheet* s2 = sh();
                    std::string nm = fld(d, 0);
                    for (auto& ch : nm) ch = (char)std::toupper((unsigned char)ch);
                    if (nm.empty() && !s2->names.empty() && lsel(d, 2) < (int)s2->names.size()) nm = s2->names[lsel(d, 2)].name;
                    if (nm.empty()) return;
                    int at = s2->findName(nm);
                    if (chk(d, 3)) {
                        if (at >= 0) s2->names.erase(s2->names.begin() + at);
                    } else {
                        Range r;
                        if (!range(fld(d, 1), r)) return;
                        if (at >= 0) s2->names[at].r = r;
                        else s2->names.push_back({nm, r});
                    }
                    touched();
                }, 420);
                return;
            }
            case C_PROTECT:
            case C_UNPROTECT:
                if (!s || !w) return;
                s->protectRange(selection(*w), id == C_PROTECT);
                touched();
                return;
            case C_VALUE:
            case C_TRANSPOSE:
            case C_COPY:
            case C_MOVE: {
                if (!s || !w) return;
                const char32_t* t = id == C_VALUE ? U"Range Value" : id == C_TRANSPOSE ? U"Range Transpose" : id == C_COPY ? U"Copy" : U"Move";
                Field f1{0, U"From:", U8(selText())};
                Field f2{0, U"To:", U8(sheet::cellName(w->curC, w->curR))};
                form(t, {f1, f2}, [this, id](PmDialog& d) {
                    Range from, to;
                    if (!range(fld(d, 0), from) || !range(fld(d, 1), to)) return;
                    Sheet* s2 = sh();
                    if (id == C_VALUE) s2->valuesOf(from, to.c1, to.r1);
                    else if (id == C_TRANSPOSE) s2->transpose(from, to.c1, to.r1);
                    else if (id == C_COPY) s2->copyTo(from, to);
                    else s2->move(from, to.c1, to.r1);
                    if (Win* w2 = active()) w2->sel = false;
                    touched();
                });
                return;
            }
            case C_FILL:
            case C_DFILL: {
                Field f1{0, U"Range:", U8(selText())};
                Field f2{0, U"Start:", U"0"};
                Field f3{0, U"Step:", U"1"};
                Field f4{0, U"Stop:", U"8191"};
                form(U"Data Fill", {f1, f2, f3, f4}, [this](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 0), r)) return;
                    sh()->fill(r, std::atof(fld(d, 1).c_str()), std::atof(fld(d, 2).c_str()), std::atof(fld(d, 3).c_str()));
                    touched();
                });
                return;
            }
            // ---- File
            case C_NEW: newFile(); return;
            case C_OPEN: fileDialog(false, L"", [this](const std::wstring& p) { openPath(p); }); return;
            case C_SAVE: {
                File* f = curFile();
                if (!f) return;
                if (f->path.empty()) saveAs(*f);
                else saveFile(*f, f->path);
                return;
            }
            case C_SAVEAS:
                if (File* f = curFile()) saveAs(*f);
                return;
            case C_CLOSE:
            case C_CLOSEWIN: closeActive(); return;
            case C_IMPORT:
                fileDialog(false, L"", [this](const std::wstring& p) {
                    std::string bytes;
                    if (!readAll(p, bytes)) {
                        message(U"File Import", U"The file could not be read.");
                        return;
                    }
                    Win* w2 = active();
                    if (!w2 || !sh()) return;
                    sh()->loadCSV(bytes, w2->curC, w2->curR, false);
                    touched();
                });
                return;
            case C_EXPORT: {
                File* f = curFile();
                if (!f) return;
                std::wstring nm = f->path.empty() ? toW(fileName(*f)) : fileNameOf(f->path);
                size_t dot = nm.rfind(L'.');
                if (dot != std::wstring::npos) nm = nm.substr(0, dot);
                fileDialog(true, nm + L".CSV", [this](const std::wstring& p) {
                    Sheet* s2 = sh();
                    Win* w2 = active();
                    if (!s2 || !w2) return;
                    Range r = w2->sel ? selection(*w2) : s2->extent();
                    if (!writeAll(p, s2->saveCSV(r))) message(U"File Export", U"The file could not be written.");
                    else msg = U"Exported " + fromW(p);
                });
                return;
            }
            // ---- Print
            case C_PRINTER:
            case C_PRINTFILE: {
                if (!s || !w) return;
                Field f1{0, U"Range:", U8(w->sel ? selText() : sheet::rangeName(s->extent()))};
                Field f2{1, U"Cell formulas instead of values"};
                std::vector<Field> fs = {f1, f2};
                if (id == C_PRINTFILE) {
                    File* f = curFile();
                    std::wstring nm = f->path.empty() ? toW(fileName(*f)) : f->path;
                    size_t dot = nm.rfind(L'.');
                    if (dot != std::wstring::npos) nm = nm.substr(0, dot);
                    fs.push_back(Field{0, U"File:", fromW(nm) + U".PRN"});
                }
                form(id == C_PRINTER ? U"Print to Printer" : U"Print to File", fs, [this, id](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 0), r)) return;
                    auto lines = sh()->printLines(r, chk(d, 1));
                    std::string text;
                    for (auto& l : lines) text += l + "\n";
                    if (id == C_PRINTER) {
                        Editor* e = A.newDoc();
                        e->insertText(U8(text));
                        e->docHome(false);
                        e->doc->dirty = true;
                        msg = U"The report is in a new RetroWrite document (a word processor look prints it)";
                    } else {
                        std::string crlf;
                        for (auto& l : lines) crlf += l + "\r\n";
                        std::wstring p = toW(U8(fld(d, 2)));
                        if (!(p.size() > 1 && (p[1] == L':' || p[0] == L'\\'))) p = S.dir + L"\\" + p;
                        if (writeAll(p, crlf)) msg = U"Printed to " + fromW(p);
                        else message(U"Print", U"The file could not be written.");
                    }
                }, 420);
                return;
            }
            // ---- Graph
            case C_GTYPE: {
                if (!s) return;
                Field f1{2, U"Type:"};
                f1.items = {U"Line", U"Bar", U"XY", U"Stacked bar", U"Pie"};
                f1.sel = s->graph.type;
                form(U"Graph Type", {f1}, [this](PmDialog& d) {
                    sh()->graph.type = lsel(d, 0);
                    touched();
                });
                return;
            }
            case C_GRANGES: {
                if (!s) return;
                const sheet::GraphSet& g = s->graph;
                std::vector<Field> fs;
                Field fx{0, U"X (labels):", g.hasX ? U8(sheet::rangeName(g.x)) : U""};
                fs.push_back(fx);
                for (int k = 0; k < 6; ++k) {
                    Field f{0, std::u32string(1, U'A' + k) + U" range:", g.has[k] ? U8(sheet::rangeName(g.ser[k])) : U""};
                    fs.push_back(f);
                }
                for (int k = 0; k < 3; ++k) {
                    Field f{0, std::u32string(1, U'A' + k) + U" legend:", U8(g.legend[k])};
                    fs.push_back(f);
                }
                form(U"Graph Ranges", fs, [this](PmDialog& d) {
                    sheet::GraphSet& g2 = sh()->graph;
                    Range r;
                    g2.hasX = !fld(d, 0).empty() && sh()->rangeOf(fld(d, 0), r);
                    if (g2.hasX) g2.x = r;
                    for (int k = 0; k < 6; ++k) {
                        g2.has[k] = !fld(d, 1 + k).empty() && sh()->rangeOf(fld(d, 1 + k), r);
                        if (g2.has[k]) g2.ser[k] = r;
                    }
                    for (int k = 0; k < 3; ++k) g2.legend[k] = fld(d, 7 + k);
                    touched();
                }, 400);
                return;
            }
            case C_GTITLES: {
                if (!s) return;
                const sheet::GraphSet& g = s->graph;
                form(U"Graph Titles",
                     {Field{0, U"First line:", U8(g.title1)}, Field{0, U"Second line:", U8(g.title2)}, Field{0, U"X axis:", U8(g.xtitle)},
                      Field{0, U"Y axis:", U8(g.ytitle)}},
                     [this](PmDialog& d) {
                         sheet::GraphSet& g2 = sh()->graph;
                         g2.title1 = fld(d, 0);
                         g2.title2 = fld(d, 1);
                         g2.xtitle = fld(d, 2);
                         g2.ytitle = fld(d, 3);
                         touched();
                     }, 420);
                return;
            }
            case C_GOPTIONS: {
                if (!s) return;
                Field f1{1, U"Horizontal grid lines"};
                f1.checked = s->graph.gridH;
                Field f2{1, U"Vertical grid lines"};
                f2.checked = s->graph.gridV;
                form(U"Graph Options", {f1, f2}, [this](PmDialog& d) {
                    sh()->graph.gridH = chk(d, 0);
                    sh()->graph.gridV = chk(d, 1);
                    touched();
                });
                return;
            }
            case C_GVIEW: {
                if (!s || !w) return;
                bool any = s->graph.hasX;
                for (bool h : s->graph.has) any = any || h;
                if (!any && pmsheet::autoGraph(*s, w->sel ? w->selection() : s->extent())) {
                    msg = (mesa ? U"Chart ranges set from " : U"Graph ranges set from ") + U8(w->selText());
                    touched();
                }
                int fi = w->file;
                for (int i = 0; i < (int)S.wins.size(); ++i)
                    if (S.wins[i].file == fi && S.wins[i].kind == 1) {
                        activate(i);
                        return;
                    }
                Win g;
                g.kind = 1;
                g.file = fi;
                g.fx = 0.40;
                g.fy = 0.30;
                g.fw = 0.56;
                g.fh = 0.64;
                S.wins.push_back(g);
                return;
            }
            case C_GRESET:
                if (!s) return;
                s->graph = sheet::GraphSet();
                touched();
                return;
            // ---- Data
            case C_SORT: {
                if (!s || !w) return;
                Range sel = selection(*w);
                Field f1{0, U"Data range:", U8(w->sel ? selText() : sheet::rangeName(s->extent()))};
                Field f2{0, U"Primary key:", U8(sheet::cellName(sel.c1, sel.r1))};
                Field f3{1, U"Primary descending"};
                Field f4{0, U"Secondary key:"};
                Field f5{1, U"Secondary descending"};
                form(U"Data Sort", {f1, f2, f3, f4, f5}, [this](PmDialog& d) {
                    Range data, k1, k2;
                    if (!range(fld(d, 0), data) || !range(fld(d, 1), k1)) return;
                    int key2 = -1;
                    if (!fld(d, 3).empty() && sh()->rangeOf(fld(d, 3), k2)) key2 = k2.c1;
                    sh()->sort(data, k1.c1, !chk(d, 2), key2, !chk(d, 4));
                    touched();
                }, 400);
                return;
            }
            // ---- Utility
            case C_CALC:
                if (s) {
                    s->recalc();
                    s->needCalc = false;
                }
                return;
            case C_RECALC: {
                if (!s) return;
                Field f1{1, U"Automatic"};
                f1.checked = s->autoCalc;
                form(U"Recalculation", {f1}, [this](PmDialog& d) {
                    sh()->autoCalc = chk(d, 0);
                    if (sh()->autoCalc) sh()->recalc();
                });
                return;
            }
            case C_LOOKS: A.openLookPicker(); return;
            case C_SETTINGS: A.openSettings(); return;
            case C_QUIT:
            case C_EXIT: quitAll(); return;
            // ---- Mesa's tool bar
            case C_AUTOSUM: {
                if (!s || !w || w->kind != 0) return;
                // the numbers above the cell (or, if none, to its left)
                auto isNum = [&](int col, int row) { return s->value(col, row).t == sheet::V_NUM && !s->contents(col, row).empty(); };
                int r0 = w->curR, c0 = w->curC;
                Range r{c0, r0, c0, r0};
                if (r0 > 0 && isNum(c0, r0 - 1)) {
                    int top = r0 - 1;
                    while (top > 0 && isNum(c0, top - 1)) --top;
                    r = Range{c0, top, c0, r0 - 1};
                } else if (c0 > 0 && isNum(c0 - 1, r0)) {
                    int left = c0 - 1;
                    while (left > 0 && isNum(left - 1, r0)) --left;
                    r = Range{left, r0, c0 - 1, r0};
                } else {
                    msg = U"Sum: put the cell under (or right of) a column (or row) of numbers";
                    return;
                }
                std::string err;
                if (s->enter(c0, r0, "@SUM(" + sheet::rangeName(r) + ")", err)) touched();
                else msg = U8(err);
                return;
            }
            case C_FMTCUR:
            case C_FMTPCT:
            case C_FMTCOMMA:
                if (!s || !w) return;
                s->formatRange(selection(*w), (uint8_t)((id == C_FMTCUR ? sheet::F_CURRENCY : id == C_FMTPCT ? sheet::F_PERCENT : sheet::F_COMMA) | 2));
                touched();
                return;
            case C_ALIGNL:
            case C_ALIGNC:
            case C_ALIGNR:
                if (!s || !w) return;
                s->labelRange(selection(*w), id == C_ALIGNL ? '\'' : id == C_ALIGNR ? '"' : '^');
                touched();
                return;
            case C_SORTA:
            case C_SORTD: {
                if (!s || !w) return;
                Range r = w->sel ? selection(*w) : s->extent();
                s->sort(r, w->sel ? r.c1 : w->curC, id == C_SORTA, -1, true);
                touched();
                msg = U"Sorted " + U8(w->sel ? w->selText() : sheet::rangeName(r));
                return;
            }
            // ---- Window
            case C_TILE: {
                int n = (int)S.wins.size();
                if (!n) return;
                int cols = (int)std::ceil(std::sqrt((double)n)), rows = (n + cols - 1) / cols;
                for (int i = 0; i < n; ++i) {
                    Win& ww = S.wins[i];
                    ww.max = false;
                    ww.fx = (double)(i % cols) / cols;
                    ww.fy = (double)(i / cols) / rows;
                    ww.fw = 1.0 / cols;
                    ww.fh = 1.0 / rows;
                }
                return;
            }
            case C_CASCADE:
                for (int i = 0; i < (int)S.wins.size(); ++i) {
                    Win& ww = S.wins[i];
                    ww.max = false;
                    ww.fx = 0.02 + 0.04 * (i % 6);
                    ww.fy = 0.02 + 0.05 * (i % 6);
                    ww.fw = 0.74;
                    ww.fh = 0.70;
                }
                return;
            case C_NEXTWIN:
                if (S.wins.size() > 1) {
                    S.wins.back().cancel();
                    Win last = S.wins.back();
                    S.wins.pop_back();
                    S.wins.insert(S.wins.begin(), last);
                    geo.clear();
                }
                return;
            // ---- Help
            case C_KEYS:
                if (excel) {
                    message(U"Microsoft Excel Keyboard",
                            U"F10 or Alt  the menus        Alt+letter  a menu\n"
                            U"Arrows, PgUp/PgDn, Tab, Ctrl+arrows, Ctrl+Home   move\n"
                            U"Shift+arrows or drag   select a range\n"
                            U"Type a number, text or a formula: =SUM(A1:A9)*2  (Enter or an arrow)\n"
                            U"In a formula, arrows point at cells; : anchors a range; F4 makes $ references\n"
                            U"F2 edit   F5 goto   F9 calculate now   F11 new chart   F12 save as\n"
                            U"Del clear   Ctrl+Ins / Shift+Del / Shift+Ins  the clipboard   Ctrl+F6 next window\n"
                            U"Ctrl+N new  Ctrl+O open  Ctrl+S save  Ctrl+P print   Alt+F4 exit");
                    return;
                }
                if (mesa) {
                    message(U"Mesa 2 Keys",
                            U"F10 or Alt  the menus        Alt+letter  a menu\n"
                            U"Arrows, PgUp/PgDn, Tab, Ctrl+Left/Right, Home   move\n"
                            U"Shift+arrows or drag   select a range\n"
                            U"Type a number, a label or a formula: =SUM(A1:A9)*2  (Enter or an arrow)\n"
                            U"In a formula, arrows point at cells; : anchors a range; F4 makes $ references\n"
                            U"F2 edit   F5 go to   F9 recalculate   F11 chart   F3 exit\n"
                            U"Del clear   Ctrl+Ins / Shift+Del / Shift+Ins  the clipboard   Ctrl+F6 next window\n"
                            U"Ctrl+N new  Ctrl+O open  Ctrl+S save  Ctrl+P print\n"
                            U"The tool bar: Sum, currency / percent / comma, alignment, sort, chart");
                    return;
                }
                message(U"1-2-3/G Keys",
                        U"/ or F10  the menu bar             Alt+letter  a menu\n"
                        U"Arrows, PgUp/PgDn, Tab, Ctrl+Left/Right, Home   move the cell pointer\n"
                        U"End then an arrow   to the edge of the data   End Home  the last cell\n"
                        U"Shift+arrows or drag  select a range (commands use it)\n"
                        U"Type a number, formula (+A1*2, @SUM(A1..A9)) or label; Enter or an arrow\n"
                        U"In a formula, arrows point at cells; . anchors a range; F4 makes $ references\n"
                        U"F2 edit   F3 range names   F5 go to   F9 calculate   F11 graph view\n"
                        U"Del erase   Ctrl+Ins/Shift+Del/Shift+Ins clipboard   Ctrl+F6 next window\n"
                        U"Ctrl+N new  Ctrl+O open  Ctrl+S save  Ctrl+P print");
                return;
            case C_ABOUT:
                if (excel) {
                    message(U"About Microsoft Excel", U"Microsoft Excel look for RetroWrite\nModelled on Microsoft Excel 2.2 for OS/2 (1989).\n"
                                                      U"Its sheets are the spreadsheet app's: .WK1 and .CSV files.\nNot affiliated with Microsoft.");
                    return;
                }
                if (mesa) {
                    message(U"About Mesa 2", U"Mesa 2 look for RetroWrite\nModelled on Mesa 2 for OS/2 by Athena Design (1994).\n"
                                             U"Its workbooks are the spreadsheet app's sheets: .WK1 and .CSV files.");
                    return;
                }
                message(U"Product information", U"1-2-3/G look for RetroWrite\nModelled on Lotus 1-2-3/G for OS/2 (1991).\nRetroWrite 1.23");
                return;
            // ---- clipboard and go to
            case C_CLIPCOPY:
            case C_CLIPCUT: {
                if (!s || !w || w->mode != pmsheet::M_READY) return;
                Range r = selection(*w);
                std::u32string text;
                for (int row = r.r1; row <= r.r2; ++row) {
                    for (int col = r.c1; col <= r.c2; ++col) {
                        sheet::Value v = s->value(col, row);
                        std::string t = v.t == sheet::V_NUM ? s->display(col, row, 30) : v.t == sheet::V_STR ? v.s : "";
                        size_t a = t.find_first_not_of(' ');
                        t = a == std::string::npos ? "" : t.substr(a);
                        while (!t.empty() && t.back() == ' ') t.pop_back();
                        text += U8(t) + (col < r.c2 ? U"\t" : U"");
                    }
                    text += U"\n";
                }
                setClipboardText(text);
                clip.file = w->file;
                clip.r = r;
                clip.seq = GetClipboardSequenceNumber();
                if (id == C_CLIPCUT) {
                    // cut: the cells move when pasted
                    clip.file = -2 - w->file;
                }
                msg = id == C_CLIPCOPY ? U"Copied to the clipboard" : U"Cut to the clipboard: paste to move the cells";
                return;
            }
            case C_CLIPPASTE: {
                if (!s || !w || w->mode != pmsheet::M_READY) return;
                bool internal = clip.seq == GetClipboardSequenceNumber() && clip.file != -1;
                if (internal) {
                    int src = clip.file >= 0 ? clip.file : -2 - clip.file;
                    bool cut = clip.file < -1;
                    if (src == w->file) {
                        if (cut) {
                            s->move(clip.r, w->curC, w->curR);
                            clip.file = -1;
                        } else
                            s->copy(clip.r, w->curC, w->curR);
                    } else if (src < (int)S.files.size() && S.files[src]) {
                        // from another worksheet: the cells' contents as typed
                        Sheet& from = S.files[src]->sh;
                        for (int row = clip.r.r1; row <= clip.r.r2; ++row)
                            for (int col = clip.r.c1; col <= clip.r.c2; ++col) {
                                std::string t = from.contents(col, row), err;
                                if (!t.empty()) s->enter(w->curC + col - clip.r.c1, w->curR + row - clip.r.r1, t, err);
                            }
                        if (cut) {
                            from.eraseRange(clip.r);
                            S.files[src]->dirty = true;
                            from.changed();
                            clip.file = -1;
                        }
                    }
                } else {
                    // text: tabs between cells, lines are rows
                    std::u32string t = A.clipboardText();
                    int row = w->curR, col = w->curC;
                    std::u32string cell;
                    auto put = [&] {
                        std::string err, v = S8(cell);
                        if (!v.empty() && !s->enter(col, row, v, err)) s->enter(col, row, "'" + v, err);
                        cell.clear();
                    };
                    for (char32_t ch : t) {
                        if (ch == U'\r') continue;
                        if (ch == U'\t') {
                            put();
                            ++col;
                        } else if (ch == U'\n') {
                            put();
                            ++row;
                            col = w->curC;
                        } else
                            cell += ch;
                    }
                    if (!cell.empty()) put();
                }
                touched();
                return;
            }
            case C_GOTO: {
                if (!s || !w) return;
                Field f1{0, U"Go to cell or range name:", U8(sheet::cellName(w->curC, w->curR))};
                form(U"Go To", {f1}, [this](PmDialog& d) {
                    Range r;
                    if (!range(fld(d, 0), r)) return;
                    Win* w2 = active();
                    w2->sel = false;
                    w2->curC = r.c1;
                    w2->curR = r.r1;
                    w2->topR = r.r1;
                    w2->leftC = r.c1;
                }, 400);
                return;
            }
        }
    }
};

}  // namespace

Theme* makeLotusGTheme(App& a) { return new LotusG(a); }
Theme* makeMesaTheme(App& a) { return new LotusG(a, true); }
Theme* makeExcelOS2Theme(App& a) { return new LotusG(a, false, true); }
