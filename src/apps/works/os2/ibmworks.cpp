// ibmworks.cpp - IBM Works (the OS/2 Warp BonusPak, 1994): the integrated program of OS/2 Warp.
// Its main window offers the parts as large buttons - Word Processor, Spreadsheet, Database,
// Report Writer, Calendar, Phone Book and To-Do List - and each document then fills the frame
// with its own menu bar; the Window menu goes between the open documents and the main window.
//
//  * Word processor: RetroWrite's document (the same text every look edits) drawn in a
//    proportional Times face: bold / italic / underline, alignment, a ruler, word count.
//  * Spreadsheet: the spreadsheet app's sheet::Sheet through the shared PM worksheet
//    (pmsheet.h) with formulas written the Works way, =SUM(B2:B5), and charts.
//  * Database: a table (pdx::Table: a .DBF with a .PXS beside it, as the Paradox look keeps
//    them) in a form view or a list view; find, sort, define fields; the Report Writer lays out
//    columns, groups with subtotals and grand totals.
//  * Personal information: a month Calendar of appointments, a Phone Book of cards and a To-Do
//    List with priorities and due dates, kept as tables in %APPDATA%\RetroWrite\IBMWorks.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "layout.h"
#include "pdx.h"
#include "pmsheet.h"
#include "pmui.h"
#include "sheet.h"
#include "util.h"
#include "xbase.h"

namespace {

using sheet::Range;

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

enum Kind { K_WP = 0, K_SHEET, K_DB, K_REPORT, K_CAL, K_PHONE, K_TODO, K_COUNT };
const char32_t* kindName(int k) {
    static const char32_t* n[] = {U"Word Processor", U"Spreadsheet", U"Database", U"Report Writer", U"Calendar", U"Phone Book", U"To-Do List"};
    return n[std::clamp(k, 0, K_COUNT - 1)];
}

enum Cmd {
    C_NEW = 1, C_OPEN, C_SAVE, C_SAVEAS, C_CLOSE, C_PRINT, C_EXIT,
    C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_CLEAR, C_SELALL, C_FIND, C_FINDNEXT, C_REPLACE,
    C_BOLD, C_ITALIC, C_UNDER, C_NORMAL, C_LEFT, C_CENTER, C_RIGHT, C_JUSTIFY, C_INDENT, C_FONTSIZE,
    C_WORDCOUNT, C_DATE, C_TIME,
    C_NUMFMT, C_ALIGN, C_COLWIDTH, C_SORT, C_INSROW, C_DELROW, C_INSCOL, C_DELCOL, C_FILLDOWN, C_FILLRIGHT,
    C_CHART, C_CHARTTYPE, C_CHARTTITLES, C_SHOWSHEET, C_GOTO,
    C_FORMVIEW, C_LISTVIEW, C_ADDREC, C_DELREC, C_SHOWALL, C_DEFINE, C_REPORT,
    C_ADDITEM, C_EDITITEM, C_DELITEM, C_TODAY, C_DONE,
    C_MAIN, C_LOOKS, C_SETTINGS, C_HELP, C_ABOUT,
    C_WIN = 900,
};

std::wstring worksDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\IBMWorks";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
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
double todayJd() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return xb::julian(st.wYear, st.wMonth, st.wDay);
}

// a report laid out from a table
struct Report {
    std::u32string title;
    std::vector<std::u32string> head;
    std::vector<bool> numeric;
    std::vector<std::vector<std::u32string>> rows;   // one per line
    std::vector<int> rowKind;                         // 0 record, 1 group heading, 2 subtotal, 3 grand total
};

// a document of IBM Works
struct WDoc {
    int kind = K_WP;
    std::wstring path;
    bool dirty = false;
    int number = 0;
    // word processor
    Editor* ed = nullptr;
    // spreadsheet
    sheet::Sheet sh;
    pmsheet::View view;
    bool chart = false;
    // database, phone book, to-do list, calendar
    pdx::Table t;
    bool listView = false;
    int rec = 0, fld = 0, top = 0;
    bool editing = false;
    std::u32string buf;
    std::vector<int> shown;         // the records the view shows (after a find), in order
    std::u32string findText;
    // calendar
    int year = 2026, month = 1, day = 1;
    // report
    Report rep;
    int repTop = 0;
};

struct State {
    bool init = false;
    std::vector<std::unique_ptr<WDoc>> docs;
    int cur = -1;         // -1: the main window
    int numbers[K_COUNT] = {};
    std::wstring dir;
    int mainSel = 0;
};
State& ST() {
    static State s;
    return s;
}

// ================================================================ the look
class IBMWorks : public Theme {
public:
    explicit IBMWorks(App& a) : A(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            S.dir = worksDir();
            makeSamples();
            SYSTEMTIME st;
            GetLocalTime(&st);
            calYear = st.wYear;
            calMonth = st.wMonth;
            calDay = st.wDay;
        }
        buildMenus();
    }
    const wchar_t* name() const override { return L"IBM Works"; }
    void onActivate() override {
        mb.close();
        dlg.reset();
        buildMenus();
    }
    bool idle() const override { return !dlg && !mb.isActive(); }
    bool requestClose() override {
        command(C_EXIT);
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
        if (builtFor != S.cur || builtKind != (cur() ? cur()->kind : -1) || (cur() && cur()->kind == K_SHEET && builtChart != cur()->chart)) buildMenus();
        c.fill(0, 0, c.w, c.h, PM_DESKTOP);
        WDoc* d = cur();
        frame = pmDrawFrame(c, {0, 0, c.w, c.h}, d ? U"IBM Works - " + docTitle(*d) : std::u32string(U"IBM Works"));
        PmRect cl = frame.client;
        int mh = mb.height(c);
        menuBar = {cl.x, cl.y, cl.w, mh};
        int sh = c.fontHeight(PMF_SMALL) + c.S(6);
        status = {cl.x, cl.y + cl.h - sh, cl.w, sh};
        body = {cl.x, cl.y + mh, cl.w, cl.h - mh - sh};
        if (!d) drawMain(c);
        else switch (d->kind) {
                case K_WP: drawWP(c, *d); break;
                case K_SHEET: drawSheet(c, *d); break;
                case K_DB: drawDB(c, *d); break;
                case K_REPORT: drawReport(c, *d); break;
                case K_CAL: drawCal(c, *d); break;
                case K_PHONE: drawPhone(c, *d); break;
                case K_TODO: drawTodo(c, *d); break;
            }
        drawStatus(c);
        mb.draw(c, menuBar);
        if (dlg) dlg->draw(c);
    }

private:
    App& A;
    State& S;
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg;
    PmFrame frame;
    PmRect menuBar, status, body;
    Canvas* canvas = nullptr;
    std::u32string msg, statusText;
    int builtFor = -2, builtKind = -2;
    bool builtChart = false;
    int calYear = 2026, calMonth = 1, calDay = 1;
    std::wstring dir;

    WDoc* cur() { return S.cur >= 0 && S.cur < (int)S.docs.size() ? S.docs[S.cur].get() : nullptr; }
    std::u32string docTitle(WDoc& d) {
        if (d.kind >= K_CAL) return kindName(d.kind);
        if (!d.path.empty()) return fromW(fileNameOf(d.path));
        if (d.kind == K_REPORT) return U"Report";
        return U"Untitled " + std::u32string(kindName(d.kind)) + U" " + itou(d.number);
    }
    void message(const std::u32string& title, const std::u32string& t) { dlg = pmMessageBox(title, t, {U"OK"}, nullptr); }

    // ---------------------------------------------------------------- the main window
    PmRect mainBtn[8];
    void drawMain(Canvas& c) {
        c.fill(body.x, body.y, body.w, body.h, 0x008080);
        int fh = c.fontHeight(PMF_SYSTEM_BOLD);
        c.textCentered(body.x, body.y + c.S(16), body.w, U"IBM Works", PMF_SYSTEM_BOLD, PM_WHITE);
        c.textCentered(body.x, body.y + c.S(20) + fh, body.w, U"Choose what you want to work with", PMF_SYSTEM, PM_WHITE);
        static const char32_t* labels[8] = {U"Word Processor", U"Spreadsheet", U"Database", U"Report Writer",
                                            U"Calendar", U"Phone Book", U"To-Do List", U"Open a document..."};
        int bw = c.S(150), bh = c.S(118), gap = c.S(26);
        int cols = 4, total = cols * bw + (cols - 1) * gap;
        int x0 = body.x + (body.w - total) / 2, y0 = body.y + c.S(70);
        for (int i = 0; i < 8; ++i) {
            PmRect r{x0 + (i % cols) * (bw + gap), y0 + (i / cols) * (bh + gap), bw, bh};
            mainBtn[i] = r;
            bool sel = i == S.mainSel;
            c.fill(r.x, r.y, r.w, r.h, sel ? 0xFFFFE0 : PM_BUTTON);
            c.bevel(r.x, r.y, r.w, r.h, true, 2);
            if (sel) c.frame(r.x + c.S(4), r.y + c.S(4), r.w - c.S(8), r.h - c.S(8), PM_BLACK);
            drawIcon(c, i, r.x + r.w / 2, r.y + c.S(42));
            c.textCentered(r.x, r.y + r.h - fh - c.S(10), r.w, labels[i], PMF_SYSTEM, PM_BLACK);
        }
        statusText = U"Arrows choose, Enter opens; the Window menu goes between documents";
    }
    // pictures for the main window's buttons, drawn with the canvas
    void drawIcon(Canvas& c, int i, int cx, int cy) {
        int s = c.S(1);
        auto box = [&](int x, int y, int w, int h, uint32_t fillc, uint32_t edge) {
            c.fill(x, y, w, h, fillc);
            c.frame(x, y, w, h, edge);
        };
        switch (i) {
            case 0:   // a page of text
                box(cx - 20 * s, cy - 26 * s, 40 * s, 52 * s, PM_WHITE, PM_BLACK);
                for (int k = 0; k < 7; ++k) c.fill(cx - 14 * s, cy - 18 * s + k * 6 * s, (k == 6 ? 16 : 28) * s, 2 * s, 0x000080);
                break;
            case 1:   // a grid
                box(cx - 26 * s, cy - 22 * s, 52 * s, 44 * s, PM_WHITE, PM_BLACK);
                for (int k = 1; k < 4; ++k) c.fill(cx - 26 * s + k * 13 * s, cy - 22 * s, s, 44 * s, PM_GRAY);
                for (int k = 1; k < 4; ++k) c.fill(cx - 26 * s, cy - 22 * s + k * 11 * s, 52 * s, s, PM_GRAY);
                c.fill(cx - 25 * s, cy - 21 * s, 51 * s, 10 * s, 0xA0C0FF);
                break;
            case 2:   // a card file
                for (int k = 2; k >= 0; --k) box(cx - 24 * s + k * 5 * s, cy - 18 * s - k * 5 * s, 40 * s, 30 * s, 0xFFF8D0, PM_BLACK);
                for (int k = 0; k < 3; ++k) c.fill(cx - 18 * s, cy - 10 * s + k * 6 * s, 26 * s, 2 * s, PM_GRAY);
                break;
            case 3:   // a report with a bar chart
                box(cx - 20 * s, cy - 26 * s, 40 * s, 52 * s, PM_WHITE, PM_BLACK);
                c.fill(cx - 14 * s, cy - 20 * s, 28 * s, 3 * s, PM_BLACK);
                for (int k = 0; k < 4; ++k) c.fill(cx - 12 * s + k * 7 * s, cy + 18 * s - (10 + k * 7) * s, 5 * s, (10 + k * 7) * s, 0xC00000);
                break;
            case 4:   // a calendar page
                box(cx - 24 * s, cy - 24 * s, 48 * s, 48 * s, PM_WHITE, PM_BLACK);
                c.fill(cx - 24 * s, cy - 24 * s, 48 * s, 12 * s, 0xC00000);
                for (int r = 0; r < 4; ++r)
                    for (int k = 0; k < 6; ++k) c.fill(cx - 20 * s + k * 7 * s, cy - 8 * s + r * 7 * s, 4 * s, 4 * s, r == 1 && k == 3 ? 0xC00000 : PM_GRAY);
                break;
            case 5:   // a telephone
                box(cx - 22 * s, cy - 6 * s, 44 * s, 26 * s, 0x404040, PM_BLACK);
                box(cx - 26 * s, cy - 20 * s, 52 * s, 10 * s, 0x404040, PM_BLACK);
                for (int r = 0; r < 3; ++r)
                    for (int k = 0; k < 3; ++k) c.fill(cx - 9 * s + k * 7 * s, cy - 2 * s + r * 7 * s, 4 * s, 4 * s, PM_WHITE);
                break;
            case 6:   // a checklist
                box(cx - 20 * s, cy - 26 * s, 40 * s, 52 * s, PM_WHITE, PM_BLACK);
                for (int k = 0; k < 4; ++k) {
                    c.frame(cx - 14 * s, cy - 18 * s + k * 11 * s, 7 * s, 7 * s, PM_BLACK);
                    if (k < 2)
                        for (int t = 0; t < 2 * s; ++t) {
                            c.line(cx - 13 * s, cy - 15 * s + k * 11 * s + t, cx - 11 * s, cy - 12 * s + k * 11 * s + t, 0x008000);
                            c.line(cx - 11 * s, cy - 12 * s + k * 11 * s + t, cx - 6 * s, cy - 20 * s + k * 11 * s + t, 0x008000);
                        }
                    c.fill(cx - 4 * s, cy - 16 * s + k * 11 * s, 18 * s, 2 * s, PM_GRAY);
                }
                break;
            case 7:   // a folder
                box(cx - 26 * s, cy - 16 * s, 52 * s, 36 * s, 0xF0D070, PM_BLACK);
                box(cx - 26 * s, cy - 22 * s, 20 * s, 7 * s, 0xF0D070, PM_BLACK);
                break;
        }
    }
    void drawStatus(Canvas& c) {
        c.fill(status.x, status.y, status.w, status.h, PM_PALEGRAY);
        c.fill(status.x, status.y, status.w, 1, PM_WHITE);
        int ty = status.y + (status.h - c.fontHeight(PMF_SMALL)) / 2;
        std::u32string t = msg.empty() ? statusText : msg;
        c.text(status.x + c.S(6), ty, t, PMF_SMALL, msg.empty() ? PM_BLACK : 0x800000, status.w - c.S(160));
        std::u32string dt = fromW(A.dateTime(true, true));
        c.text(status.x + status.w - c.S(8) - c.textWidth(dt, PMF_SMALL), ty, dt, PMF_SMALL, PM_BLACK);
    }

    // ================================================================ word processor
    int wpFontPts() { return A.opt("works.font", 12); }
    Editor& wpEd(WDoc& d) {
        for (auto& e : A.eds)
            if (e.get() == d.ed) return *d.ed;
        d.ed = A.newDoc();   // its document went away (closed in another look): a fresh one
        return *d.ed;
    }
    void selectEd(Editor* e) {
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i].get() == e) A.selectDoc(i);
    }
    struct WpLine {
        int li = -1, y = 0;
        std::vector<int> xs;   // the left edge of each cell, then the end
    };
    std::vector<WpLine> wpLines;
    PmRect wpText, wpRuler;
    PmScroll wpVs;
    int wpRows = 20, wpLineH = 18;
    bool wpFollow = true, wpDrag = false;
    int fonts[8] = {};
    void drawWP(Canvas& c, WDoc& d) {
        Editor& e = wpEd(d);
        selectEd(&e);
        double pts = wpFontPts();
        for (int k = 0; k < 8; ++k) fonts[k] = c.createFont(L"Times New Roman", pts, k & 1, (k & 2) != 0, (k & 4) != 0);
        int sb = c.S(16);
        // the ruler
        int rh = c.S(24);
        wpRuler = {body.x, body.y, body.w - sb, rh};
        PmRect area{body.x, body.y + rh, body.w - sb, body.h - rh};
        c.fill(area.x, area.y, area.w, area.h, 0x808080);
        int inch = c.S(96), margin = c.S(72);
        int pageW = std::min(area.w - c.S(24), c.S(816));
        int pageX = area.x + (area.w - pageW) / 2;
        c.fill(pageX, area.y, pageW, area.h, PM_WHITE);
        c.fill(pageX + pageW, area.y + c.S(4), c.S(4), area.h, 0x404040);
        wpText = {pageX + margin, area.y + c.S(12), pageW - 2 * margin, area.h - c.S(12)};
        c.fill(wpRuler.x, wpRuler.y, wpRuler.w, wpRuler.h, PM_PALEGRAY);
        c.fill(pageX, wpRuler.y + c.S(5), pageW, rh - c.S(10), PM_WHITE);
        c.frame(pageX, wpRuler.y + c.S(5), pageW, rh - c.S(10), PM_GRAY);
        for (int i = 0; pageX + i * inch / 8 < pageX + pageW; ++i) {
            int x = pageX + i * inch / 8, hgt = i % 8 == 0 ? c.S(8) : i % 4 == 0 ? c.S(5) : c.S(3);
            c.fill(x, wpRuler.y + rh - c.S(5) - hgt, 1, hgt, PM_BLACK);
            if (i % 8 == 0 && i) c.text(x + c.S(2), wpRuler.y + c.S(5), itou(i / 8), PMF_SMALL, PM_BLACK);
        }
        // margin markers
        for (int x : {wpText.x, wpText.x + wpText.w}) {
            for (int k = 0; k < c.S(5); ++k) c.fill(x - k, wpRuler.y + rh - c.S(5) + k - c.S(4), 2 * k + 1, 1, 0x000080);
        }
        // layout: characters by the average width of the face
        int avg = std::max(1, c.textWidth(U"The quick brown fox jumps over the lazy dog", fonts[0]) / 43);
        wpLineH = c.fontHeight(fonts[0]) + c.S(2);
        wpRows = std::max(1, wpText.h / wpLineH);
        e.lp.wrap = true;
        e.lp.width = std::max(10, wpText.w * 95 / 100 / avg);
        e.lp.linesPerPage = 0;
        e.lp.tab = 5;
        e.ensureLayout();
        if (wpFollow) e.scrollToCursor(wpRows, e.lp.width + 10);
        wpFollow = true;
        e.leftCol = 0;
        Pos sa, sb2;
        bool sel = e.hasSel();
        if (sel) e.selRange(sa, sb2);
        std::vector<RowCell> cells;
        const Layout& L = e.lay;
        int curLine = e.curLine(), curCol = e.curCol();
        wpLines.clear();
        c.clip(pageX, area.y, pageW, area.h);
        int tabPx = std::max(1, avg * 5);
        for (int r = 0; r < wpRows + 1; ++r) {
            int li = e.top + r;
            if (li >= (int)L.lines.size()) break;
            const VLine& v = L.lines[li];
            int y = wpText.y + r * wpLineH;
            WpLine wl;
            wl.li = li;
            wl.y = y;
            if (v.kind != LK_TEXT) {
                wpLines.push_back(wl);
                continue;
            }
            L.rowCells(*e.doc, li, cells);
            const Para& para = e.doc->paras[v.p];
            // pixel positions: leading blank cells are the indent (left / justified) or the alignment
            int n = (int)cells.size(), lead = 0;
            while (lead < n && cells[lead].kind == RC_EMPTY) ++lead;
            std::vector<int> w(n, 0);
            int width = 0;
            for (int i = lead; i < n; ++i) {
                const RowCell& rc = cells[i];
                if (rc.kind == RC_TEXT) {
                    int f = ((rc.a & A_BOLD) ? 1 : 0) | ((rc.a & A_ITALIC) ? 2 : 0) | ((rc.a & A_UNDER) ? 4 : 0);
                    w[i] = c.textWidth(std::u32string(1, rc.ch), fonts[f]);
                } else if (rc.kind == RC_TAB) {
                    w[i] = -1;   // a tab: to the next stop
                } else
                    w[i] = c.textWidth(U" ", fonts[0]);
            }
            int x = wpText.x;
            if (para.align == AL_LEFT || para.align == AL_JUSTIFY) x += lead * avg;
            wl.xs.assign(n + 1, x);
            for (int i = 0; i < lead; ++i) wl.xs[i] = wpText.x + i * avg;
            int xx = x;
            for (int i = lead; i < n; ++i) {
                wl.xs[i] = xx;
                if (w[i] < 0) xx = wpText.x + ((xx - wpText.x) / tabPx + 1) * tabPx;
                else xx += w[i];
            }
            wl.xs[n] = xx;
            width = xx - x;
            int shift = para.align == AL_CENTER ? (wpText.w - width) / 2 - (x - wpText.x) : para.align == AL_RIGHT ? wpText.w - width - (x - wpText.x) : 0;
            if (shift > 0)
                for (int i = lead; i <= n; ++i) wl.xs[i] += shift;
            // draw in runs of one font and selection state
            for (int i = lead; i < n; ++i) {
                const RowCell& rc = cells[i];
                bool s = sel && rc.p >= 0 && !(Pos{rc.p, rc.o} < sa) && Pos{rc.p, rc.o} < sb2;
                int cw = wl.xs[i + 1] - wl.xs[i];
                if (s) c.fill(wl.xs[i], y, std::max(cw, c.S(3)), wpLineH, PM_SELECTION);
                if (rc.kind != RC_TEXT) continue;
                int f = ((rc.a & A_BOLD) ? 1 : 0) | ((rc.a & A_ITALIC) ? 2 : 0) | ((rc.a & A_UNDER) ? 4 : 0);
                uint32_t col = s ? PM_SELECTIONTEXT : (rc.a & A_DEL) ? 0xC00000 : (rc.a & A_INS) ? 0x008000 : PM_BLACK;
                c.text(wl.xs[i], y, std::u32string(1, rc.ch), fonts[f], col);
            }
            if (sel && v.lastOfPara && v.p >= sa.p && v.p < sb2.p) c.fill(wl.xs[n], y, c.S(4), wpLineH, PM_SELECTION);
            if (li == curLine && c.caretOn && !dlg && !mb.isActive()) {
                int cx = wl.xs[std::clamp(curCol, 0, n)];
                if (curCol > n) cx = wl.xs[n] + (curCol - n) * avg;
                c.fill(cx, y, std::max(2, c.S(2)), wpLineH, PM_BLACK);
            }
            wpLines.push_back(wl);
        }
        c.unclip();
        wpVs.vertical = true;
        wpVs.r = {body.x + body.w - sb, body.y, sb, body.h};
        wpVs.range = std::max(1, (int)L.lines.size());
        wpVs.page = wpRows;
        wpVs.pos = e.top;
        pmDrawScroll(c, wpVs);
        int perPage = std::max(1, (int)(9 * 72 * 1.0 / (pts * 1.2)));
        statusText = U"Page " + itou(curLine / perPage + 1) + U"   Line " + itou(curLine % perPage + 1) + U"   Col " + itou(curCol + 1) +
                     U"     " + (e.overwrite ? U"Overtype" : U"Insert") + (e.doc->dirty ? U"     Modified" : U"");
    }
    Pos wpPosAt(int x, int y) {
        WDoc* d = cur();
        Editor& e = wpEd(*d);
        if (wpLines.empty()) return e.cur;
        const WpLine* best = &wpLines.front();
        for (auto& wl : wpLines)
            if (y >= wl.y) best = &wl;
        int col = 0;
        if (!best->xs.empty()) {
            int n = (int)best->xs.size() - 1;
            col = n;
            for (int i = 0; i < n; ++i)
                if (x < (best->xs[i] + best->xs[i + 1]) / 2) {
                    col = i;
                    break;
                }
        }
        return e.lay.posAt(*e.doc, best->li, col);
    }
    void wpKey(WDoc& d, const Key& k) {
        Editor& e = wpEd(d);
        bool sh = k.shift;
        auto mv = [&](auto f) { f(); };
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_LEFT: mv([&] { e.wordLeft(sh); }); return;
                case VK_RIGHT: mv([&] { e.wordRight(sh); }); return;
                case VK_HOME: mv([&] { e.docHome(sh); }); return;
                case VK_END: mv([&] { e.docEnd(sh); }); return;
                case 'B': command(C_BOLD); return;
                case 'I': command(C_ITALIC); return;
                case 'U': command(C_UNDER); return;
                case VK_SPACE: command(C_NORMAL); return;
                case 'L': command(C_LEFT); return;
                case 'E': command(C_CENTER); return;
                case 'R': command(C_RIGHT); return;
                case 'J': command(C_JUSTIFY); return;
                case 'Z': command(C_UNDO); return;
                case 'Y': command(C_REDO); return;
                case 'X': command(C_CUT); return;
                case 'C':
                case VK_INSERT: command(C_COPY); return;
                case 'V': command(C_PASTE); return;
                case 'A': command(C_SELALL); return;
                case 'F': command(C_FIND); return;
                case 'H': command(C_REPLACE); return;
                case 'S': command(C_SAVE); return;
                case 'O': command(C_OPEN); return;
                case 'P': command(C_PRINT); return;
            }
            return;
        }
        if (k.alt) {
            if (k.vk == VK_BACK) command(C_UNDO);
            return;
        }
        switch (k.vk) {
            case VK_LEFT: mv([&] { e.left(sh); }); break;
            case VK_RIGHT: mv([&] { e.right(sh); }); break;
            case VK_UP: mv([&] { e.up(sh); }); break;
            case VK_DOWN: mv([&] { e.down(sh); }); break;
            case VK_HOME: mv([&] { e.lineHome(sh); }); break;
            case VK_END: mv([&] { e.lineEnd(sh); }); break;
            case VK_PRIOR: mv([&] { e.pageUp(wpRows, sh); }); break;
            case VK_NEXT: mv([&] { e.pageDown(wpRows, sh); }); break;
            case VK_RETURN:
                if (e.hasSel()) e.deleteSel();
                e.selOn = false;
                e.newline();
                break;
            case VK_TAB:
                if (e.hasSel()) e.deleteSel();
                e.selOn = false;
                e.typeChar(U'\t');
                break;
            case VK_BACK:
                if (e.hasSel()) e.deleteSel();
                else e.backspace();
                e.selOn = false;
                break;
            case VK_DELETE:
                if (sh) command(C_CUT);
                else if (e.hasSel()) e.deleteSel();
                else e.del();
                e.selOn = false;
                break;
            case VK_INSERT:
                if (sh) command(C_PASTE);
                else e.overwrite = !e.overwrite;
                break;
            case VK_F1: command(C_HELP); break;
            case VK_F3: command(C_FINDNEXT); break;
        }
    }
    void wpChar(WDoc& d, char32_t ch) {
        Editor& e = wpEd(d);
        if (e.hasSel()) e.deleteSel();
        e.selOn = false;
        e.typeChar(ch);
    }
    void findDialog(bool replace) {
        WDoc* d = cur();
        if (!d || d->kind != K_WP) return;
        Editor& e = wpEd(*d);
        std::vector<Field> fs = {Field{0, U"Find:", e.find.text}};
        if (replace) fs.push_back(Field{0, U"Replace with:", e.find.repl});
        Field mc{1, U"Match upper and lower case"};
        mc.checked = e.find.matchCase;
        Field ww{1, U"Whole words only"};
        ww.checked = e.find.wholeWord;
        fs.push_back(mc);
        fs.push_back(ww);
        if (replace) {
            Field all{1, U"Replace all"};
            all.checked = true;
            fs.push_back(all);
        }
        form(replace ? U"Replace" : U"Find", fs, [this, replace](PmDialog& dd) {
            WDoc* d2 = cur();
            if (!d2) return;
            Editor& ee = wpEd(*d2);
            int i = 0;
            ee.find.text = U8(fld(dd, i++));
            if (replace) ee.find.repl = U8(fld(dd, i++));
            ee.find.matchCase = chk(dd, i++);
            ee.find.wholeWord = chk(dd, i++);
            ee.find.backward = false;
            if (ee.find.text.empty()) return;
            if (replace && chk(dd, i)) {
                ee.docHome(false);
                int n = ee.replaceAll();
                ee.selOn = false;
                msg = itou(n) + U" replacements";
            } else if (replace) {
                if (ee.findNext()) ee.replaceCurrent();
                else msg = U"Not found: " + ee.find.text;
            } else if (!ee.findNext())
                msg = U"Not found: " + ee.find.text;
        }, 420);
    }

    // ================================================================ dialogs
    struct Field {
        int kind = 0;          // 0 entry, 1 check, 2 list
        std::u32string label, text;
        bool checked = false;
        std::vector<std::u32string> items;
        int sel = 0;
    };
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
                y += 24;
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
            if (id >= 100) id = 10;
            dd.done = true;
            if (id == 10) done(dd);
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    static std::string fld(PmDialog& d, int i) { return S8(d.byId(100 + i)->text); }
    static bool chk(PmDialog& d, int i) { return d.byId(100 + i)->checked; }
    static int lsel(PmDialog& d, int i) { return d.byId(100 + i)->sel; }

    // ================================================================ spreadsheet
    PmRect formulaBar;
    void drawSheet(Canvas& c, WDoc& d) {
        d.view.worksStyle = true;
        int lh = c.fontHeight(PMF_SYSTEM) + c.S(10);
        formulaBar = {body.x, body.y, body.w, lh};
        PmRect r = formulaBar;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
        int pad = c.S(4), bh = r.h - 2 * pad;
        PmRect ab{r.x + pad, r.y + pad, c.S(90), bh};
        c.fill(ab.x, ab.y, ab.w, ab.h, PM_WHITE);
        c.bevel(ab.x, ab.y, ab.w, ab.h, false);
        int ty = ab.y + (bh - c.fontHeight(PMF_SYSTEM)) / 2;
        c.text(ab.x + c.S(4), ty, U8(d.view.sel ? d.view.selText() : sheet::cellName(d.view.curC, d.view.curR)), PMF_SYSTEM, PM_BLACK, ab.w - c.S(8));
        PmRect cb{ab.x + ab.w + pad, r.y + pad, r.w - ab.w - 3 * pad, bh};
        c.fill(cb.x, cb.y, cb.w, cb.h, PM_WHITE);
        c.bevel(cb.x, cb.y, cb.w, cb.h, false);
        if (d.view.mode != pmsheet::M_READY) {
            c.clip(cb.x + 1, cb.y + 1, cb.w - 2, cb.h - 2);
            c.text(cb.x + c.S(4), ty, d.view.buf, PMF_SYSTEM, PM_BLACK);
            if (c.caretOn && !dlg && !mb.isActive()) {
                int cx = cb.x + c.S(4) + c.textWidth(d.view.buf.substr(0, d.view.caret), PMF_SYSTEM);
                c.fill(cx, cb.y + c.S(3), std::max(1, c.S(1)), cb.h - c.S(6), PM_BLACK);
            }
            c.unclip();
        } else
            c.text(cb.x + c.S(4), ty, d.view.contents(d.sh), PMF_SYSTEM, PM_BLACK, cb.w - c.S(8));
        PmRect g{body.x, body.y + lh, body.w, body.h - lh};
        if (d.chart) {
            pmsheet::drawChart(c, d.sh, g);
            statusText = U"Chart of " + U8(rangeToWorks(rangeText(d))) + U"   Chart menu: type and titles; Show worksheet returns";
        } else {
            d.view.draw(c, d.sh, g, !dlg);
            const char32_t* modes[] = {U"Ready", U"Value", U"Text", U"Edit", U"Point"};
            statusText = std::u32string(modes[std::clamp(d.view.mode, 0, 4)]) + U"     Type =SUM(B2:B5) for formulas, arrows point at cells";
            if (d.sh.needCalc) statusText += U"     Calc";
        }
    }
    std::string rangeText(WDoc& d) {
        const sheet::GraphSet& g = d.sh.graph;
        for (int k = 0; k < 6; ++k)
            if (g.has[k]) return sheet::rangeName(g.ser[k]);
        return "";
    }
    void sheetKey(WDoc& d, const Key& k) {
        if (d.chart) {
            if (k.vk == VK_ESCAPE) command(C_SHOWSHEET);
            return;
        }
        bool ready = d.view.mode == pmsheet::M_READY;
        if (ready && k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'C':
                case VK_INSERT: command(C_COPY); return;
                case 'X': command(C_CUT); return;
                case 'V': command(C_PASTE); return;
                case 'S': command(C_SAVE); return;
                case 'O': command(C_OPEN); return;
                case 'P': command(C_PRINT); return;
                case 'G': command(C_GOTO); return;
            }
        }
        if (ready && !k.ctrl && !k.alt) {
            if (k.vk == VK_DELETE && k.shift) {
                command(C_CUT);
                return;
            }
            if (k.vk == VK_INSERT && k.shift) {
                command(C_PASTE);
                return;
            }
            if (k.vk == VK_F1) {
                command(C_HELP);
                return;
            }
            if (k.vk == VK_F5) {
                command(C_GOTO);
                return;
            }
            if (k.vk == VK_F11) {
                command(C_CHART);
                return;
            }
        }
        bool changed = false;
        msg.clear();
        if (d.view.key(k, d.sh, msg, changed) && changed) {
            d.dirty = true;
            d.sh.changed();
        }
    }
    // the clipboard: cells keep their formulas inside the worksheet; text goes to other programs
    struct { int doc = -1; Range r; unsigned seq = 0; bool cut = false; } sclip;
    void sheetCopy(WDoc& d, bool cut) {
        Range r = d.view.selection();
        std::u32string text;
        for (int row = r.r1; row <= r.r2; ++row) {
            for (int col = r.c1; col <= r.c2; ++col) {
                sheet::Value v = d.sh.value(col, row);
                std::string t = v.t == sheet::V_NUM ? d.sh.display(col, row, 30) : v.t == sheet::V_STR ? v.s : "";
                size_t a = t.find_first_not_of(' ');
                t = a == std::string::npos ? "" : t.substr(a);
                while (!t.empty() && t.back() == ' ') t.pop_back();
                text += U8(t) + (col < r.c2 ? U"\t" : U"");
            }
            text += U"\r\n";
        }
        setClipboard(text);
        sclip.doc = S.cur;
        sclip.r = r;
        sclip.seq = GetClipboardSequenceNumber();
        sclip.cut = cut;
        msg = cut ? U"Cut: paste to move the cells" : U"Copied";
    }
    void sheetPaste(WDoc& d) {
        if (sclip.seq == GetClipboardSequenceNumber() && sclip.doc == S.cur) {
            if (sclip.cut) {
                d.sh.move(sclip.r, d.view.curC, d.view.curR);
                sclip.doc = -1;
            } else
                d.sh.copy(sclip.r, d.view.curC, d.view.curR);
        } else {
            std::u32string t = A.clipboardText();
            int row = d.view.curR, col = d.view.curC;
            std::u32string cell;
            auto put = [&] {
                std::string err, v = pmsheet::fromWorks(S8(cell));
                if (!v.empty() && !d.sh.enter(col, row, v, err)) d.sh.enter(col, row, "'" + v, err);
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
                    col = d.view.curC;
                } else
                    cell += ch;
            }
            if (!cell.empty()) put();
        }
        d.dirty = true;
        d.sh.changed();
    }
    void setClipboard(const std::u32string& t) {
        std::wstring w;
        for (char32_t ch : t)
            if (ch < 0x10000) w += (wchar_t)ch;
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

    // ================================================================ database
    void refreshShown(WDoc& d) {
        d.shown.clear();
        std::u32string f = d.findText;
        for (auto& ch : f)
            if (ch >= U'A' && ch <= U'Z') ch += 32;
        for (int i = 0; i < (int)d.t.rows.size(); ++i) {
            if (!f.empty()) {
                bool hit = false;
                for (int k = 0; k < (int)d.t.fields.size() && !hit; ++k) {
                    std::u32string v = U8(pdx::show(d.t.rows[i][k], d.t.fields[k]));
                    for (auto& ch : v)
                        if (ch >= U'A' && ch <= U'Z') ch += 32;
                    hit = v.find(f) != std::u32string::npos;
                }
                if (!hit) continue;
            }
            d.shown.push_back(i);
        }
        d.rec = std::clamp(d.rec, 0, std::max(0, (int)d.shown.size() - 1));
        d.fld = std::clamp(d.fld, 0, std::max(0, (int)d.t.fields.size() - 1));
    }
    int recIdx(WDoc& d) { return d.rec >= 0 && d.rec < (int)d.shown.size() ? d.shown[d.rec] : -1; }
    PmRect dbArea;
    int dbRowH = 20, dbRows = 10;
    std::vector<std::pair<int, int>> dbColX;   // list view: (field, x)
    void drawDB(Canvas& c, WDoc& d) {
        if (d.shown.size() != d.t.rows.size() && d.findText.empty()) refreshShown(d);
        int fh = c.fontHeight(PMF_SYSTEM);
        // the record bar
        int bh = fh + c.S(12);
        PmRect bar{body.x, body.y, body.w, bh};
        c.fill(bar.x, bar.y, bar.w, bar.h, PM_PALEGRAY);
        c.fill(bar.x, bar.y + bar.h - 1, bar.w, 1, PM_GRAY);
        std::u32string rt = U"Record " + itou(d.shown.empty() ? 0 : d.rec + 1) + U" of " + itou((int)d.shown.size());
        if (!d.findText.empty()) rt += U"   (found by \"" + d.findText + U"\" - Records Show all)";
        c.text(bar.x + c.S(10), bar.y + c.S(6), rt, PMF_SYSTEM_BOLD, PM_BLACK);
        std::u32string vt = d.listView ? U"List view" : U"Form view";
        c.text(bar.x + bar.w - c.S(10) - c.textWidth(vt, PMF_SYSTEM), bar.y + c.S(6), vt, PMF_SYSTEM, PM_BLACK);
        dbArea = {body.x, body.y + bh, body.w, body.h - bh};
        int ri = recIdx(d);
        if (d.listView) drawDBList(c, d, ri);
        else drawDBForm(c, d, ri);
        statusText = d.editing ? U"Enter or Tab stores the field, Esc cancels"
                               : U"Type to fill in a field (F2 edits it), Ins adds a record, F9 form / list, PgUp/PgDn records";
    }
    void editBox(Canvas& c, WDoc& d, PmRect r, const std::u32string& text, bool here, bool numeric) {
        c.fill(r.x, r.y, r.w, r.h, here ? 0xFFFFE0 : PM_WHITE);
        c.bevel(r.x, r.y, r.w, r.h, false);
        if (here) c.frame(r.x - 1, r.y - 1, r.w + 2, r.h + 2, 0x000080);
        int ty = r.y + (r.h - c.fontHeight(PMF_SYSTEM)) / 2;
        c.clip(r.x + 2, r.y + 1, r.w - 4, r.h - 2);
        if (here && d.editing) {
            c.text(r.x + c.S(4), ty, d.buf, PMF_SYSTEM, PM_BLACK);
            if (c.caretOn && !dlg) c.fill(r.x + c.S(4) + c.textWidth(d.buf, PMF_SYSTEM), r.y + c.S(3), std::max(1, c.S(1)), r.h - c.S(6), PM_BLACK);
        } else {
            int tw = c.textWidth(text, PMF_SYSTEM);
            c.text(numeric ? r.x + r.w - c.S(5) - tw : r.x + c.S(4), ty, text, PMF_SYSTEM, PM_BLACK);
        }
        c.unclip();
    }
    void drawDBForm(Canvas& c, WDoc& d, int ri) {
        PmRect a = dbArea;
        c.fill(a.x, a.y, a.w, a.h, 0xD8D8D8);
        int fh = c.fontHeight(PMF_SYSTEM), lh = fh + c.S(14);
        dbRowH = lh;
        dbRows = std::max(1, (a.h - c.S(20)) / lh);
        int lw = 0;
        for (auto& f : d.t.fields) lw = std::max(lw, c.textWidth(U8(f.name) + U":", PMF_SYSTEM));
        int avg = std::max(1, c.textWidth(U"0", PMF_SYSTEM));
        if (d.fld < d.top) d.top = d.fld;
        if (d.fld >= d.top + dbRows) d.top = d.fld - dbRows + 1;
        // the form card: as wide as its widest box
        int widest = 0;
        for (auto& f : d.t.fields) widest = std::max(widest, std::max(8, std::min(f.width(), 60)) * avg + c.S(12));
        int cw = std::min(a.w - c.S(40), lw + c.S(44) + widest);
        PmRect card{a.x + c.S(20), a.y + c.S(10), cw, std::min(a.h - c.S(20), (int)d.t.fields.size() * lh + c.S(20))};
        c.fill(card.x, card.y, card.w, card.h, PM_PALEGRAY);
        c.bevel(card.x, card.y, card.w, card.h, true, 2);
        for (int k = d.top; k < (int)d.t.fields.size() && k < d.top + dbRows; ++k) {
            const pdx::Field& f = d.t.fields[k];
            int y = card.y + c.S(10) + (k - d.top) * lh;
            c.text(card.x + c.S(12) + lw - c.textWidth(U8(f.name) + U":", PMF_SYSTEM), y + c.S(4), U8(f.name) + U":", PMF_SYSTEM, PM_BLACK);
            int bw = std::min(card.w - lw - c.S(36), std::max(8, std::min(f.width(), 60)) * avg + c.S(12));
            PmRect box{card.x + lw + c.S(20), y, bw, lh - c.S(6)};
            std::u32string v = ri >= 0 ? U8(pdx::show(d.t.rows[ri][k], f)) : U"";
            editBox(c, d, box, v, k == d.fld && ri >= 0, f.kind() == 'N');
        }
        if (ri < 0) c.text(card.x + c.S(12), card.y + card.h + c.S(6), U"No records: Ins (or Records Add record) adds one", PMF_SYSTEM, 0x800000);
    }
    void drawDBList(Canvas& c, WDoc& d, int ri) {
        PmRect a = dbArea;
        c.fill(a.x, a.y, a.w, a.h, PM_WHITE);
        int fh = c.fontHeight(PMF_SYSTEM);
        dbRowH = fh + c.S(6);
        dbRows = std::max(1, a.h / dbRowH - 1);
        if (d.rec < d.top) d.top = d.rec;
        if (d.rec >= d.top + dbRows) d.top = d.rec - dbRows + 1;
        int avg = std::max(1, c.textWidth(U"0", PMF_SYSTEM));
        int numW = c.textWidth(U"88888", PMF_SYSTEM) + c.S(8);
        dbColX.clear();
        int x = a.x + numW;
        // the current field in view
        static int leftF = 0;
        leftF = std::min(leftF, d.fld);
        for (;;) {
            int xx = x;
            bool fits = false;
            for (int k = leftF; k < (int)d.t.fields.size(); ++k) {
                xx += std::max(std::min(d.t.fields[k].width(), 30) * avg + c.S(10), c.textWidth(U8(d.t.fields[k].name), PMF_SYSTEM) + c.S(10));
                if (k == d.fld) {
                    fits = xx <= a.x + a.w || k == leftF;
                    break;
                }
            }
            if (fits || leftF >= d.fld) break;
            ++leftF;
        }
        c.fill(a.x, a.y, a.w, dbRowH, PM_PALEGRAY);
        for (int k = leftF; k < (int)d.t.fields.size() && x < a.x + a.w; ++k) {
            const pdx::Field& f = d.t.fields[k];
            int w = std::max(std::min(f.width(), 30) * avg + c.S(10), c.textWidth(U8(f.name), PMF_SYSTEM) + c.S(10));
            dbColX.push_back({k, x});
            c.bevel(x, a.y, w, dbRowH, true);
            c.text(x + c.S(4), a.y + c.S(3), U8(f.name), PMF_SYSTEM_BOLD, PM_BLACK, w - c.S(6));
            for (int r = 0; r < dbRows; ++r) {
                int i = d.top + r;
                if (i >= (int)d.shown.size()) break;
                int y = a.y + dbRowH * (r + 1);
                if (k == leftF) {
                    c.fill(a.x, y, numW, dbRowH, i == d.rec ? 0xB0C4DE : PM_PALEGRAY);
                    c.textCentered(a.x, y + c.S(3), numW, itou(i + 1), PMF_SYSTEM, PM_BLACK);
                    c.fill(a.x + numW, y + dbRowH - 1, a.w - numW, 1, 0xE0E0E0);
                }
                PmRect cell{x, y, w, dbRowH};
                std::u32string v = U8(pdx::show(d.t.rows[d.shown[i]][k], f));
                bool here = i == d.rec && k == d.fld;
                if (here) editBox(c, d, {cell.x + 1, cell.y + 1, cell.w - 2, cell.h - 2}, v, true, f.kind() == 'N');
                else {
                    if (i == d.rec) c.fill(cell.x, cell.y, cell.w, cell.h - 1, 0xEEF2FF);
                    int tw = c.textWidth(v, PMF_SYSTEM);
                    c.clip(cell.x, cell.y, cell.w - c.S(2), cell.h);
                    c.text(f.kind() == 'N' ? cell.x + cell.w - c.S(5) - tw : cell.x + c.S(4), y + c.S(3), v, PMF_SYSTEM, PM_BLACK);
                    c.unclip();
                }
                c.fill(x + w - 1, y, 1, dbRowH, 0xE0E0E0);
            }
            x += w;
        }
        (void)ri;
    }
    bool commitDB(WDoc& d) {
        if (!d.editing) return true;
        int ri = recIdx(d);
        if (ri < 0) {
            d.editing = false;
            return true;
        }
        pdx::V v;
        std::string err;
        if (!pdx::parse(S8(d.buf), d.t.fields[d.fld], v, err)) {
            msg = U8(err);
            A.beep();
            return false;
        }
        d.t.rows[ri][d.fld] = v;
        d.editing = false;
        d.dirty = true;
        if (d.kind != K_DB) savePim(d);
        return true;
    }
    void addRecord(WDoc& d) {
        if (!commitDB(d)) return;
        if (d.t.fields.empty()) {
            command(C_DEFINE);
            return;
        }
        d.t.rows.push_back(d.t.blankRow());
        d.shown.push_back((int)d.t.rows.size() - 1);
        d.rec = (int)d.shown.size() - 1;
        d.fld = 0;
        d.dirty = true;
    }
    void dbKey(WDoc& d, const Key& k) {
        int nf = (int)d.t.fields.size(), nr = (int)d.shown.size();
        if (d.editing) {
            switch (k.vk) {
                case VK_ESCAPE: d.editing = false; return;
                case VK_BACK:
                    if (!d.buf.empty()) d.buf.pop_back();
                    return;
                case VK_RETURN:
                case VK_TAB:
                case VK_UP:
                case VK_DOWN:
                    if (!commitDB(d)) return;
                    break;
                default: return;
            }
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_HOME: d.rec = 0; return;
                case VK_END: d.rec = std::max(0, nr - 1); return;
                case VK_DELETE: command(C_DELREC); return;
                case 'F': command(C_FIND); return;
                case 'S': command(C_SAVE); return;
                case 'P': command(C_PRINT); return;
            }
            return;
        }
        bool list = d.listView;
        switch (k.vk) {
            case VK_UP:
                if (list) d.rec = std::max(0, d.rec - 1);
                else d.fld = std::max(0, d.fld - 1);
                return;
            case VK_DOWN:
                if (list) d.rec = std::min(std::max(0, nr - 1), d.rec + 1);
                else d.fld = std::min(std::max(0, nf - 1), d.fld + 1);
                return;
            case VK_LEFT:
                if (list) d.fld = std::max(0, d.fld - 1);
                return;
            case VK_RIGHT:
                if (list) d.fld = std::min(std::max(0, nf - 1), d.fld + 1);
                return;
            case VK_TAB:
                if (k.shift) d.fld = std::max(0, d.fld - 1);
                else if (d.fld + 1 < nf) ++d.fld;
                else if (!list && d.rec + 1 < nr) {
                    ++d.rec;
                    d.fld = 0;
                }
                return;
            case VK_RETURN:
                if (list) d.rec = std::min(std::max(0, nr - 1), d.rec + 1);
                else if (d.fld + 1 < nf) ++d.fld;
                return;
            case VK_PRIOR:
                d.rec = std::max(0, d.rec - (list ? dbRows : 1));
                return;
            case VK_NEXT:
                d.rec = std::min(std::max(0, nr - 1), d.rec + (list ? dbRows : 1));
                return;
            case VK_HOME: d.fld = 0; return;
            case VK_END: d.fld = std::max(0, nf - 1); return;
            case VK_INSERT: addRecord(d); return;
            case VK_DELETE:
                if (recIdx(d) >= 0) {
                    d.t.rows[recIdx(d)][d.fld] = pdx::V();
                    d.dirty = true;
                    if (d.kind != K_DB) savePim(d);
                }
                return;
            case VK_F2:
                if (recIdx(d) >= 0) {
                    d.editing = true;
                    d.buf = U8(pdx::editText(d.t.rows[recIdx(d)][d.fld], d.t.fields[d.fld]));
                }
                return;
            case VK_F9: command(d.listView ? C_FORMVIEW : C_LISTVIEW); return;
            case VK_F1: command(C_HELP); return;
        }
    }
    void dbChar(WDoc& d, char32_t ch) {
        if (recIdx(d) < 0 || d.t.fields.empty()) return;
        if (!d.editing) {
            d.editing = true;
            d.buf.clear();
        }
        d.buf += ch;
    }
    void defineFields(WDoc& d) {
        auto dl = std::make_unique<PmDialog>();
        dl->title = U"Define Fields";
        dl->w = 470;
        dl->h = 300;
        PmCtl ls;
        ls.kind = PmCtl::LIST;
        ls.id = 1;
        ls.r = {12, 12, 230, 236};
        dl->add(ls);
        auto st = [&](int y, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {256, y, 200, 16};
            dl->add(c);
        };
        st(12, U"Field name:");
        PmCtl nm;
        nm.kind = PmCtl::ENTRY;
        nm.id = 2;
        nm.r = {256, 30, 200, 22};
        dl->add(nm);
        st(60, U"Type:");
        PmCtl ty;
        ty.kind = PmCtl::LIST;
        ty.id = 3;
        ty.r = {256, 78, 200, 96};
        ty.items = {U"Text", U"Number", U"Money", U"Whole number", U"Date"};
        dl->add(ty);
        st(182, U"Size (text):");
        PmCtl sz;
        sz.kind = PmCtl::ENTRY;
        sz.id = 4;
        sz.text = U"20";
        sz.r = {256, 200, 80, 22};
        dl->add(sz);
        const char32_t* bl[] = {U"~Add", U"~Delete", U"Done"};
        for (int i = 0; i < 3; ++i) {
            PmCtl b;
            b.kind = PmCtl::BUTTON;
            b.id = 20 + i;
            b.text = bl[i];
            b.isDefault = i == 0;
            b.isCancel = i == 2;
            b.r = {12 + i * 92, 258, 84, 28};
            dl->add(b);
        }
        int di = S.cur;
        auto fill = [this, di](PmDialog& dd) {
            WDoc& dd2 = *S.docs[di];
            PmCtl* l = dd.byId(1);
            l->items.clear();
            for (auto& f : dd2.t.fields) {
                std::u32string t = f.type == "N" ? U"Number" : f.type == "$" ? U"Money" : f.type == "S" ? U"Whole number" : f.type == "D" ? U"Date" : U"Text " + U8(f.type.substr(1));
                l->items.push_back(U8(f.name) + U"   (" + t + U")");
            }
            if (l->sel >= (int)l->items.size()) l->sel = std::max(0, (int)l->items.size() - 1);
        };
        fill(*dl);
        dl->onCommand = [this, di, fill](PmDialog& dd, int id) {
            WDoc& d2 = *S.docs[di];
            if (id == 22) {
                dd.done = true;
                refreshShown(d2);
                return;
            }
            if (id == 20 || id == 2) {
                std::string name = pdx::trim(S8(dd.byId(2)->text));
                if (name.empty()) return;
                if (d2.t.field(name) >= 0) {
                    msg = U"There is a field of that name";
                    return;
                }
                static const char* types[] = {"A", "N", "$", "S", "D"};
                std::string t = types[std::clamp(dd.byId(3)->sel, 0, 4)];
                if (t == "A") t += std::to_string(std::clamp(std::atoi(S8(dd.byId(4)->text).c_str()), 1, 255));
                d2.t.fields.push_back({name, t});
                for (auto& r : d2.t.rows) r.push_back(pdx::V());
                d2.dirty = true;
                dd.byId(2)->text.clear();
                dd.byId(2)->cur = 0;
                fill(dd);
                return;
            }
            if (id == 21) {
                int k = dd.byId(1)->sel;
                if (k < 0 || k >= (int)d2.t.fields.size()) return;
                d2.t.fields.erase(d2.t.fields.begin() + k);
                for (auto& r : d2.t.rows) r.erase(r.begin() + k);
                d2.dirty = true;
                d2.fld = 0;
                fill(dd);
            }
        };
        dl->focus = -1;
        dl->focusFirst();
        dlg = std::move(dl);
    }

    // ================================================================ reports
    void reportDialog(int dbDoc) {
        WDoc& d = *S.docs[dbDoc];
        std::vector<Field> fs;
        fs.push_back(Field{0, U"Report title:", U"Report of " + docTitle(d)});
        for (auto& f : d.t.fields) {
            Field ck{1, U"Include " + U8(f.name)};
            ck.checked = true;
            fs.push_back(ck);
        }
        Field sortBy{2, U"Sort by:"};
        sortBy.items.push_back(U"(as they are)");
        for (auto& f : d.t.fields) sortBy.items.push_back(U8(f.name));
        Field groupBy = sortBy;
        groupBy.label = U"Group by:";
        groupBy.items[0] = U"(no groups)";
        fs.push_back(sortBy);
        fs.push_back(groupBy);
        Field tot{1, U"Totals of number fields"};
        tot.checked = true;
        fs.push_back(tot);
        int nf = (int)d.t.fields.size();
        form(U"Report Writer", fs, [this, dbDoc, nf](PmDialog& dd) {
            WDoc& d2 = *S.docs[dbDoc];
            std::vector<int> cols;
            for (int k = 0; k < nf; ++k)
                if (chk(dd, 1 + k)) cols.push_back(k);
            if (cols.empty()) return;
            int sortF = lsel(dd, 1 + nf) - 1, groupF = lsel(dd, 2 + nf) - 1;
            bool totals = chk(dd, 3 + nf);
            buildReport(d2, U8(fld(dd, 0)), cols, sortF, groupF, totals);
        }, 420);
    }
    void buildReport(WDoc& d, const std::u32string& title, const std::vector<int>& cols, int sortF, int groupF, bool totals) {
        if (d.shown.empty() && d.findText.empty()) refreshShown(d);
        std::vector<int> recs = d.shown;
        std::stable_sort(recs.begin(), recs.end(), [&](int a, int b) {
            if (groupF >= 0) {
                int c = pdx::compare(d.t.rows[a][groupF], d.t.rows[b][groupF]);
                if (c) return c < 0;
            }
            if (sortF >= 0) return pdx::compare(d.t.rows[a][sortF], d.t.rows[b][sortF]) < 0;
            return false;
        });
        auto doc = std::make_unique<WDoc>();
        doc->kind = K_REPORT;
        Report& r = doc->rep;
        r.title = title;
        for (int k : cols) {
            r.head.push_back(U8(d.t.fields[k].name));
            r.numeric.push_back(d.t.fields[k].kind() == 'N');
        }
        std::vector<double> sub(cols.size(), 0), grand(cols.size(), 0);
        int subN = 0, n = 0;
        auto totalRow = [&](std::vector<double>& t, int kind, int count, const std::u32string& label) {
            std::vector<std::u32string> row;
            for (size_t i = 0; i < cols.size(); ++i) {
                if (i == 0) row.push_back(label + U" (" + itou(count) + (count == 1 ? U" record)" : U" records)"));
                else if (r.numeric[i] && totals) row.push_back(U8(pdx::show(pdx::V::N(t[i]), d.t.fields[cols[i]])));
                else row.push_back(U"");
            }
            r.rows.push_back(row);
            r.rowKind.push_back(kind);
        };
        pdx::V lastGroup;
        bool first = true;
        for (int ri : recs) {
            if (groupF >= 0 && (first || pdx::compare(d.t.rows[ri][groupF], lastGroup) != 0)) {
                if (!first) totalRow(sub, 2, subN, U"Subtotal");
                std::fill(sub.begin(), sub.end(), 0.0);
                subN = 0;
                lastGroup = d.t.rows[ri][groupF];
                std::vector<std::u32string> hrow(cols.size());
                hrow[0] = U8(d.t.fields[groupF].name) + U": " + U8(pdx::show(lastGroup, d.t.fields[groupF]));
                r.rows.push_back(hrow);
                r.rowKind.push_back(1);
            }
            first = false;
            std::vector<std::u32string> row;
            for (size_t i = 0; i < cols.size(); ++i) {
                const pdx::V& v = d.t.rows[ri][cols[i]];
                row.push_back(U8(pdx::show(v, d.t.fields[cols[i]])));
                if (v.t == 'N') {
                    sub[i] += v.n;
                    grand[i] += v.n;
                }
            }
            r.rows.push_back(row);
            r.rowKind.push_back(0);
            ++subN;
            ++n;
        }
        if (groupF >= 0 && !first) totalRow(sub, 2, subN, U"Subtotal");
        totalRow(grand, 3, n, U"Total");
        S.docs.push_back(std::move(doc));
        S.cur = (int)S.docs.size() - 1;
    }
    void drawReport(Canvas& c, WDoc& d) {
        const Report& r = d.rep;
        c.fill(body.x, body.y, body.w, body.h, 0x808080);
        int pageW = std::min(body.w - c.S(24), c.S(816));
        PmRect page{body.x + (body.w - pageW) / 2, body.y + c.S(8), pageW, body.h - c.S(8)};
        c.fill(page.x, page.y, page.w, page.h, PM_WHITE);
        int fh = c.fontHeight(PMF_SYSTEM), lh = fh + c.S(4);
        int x0 = page.x + c.S(40), y = page.y + c.S(20) - d.repTop * lh;
        c.clip(page.x, page.y, page.w, page.h);
        c.textCentered(page.x, y, page.w, r.title, PMF_SYSTEM_BOLD, PM_BLACK);
        y += lh;
        c.textCentered(page.x, y, page.w, fromW(A.dateTime(true, false)), PMF_SMALL, PM_GRAY);
        y += lh + c.S(8);
        // column widths from the text
        std::vector<int> w(r.head.size(), 0);
        for (size_t i = 0; i < r.head.size(); ++i) w[i] = c.textWidth(r.head[i], PMF_SYSTEM_BOLD);
        for (size_t k = 0; k < r.rows.size(); ++k)
            for (size_t i = 0; i < r.rows[k].size(); ++i)
                if (r.rowKind[k] == 0 || i > 0) w[i] = std::max(w[i], c.textWidth(r.rows[k][i], PMF_SYSTEM));
        std::vector<int> xs;
        int x = x0;
        for (int wi : w) {
            xs.push_back(x);
            x += wi + c.S(24);
        }
        for (size_t i = 0; i < r.head.size(); ++i) {
            int tx = r.numeric[i] ? xs[i] + w[i] - c.textWidth(r.head[i], PMF_SYSTEM_BOLD) : xs[i];
            c.text(tx, y, r.head[i], PMF_SYSTEM_BOLD, PM_BLACK);
        }
        y += lh;
        c.fill(x0, y - c.S(2), x - x0 - c.S(24), std::max(1, c.S(1)), PM_BLACK);
        y += c.S(4);
        for (size_t k = 0; k < r.rows.size(); ++k) {
            int kind = r.rowKind[k];
            if (kind == 1) {
                y += c.S(6);
                c.text(x0, y, r.rows[k][0], PMF_SYSTEM_BOLD, 0x000080);
                y += lh;
                continue;
            }
            if (kind >= 2) c.fill(x0, y - c.S(1), x - x0 - c.S(24), std::max(1, c.S(1)), kind == 3 ? PM_BLACK : PM_GRAY);
            for (size_t i = 0; i < r.rows[k].size(); ++i) {
                int font = kind >= 2 ? PMF_SYSTEM_BOLD : PMF_SYSTEM;
                const std::u32string& t = r.rows[k][i];
                int tx = r.numeric[i] && !(kind >= 2 && i == 0) ? xs[i] + w[i] - c.textWidth(t, font) : xs[i];
                c.text(tx, y, t, font, PM_BLACK);
            }
            y += lh + (kind == 2 ? c.S(6) : 0);
        }
        c.unclip();
        statusText = U"Report: arrows and PgUp/PgDn scroll; File Print prints it, Save as writes it as text";
    }
    std::string reportText(const Report& r) {
        std::vector<size_t> w(r.head.size(), 0);
        auto len = [](const std::u32string& s) { return s.size(); };
        for (size_t i = 0; i < r.head.size(); ++i) w[i] = len(r.head[i]);
        for (size_t k = 0; k < r.rows.size(); ++k)
            for (size_t i = 0; i < r.rows[k].size(); ++i)
                if (r.rowKind[k] == 0 || i > 0) w[i] = std::max(w[i], len(r.rows[k][i]));
        auto pad = [&](const std::u32string& s, size_t n, bool right) {
            std::u32string p(n > s.size() ? n - s.size() : 0, U' ');
            return right ? p + s : s + p;
        };
        std::u32string out = r.title + U"\n" + fromW(A.dateTime(true, false)) + U"\n\n";
        std::u32string line;
        for (size_t i = 0; i < r.head.size(); ++i) line += pad(r.head[i], w[i], r.numeric[i]) + U"   ";
        out += line + U"\n";
        size_t total = 0;
        for (size_t x : w) total += x + 3;
        out += std::u32string(total, U'-') + U"\n";
        for (size_t k = 0; k < r.rows.size(); ++k) {
            if (r.rowKind[k] == 1) {
                out += U"\n" + r.rows[k][0] + U"\n";
                continue;
            }
            if (r.rowKind[k] >= 2) out += std::u32string(total, r.rowKind[k] == 3 ? U'=' : U'-') + U"\n";
            line.clear();
            for (size_t i = 0; i < r.rows[k].size(); ++i) {
                if (r.rowKind[k] >= 2 && i == 0) line += r.rows[k][0] + U"   ";
                else line += pad(r.rows[k][i], w[i], r.numeric[i]) + U"   ";
            }
            while (!line.empty() && line.back() == U' ') line.pop_back();
            out += line + U"\n";
        }
        return S8(out);
    }

    // ================================================================ personal information
    std::wstring pimPath(int kind) {
        const wchar_t* n = kind == K_CAL ? L"CALENDAR.DBF" : kind == K_PHONE ? L"PHONE.DBF" : L"TODO.DBF";
        return S.dir + L"\\" + n;
    }
    static std::vector<pdx::Field> pimFields(int kind) {
        if (kind == K_CAL) return {{"Date", "D"}, {"Time", "A8"}, {"Description", "A60"}};
        if (kind == K_PHONE)
            return {{"Name", "A30"}, {"Company", "A30"}, {"Phone", "A20"}, {"Fax", "A20"}, {"Address", "A40"},
                    {"City", "A20"}, {"State", "A2"}, {"Zip", "A10"}, {"Notes", "A60"}};
        return {{"Done", "A1"}, {"Priority", "S"}, {"Due", "D"}, {"Task", "A60"}};
    }
    void savePim(WDoc& d) {
        d.t.path = wToUtf8(d.path);
        std::string err;
        if (d.t.save(err)) d.dirty = false;
        else msg = U"Could not save " + docTitle(d) + U": " + U8(err);
    }
    void openPim(int kind) {
        for (int i = 0; i < (int)S.docs.size(); ++i)
            if (S.docs[i]->kind == kind) {
                S.cur = i;
                return;
            }
        auto d = std::make_unique<WDoc>();
        d->kind = kind;
        d->path = pimPath(kind);
        std::string err;
        if (!d->t.load(wToUtf8(d->path), err) || d->t.fields.size() != pimFields(kind).size()) {
            d->t = pdx::Table();
            d->t.fields = pimFields(kind);
            d->t.path = wToUtf8(d->path);
        }
        SYSTEMTIME st;
        GetLocalTime(&st);
        d->year = st.wYear;
        d->month = st.wMonth;
        d->day = st.wDay;
        S.docs.push_back(std::move(d));
        S.cur = (int)S.docs.size() - 1;
        sortPim(*S.docs.back());
    }
    static int icmp(const std::string& a, const std::string& b) {
        for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
            int x = std::tolower((unsigned char)a[i]), y = std::tolower((unsigned char)b[i]);
            if (x != y) return x < y ? -1 : 1;
        }
        return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
    }
    // the order the view shows: names; or not done, priority, due date; or date and time
    void sortPim(WDoc& d) {
        d.shown.clear();
        for (int i = 0; i < (int)d.t.rows.size(); ++i) d.shown.push_back(i);
        auto& rows = d.t.rows;
        if (d.kind == K_PHONE)
            std::stable_sort(d.shown.begin(), d.shown.end(), [&](int a, int b) { return icmp(rows[a][0].s, rows[b][0].s) < 0; });
        else if (d.kind == K_TODO)
            std::stable_sort(d.shown.begin(), d.shown.end(), [&](int a, int b) {
                bool da = rows[a][0].s == "Y", db = rows[b][0].s == "Y";
                if (da != db) return !da;
                double pa = rows[a][1].blank() ? 9 : rows[a][1].n, pb = rows[b][1].blank() ? 9 : rows[b][1].n;
                if (pa != pb) return pa < pb;
                double ua = rows[a][2].blank() ? 1e9 : rows[a][2].n, ub = rows[b][2].blank() ? 1e9 : rows[b][2].n;
                return ua < ub;
            });
        d.rec = std::clamp(d.rec, 0, std::max(0, (int)d.shown.size() - 1));
    }
    // ---------------------------------------------------------------- calendar
    PmRect calPrev, calNext, calGrid, calList;
    bool calListFocus = false;
    int calSel = 0;
    std::vector<int> dayAppts(WDoc& d, double jd) {
        std::vector<int> v;
        for (int i = 0; i < (int)d.t.rows.size(); ++i)
            if (!d.t.rows[i][0].blank() && d.t.rows[i][0].n == jd) v.push_back(i);
        auto minutes = [&](int i) {
            int h = 0, m = 0;
            char ap[4] = {0};
            std::string t = d.t.rows[i][1].s;
            if (std::sscanf(t.c_str(), "%d:%d %2s", &h, &m, ap) >= 1) {
                if ((ap[0] == 'P' || ap[0] == 'p') && h < 12) h += 12;
                if ((ap[0] == 'A' || ap[0] == 'a') && h == 12) h = 0;
                return h * 60 + m;
            }
            return -1;
        };
        std::stable_sort(v.begin(), v.end(), [&](int a, int b) { return minutes(a) < minutes(b); });
        return v;
    }
    void drawCal(Canvas& c, WDoc& d) {
        static const char32_t* months[] = {U"January", U"February", U"March", U"April", U"May", U"June", U"July", U"August", U"September", U"October", U"November", U"December"};
        static const char32_t* wdays[] = {U"Sunday", U"Monday", U"Tuesday", U"Wednesday", U"Thursday", U"Friday", U"Saturday"};
        c.fill(body.x, body.y, body.w, body.h, PM_PALEGRAY);
        int fh = c.fontHeight(PMF_SYSTEM_BOLD);
        int gw = body.w * 64 / 100;
        // the month heading with its arrows
        int hy = body.y + c.S(8);
        std::u32string head = std::u32string(months[d.month - 1]) + U" " + itou(d.year);
        c.textCentered(body.x, hy + c.S(2), gw, head, PMF_SYSTEM_BOLD, PM_BLACK);
        int bw = c.S(26), bh = fh + c.S(6);
        calPrev = {body.x + c.S(16), hy, bw, bh};
        calNext = {body.x + gw - c.S(16) - bw, hy, bw, bh};
        for (int k = 0; k < 2; ++k) {
            PmRect r = k ? calNext : calPrev;
            c.fill(r.x, r.y, r.w, r.h, PM_BUTTON);
            c.bevel(r.x, r.y, r.w, r.h, true, 2);
            int th = std::max(5, (r.h / 2) | 1);
            for (int i = 0; i < th; ++i) {
                int half = i <= th / 2 ? i : th - 1 - i;
                int cy = r.y + (r.h - th) / 2 + i;
                if (k == 0) c.fill(r.x + r.w / 2 + th / 4 - half, cy, half + 1, 1, PM_BLACK);
                else c.fill(r.x + r.w / 2 - th / 4, cy, half + 1, 1, PM_BLACK);
            }
        }
        // the grid
        int top = hy + bh + c.S(10);
        calGrid = {body.x + c.S(12), top, gw - c.S(24), body.h - (top - body.y) - c.S(12)};
        int cw = calGrid.w / 7, dh = c.fontHeight(PMF_SMALL) + c.S(6);
        int ch = (calGrid.h - dh) / 6;
        for (int k = 0; k < 7; ++k) {
            c.fill(calGrid.x + k * cw, calGrid.y, cw, dh, 0x000080);
            c.textCentered(calGrid.x + k * cw, calGrid.y + c.S(3), cw, std::u32string(wdays[k]).substr(0, 3), PMF_SMALL, PM_WHITE);
        }
        double first = xb::julian(d.year, d.month, 1);
        int startDow = xb::dow(first) - 1;   // 0 = Sunday
        int days = 31;
        while (days > 28 && xb::julian(d.year, d.month, days) == 0) --days;
        double today = todayJd();
        for (int cell = 0; cell < 42; ++cell) {
            int x = calGrid.x + (cell % 7) * cw, y = calGrid.y + dh + (cell / 7) * ch;
            int dayNo = cell - startDow + 1;
            bool in = dayNo >= 1 && dayNo <= days;
            c.fill(x, y, cw, ch, !in ? 0xE8E8E8 : dayNo == d.day ? 0xFFFFE0 : PM_WHITE);
            c.frame(x, y, cw + 1, ch + 1, PM_GRAY);
            if (!in) continue;
            double jd = first + dayNo - 1;
            bool isToday = jd == today;
            if (isToday) c.frame(x + 1, y + 1, cw - 1, ch - 1, 0xC00000, std::max(2, c.S(2)));
            if (dayNo == d.day) c.frame(x + 1, y + 1, cw - 1, ch - 1, 0x000080, std::max(2, c.S(2)));
            c.text(x + c.S(5), y + c.S(3), itou(dayNo), PMF_SYSTEM_BOLD, isToday ? 0xC00000 : PM_BLACK);
            auto ap = dayAppts(d, jd);
            int ly = y + c.S(5) + fh;
            int sh2 = c.fontHeight(PMF_SMALL);
            for (size_t k = 0; k < ap.size() && ly + sh2 <= y + ch - c.S(2); ++k, ly += sh2) {
                std::u32string t = U8(d.t.rows[ap[k]][1].s + " " + d.t.rows[ap[k]][2].s);
                c.clip(x + c.S(3), ly, cw - c.S(6), sh2);
                c.text(x + c.S(4), ly, t, PMF_SMALL, 0x000080);
                c.unclip();
            }
        }
        // the day's appointments
        calList = {body.x + gw, body.y + c.S(8), body.w - gw - c.S(12), body.h - c.S(16)};
        c.fill(calList.x, calList.y, calList.w, calList.h, PM_WHITE);
        c.bevel(calList.x, calList.y, calList.w, calList.h, false);
        double jd = xb::julian(d.year, d.month, d.day);
        std::u32string dayHead = std::u32string(wdays[xb::dow(jd) - 1]) + U", " + months[d.month - 1] + U" " + itou(d.day) + U", " + itou(d.year);
        c.text(calList.x + c.S(10), calList.y + c.S(8), dayHead, PMF_SYSTEM_BOLD, PM_BLACK, calList.w - c.S(16));
        auto ap = dayAppts(d, jd);
        calSel = std::clamp(calSel, 0, std::max(0, (int)ap.size() - 1));
        int y = calList.y + c.S(16) + fh;
        c.fill(calList.x + c.S(8), y - c.S(4), calList.w - c.S(16), 1, PM_GRAY);
        int lh = c.fontHeight(PMF_SYSTEM) + c.S(6);
        if (ap.empty()) c.text(calList.x + c.S(10), y + c.S(4), U"No appointments. Ins adds one.", PMF_SYSTEM, PM_GRAY);
        for (size_t k = 0; k < ap.size(); ++k, y += lh) {
            bool hi = calListFocus && (int)k == calSel;
            if (hi) c.fill(calList.x + c.S(4), y, calList.w - c.S(8), lh, PM_SELECTION);
            uint32_t col = hi ? PM_WHITE : PM_BLACK;
            c.text(calList.x + c.S(10), y + c.S(3), U8(d.t.rows[ap[k]][1].s), PMF_SYSTEM_BOLD, col);
            c.text(calList.x + c.S(90), y + c.S(3), U8(d.t.rows[ap[k]][2].s), PMF_SYSTEM, col, calList.w - c.S(96));
        }
        statusText = calListFocus ? U"Up/Down choose, Enter changes, Del removes, Ins adds, Tab back to the month"
                                  : U"Arrows choose a day, PgUp/PgDn months, Ins adds an appointment, Tab to the day's list, Ctrl+Home today";
    }
    void calMove(WDoc& d, int days) {
        double jd = xb::julian(d.year, d.month, d.day) + days;
        int y, m, dd;
        xb::fromJulian(jd, y, m, dd);
        d.year = y;
        d.month = m;
        d.day = dd;
        calSel = 0;
    }
    void calMonthStep(WDoc& d, int dm) {
        int m = d.month - 1 + dm, y = d.year;
        while (m < 0) m += 12, --y;
        while (m > 11) m -= 12, ++y;
        d.year = y;
        d.month = m + 1;
        while (d.day > 28 && xb::julian(d.year, d.month, d.day) == 0) --d.day;
        calSel = 0;
    }
    void apptDialog(WDoc& d, int row) {
        double jd = xb::julian(d.year, d.month, d.day);
        std::u32string date = U8(row >= 0 ? pdx::show(d.t.rows[row][0], d.t.fields[0]) : pdx::dateStr(jd));
        std::u32string time = row >= 0 ? U8(d.t.rows[row][1].s) : U"9:00 AM";
        std::u32string desc = row >= 0 ? U8(d.t.rows[row][2].s) : U"";
        int di = S.cur;
        form(row >= 0 ? U"Change Appointment" : U"Add Appointment",
             {Field{0, U"Date:", date}, Field{0, U"Time:", time}, Field{0, U"Description:", desc}}, [this, di, row](PmDialog& dd) {
                 WDoc& d2 = *S.docs[di];
                 pdx::V dv;
                 std::string err;
                 if (!pdx::parse(fld(dd, 0), d2.t.fields[0], dv, err) || dv.blank()) {
                     msg = U"Not a date: type it as mm/dd/yy";
                     return;
                 }
                 std::vector<pdx::V> r = {dv, pdx::V::A(fld(dd, 1).substr(0, 8)), pdx::V::A(fld(dd, 2).substr(0, 60))};
                 if (row >= 0) d2.t.rows[row] = r;
                 else d2.t.rows.push_back(r);
                 int y, m, dday;
                 xb::fromJulian(dv.n, y, m, dday);
                 d2.year = y;
                 d2.month = m;
                 d2.day = dday;
                 savePim(d2);
             }, 440);
    }
    void calKey(WDoc& d, const Key& k) {
        auto ap = dayAppts(d, xb::julian(d.year, d.month, d.day));
        if (k.ctrl && k.vk == VK_HOME) {
            command(C_TODAY);
            return;
        }
        if (k.vk == VK_TAB) {
            calListFocus = !calListFocus && !ap.empty();
            return;
        }
        if (k.vk == VK_INSERT) {
            apptDialog(d, -1);
            return;
        }
        if (calListFocus) {
            switch (k.vk) {
                case VK_UP: calSel = std::max(0, calSel - 1); return;
                case VK_DOWN: calSel = std::min((int)ap.size() - 1, calSel + 1); return;
                case VK_RETURN:
                    if (!ap.empty()) apptDialog(d, ap[calSel]);
                    return;
                case VK_DELETE:
                    if (!ap.empty()) {
                        d.t.rows.erase(d.t.rows.begin() + ap[calSel]);
                        savePim(d);
                        if (ap.size() == 1) calListFocus = false;
                    }
                    return;
                case VK_ESCAPE: calListFocus = false; return;
            }
            return;
        }
        switch (k.vk) {
            case VK_LEFT: calMove(d, -1); return;
            case VK_RIGHT: calMove(d, 1); return;
            case VK_UP: calMove(d, -7); return;
            case VK_DOWN: calMove(d, 7); return;
            case VK_PRIOR: calMonthStep(d, -1); return;
            case VK_NEXT: calMonthStep(d, 1); return;
            case VK_HOME: d.day = 1; return;
            case VK_RETURN: apptDialog(d, -1); return;
            case VK_F1: command(C_HELP); return;
        }
    }
    // ---------------------------------------------------------------- phone book
    PmRect phList, phCard;
    std::vector<PmRect> phTabs;
    void drawPhone(Canvas& c, WDoc& d) {
        c.fill(body.x, body.y, body.w, body.h, 0x806040);
        int fh = c.fontHeight(PMF_SYSTEM), lh = fh + c.S(6);
        // letter tabs
        phTabs.clear();
        int tw = std::max(c.S(18), (body.w - c.S(24)) / 26);
        char32_t curLetter = 0;
        int ri = recIdx(d);
        if (ri >= 0 && !d.t.rows[ri][0].s.empty()) curLetter = (char32_t)std::toupper((unsigned char)d.t.rows[ri][0].s[0]);
        for (int k = 0; k < 26; ++k) {
            PmRect r{body.x + c.S(12) + k * tw, body.y + c.S(6), tw - c.S(2), lh};
            phTabs.push_back(r);
            bool on = curLetter == (char32_t)(U'A' + k);
            c.fill(r.x, r.y, r.w, r.h, on ? 0xFFF8D0 : 0xE0D0A0);
            c.bevel(r.x, r.y, r.w, r.h, true);
            c.textCentered(r.x, r.y + c.S(3), r.w, std::u32string(1, U'A' + k), PMF_SYSTEM_BOLD, PM_BLACK);
        }
        int top = body.y + c.S(12) + lh;
        phList = {body.x + c.S(12), top, body.w * 38 / 100, body.h - (top - body.y) - c.S(12)};
        c.fill(phList.x, phList.y, phList.w, phList.h, PM_WHITE);
        c.bevel(phList.x, phList.y, phList.w, phList.h, false);
        int rows = std::max(1, (phList.h - c.S(8)) / lh);
        if (d.rec < d.top) d.top = d.rec;
        if (d.rec >= d.top + rows) d.top = d.rec - rows + 1;
        for (int i = d.top; i < (int)d.shown.size() && i < d.top + rows; ++i) {
            int y = phList.y + c.S(4) + (i - d.top) * lh;
            const auto& r = d.t.rows[d.shown[i]];
            bool hi = i == d.rec;
            if (hi) c.fill(phList.x + c.S(3), y, phList.w - c.S(6), lh, PM_SELECTION);
            c.text(phList.x + c.S(8), y + c.S(3), U8(r[0].s), PMF_SYSTEM, hi ? PM_WHITE : PM_BLACK, phList.w / 2);
            c.text(phList.x + phList.w / 2 + c.S(8), y + c.S(3), U8(r[2].s), PMF_SYSTEM, hi ? PM_WHITE : PM_GRAY, phList.w / 2 - c.S(16));
        }
        // the card
        phCard = {phList.x + phList.w + c.S(16), top, body.w - phList.w - c.S(40), std::min(phList.h, c.S(300))};
        c.fill(phCard.x + c.S(5), phCard.y + c.S(5), phCard.w, phCard.h, 0x403020);
        c.fill(phCard.x, phCard.y, phCard.w, phCard.h, 0xFFFFF0);
        c.frame(phCard.x, phCard.y, phCard.w, phCard.h, PM_BLACK);
        for (int y = phCard.y + c.S(48); y < phCard.y + phCard.h - c.S(4); y += lh) c.fill(phCard.x + c.S(6), y, phCard.w - c.S(12), 1, 0xA0C0E0);
        c.fill(phCard.x + c.S(6), phCard.y + c.S(42), phCard.w - c.S(12), 1, 0xC00000);
        if (ri >= 0) {
            const auto& r = d.t.rows[ri];
            int x = phCard.x + c.S(16), y = phCard.y + c.S(14);
            c.text(x, y, U8(r[0].s), PMF_SYSTEM_BOLD, PM_BLACK, phCard.w - c.S(32));
            y = phCard.y + c.S(48) - lh + c.S(2);
            auto line = [&](const char32_t* label, const std::string& v) {
                if (v.empty()) return;
                y += lh;
                c.text(x, y - c.S(1), label, PMF_SMALL, PM_GRAY);
                c.text(x + c.S(80), y - c.S(3), U8(v), PMF_SYSTEM, PM_BLACK, phCard.w - c.S(110));
            };
            line(U"Company", r[1].s);
            line(U"Phone", r[2].s);
            line(U"Fax", r[3].s);
            line(U"Address", r[4].s);
            std::string city = r[5].s + (r[6].s.empty() ? "" : ", " + r[6].s) + (r[7].s.empty() ? "" : "  " + r[7].s);
            line(U"", city);
            line(U"Notes", r[8].s);
        } else
            c.text(phCard.x + c.S(16), phCard.y + c.S(14), U"The phone book is empty: Ins adds a card", PMF_SYSTEM, PM_GRAY);
        statusText = U"Up/Down or a letter find a card; Ins adds, Enter changes, Del removes";
    }
    void cardDialog(WDoc& d, int row) {
        std::vector<Field> fs;
        for (int k = 0; k < (int)d.t.fields.size(); ++k)
            fs.push_back(Field{0, U8(d.t.fields[k].name) + U":", row >= 0 ? U8(pdx::editText(d.t.rows[row][k], d.t.fields[k])) : U""});
        int di = S.cur;
        form(row >= 0 ? U"Change Card" : U"Add Card", fs, [this, di, row](PmDialog& dd) {
            WDoc& d2 = *S.docs[di];
            std::vector<pdx::V> r = d2.t.blankRow();
            for (int k = 0; k < (int)d2.t.fields.size(); ++k) {
                std::string err;
                std::string v = fld(dd, k);
                if (d2.t.fields[k].kind() == 'A') v = toUtf8(fromUtf8(v).substr(0, d2.t.fields[k].alen()));
                pdx::parse(v, d2.t.fields[k], r[k], err);
            }
            if (r[0].blank()) return;
            int idx = row;
            if (row >= 0) d2.t.rows[row] = r;
            else {
                d2.t.rows.push_back(r);
                idx = (int)d2.t.rows.size() - 1;
            }
            savePim(d2);
            sortPim(d2);
            for (int i = 0; i < (int)d2.shown.size(); ++i)
                if (d2.shown[i] == idx) d2.rec = i;
        }, 460);
    }
    void phoneKey(WDoc& d, const Key& k) {
        int n = (int)d.shown.size();
        switch (k.vk) {
            case VK_UP: d.rec = std::max(0, d.rec - 1); return;
            case VK_DOWN: d.rec = std::min(std::max(0, n - 1), d.rec + 1); return;
            case VK_PRIOR: d.rec = std::max(0, d.rec - 10); return;
            case VK_NEXT: d.rec = std::min(std::max(0, n - 1), d.rec + 10); return;
            case VK_HOME: d.rec = 0; return;
            case VK_END: d.rec = std::max(0, n - 1); return;
            case VK_INSERT: cardDialog(d, -1); return;
            case VK_RETURN:
                if (recIdx(d) >= 0) cardDialog(d, recIdx(d));
                return;
            case VK_DELETE: command(C_DELITEM); return;
            case VK_F1: command(C_HELP); return;
        }
    }
    void phoneLetter(WDoc& d, char32_t ch) {
        char up = (char)std::toupper((int)(ch < 128 ? ch : 0));
        if (!up) return;
        for (int i = 0; i < (int)d.shown.size(); ++i) {
            const std::string& nm = d.t.rows[d.shown[i]][0].s;
            if (!nm.empty() && std::toupper((unsigned char)nm[0]) >= up) {
                d.rec = i;
                return;
            }
        }
        d.rec = std::max(0, (int)d.shown.size() - 1);
    }
    // ---------------------------------------------------------------- to-do list
    PmRect tdList;
    void drawTodo(Canvas& c, WDoc& d) {
        c.fill(body.x, body.y, body.w, body.h, PM_PALEGRAY);
        int fh = c.fontHeight(PMF_SYSTEM), lh = fh + c.S(10);
        tdList = {body.x + c.S(12), body.y + c.S(12), body.w - c.S(24), body.h - c.S(24)};
        c.fill(tdList.x, tdList.y, tdList.w, tdList.h, PM_WHITE);
        c.bevel(tdList.x, tdList.y, tdList.w, tdList.h, false);
        int xs[4] = {tdList.x + c.S(12), tdList.x + c.S(60), tdList.x + c.S(140), tdList.x + c.S(240)};
        const char32_t* heads[4] = {U"Done", U"Priority", U"Due", U"Task"};
        c.fill(tdList.x + 2, tdList.y + 2, tdList.w - 4, lh, PM_PALEGRAY);
        for (int k = 0; k < 4; ++k) c.text(xs[k], tdList.y + c.S(6), heads[k], PMF_SYSTEM_BOLD, PM_BLACK);
        int rows = std::max(1, (tdList.h - lh - c.S(8)) / lh);
        if (d.rec < d.top) d.top = d.rec;
        if (d.rec >= d.top + rows) d.top = d.rec - rows + 1;
        double today = todayJd();
        for (int i = d.top; i < (int)d.shown.size() && i < d.top + rows; ++i) {
            const auto& r = d.t.rows[d.shown[i]];
            int y = tdList.y + lh + c.S(4) + (i - d.top) * lh;
            bool hi = i == d.rec, done = r[0].s == "Y";
            if (hi) c.fill(tdList.x + c.S(3), y, tdList.w - c.S(6), lh, 0xD0DCFF);
            // the check box
            int bs = fh;
            c.fill(xs[0] + c.S(4), y + c.S(4), bs, bs, PM_WHITE);
            c.frame(xs[0] + c.S(4), y + c.S(4), bs, bs, PM_BLACK);
            if (done)
                for (int t = 0; t < std::max(2, c.S(2)); ++t) {
                    c.line(xs[0] + c.S(6), y + c.S(4) + bs / 2 + t, xs[0] + c.S(4) + bs / 2 - c.S(1), y + c.S(4) + bs - c.S(4) + t, 0x008000);
                    c.line(xs[0] + c.S(4) + bs / 2 - c.S(1), y + c.S(4) + bs - c.S(4) + t, xs[0] + c.S(2) + bs, y + c.S(6) + t, 0x008000);
                }
            uint32_t col = done ? PM_GRAY : PM_BLACK;
            int pri = r[1].blank() ? 0 : (int)r[1].n;
            std::u32string pt = pri == 1 ? U"1 High" : pri == 2 ? U"2 Medium" : pri == 3 ? U"3 Low" : U"";
            c.text(xs[1], y + c.S(5), pt, PMF_SYSTEM, pri == 1 && !done ? 0xC00000 : col);
            bool late = !r[2].blank() && r[2].n < today && !done;
            c.text(xs[2], y + c.S(5), U8(pdx::show(r[2], d.t.fields[2])), PMF_SYSTEM, late ? 0xC00000 : col);
            std::u32string task = U8(r[3].s);
            int tw = c.text(xs[3], y + c.S(5), task, PMF_SYSTEM, col, tdList.x + tdList.w - xs[3] - c.S(8));
            if (done) c.fill(xs[3], y + c.S(5) + fh / 2, tw, std::max(1, c.S(1)), PM_GRAY);
        }
        if (d.shown.empty()) c.text(xs[0], tdList.y + lh + c.S(10), U"Nothing to do. Ins adds a task.", PMF_SYSTEM, PM_GRAY);
        int open = 0;
        for (auto& r : d.t.rows) open += r[0].s != "Y";
        statusText = itou(open) + U" open, " + itou((int)d.t.rows.size() - open) + U" done      Space checks off, Ins adds, Enter changes, Del removes";
    }
    void taskDialog(WDoc& d, int row) {
        const auto* r = row >= 0 ? &d.t.rows[row] : nullptr;
        Field pri{2, U"Priority:"};
        pri.items = {U"1 High", U"2 Medium", U"3 Low"};
        pri.sel = r && !(*r)[1].blank() ? std::clamp((int)(*r)[1].n - 1, 0, 2) : 1;
        Field done{1, U"Done"};
        done.checked = r && (*r)[0].s == "Y";
        int di = S.cur;
        form(row >= 0 ? U"Change Task" : U"Add Task",
             {Field{0, U"Task:", r ? U8((*r)[3].s) : U""}, pri, Field{0, U"Due (mm/dd/yy):", r ? U8(pdx::show((*r)[2], d.t.fields[2])) : U""}, done},
             [this, di, row](PmDialog& dd) {
                 WDoc& d2 = *S.docs[di];
                 std::string task = fld(dd, 0);
                 if (pdx::trim(task).empty()) return;
                 pdx::V due;
                 std::string err;
                 if (!pdx::parse(fld(dd, 2), d2.t.fields[2], due, err)) {
                     msg = U"Not a date: type it as mm/dd/yy";
                     return;
                 }
                 std::vector<pdx::V> nr = {pdx::V::A(chk(dd, 3) ? "Y" : ""), pdx::V::N(lsel(dd, 1) + 1), due, pdx::V::A(toUtf8(fromUtf8(task).substr(0, 60)))};
                 if (row >= 0) d2.t.rows[row] = nr;
                 else d2.t.rows.push_back(nr);
                 savePim(d2);
                 sortPim(d2);
             }, 440);
    }
    void todoKey(WDoc& d, const Key& k) {
        int n = (int)d.shown.size();
        switch (k.vk) {
            case VK_UP: d.rec = std::max(0, d.rec - 1); return;
            case VK_DOWN: d.rec = std::min(std::max(0, n - 1), d.rec + 1); return;
            case VK_HOME: d.rec = 0; return;
            case VK_END: d.rec = std::max(0, n - 1); return;
            case VK_SPACE: command(C_DONE); return;
            case VK_INSERT: taskDialog(d, -1); return;
            case VK_RETURN:
                if (recIdx(d) >= 0) taskDialog(d, recIdx(d));
                return;
            case VK_DELETE: command(C_DELITEM); return;
            case VK_F1: command(C_HELP); return;
        }
    }

    // ================================================================ samples
    void makeSamples() {
        std::string err;
        double t = todayJd();
        auto table = [&](const std::wstring& name, std::vector<pdx::Field> fs, std::vector<std::vector<pdx::V>> rows) {
            std::wstring p = S.dir + L"\\" + name;
            if (fileExists(p)) return;
            pdx::Table tb;
            tb.fields = fs;
            tb.rows = rows;
            tb.path = wToUtf8(p);
            tb.save(err);
        };
        auto A_ = [](const char* s) { return pdx::V::A(s); };
        auto N_ = [](double n) { return pdx::V::N(n); };
        table(L"CALENDAR.DBF", pimFields(K_CAL),
              {{pdx::V::D(t), A_("9:00 AM"), A_("Staff meeting")}, {pdx::V::D(t), A_("12:30 PM"), A_("Lunch with Pat")},
               {pdx::V::D(t + 1), A_("2:00 PM"), A_("Dentist")}, {pdx::V::D(t + 3), A_("10:00 AM"), A_("Budget review")},
               {pdx::V::D(t - 2), A_("4:00 PM"), A_("Call the printer about the catalogue")}, {pdx::V::D(t + 8), A_("7:30 PM"), A_("User group: OS/2 Warp")}});
        table(L"PHONE.DBF", pimFields(K_PHONE),
              {{A_("Adams, Pat"), A_("Adams & Co."), A_("(555) 010-1200"), A_(""), A_("12 Elm Street"), A_("Boston"), A_("MA"), A_("02110"), A_("Lunch on Tuesdays")},
               {A_("Baker, Lee"), A_("Northwind Printing"), A_("(555) 010-2211"), A_("(555) 010-2212"), A_("400 Main Street"), A_("Chicago"), A_("IL"), A_("60601"), A_("")},
               {A_("Chen, Mei"), A_("Lakeside Software"), A_("(555) 010-3456"), A_(""), A_("77 Pine Avenue"), A_("Denver"), A_("CO"), A_("80202"), A_("OS/2 user group")},
               {A_("Garcia, Luis"), A_(""), A_("(555) 010-9090"), A_(""), A_("5 Harbor Road"), A_("Boston"), A_("MA"), A_("02109"), A_("")},
               {A_("Murphy, Kate"), A_("Murphy Travel"), A_("(555) 010-7788"), A_("(555) 010-7789"), A_("19 Bay Street"), A_("Portland"), A_("OR"), A_("97201"), A_("")},
               {A_("Smith, Ann"), A_("Smith & Daughters"), A_("(555) 010-0177"), A_(""), A_("8 Hill Road"), A_("Austin"), A_("TX"), A_("78701"), A_("")}});
        table(L"TODO.DBF", pimFields(K_TODO),
              {{A_(""), N_(1), pdx::V::D(t + 1), A_("Finish the quarterly budget")}, {A_(""), N_(2), pdx::V::D(t + 4), A_("Order toner for the printer")},
               {A_("Y"), N_(2), pdx::V::D(t - 1), A_("Send the newsletter")}, {A_(""), N_(3), pdx::V(), A_("Clean up the hard disk")},
               {A_(""), N_(1), pdx::V::D(t - 1), A_("Renew the software licences")}});
        table(L"INVENTRY.DBF", {{"Item", "A24"}, {"Category", "A12"}, {"Qty", "S"}, {"Price", "$"}, {"Supplier", "A20"}},
              {{A_("Desk lamp"), A_("Lighting"), N_(14), N_(39.95), A_("Bright Co.")}, {A_("Floor lamp"), A_("Lighting"), N_(6), N_(89.00), A_("Bright Co.")},
               {A_("Office chair"), A_("Furniture"), N_(4), N_(129.00), A_("SitWell")}, {A_("Filing cabinet"), A_("Furniture"), N_(9), N_(159.00), A_("Steelcase Supply")},
               {A_("Desk"), A_("Furniture"), N_(3), N_(349.00), A_("SitWell")}, {A_("Stapler"), A_("Supplies"), N_(40), N_(8.50), A_("Office Depot")},
               {A_("Paper, 10 reams"), A_("Supplies"), N_(25), N_(32.00), A_("Office Depot")}, {A_("Toner cartridge"), A_("Supplies"), N_(7), N_(64.99), A_("Laser Plus")}});
        std::wstring bp = S.dir + L"\\BUDGET.WK1";
        if (!fileExists(bp)) {
            sheet::Sheet sh;
            const char* cells[][5] = {{"'Household budget", "", "", "", ""},
                                      {"", "\"Jan", "\"Feb", "\"Mar", "\"Total"},
                                      {"'Rent", "950", "950", "950", "@SUM(B3..D3)"},
                                      {"'Food", "420", "385", "440", "@SUM(B4..D4)"},
                                      {"'Utilities", "160", "175", "130", "@SUM(B5..D5)"},
                                      {"'Car", "210", "190", "260", "@SUM(B6..D6)"},
                                      {"'Fun", "120", "90", "150", "@SUM(B7..D7)"},
                                      {"'Total", "@SUM(B3..B7)", "@SUM(C3..C7)", "@SUM(D3..D7)", "@SUM(E3..E7)"}};
            for (int r = 0; r < 8; ++r)
                for (int c = 0; c < 5; ++c)
                    if (*cells[r][c]) sh.enter(c, r, cells[r][c], err);
            sh.formatRange(Range(1, 2, 4, 7), sheet::F_CURRENCY | 0);
            sh.recalc();
            writeAll(bp, sh.saveWK1(false));
        }
        std::wstring lp = S.dir + L"\\LETTER.TXT";
        if (!fileExists(lp))
            writeAll(lp, "Dear Pat,\r\n\r\nThank you for the catalogue. The new desk lamps are just what the office needed, and we would like to order "
                         "ten more before the end of the month.\r\n\r\nPlease send the invoice to the usual address.\r\n\r\nSincerely,\r\n\r\nChris\r\n");
    }

    // ================================================================ menus
    std::vector<PmMenuItem> fileItems(bool full) {
        std::vector<PmMenuItem> v = {{U"~New...", C_NEW, U"Ctrl+N"}, {U"~Open...", C_OPEN, U"Ctrl+O"}};
        if (full) {
            v.push_back({U"", 0, U"", true});
            v.push_back({U"~Save", C_SAVE, U"Ctrl+S"});
            v.push_back({U"Save ~as...", C_SAVEAS});
            v.push_back({U"~Close", C_CLOSE});
            v.push_back({U"", 0, U"", true});
            v.push_back({U"~Print...", C_PRINT, U"Ctrl+P"});
        }
        v.push_back({U"", 0, U"", true});
        v.push_back({U"E~xit", C_EXIT, U"F3"});
        return v;
    }
    void buildMenus() {
        WDoc* d = cur();
        builtFor = S.cur;
        builtKind = d ? d->kind : -1;
        builtChart = d && d->kind == K_SHEET && d->chart;
        std::vector<PmMenu> m;
        m.push_back({U"~File", fileItems(d != nullptr)});
        if (d) switch (d->kind) {
                case K_WP:
                    m.push_back({U"~Edit",
                                 {{U"~Undo", C_UNDO, U"Ctrl+Z"}, {U"~Redo", C_REDO, U"Ctrl+Y"}, {U"", 0, U"", true}, {U"Cu~t", C_CUT, U"Ctrl+X"},
                                  {U"~Copy", C_COPY, U"Ctrl+C"}, {U"~Paste", C_PASTE, U"Ctrl+V"}, {U"Cl~ear", C_CLEAR, U"Del"}, {U"", 0, U"", true},
                                  {U"Select ~all", C_SELALL, U"Ctrl+A"}, {U"", 0, U"", true}, {U"~Find...", C_FIND, U"Ctrl+F"},
                                  {U"Find ~next", C_FINDNEXT, U"F3"}, {U"R~eplace...", C_REPLACE, U"Ctrl+H"}}});
                    m.push_back({U"F~ormat",
                                 {{U"~Bold", C_BOLD, U"Ctrl+B"}, {U"~Italic", C_ITALIC, U"Ctrl+I"}, {U"~Underline", C_UNDER, U"Ctrl+U"},
                                  {U"~Normal text", C_NORMAL, U"Ctrl+Space"}, {U"", 0, U"", true}, {U"Align ~left", C_LEFT, U"Ctrl+L"},
                                  {U"~Center", C_CENTER, U"Ctrl+E"}, {U"Align ~right", C_RIGHT, U"Ctrl+R"}, {U"~Justify", C_JUSTIFY, U"Ctrl+J"},
                                  {U"", 0, U"", true}, {U"In~dent...", C_INDENT}, {U"Font ~size...", C_FONTSIZE}}});
                    m.push_back({U"~Tools", {{U"~Word count", C_WORDCOUNT}, {U"Insert ~date", C_DATE}, {U"Insert ~time", C_TIME}}});
                    break;
                case K_SHEET:
                    m.push_back({U"~Edit",
                                 {{U"Cu~t", C_CUT, U"Ctrl+X"}, {U"~Copy", C_COPY, U"Ctrl+C"}, {U"~Paste", C_PASTE, U"Ctrl+V"}, {U"Cl~ear", C_CLEAR, U"Del"},
                                  {U"", 0, U"", true}, {U"Fill ~down", C_FILLDOWN}, {U"Fill ~right", C_FILLRIGHT}, {U"", 0, U"", true},
                                  {U"~Go to...", C_GOTO, U"F5"}}});
                    m.push_back({U"F~ormat", {{U"~Number...", C_NUMFMT}, {U"~Alignment...", C_ALIGN}, {U"~Column width...", C_COLWIDTH}}});
                    m.push_back({U"~Data",
                                 {{U"~Sort...", C_SORT}, {U"", 0, U"", true}, {U"~Insert row", C_INSROW}, {U"~Delete row", C_DELROW},
                                  {U"Insert ~column", C_INSCOL}, {U"Delete c~olumn", C_DELCOL}}});
                    m.push_back({U"~Chart",
                                 {{d->chart ? U"~Show worksheet" : U"~Chart the selection", d->chart ? C_SHOWSHEET : C_CHART, U"F11"},
                                  {U"Chart ~type...", C_CHARTTYPE}, {U"Chart t~itles...", C_CHARTTITLES}}});
                    break;
                case K_DB:
                    m.push_back({U"~View", {{U"~Form view", C_FORMVIEW, U"F9"}, {U"~List view", C_LISTVIEW, U"F9"}}});
                    m.push_back({U"~Records",
                                 {{U"~Add record", C_ADDREC, U"Ins"}, {U"~Delete record", C_DELREC, U"Ctrl+Del"}, {U"", 0, U"", true},
                                  {U"~Find...", C_FIND, U"Ctrl+F"}, {U"Show ~all records", C_SHOWALL}, {U"", 0, U"", true}, {U"~Sort...", C_SORT}}});
                    m.push_back({U"Fi~elds", {{U"~Define fields...", C_DEFINE}}});
                    m.push_back({U"Re~port", {{U"~Report writer...", C_REPORT}}});
                    break;
                case K_CAL:
                    m.push_back({U"~Appointments",
                                 {{U"~Add...", C_ADDITEM, U"Ins"}, {U"~Change...", C_EDITITEM, U"Enter"}, {U"~Delete", C_DELITEM, U"Del"},
                                  {U"", 0, U"", true}, {U"~Today", C_TODAY, U"Ctrl+Home"}}});
                    break;
                case K_PHONE:
                    m.push_back({U"~Cards", {{U"~Add...", C_ADDITEM, U"Ins"}, {U"~Change...", C_EDITITEM, U"Enter"}, {U"~Delete", C_DELITEM, U"Del"}}});
                    break;
                case K_TODO:
                    m.push_back({U"~Tasks",
                                 {{U"~Add...", C_ADDITEM, U"Ins"}, {U"~Change...", C_EDITITEM, U"Enter"}, {U"Check ~off", C_DONE, U"Space"},
                                  {U"~Delete", C_DELITEM, U"Del"}}});
                    break;
            }
        m.push_back({U"~Window", {{U"IBM Works ~main window", C_MAIN}}});
        m.push_back({U"~Help", {{U"~Help for this part", C_HELP, U"F1"}, {U"", 0, U"", true}, {U"~Product information", C_ABOUT}}});
        mb.close();
        mb.menus = m;
        mb.onOpen = [this](int i) {
            if (mb.menus[i].label != U"~Window") return;
            auto& it = mb.menus[i].items;
            it = {{U"IBM Works ~main window", C_MAIN, U"Ctrl+F6"}, {U"", 0, U"", true}};
            for (int k = 0; k < (int)S.docs.size(); ++k) {
                PmMenuItem mi{itou(k + 1) + U" " + docTitle(*S.docs[k]) + U"  (" + kindName(S.docs[k]->kind) + U")", C_WIN + k};
                mi.checked = k == S.cur;
                it.push_back(mi);
            }
            it.push_back({U"", 0, U"", true});
            it.push_back({U"RetroWrite ~looks...", C_LOOKS, U"Ctrl+Shift+L"});
            it.push_back({U"RetroWrite ~settings...", C_SETTINGS, U"Ctrl+Shift+O"});
        };
    }

    // ================================================================ files
    void fileDialog(bool saving, const std::wstring& suggest, std::function<void(const std::wstring&)> done) {
        if (dir.empty()) dir = S.dir;
        auto d = std::make_unique<PmDialog>();
        d->title = saving ? U"Save As" : U"Open";
        d->w = 460;
        d->h = 300;
        auto st = [&](int x, int y, int w, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {x, y, w, 16};
            d->add(c);
        };
        st(12, 10, 436, saving ? U"Save as filename:" : U"Open filename (.TXT .RTF .DOCX  .WK1 .WKS .CSV  .DBF):");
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
        st(12, 80, 200, U"Directory:");
        st(236, 80, 200, U"File:");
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
                    if (e != L".pxs" && e != L".dbt") fs->items.push_back(fromW(de.name));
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
            dd.done = true;
            done(p);
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    static bool isSheetExt(const std::wstring& e) { return e == L".wk1" || e == L".wks" || e == L".wg1" || e == L".wq1" || e == L".csv"; }
    void openPath(const std::wstring& p) {
        std::wstring e = extOf(p);
        for (int i = 0; i < (int)S.docs.size(); ++i)
            if (!S.docs[i]->path.empty() && lowerW(S.docs[i]->path) == lowerW(p)) {
                S.cur = i;
                return;
            }
        std::string err;
        if (isSheetExt(e)) {
            std::string bytes;
            auto d = std::make_unique<WDoc>();
            d->kind = K_SHEET;
            if (!readAll(p, bytes)) {
                message(U"Open", U"The file could not be read.");
                return;
            }
            if (e == L".csv") d->sh.loadCSV(bytes, 0, 0, false);
            else if (!d->sh.loadWK1(bytes, err)) {
                message(U"Open", U"Not a worksheet: " + U8(err));
                return;
            }
            d->path = p;
            S.docs.push_back(std::move(d));
            S.cur = (int)S.docs.size() - 1;
        } else if (e == L".dbf") {
            if (lowerW(p) == lowerW(pimPath(K_CAL))) return openPim(K_CAL);
            if (lowerW(p) == lowerW(pimPath(K_PHONE))) return openPim(K_PHONE);
            if (lowerW(p) == lowerW(pimPath(K_TODO))) return openPim(K_TODO);
            auto d = std::make_unique<WDoc>();
            d->kind = K_DB;
            if (!d->t.load(wToUtf8(p), err)) {
                message(U"Open", U"Not a database: " + U8(err));
                return;
            }
            d->path = p;
            refreshShown(*d);
            S.docs.push_back(std::move(d));
            S.cur = (int)S.docs.size() - 1;
        } else {
            std::wstring er;
            Editor* ed = A.open(p, 0, er);
            if (!ed) {
                message(U"Open", U"The file could not be opened.\n" + fromW(er));
                return;
            }
            for (int i = 0; i < (int)S.docs.size(); ++i)
                if (S.docs[i]->kind == K_WP && S.docs[i]->ed == ed) {
                    S.cur = i;
                    return;
                }
            auto d = std::make_unique<WDoc>();
            d->kind = K_WP;
            d->ed = ed;
            d->path = p;
            S.docs.push_back(std::move(d));
            S.cur = (int)S.docs.size() - 1;
            lastEd = ed;
        }
        A.addRecent(p);
    }
    void newDoc(int kind) {
        if (kind >= K_CAL) return openPim(kind);
        if (kind == K_REPORT) return chooseReportDb();
        auto d = std::make_unique<WDoc>();
        d->kind = kind;
        d->number = ++S.numbers[kind];
        if (kind == K_WP) {
            d->ed = A.newDoc();
            lastEd = d->ed;
        }
        if (kind == K_DB) {
            d->t.fields = {{"Name", "A30"}, {"Address", "A40"}, {"City", "A20"}, {"Phone", "A20"}};
            d->t.rows.push_back(d->t.blankRow());
            refreshShown(*d);
        }
        S.docs.push_back(std::move(d));
        S.cur = (int)S.docs.size() - 1;
        if (kind == K_DB) defineFields(*S.docs.back());
    }
    void chooseReportDb() {
        std::vector<int> dbs;
        Field f{2, U"Database:"};
        for (int i = 0; i < (int)S.docs.size(); ++i)
            if (S.docs[i]->kind == K_DB) {
                dbs.push_back(i);
                f.items.push_back(docTitle(*S.docs[i]));
            }
        f.items.push_back(U"Open a database file...");
        form(U"Report Writer", {f}, [this, dbs](PmDialog& dd) {
            int k = lsel(dd, 0);
            if (k < (int)dbs.size()) {
                S.cur = dbs[k];
                reportDialog(dbs[k]);
                return;
            }
            fileDialog(false, L"*.DBF", [this](const std::wstring& p) {
                openPath(p);
                WDoc* d2 = cur();
                if (d2 && d2->kind == K_DB) reportDialog(S.cur);
            });
        });
    }
    bool isDirty(WDoc& d) {
        if (d.kind == K_WP) return wpEd(d).doc->dirty;
        if (d.kind == K_REPORT) return false;
        return d.dirty;
    }
    // save d (asking for a name if it has none); then() afterwards
    void saveDoc(int di, bool as, std::function<void()> then = nullptr) {
        WDoc& d = *S.docs[di];
        if (d.kind >= K_CAL) {
            savePim(d);
            if (then) then();
            return;
        }
        if (as || d.path.empty()) {
            std::wstring sug = d.path.empty() ? toW(docTitle(d)) : fileNameOf(d.path);
            if (d.path.empty()) {
                static const wchar_t* ext[] = {L".RTF", L".WK1", L".DBF", L".TXT"};
                sug = L"UNTITLED" + std::to_wstring(d.number ? d.number : 1) + ext[std::min(d.kind, 3)];
            }
            fileDialog(true, sug, [this, di, then](const std::wstring& p) {
                if (di >= (int)S.docs.size()) return;
                S.docs[di]->path = p;
                writeDoc(di, then);
            });
            return;
        }
        writeDoc(di, then);
    }
    void writeDoc(int di, std::function<void()> then) {
        WDoc& d = *S.docs[di];
        std::wstring e = extOf(d.path);
        bool ok = true;
        std::wstring err;
        switch (d.kind) {
            case K_WP: ok = A.save(wpEd(d), d.path, err); break;
            case K_SHEET: ok = writeAll(d.path, e == L".csv" ? d.sh.saveCSV(d.sh.extent()) : d.sh.saveWK1(e == L".wq1")); break;
            case K_DB: {
                d.t.path = wToUtf8(d.path);
                std::string er;
                ok = d.t.save(er);
                err = utf8ToW(er);
                break;
            }
            case K_REPORT: ok = writeAll(d.path, reportText(d.rep)); break;
        }
        if (!ok) {
            message(U"Save", U"The file could not be saved.\n" + fromW(err));
            return;
        }
        d.dirty = false;
        A.addRecent(d.path);
        msg = U"Saved " + fromW(d.path);
        if (then) then();
    }
    void askSave(int di, std::function<void()> then) {
        WDoc& d = *S.docs[di];
        if (!isDirty(d)) {
            then();
            return;
        }
        dlg = pmMessageBox(U"IBM Works", docTitle(d) + U" has changed.\nSave the changes?", {U"~Yes", U"~No", U"Cancel"}, [this, di, then](int b) {
            if (b == 0) saveDoc(di, false, then);
            else if (b == 1) {
                WDoc& d2 = *S.docs[di];
                if (d2.kind == K_WP) wpEd(d2).doc->dirty = false;
                d2.dirty = false;
                then();
            }
        });
    }
    void closeDoc(int di) {
        askSave(di, [this, di] {
            if (di >= (int)S.docs.size()) return;
            WDoc& d = *S.docs[di];
            if (d.kind == K_WP)
                for (int i = 0; i < (int)A.eds.size(); ++i)
                    if (A.eds[i].get() == d.ed) {
                        A.closeDoc(i);
                        break;
                    }
            S.docs.erase(S.docs.begin() + di);
            S.cur = -1;
            lastEd = A.eds.empty() ? nullptr : &A.ed();
        });
    }
    void exitAll() {
        for (int i = 0; i < (int)S.docs.size(); ++i)
            if (isDirty(*S.docs[i])) {
                S.cur = i;
                askSave(i, [this] { exitAll(); });
                return;
            }
        A.quit();
    }
    // print lines of text on the Windows printer, through a RetroWrite document
    void printText(const std::string& text) {
        Editor* e = A.newDoc();
        e->insertText(U8(text));
        e->docHome(false);
        e->doc->dirty = false;
        std::wstring err;
        if (!A.print(*e, 0, 0, true, err) && !err.empty()) message(U"Print", fromW(err));
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i].get() == e) {
                A.closeDoc(i);
                break;
            }
        lastEd = A.eds.empty() ? nullptr : &A.ed();
    }
    // a document of RetroWrite's that this look has not seen comes in as a Works document
    Editor* lastEd = nullptr;
    void adoptDocument() {
        if (A.eds.empty()) return;
        Editor* e = &A.ed();
        if (e == lastEd) return;
        lastEd = e;
        for (auto& d : S.docs)
            if (d->kind == K_WP && d->ed == e) return;
        std::wstring p = e->doc->path;
        std::wstring x = extOf(p);
        if (!p.empty() && (isSheetExt(x) || x == L".dbf")) {
            openPath(p);
            if (!e->doc->dirty)
                for (int i = 0; i < (int)A.eds.size(); ++i)
                    if (A.eds[i].get() == e) {
                        A.closeDoc(i);
                        break;
                    }
            lastEd = A.eds.empty() ? nullptr : &A.ed();
            return;
        }
        if (p.empty() && e->doc->empty()) return;
        auto d = std::make_unique<WDoc>();
        d->kind = K_WP;
        d->ed = e;
        d->path = p;
        d->number = ++S.numbers[K_WP];
        S.docs.push_back(std::move(d));
        S.cur = (int)S.docs.size() - 1;
    }

    // ================================================================ commands
    void command(int id) {
        mb.close();
        WDoc* d = cur();
        if (id >= C_WIN) {
            S.cur = std::clamp(id - C_WIN, -1, (int)S.docs.size() - 1);
            return;
        }
        if (d && d->kind == K_SHEET && d->view.mode != pmsheet::M_READY && id != C_HELP) {
            bool ch = false;
            if (!d->view.commit(d->sh, msg, ch)) return;
            if (ch) {
                d->dirty = true;
                d->sh.changed();
            }
        }
        if (d && d->kind == K_DB && d->editing && !commitDB(*d)) return;
        Editor* e = d && d->kind == K_WP ? &wpEd(*d) : nullptr;
        std::wstring err;
        switch (id) {
            // ---- File
            case C_NEW: {
                Field f{2, U"Create a new:"};
                for (int k = 0; k < K_COUNT; ++k) f.items.push_back(kindName(k));
                f.sel = d ? d->kind : 0;
                form(U"New", {f}, [this](PmDialog& dd) { newDoc(lsel(dd, 0)); });
                return;
            }
            case C_OPEN: fileDialog(false, L"", [this](const std::wstring& p) { openPath(p); }); return;
            case C_SAVE:
                if (d) saveDoc(S.cur, false);
                return;
            case C_SAVEAS:
                if (d) saveDoc(S.cur, true);
                return;
            case C_CLOSE:
                if (d) closeDoc(S.cur);
                return;
            case C_PRINT:
                if (!d) return;
                if (e) {
                    if (!A.print(*e, 0, 0, true, err) && !err.empty()) message(U"Print", fromW(err));
                } else if (d->kind == K_SHEET) {
                    std::string t;
                    for (auto& l : d->sh.printLines(d->view.sel ? d->view.selection() : d->sh.extent(), false)) t += l + "\n";
                    printText(t);
                } else if (d->kind == K_REPORT)
                    printText(reportText(d->rep));
                else
                    printText(tableText(*d));
                return;
            case C_EXIT: exitAll(); return;
            // ---- Edit
            case C_UNDO:
                if (e) e->undo();
                return;
            case C_REDO:
                if (e) e->redo();
                return;
            case C_CUT:
            case C_COPY:
                if (e && e->hasSel()) {
                    if (id == C_CUT) A.cut(*e);
                    else A.copy(*e);
                } else if (d && d->kind == K_SHEET)
                    sheetCopy(*d, id == C_CUT);
                return;
            case C_PASTE:
                if (e) {
                    if (e->hasSel()) e->deleteSel();
                    e->selOn = false;
                    A.paste(*e);
                } else if (d && d->kind == K_SHEET)
                    sheetPaste(*d);
                return;
            case C_CLEAR:
                if (e && e->hasSel()) e->deleteSel();
                else if (d && d->kind == K_SHEET) {
                    d->sh.eraseRange(d->view.selection());
                    d->dirty = true;
                    d->sh.changed();
                }
                return;
            case C_SELALL:
                if (e) {
                    e->docHome(false);
                    e->startSel(false);
                    e->docEnd(true);
                }
                return;
            case C_FIND:
                if (e) findDialog(false);
                else if (d && d->kind == K_DB)
                    form(U"Find", {Field{0, U"Find records with:", d->findText}}, [this](PmDialog& dd) {
                        WDoc* d2 = cur();
                        d2->findText = U8(fld(dd, 0));
                        d2->rec = 0;
                        refreshShown(*d2);
                        msg = itou((int)d2->shown.size()) + U" records found";
                    });
                return;
            case C_FINDNEXT:
                if (e) {
                    if (e->find.text.empty()) findDialog(false);
                    else if (!e->findNext()) msg = U"Not found: " + e->find.text;
                }
                return;
            case C_REPLACE:
                if (e) findDialog(true);
                return;
            // ---- Format (word processor)
            case C_BOLD: if (e) e->toggleAttr(A_BOLD); return;
            case C_ITALIC: if (e) e->toggleAttr(A_ITALIC); return;
            case C_UNDER: if (e) e->toggleAttr(A_UNDER); return;
            case C_NORMAL: if (e) e->setAttr(A_FORMAT, false); return;
            case C_LEFT: if (e) e->setAlign(AL_LEFT); return;
            case C_CENTER: if (e) e->setAlign(AL_CENTER); return;
            case C_RIGHT: if (e) e->setAlign(AL_RIGHT); return;
            case C_JUSTIFY: if (e) e->setAlign(AL_JUSTIFY); return;
            case C_INDENT:
                if (e) {
                    int cur0 = e->doc->paras[e->cur.p].indL;
                    form(U"Indent", {Field{0, U"Left indent (characters):", itou(cur0)}}, [this, cur0](PmDialog& dd) {
                        WDoc* d2 = cur();
                        if (!d2 || d2->kind != K_WP) return;
                        int n = std::clamp(std::atoi(fld(dd, 0).c_str()), 0, 40);
                        wpEd(*d2).indent(n - cur0, 0);
                    });
                }
                return;
            case C_FONTSIZE: {
                Field f{2, U"Font size:"};
                static const int sizes[] = {10, 11, 12, 14, 16, 18};
                for (int k = 0; k < 6; ++k) {
                    f.items.push_back(itou(sizes[k]) + U" point");
                    if (sizes[k] == wpFontPts()) f.sel = k;
                }
                form(U"Font Size", {f}, [this](PmDialog& dd) { A.setOpt("works.font", sizes[std::clamp(lsel(dd, 0), 0, 5)]); });
                return;
            }
            case C_WORDCOUNT:
                if (e) {
                    App::WordStats w = A.wordStats(*e);
                    message(U"Word Count", U"Words: " + itou(w.words) + U"\nCharacters: " + itou(w.chars) + U" (" + itou(w.charsNoSpace) +
                                               U" without spaces)\nParagraphs: " + itou(w.paras));
                }
                return;
            case C_DATE:
            case C_TIME:
                if (e) {
                    if (e->hasSel()) e->deleteSel();
                    e->selOn = false;
                    e->insertText(fromW(A.dateTime(id == C_DATE, id == C_TIME)));
                }
                return;
            // ---- spreadsheet
            case C_NUMFMT: {
                if (!d || d->kind != K_SHEET) return;
                Field f{2, U"Format:"};
                f.items = {U"General", U"Fixed", U"Currency", U"Comma", U"Percent", U"Date (MM/DD/YY)", U"Time", U"Text"};
                form(U"Number Format", {f, Field{0, U"Decimal places:", U"2"}, Field{0, U"Cells:", U8(d->view.selText())}}, [this](PmDialog& dd) {
                    WDoc* d2 = cur();
                    Range r;
                    if (!d2->sh.rangeOf(rangeOfWorks(fld(dd, 2)), r)) return;
                    int dec = std::clamp(std::atoi(fld(dd, 1).c_str()), 0, 15);
                    static const uint8_t base[] = {sheet::F_GENERAL, sheet::F_FIXED, sheet::F_CURRENCY, sheet::F_COMMA, sheet::F_PERCENT, sheet::F_D4, sheet::F_D7, sheet::F_TEXT};
                    int k = std::clamp(lsel(dd, 0), 0, 7);
                    uint8_t fm = base[k];
                    if (k >= 1 && k <= 4) fm |= dec;
                    d2->sh.formatRange(r, fm);
                    d2->dirty = true;
                }, 420);
                return;
            }
            case C_ALIGN: {
                if (!d || d->kind != K_SHEET) return;
                Field f{2, U"Alignment:"};
                f.items = {U"Left", U"Right", U"Center"};
                form(U"Alignment", {f, Field{0, U"Cells:", U8(d->view.selText())}}, [this](PmDialog& dd) {
                    WDoc* d2 = cur();
                    Range r;
                    if (!d2->sh.rangeOf(rangeOfWorks(fld(dd, 1)), r)) return;
                    d2->sh.labelRange(r, "'\"^"[std::clamp(lsel(dd, 0), 0, 2)]);
                    d2->dirty = true;
                });
                return;
            }
            case C_COLWIDTH: {
                if (!d || d->kind != K_SHEET) return;
                int w0 = d->sh.colWidth(d->view.curC);
                form(U"Column Width", {Field{0, U"Width (characters):", itou(w0 ? w0 : 9)}}, [this](PmDialog& dd) {
                    WDoc* d2 = cur();
                    int w = std::clamp(std::atoi(fld(dd, 0).c_str()), 1, 120);
                    Range r = d2->view.selection();
                    for (int col = r.c1; col <= r.c2; ++col) d2->sh.setWidth(col, w);
                    d2->dirty = true;
                });
                return;
            }
            case C_SORT:
                if (d && d->kind == K_SHEET) {
                    Range r = d->view.sel ? d->view.selection() : d->sh.extent();
                    form(U"Sort", {Field{0, U"Cells:", U8(rangeToWorks(sheet::rangeName(r)))}, Field{0, U"By column:", U8(sheet::colName(d->view.curC))},
                                   Field{1, U"Descending"}},
                         [this](PmDialog& dd) {
                             WDoc* d2 = cur();
                             Range r2, k;
                             std::string col = fld(dd, 1);
                             if (!d2->sh.rangeOf(rangeOfWorks(fld(dd, 0)), r2) || !d2->sh.rangeOf(col + "1", k)) return;
                             d2->sh.sort(r2, k.c1, !chk(dd, 2), -1, true);
                             d2->dirty = true;
                             d2->sh.changed();
                         }, 400);
                } else if (d && d->kind == K_DB) {
                    Field f{2, U"Sort by:"};
                    for (auto& fd : d->t.fields) f.items.push_back(U8(fd.name));
                    f.sel = d->fld;
                    form(U"Sort Records", {f, Field{1, U"Descending"}}, [this](PmDialog& dd) {
                        WDoc* d2 = cur();
                        int k = lsel(dd, 0);
                        bool desc = chk(dd, 1);
                        std::stable_sort(d2->t.rows.begin(), d2->t.rows.end(), [&](const std::vector<pdx::V>& a, const std::vector<pdx::V>& b) {
                            int c = pdx::compare(a[k], b[k]);
                            return desc ? c > 0 : c < 0;
                        });
                        d2->dirty = true;
                        refreshShown(*d2);
                    });
                }
                return;
            case C_INSROW:
            case C_DELROW:
            case C_INSCOL:
            case C_DELCOL:
                if (d && d->kind == K_SHEET) {
                    Range r = d->view.selection();
                    if (id == C_INSROW) d->sh.insertRows(r.r1, r.rows());
                    if (id == C_DELROW) d->sh.deleteRows(r.r1, r.rows());
                    if (id == C_INSCOL) d->sh.insertCols(r.c1, r.cols());
                    if (id == C_DELCOL) d->sh.deleteCols(r.c1, r.cols());
                    d->view.sel = false;
                    d->dirty = true;
                    d->sh.changed();
                }
                return;
            case C_FILLDOWN:
            case C_FILLRIGHT:
                if (d && d->kind == K_SHEET && d->view.sel) {
                    Range r = d->view.selection();
                    if (id == C_FILLDOWN && r.rows() > 1) d->sh.copyTo(Range(r.c1, r.r1, r.c2, r.r1), Range(r.c1, r.r1 + 1, r.c2, r.r2));
                    if (id == C_FILLRIGHT && r.cols() > 1) d->sh.copyTo(Range(r.c1, r.r1, r.c1, r.r2), Range(r.c1 + 1, r.r1, r.c2, r.r2));
                    d->dirty = true;
                    d->sh.changed();
                }
                return;
            case C_CHART:
                if (d && d->kind == K_SHEET) {
                    bool any = false;
                    for (bool h : d->sh.graph.has) any = any || h;
                    if (d->view.sel || !any) pmsheet::autoGraph(d->sh, d->view.sel ? d->view.selection() : d->sh.extent());
                    d->chart = true;
                    d->dirty = true;
                }
                return;
            case C_SHOWSHEET:
                if (d) d->chart = false;
                return;
            case C_CHARTTYPE:
                if (d && d->kind == K_SHEET) {
                    Field f{2, U"Chart type:"};
                    f.items = {U"Line", U"Bar", U"XY", U"Stacked bar", U"Pie"};
                    f.sel = d->sh.graph.type;
                    form(U"Chart Type", {f}, [this](PmDialog& dd) {
                        cur()->sh.graph.type = lsel(dd, 0);
                        cur()->chart = true;
                    });
                }
                return;
            case C_CHARTTITLES:
                if (d && d->kind == K_SHEET) {
                    const sheet::GraphSet& g = d->sh.graph;
                    form(U"Chart Titles", {Field{0, U"Title:", U8(g.title1)}, Field{0, U"Subtitle:", U8(g.title2)}, Field{0, U"X axis:", U8(g.xtitle)},
                                           Field{0, U"Y axis:", U8(g.ytitle)}},
                         [this](PmDialog& dd) {
                             sheet::GraphSet& g2 = cur()->sh.graph;
                             g2.title1 = fld(dd, 0);
                             g2.title2 = fld(dd, 1);
                             g2.xtitle = fld(dd, 2);
                             g2.ytitle = fld(dd, 3);
                             cur()->chart = true;
                         }, 420);
                }
                return;
            case C_GOTO:
                if (d && d->kind == K_SHEET)
                    form(U"Go To", {Field{0, U"Cell:", U8(sheet::cellName(d->view.curC, d->view.curR))}}, [this](PmDialog& dd) {
                        WDoc* d2 = cur();
                        Range r;
                        if (!d2->sh.rangeOf(rangeOfWorks(fld(dd, 0)), r)) return;
                        d2->view.sel = false;
                        d2->view.curC = r.c1;
                        d2->view.curR = r.r1;
                    });
                return;
            // ---- database
            case C_FORMVIEW: if (d) d->listView = false; return;
            case C_LISTVIEW: if (d) d->listView = true; return;
            case C_ADDREC: if (d) addRecord(*d); return;
            case C_DELREC:
                if (d && recIdx(*d) >= 0)
                    dlg = pmMessageBox(U"Delete Record", U"Delete this record?", {U"~Yes", U"~No"}, [this](int b) {
                        WDoc* d2 = cur();
                        if (b != 0 || !d2 || recIdx(*d2) < 0) return;
                        d2->t.rows.erase(d2->t.rows.begin() + recIdx(*d2));
                        d2->dirty = true;
                        refreshShown(*d2);
                    });
                return;
            case C_SHOWALL:
                if (d) {
                    d->findText.clear();
                    refreshShown(*d);
                }
                return;
            case C_DEFINE: if (d && d->kind == K_DB) defineFields(*d); return;
            case C_REPORT: if (d && d->kind == K_DB) reportDialog(S.cur); return;
            // ---- personal information
            case C_ADDITEM:
            case C_EDITITEM: {
                if (!d) return;
                int row = id == C_EDITITEM ? recIdx(*d) : -1;
                if (d->kind == K_CAL) {
                    auto ap = dayAppts(*d, xb::julian(d->year, d->month, d->day));
                    row = id == C_EDITITEM && !ap.empty() ? ap[std::clamp(calSel, 0, (int)ap.size() - 1)] : -1;
                    apptDialog(*d, row);
                } else if (d->kind == K_PHONE)
                    cardDialog(*d, row);
                else if (d->kind == K_TODO)
                    taskDialog(*d, row);
                return;
            }
            case C_DELITEM:
                if (!d) return;
                if (d->kind == K_CAL) {
                    calListFocus = true;
                    Key k;
                    k.vk = VK_DELETE;
                    calKey(*d, k);
                } else if (recIdx(*d) >= 0)
                    dlg = pmMessageBox(U"Delete", d->kind == K_PHONE ? U"Delete this card?" : U"Delete this task?", {U"~Yes", U"~No"}, [this](int b) {
                        WDoc* d2 = cur();
                        if (b != 0 || !d2 || recIdx(*d2) < 0) return;
                        d2->t.rows.erase(d2->t.rows.begin() + recIdx(*d2));
                        savePim(*d2);
                        sortPim(*d2);
                    });
                return;
            case C_TODAY:
                if (d && d->kind == K_CAL) {
                    SYSTEMTIME st;
                    GetLocalTime(&st);
                    d->year = st.wYear;
                    d->month = st.wMonth;
                    d->day = st.wDay;
                }
                return;
            case C_DONE:
                if (d && d->kind == K_TODO && recIdx(*d) >= 0) {
                    auto& r = d->t.rows[recIdx(*d)];
                    r[0] = pdx::V::A(r[0].s == "Y" ? "" : "Y");
                    int keep = recIdx(*d);
                    savePim(*d);
                    sortPim(*d);
                    for (int i = 0; i < (int)d->shown.size(); ++i)
                        if (d->shown[i] == keep) d->rec = i;
                }
                return;
            // ---- window, help
            case C_MAIN: S.cur = -1; return;
            case C_LOOKS: A.openLookPicker(); return;
            case C_SETTINGS: A.openSettings(); return;
            case C_HELP: helpFor(d ? d->kind : -1); return;
            case C_ABOUT:
                message(U"Product information", U"IBM Works look for RetroWrite\nModelled on IBM Works from the OS/2 Warp BonusPak (1994).\nRetroWrite 1.24");
                return;
        }
    }
    static std::string rangeOfWorks(const std::string& t) {
        std::string r = t;
        size_t p = r.find(':');
        if (p != std::string::npos) r.replace(p, 1, "..");
        return r;
    }
    static std::string rangeToWorks(const std::string& t) {
        std::string r = t;
        size_t p = r.find("..");
        if (p != std::string::npos) r.replace(p, 2, ":");
        return r;
    }
    std::string tableText(WDoc& d) {
        std::string out = S8(docTitle(d)) + "\n\n";
        std::vector<int> order = d.shown;
        if (order.empty())
            for (int i = 0; i < (int)d.t.rows.size(); ++i) order.push_back(i);
        for (int i : order) {
            std::string line;
            for (size_t k = 0; k < d.t.fields.size(); ++k) {
                std::string v = pdx::show(d.t.rows[i][k], d.t.fields[k]);
                if (v.empty()) continue;
                line += (line.empty() ? "" : "   ") + v;
            }
            out += line + "\n";
        }
        return out;
    }
    void helpFor(int kind) {
        std::u32string t;
        switch (kind) {
            case K_WP:
                t = U"Type the text; Shift+arrows select.\nCtrl+B bold, Ctrl+I italic, Ctrl+U underline, Ctrl+Space normal.\n"
                    U"Ctrl+L / Ctrl+E / Ctrl+R / Ctrl+J align left / center / right / justify.\n"
                    U"Ctrl+Z undo, Ctrl+X/C/V clipboard, Ctrl+F find, F3 find next, Ctrl+H replace.\n"
                    U"Files: .RTF and .DOCX keep the formatting, .TXT is plain text.";
                break;
            case K_SHEET:
                t = U"Type numbers, text or formulas: =SUM(B2:B5), =B2*1.05, =AVG(C2:C9).\n"
                    U"While typing a formula, the arrow keys point at cells; : or . anchors a range.\n"
                    U"F2 edits a cell, Shift+arrows select, Del clears, F5 goes to a cell.\n"
                    U"Chart the selection with F11 (Chart menu: type and titles; Esc returns).\n"
                    U"Files: .WK1 (1-2-3), .WKS, .CSV.";
                break;
            case K_DB:
                t = U"Form view shows one record, list view all of them (F9 switches).\n"
                    U"Type to fill in a field, F2 to change it; Enter or Tab stores it.\n"
                    U"Ins adds a record, Ctrl+Del removes it; Ctrl+F finds, Records Sort sorts.\n"
                    U"Fields Define fields adds or removes fields. Report Report writer prints\n"
                    U"columns with groups and totals. Files: .DBF (dBASE), as the Paradox look keeps them.";
                break;
            case K_CAL:
                t = U"Arrows choose a day, PgUp/PgDn the month, Ctrl+Home today.\n"
                    U"Ins or Enter adds an appointment; Tab moves to the day's list, where Enter\n"
                    U"changes one and Del removes it. Appointments are saved as you go.";
                break;
            case K_PHONE: t = U"Up/Down or a letter (or the tabs) find a card.\nIns adds a card, Enter changes it, Del removes it."; break;
            case K_TODO: t = U"Space checks a task off (or back on), Ins adds one, Enter changes it,\nDel removes it. Overdue tasks are red."; break;
            case K_REPORT: t = U"Arrows and PgUp/PgDn scroll the report. File Print prints it, Save as writes it as text."; break;
            default:
                t = U"Choose a part with the arrows and Enter (or a click).\nFile New makes a document of any kind, File Open opens one;\n"
                    U"the Window menu goes between the open documents and this window (Ctrl+F6).";
        }
        message(U"IBM Works Help", t);
    }

    // ================================================================ input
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
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            int r = mb.altLetter(k.vk);
            if (r > 0) command(r);
            return;
        }
        msg.clear();
        if (k.ctrl && k.vk == VK_F6) {
            int n = (int)S.docs.size();
            S.cur = S.cur + 1 >= n ? -1 : S.cur + 1;
            return;
        }
        if (k.vk == VK_F3 && !k.ctrl && !k.alt && !(cur() && cur()->kind == K_WP)) {
            command(C_EXIT);
            return;
        }
        WDoc* d = cur();
        if (k.ctrl && !k.alt && (!d || d->kind != K_WP) && (!d || d->kind != K_SHEET || d->view.mode == pmsheet::M_READY)) {
            if (k.vk == 'N') {
                command(C_NEW);
                return;
            }
            if (k.vk == 'O') {
                command(C_OPEN);
                return;
            }
        }
        if (!d) {
            mainKey(k);
            return;
        }
        switch (d->kind) {
            case K_WP: wpKey(*d, k); break;
            case K_SHEET: sheetKey(*d, k); break;
            case K_DB: dbKey(*d, k); break;
            case K_REPORT: {
                int n = (int)d->rep.rows.size() + 5;
                if (k.vk == VK_UP) d->repTop = std::max(0, d->repTop - 1);
                if (k.vk == VK_DOWN) d->repTop = std::min(n, d->repTop + 1);
                if (k.vk == VK_PRIOR) d->repTop = std::max(0, d->repTop - 20);
                if (k.vk == VK_NEXT) d->repTop = std::min(n, d->repTop + 20);
                if (k.vk == VK_HOME) d->repTop = 0;
                if (k.ctrl && k.vk == 'P') command(C_PRINT);
                if (k.vk == VK_F1) command(C_HELP);
                break;
            }
            case K_CAL: calKey(*d, k); break;
            case K_PHONE: phoneKey(*d, k); break;
            case K_TODO: todoKey(*d, k); break;
        }
    }
    void onChar(char32_t ch) override {
        if (dlg) {
            dlg->ch(ch);
            return;
        }
        if (mb.isActive() || ch < 32) return;
        WDoc* d = cur();
        if (!d) return;
        switch (d->kind) {
            case K_WP: wpChar(*d, ch); break;
            case K_SHEET:
                if (!d->chart) d->view.ch(ch, d->sh);
                break;
            case K_DB: dbChar(*d, ch); break;
            case K_PHONE: phoneLetter(*d, ch); break;
            default: break;
        }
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
            wpDrag = false;
            sheetDrag = false;
            return;
        }
        if (frame.minBtn.in(x, y) && ev == ME_DOWN) {
            A.minimize();
            return;
        }
        if (frame.maxBtn.in(x, y) && ev == ME_DOWN) {
            A.toggleFullscreen();
            return;
        }
        WDoc* d = cur();
        if (!d) {
            if (ev != ME_DOWN && ev != ME_DBL) return;
            for (int i = 0; i < 8; ++i)
                if (mainBtn[i].in(x, y)) {
                    S.mainSel = i;
                    openPart(i);
                }
            return;
        }
        switch (d->kind) {
            case K_WP: {
                Editor& e = wpEd(*d);
                if (ev == ME_DOWN || ev == ME_DBL) {
                    int h = pmScrollHit(*canvas, wpVs, x, y);
                    if (h) {
                        int maxTop = std::max(0, (int)e.lay.lines.size() - wpRows);
                        e.top = std::clamp(e.top + (h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -wpRows : h == 1 ? wpRows : 0), 0, maxTop);
                        wpFollow = false;
                        return;
                    }
                }
                if (ev == ME_MOVE && !wpDrag) return;
                if (ev != ME_MOVE && !body.in(x, y)) return;
                Pos p = wpPosAt(x, y);
                if (ev == ME_DOWN) {
                    e.moveTo(p, false);
                    e.startSel(false);
                    wpDrag = true;
                } else if (ev == ME_MOVE) {
                    e.moveTo(p, true);
                    wpFollow = false;
                } else if (ev == ME_DBL) {
                    Pos a, b;
                    e.moveTo(p, false);
                    if (e.wordAt(a, b)) {
                        e.moveTo(a, false);
                        e.startSel(false);
                        e.moveTo(b, true);
                    }
                }
                return;
            }
            case K_SHEET: {
                if (d->chart) return;
                bool ch = false;
                if (ev == ME_MOVE) {
                    if (sheetDrag) d->view.mouse(x, y, true, d->sh, msg, ch);
                    return;
                }
                if (d->view.scrollHit(*canvas, x, y)) return;
                if (d->view.mouse(x, y, false, d->sh, msg, ch)) {
                    sheetDrag = d->view.mode == pmsheet::M_READY;
                    if (ch) {
                        d->dirty = true;
                        d->sh.changed();
                    }
                }
                return;
            }
            case K_DB:
                if (ev == ME_DOWN && d->listView && dbArea.in(x, y)) {
                    int r = d->top + (y - dbArea.y) / std::max(1, dbRowH) - 1;
                    if (r >= 0 && r < (int)d->shown.size() && commitDB(*d)) {
                        d->rec = r;
                        for (auto& cx : dbColX)
                            if (x >= cx.second) d->fld = cx.first;
                    }
                }
                return;
            case K_CAL:
                if (ev != ME_DOWN && ev != ME_DBL) return;
                if (calPrev.in(x, y)) calMonthStep(*d, -1);
                else if (calNext.in(x, y)) calMonthStep(*d, 1);
                else if (calGrid.in(x, y)) {
                    int cw = calGrid.w / 7, dh = canvas->fontHeight(PMF_SMALL) + canvas->S(6), ch = (calGrid.h - dh) / 6;
                    if (y < calGrid.y + dh) return;
                    int cell = (y - calGrid.y - dh) / std::max(1, ch) * 7 + (x - calGrid.x) / std::max(1, cw);
                    int startDow = xb::dow(xb::julian(d->year, d->month, 1)) - 1;
                    int day = cell - startDow + 1;
                    if (day >= 1 && xb::julian(d->year, d->month, day) > 0) {
                        d->day = day;
                        calListFocus = false;
                        if (ev == ME_DBL) apptDialog(*d, -1);
                    }
                } else if (calList.in(x, y)) {
                    calListFocus = true;
                    int lh = canvas->fontHeight(PMF_SYSTEM) + canvas->S(6);
                    int i = (y - calList.y - canvas->S(16) - canvas->fontHeight(PMF_SYSTEM_BOLD)) / std::max(1, lh);
                    auto ap = dayAppts(*d, xb::julian(d->year, d->month, d->day));
                    if (i >= 0 && i < (int)ap.size()) {
                        calSel = i;
                        if (ev == ME_DBL) apptDialog(*d, ap[i]);
                    }
                }
                return;
            case K_PHONE:
                if (ev != ME_DOWN && ev != ME_DBL) return;
                for (int k = 0; k < (int)phTabs.size(); ++k)
                    if (phTabs[k].in(x, y)) {
                        phoneLetter(*d, U'A' + k);
                        return;
                    }
                if (phList.in(x, y)) {
                    int lh = canvas->fontHeight(PMF_SYSTEM) + canvas->S(6);
                    int i = d->top + (y - phList.y - canvas->S(4)) / std::max(1, lh);
                    if (i >= 0 && i < (int)d->shown.size()) {
                        d->rec = i;
                        if (ev == ME_DBL) cardDialog(*d, recIdx(*d));
                    }
                }
                return;
            case K_TODO:
                if ((ev == ME_DOWN || ev == ME_DBL) && tdList.in(x, y)) {
                    int lh = canvas->fontHeight(PMF_SYSTEM) + canvas->S(10);
                    int i = d->top + (y - tdList.y - lh - canvas->S(4)) / std::max(1, lh);
                    if (i >= 0 && i < (int)d->shown.size()) {
                        d->rec = i;
                        if (x < tdList.x + canvas->S(50)) command(C_DONE);
                        else if (ev == ME_DBL) taskDialog(*d, recIdx(*d));
                    }
                }
                return;
            default: return;
        }
    }
    void onWheel(int lines) override {
        WDoc* d = cur();
        if (!d) return;
        if (d->kind == K_WP) {
            Editor& e = wpEd(*d);
            e.top = std::clamp(e.top - lines * 3, 0, std::max(0, (int)e.lay.lines.size() - wpRows));
            wpFollow = false;
        } else if (d->kind == K_SHEET)
            d->view.wheel(lines);
        else if (d->kind == K_REPORT)
            d->repTop = std::max(0, d->repTop - lines * 3);
    }

private:
    bool sheetDrag = false;
    void mainKey(const Key& k) {
        switch (k.vk) {
            case VK_LEFT: S.mainSel = (S.mainSel + 7) % 8; return;
            case VK_RIGHT: S.mainSel = (S.mainSel + 1) % 8; return;
            case VK_UP:
            case VK_DOWN: S.mainSel = (S.mainSel + 4) % 8; return;
            case VK_RETURN: openPart(S.mainSel); return;
            case VK_F1: command(C_HELP); return;
        }
    }
    void openPart(int i) {
        switch (i) {
            case 0: newDoc(K_WP); return;
            case 1: newDoc(K_SHEET); return;
            case 2: newDoc(K_DB); return;
            case 3: chooseReportDb(); return;
            case 4: openPim(K_CAL); return;
            case 5: openPim(K_PHONE); return;
            case 6: openPim(K_TODO); return;
            case 7: command(C_OPEN); return;
        }
    }
};

}  // namespace

Theme* makeIBMWorksTheme(App& a) { return new IBMWorks(a); }
