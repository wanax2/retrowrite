// framework.cpp - Ashton-Tate Framework (1984; Framework II 1985), the integrated program built on
// FRAMES: word, spreadsheet, database, graph, outline and empty frames laid out on a desktop.
//
// The desktop: the menu bar on the top line (Disk Create Edit Locate Frames Words Numbers Graphs
// Print DOS - F10 or Ctrl + the first letter pulls one down), the frames with their labels in the
// borders, and the status line at the bottom. Arrow keys / Tab choose a frame; Enter (or +) goes
// IN to work on its contents, Esc (or -) comes back OUT. F6 zooms the frame to the whole screen,
// F7 moves and sizes it, F2 edits its label; inside, F3 copies and F4 moves the highlighted text
// or range, F5 extends the highlight, F8 recalculates, F9 draws the graph of the highlighted
// numbers. Outline frames hold frames as numbered entries (1, 1.1 ...): Enter opens one.
// The model (apps/frame/core) keeps the desktop, saved as a .FWX file.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <map>
#include "frames.h"
#include "look.h"

using namespace look;

namespace {

fw::Desktop& desk() {
    static fw::Desktop d;
    return d;
}
bool& deskLoaded() {
    static bool b = false;
    return b;
}
std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring fwDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\Framework";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
bool readAllW(const std::wstring& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
bool writeAllW(const std::wstring& p, const std::string& d) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}

struct PItem {
    std::string name;   // '&' before the hot letter
    std::string key;    // shortcut shown at the right
    std::function<void()> act;
    bool sep = false;
};
struct PMenu {
    std::string name;
    std::vector<PItem> items;
};

const char* kHelpLines[] = {
    "FRAMEWORK - KEYS",
    "",
    " On the desktop:  arrows or Tab choose a frame; Enter or + goes IN to it.",
    " Inside a frame:  Esc or - (keypad) comes back OUT to the desktop.",
    "",
    " F1  Help              F2  Edit the label (desktop) / the cell (inside)",
    " F3  Copy              F4  Move   (the highlighted text, cells or frame)",
    " F5  Extend highlight  F6  Zoom (the frame fills the screen, and back)",
    " F7  Move/size frame   F8  Recalculate",
    " F9  Draw: graph the highlighted spreadsheet range",
    " F10 or Ctrl + letter  the menus: Disk Create Edit Locate Frames Words",
    "                       Numbers Graphs Print DOS   (Ctrl-O for DOS)",
    " Ctrl-S  save the desktop",
    "",
    " Word frames:   type; Shift+arrows (or F5 then arrows) highlight text.",
    " Spreadsheets:  type a number, a label or a formula (+B2*2, @SUM(B2..B5));",
    "                Enter stores it; F2 edits; Del erases; Shift+arrows mark",
    "                a range (for F3/F4, Numbers and Graphs).",
    " Databases:     field names across the top, one record per row; Ins adds",
    "                a record, Del (not typing) deletes one; Enter stores a value.",
    " Outlines:      numbered entries; Enter opens one, Ins adds one, Del",
    "                deletes, Alt-Up/Alt-Down move it, F2 renames it.",
    " Graphs:        draw a range of a spreadsheet frame; Graphs menu: Bar,",
    "                Stacked bar, Line, Pie, series by rows or columns, range.",
    "",
    " The desktop is saved as a .FWX file (Disk Save); spreadsheets inside it",
    " can be exported as .WK1 for Lotus 1-2-3, Quattro Pro and Symphony.",
    "",
    " Press Esc to return.",
    nullptr};

// ================================================================ the look
class FrameworkTheme : public LookBase {
public:
    explicit FrameworkTheme(App& a) : LookBase(a), D(desk()) { startup(); }
    const wchar_t* name() const override { return L"Framework"; }
    bool idle() const override { return pr.type == Prompt::NONE && menuOpen < 0 && mode == MD_DESK && stack.empty(); }
    bool requestClose() override {
        menuOpen = -1;
        pr = Prompt{};
        exitAsk();
        return false;
    }
    void onActivate() override { adoptCurrentDocument(); }

private:
    fw::Desktop& D;
    enum Mode { MD_DESK, MD_IN, MD_SIZE, MD_HELP };
    Mode mode = MD_DESK;
    int sel = -1;                 // the chosen desktop frame
    std::vector<int> stack;       // frames gone into (the last is the one being worked on)
    bool zoom = false;
    std::map<int, std::unique_ptr<Editor>> eds;  // word / empty / outline-note frames being edited
    // highlight (F5 / Shift+arrows) in spreadsheet frames
    bool extend = false;
    bool hasMark = false;
    int markC = 0, markR = 0;
    // F3 / F4 pending: "to where?"
    int pending = 0;              // 0 none, 1 copy, 2 move
    sheet::Range pendRange;
    // cell / field entry
    bool entering = false;
    std::u32string ebuf;
    int ecur = 0;
    // menus
    int menuOpen = -1, menuItem = 0;
    std::vector<std::pair<int, int>> barX;
    // colours
    uint8_t cBar = AT(BLACK, CYAN), cBarHot = AT(RED, CYAN), cBarSel = AT(WHITE, BLACK), cBarSelHot = AT(YELLOW, BLACK),
            cDesk = AT(BLUE, BLACK), cFrame = AT(LIGHTGRAY, BLACK), cBorder = AT(CYAN, BLACK), cBorderSel = AT(YELLOW, BLACK),
            cLabel = AT(WHITE, BLACK), cHi = AT(BLACK, CYAN), cHead = AT(BLACK, LIGHTGRAY), cStatus = AT(BLACK, CYAN),
            cMenu = AT(BLACK, LIGHTGRAY), cMenuHot = AT(RED, LIGHTGRAY), cMenuSel = AT(WHITE, BLACK), cDim = AT(DARKGRAY, BLACK);
    int scheme() const { return A.opt("framework.screen", 0); }
    void colors() {
        if (scheme() == 1) {
            cBar = cStatus = cMenu = cHead = cHi = AT(BLACK, LIGHTGRAY);
            cBarHot = cMenuHot = AT(WHITE, LIGHTGRAY);
            cBarSel = cMenuSel = AT(LIGHTGRAY, BLACK);
            cBarSelHot = AT(WHITE, BLACK);
            cDesk = AT(DARKGRAY, BLACK);
            cFrame = AT(LIGHTGRAY, BLACK);
            cBorder = AT(LIGHTGRAY, BLACK);
            cBorderSel = AT(WHITE, BLACK);
            cLabel = AT(WHITE, BLACK);
            cDim = AT(DARKGRAY, BLACK);
        } else {
            cBar = AT(BLACK, CYAN);
            cBarHot = AT(RED, CYAN);
            cBarSel = AT(WHITE, BLACK);
            cBarSelHot = AT(YELLOW, BLACK);
            cDesk = AT(BLUE, BLACK);
            cFrame = AT(LIGHTGRAY, BLACK);
            cBorder = AT(CYAN, BLACK);
            cBorderSel = AT(YELLOW, BLACK);
            cLabel = AT(WHITE, BLACK);
            cHi = AT(BLACK, CYAN);
            cHead = AT(BLACK, LIGHTGRAY);
            cStatus = AT(BLACK, CYAN);
            cMenu = AT(BLACK, LIGHTGRAY);
            cMenuHot = AT(RED, LIGHTGRAY);
            cMenuSel = AT(WHITE, BLACK);
            cDim = AT(DARKGRAY, BLACK);
        }
    }

    // ============================================================ files
    std::wstring lastRecord() const { return fwDir() + L"\\framework.last"; }
    void startup() {
        if (deskLoaded()) {
            if (!D.order.empty()) sel = D.order.back();
            return;
        }
        deskLoaded() = true;
        std::string last;
        if (readAllW(lastRecord(), last)) {
            while (!last.empty() && (last.back() == '\n' || last.back() == '\r' || last.back() == ' ')) last.pop_back();
            std::string err;
            if (!last.empty() && D.load(last, err)) {
                if (!D.order.empty()) sel = D.order.back();
                return;
            }
        }
        std::wstring p = fwDir() + L"\\DESKTOP.FWX";
        std::string err;
        if (!D.load(wToUtf8(p), err)) {
            D.sample();
            D.path = wToUtf8(p);
            D.save(err);
        }
        writeAllW(lastRecord(), D.path);
        if (!D.order.empty()) sel = D.order.back();
        say(U("Welcome to Framework. Enter goes into a frame, Esc comes out; F10 or Ctrl+letter: menus; F1: keys."));
    }
    void remember() { writeAllW(lastRecord(), D.path); }
    bool saveDesk() {
        syncAll();
        std::string err;
        if (!D.save(err)) {
            error(err.c_str());
            return false;
        }
        remember();
        say(U("Saved ") + U8(D.path));
        return true;
    }
    bool openDesk(const std::wstring& p) {
        syncAll();
        fw::Desktop nd;
        std::string err;
        if (!nd.load(wToUtf8(p), err)) {
            error(err.c_str());
            return false;
        }
        D.frames = std::move(nd.frames);
        D.order = std::move(nd.order);
        D.path = nd.path;
        D.dirty = false;
        eds.clear();
        stack.clear();
        mode = MD_DESK;
        zoom = false;
        sel = D.order.empty() ? -1 : D.order.back();
        remember();
        say(U("Desktop ") + fromW(fileNameOf(p)));
        return true;
    }
    const void* lastDoc = nullptr;
    std::wstring lastDocPath;
    void adoptCurrentDocument() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastDocPath) return;
        lastDoc = e.doc.get();
        lastDocPath = e.doc->path;
        if (extOf(e.doc->path) != L".fwx") return;
        if (wToUtf8(e.doc->path) != D.path) {
            if (D.dirty) {
                say(U("Desktop changes not saved: use Disk Get to open ") + fromW(fileNameOf(e.doc->path)));
                return;
            }
            openDesk(e.doc->path);
        }
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastDocPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }
    void exitAsk() {
        syncAll();
        if (!D.dirty) {
            askYN(U("Leave Framework (Y/N)? "), [this](bool y) {
                if (y) exitCheck();
            });
            return;
        }
        askKey(U("The desktop has changed. Save it first (Y/N, Esc cancels)? "), [this](char32_t c) {
            if (c == U'Y') {
                if (saveDesk()) exitCheck();
            } else if (c == U'N') {
                D.dirty = false;
                exitCheck();
            }
        });
    }

    // ============================================================ geometry
    int deskTop() const { return 1; }
    int deskH() const { return H - 2; }
    fw::Frame* cur() { return stack.empty() ? D.get(sel) : D.get(stack.back()); }
    bool fullScreen() const { return zoom || stack.size() > 1; }
    // the rectangle of a frame on the screen (border included)
    void rectOf(fw::Frame& f, int& x, int& y, int& w, int& h) {
        if (fullScreen() && cur() == &f) {
            x = 0;
            y = deskTop();
            w = W;
            h = deskH();
            return;
        }
        w = std::clamp(f.w, 8, W);
        h = std::clamp(f.h, 3, deskH());
        x = std::clamp(f.x, 0, std::max(0, W - w));
        y = deskTop() + std::clamp(f.y, 0, std::max(0, deskH() - h));
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        adoptCurrentDocument();
        colors();
        s.clear(cDesk);
        s.curOn = false;
        if (mode == MD_HELP) {
            drawHelp(s);
            return;
        }
        // the desktop pattern
        s.fill(0, deskTop(), W, deskH(), 0x2591, cDesk);
        if (fullScreen()) {
            if (fw::Frame* f = cur()) drawFrame(s, *f, true);
        } else {
            for (int id : D.order) {
                fw::Frame* f = D.get(id);
                if (f && id != sel) drawFrame(s, *f, false);
            }
            if (fw::Frame* f = D.get(sel)) drawFrame(s, *f, true);
        }
        if (D.order.empty() && !fullScreen())
            s.text(4, deskTop() + 2, " The desktop is empty: Ctrl-C (Create) makes a frame ", cLabel);
        drawBar(s);
        drawStatus(s);
        if (menuOpen >= 0) drawPull(s);
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 1, W, 1, U' ', cStatus);
            drawPrompt(s, 0, H - 1, cStatus, cStatus, W);
        }
    }

    void drawFrame(Screen& s, fw::Frame& f, bool selected) {
        int x, y, w, h;
        rectOf(f, x, y, w, h);
        bool inside = selected && mode != MD_DESK && !stack.empty();
        s.fill(x, y, w, h, U' ', cFrame);
        uint8_t bc = selected ? cBorderSel : cBorder;
        s.box(x, y, w, h, bc, selected);
        // the label in the top border, the type at the bottom
        std::u32string lab = U(" ") + U8(f.label) + U(" ");
        std::string num = D.number(f.id);
        if (!num.empty()) lab = U(" ") + U8(num) + U(" ") + U8(f.label) + U(" ");
        s.text(x + 2, y, lab, selected ? AT(BLACK, scheme() == 1 ? LIGHTGRAY : YELLOW) : cLabel, std::max(0, w - 4));
        std::u32string ty = U(" ") + U8(fw::typeName(f.type)) + U(" ");
        if (w > (int)ty.size() + (int)lab.size() + 6) s.text(x + w - (int)ty.size() - 2, y + h - 1, ty, bc);
        int ix = x + 1, iy = y + 1, iw = w - 2, ih = h - 2;
        if (iw < 1 || ih < 1) return;
        switch (f.type) {
            case fw::FT_WORD:
            case fw::FT_EMPTY: drawWords(s, f, ix, iy, iw, ih, inside); break;
            case fw::FT_SHEET: drawSheet(s, f, ix, iy, iw, ih, inside); break;
            case fw::FT_DB: drawDb(s, f, ix, iy, iw, ih, inside); break;
            case fw::FT_GRAPH: drawGraph(s, f, ix, iy, iw, ih); break;
            case fw::FT_OUTLINE: drawOutline(s, f, ix, iy, iw, ih, inside); break;
        }
    }

    // ---------------------------------------------------------------- word frames
    Editor& edFor(fw::Frame& f) {
        auto it = eds.find(f.id);
        if (it != eds.end()) return *it->second;
        auto e = std::make_unique<Editor>(std::make_shared<Document>());
        if (!f.text.empty()) e->insertText(U8(f.text));
        e->docHome(false);
        e->doc->dirty = false;
        Editor& r = *e;
        eds[f.id] = std::move(e);
        verOf[f.id] = r.doc->version;
        return r;
    }
    std::map<int, int> verOf;
    void syncWords(fw::Frame& f) {
        auto it = eds.find(f.id);
        if (it == eds.end()) return;
        Editor& e = *it->second;
        if (verOf[f.id] == e.doc->version) return;
        verOf[f.id] = e.doc->version;
        f.text = S8(e.doc->text(Pos{}, e.doc->end()));
        D.dirty = true;
    }
    void syncAll() {
        for (auto& kv : eds)
            if (fw::Frame* f = D.get(kv.first)) syncWords(*f);
    }
    void drawWords(Screen& s, fw::Frame& f, int x, int y, int w, int h, bool active) {
        if (f.text.empty() && !active) {
            if (f.type == fw::FT_EMPTY) s.text(x + 1, y, "(empty frame)", cDim, w - 1);
            return;
        }
        Editor& e = edFor(f);
        setLayout(e, true, std::max(4, w - 1), 8, 0, false);
        TextStyle st;
        st.text = cFrame;
        st.bold = cLabel;
        st.under = cFrame;
        st.ital = cFrame;
        st.boldUnder = cLabel;
        st.sel = cHi;
        st.realUnder = false;
        if (!active) noScroll = true;
        drawText(s, e, x, y, w, h, st, active && pr.type == Prompt::NONE && menuOpen < 0);
        s.curBlock = e.overwrite;
    }

    // ---------------------------------------------------------------- spreadsheet frames
    struct Grid {
        int x0 = 0, y0 = 0, rowW = 4;
        std::vector<std::pair<int, int>> cols;  // column, screen x
        int rows = 0;
    };
    Grid gridOf(fw::Frame& f, int x, int y, int w, int h) {
        Grid g;
        g.rowW = 4;
        g.x0 = x;
        g.y0 = y;
        sheet::Sheet& sh = *f.sheet;
        int cx = x + g.rowW;
        for (int c = f.leftC; c < sheet::MAXCOL && cx < x + w; ++c) {
            int cw = sh.colWidth(c);
            if (cw <= 0) continue;
            g.cols.push_back({c, cx});
            cx += cw;
        }
        g.rows = std::max(0, h - 1);
        return g;
    }
    void scrollSheet(fw::Frame& f, int w, int h) {
        sheet::Sheet& sh = *f.sheet;
        int rows = std::max(1, h - 1);
        if (f.curR < f.topR) f.topR = f.curR;
        if (f.curR >= f.topR + rows) f.topR = f.curR - rows + 1;
        if (f.curC < f.leftC) f.leftC = f.curC;
        for (;;) {  // the cursor column must fit
            int cx = 4, last = f.leftC - 1;
            for (int c = f.leftC; c < sheet::MAXCOL; ++c) {
                int cw = sh.colWidth(c);
                if (cw <= 0) continue;
                if (cx + cw > w) break;
                cx += cw;
                last = c;
            }
            if (f.curC <= last || f.leftC >= f.curC) break;
            ++f.leftC;
        }
    }
    sheet::Range markRange(fw::Frame& f) {
        if (!hasMark) return sheet::Range(f.curC, f.curR, f.curC, f.curR);
        return sheet::Range(std::min(markC, f.curC), std::min(markR, f.curR), std::max(markC, f.curC), std::max(markR, f.curR));
    }
    void drawSheet(Screen& s, fw::Frame& f, int x, int y, int w, int h, bool active) {
        sheet::Sheet& sh = *f.sheet;
        if (active) scrollSheet(f, w, h);
        Grid g = gridOf(f, x, y, w, h);
        s.fill(x, y, w, 1, U' ', cHead);
        for (auto& cp : g.cols) {
            std::string l = sheet::colName(cp.first);
            int cw = sh.colWidth(cp.first);
            int lx = cp.second + (cw - (int)l.size()) / 2;
            if (lx < x + w) s.text(lx, y, l.c_str(), cHead, x + w - lx);
        }
        sheet::Range mr = markRange(f);
        for (int i = 0; i < g.rows; ++i) {
            int r = f.topR + i, yy = y + 1 + i;
            std::string n = std::to_string(r + 1);
            s.fill(x, yy, g.rowW, 1, U' ', cHead);
            s.text(x, yy, n.c_str(), cHead, g.rowW);
            if (!g.cols.empty()) {
                std::u32string t = U8(sh.rowText(r, g.cols.front().first, g.cols.back().first));
                s.text(g.cols.front().second, yy, t, cFrame, x + w - g.cols.front().second);
            }
            if (!active) continue;
            for (auto& cp : g.cols) {
                int c = cp.first;
                bool on = (c == f.curC && r == f.curR) || (hasMark && mr.contains(c, r));
                if (!on) continue;
                int cw = std::min(sh.colWidth(c), x + w - cp.second);
                for (int k = 0; k < cw; ++k) s.attr(cp.second + k, yy, cHi);
            }
        }
    }

    // ---------------------------------------------------------------- database frames
    std::vector<int> dbWidths(fw::Frame& f) {
        std::vector<int> w;
        for (size_t i = 0; i < f.fields.size(); ++i) {
            int m = std::max(4, (int)U8(f.fields[i]).size());
            for (auto& r : f.rows)
                if (i < r.size()) m = std::max(m, (int)U8(r[i]).size());
            w.push_back(std::min(m, 24) + 1);
        }
        return w;
    }
    void drawDb(Screen& s, fw::Frame& f, int x, int y, int w, int h, bool active) {
        std::vector<int> cw = dbWidths(f);
        int rows = std::max(0, h - 1);
        if (active) {
            if (f.curR < f.topR) f.topR = f.curR;
            if (f.curR >= f.topR + rows) f.topR = f.curR - rows + 1;
            if (f.curC < f.leftC) f.leftC = f.curC;
            for (;;) {
                int cx = 0, last = f.leftC - 1;
                for (int i = f.leftC; i < (int)cw.size(); ++i) {
                    if (cx + cw[i] > w) break;
                    cx += cw[i];
                    last = i;
                }
                if (f.curC <= last || f.leftC >= f.curC) break;
                ++f.leftC;
            }
        }
        s.fill(x, y, w, 1, U' ', cHead);
        int cx = x;
        std::vector<std::pair<int, int>> xs;
        for (int i = f.leftC; i < (int)f.fields.size() && cx < x + w; ++i) {
            xs.push_back({i, cx});
            s.text(cx, y, U8(f.fields[i]), cHead, std::min(cw[i] - 1, x + w - cx));
            cx += cw[i];
        }
        for (int k = 0; k < rows; ++k) {
            int r = f.topR + k;
            int yy = y + 1 + k;
            if (r > (int)f.rows.size()) break;
            bool isNew = r == (int)f.rows.size();
            if (isNew && !active) break;
            for (auto& p : xs) {
                int i = p.first;
                int ww = std::min(cw[i] - 1, x + w - p.second);
                std::u32string v = isNew ? U("") : U8(i < (int)f.rows[r].size() ? f.rows[r][i] : std::string());
                bool on = active && r == f.curR && i == f.curC;
                if (on && entering) v = ebuf;
                if (on) s.fill(p.second, yy, ww, 1, U' ', cHi);
                s.text(p.second, yy, v, on ? cHi : (isNew ? cDim : cFrame), ww);
                if (on && entering) {
                    s.curOn = true;
                    s.curX = p.second + std::min(ecur, ww - 1);
                    s.curY = yy;
                    s.curBlock = false;
                }
            }
            if (isNew && !(active && f.curR == r)) s.text(x, yy, "(Ins adds a record)", cDim, w);
        }
    }

    // ---------------------------------------------------------------- graph frames
    void drawGraph(Screen& s, fw::Frame& f, int x, int y, int w, int h) {
        std::vector<std::vector<double>> ser;
        std::vector<std::string> labels;
        std::string err;
        if (!D.graphData(f, ser, labels, err)) {
            s.text(x + 1, y, U8(err), cDim, w - 2);
            return;
        }
        static const uint8_t col[] = {LIGHTRED, LIGHTGREEN, LIGHTCYAN, YELLOW, LIGHTMAGENTA, LIGHTBLUE};
        auto colour = [&](int i) { return scheme() == 1 ? AT(i % 2 ? LIGHTGRAY : WHITE, BLACK) : AT(col[i % 6], BLACK); };
        int n = (int)labels.size(), ns = (int)ser.size();
        if (n == 0) return;
        if (f.graphKind == fw::GK_PIE) {
            // a pie as proportional bars: each slice's share of the whole
            double total = 0;
            for (double v : ser[0]) total += std::max(0.0, v);
            if (total <= 0) return;
            int lw = 0;
            for (auto& l : labels) lw = std::max(lw, (int)U8(l).size());
            lw = std::min(lw, w / 3);
            for (int i = 0; i < n && i < h; ++i) {
                double share = std::max(0.0, ser[0][i]) / total;
                s.text(x + 1, y + i, U8(labels[i]), cFrame, lw);
                int bw = std::max(0, w - lw - 10);
                int len = (int)std::lround(share * bw);
                for (int k = 0; k < len; ++k) s.put(x + lw + 2 + k, y + i, 0x2588, colour(i));
                char b[16];
                std::snprintf(b, sizeof b, "%3.0f%%", share * 100);
                s.text(x + lw + 3 + len, y + i, b, cFrame);
            }
            return;
        }
        // axes
        double mx = 0, mn = 0;
        for (int i = 0; i < n; ++i) {
            double stack = 0;
            for (int k = 0; k < ns; ++k) {
                double v = ser[k][i];
                if (f.graphKind == fw::GK_STACKED) stack += std::max(0.0, v);
                else mx = std::max(mx, v);
                mn = std::min(mn, v);
            }
            if (f.graphKind == fw::GK_STACKED) mx = std::max(mx, stack);
        }
        if (mx <= mn) mx = mn + 1;
        char top[32];
        std::snprintf(top, sizeof top, "%g", mx);
        int axisW = std::max(3, (int)std::strlen(top)) + 1;
        int plotX = x + axisW, plotW = w - axisW - 1, plotH = h - 2;
        if (plotW < 4 || plotH < 2) return;
        s.text(x, y, top, cFrame, axisW - 1);
        s.text(x, y + plotH - 1, "0", cFrame);
        for (int k = 0; k < plotH; ++k) s.put(plotX - 1, y + k, 0x2502, cFrame);
        for (int k = 0; k < plotW; ++k) s.put(plotX + k, y + plotH, 0x2500, cFrame);
        s.put(plotX - 1, y + plotH, 0x2514, cFrame);
        int slot = std::max(1, plotW / n);
        auto heightOf = [&](double v) { return (int)std::lround(std::max(0.0, v) / mx * plotH * 2); };  // half rows
        for (int i = 0; i < n; ++i) {
            int sx = plotX + i * slot;
            std::u32string lab = U8(labels[i]);
            s.text(sx, y + plotH + 1, lab, cFrame, std::max(1, slot - 1));
            if (f.graphKind == fw::GK_LINE) {
                for (int k = 0; k < ns; ++k) {
                    int hh = heightOf(ser[k][i]);
                    int ry = y + plotH - 1 - (hh - 1) / 2;
                    if (hh <= 0) ry = y + plotH - 1;
                    s.put(sx + slot / 2, std::clamp(ry, y, y + plotH - 1), k == 0 ? 0x25A0 : k == 1 ? 0x25CF : 0x2666, colour(k));
                }
                continue;
            }
            int bw = std::max(1, (slot - 1) / (f.graphKind == fw::GK_STACKED ? 1 : ns));
            int base = 0;
            for (int k = 0; k < ns; ++k) {
                int hh = heightOf(ser[k][i]);
                int bx = sx + (f.graphKind == fw::GK_STACKED ? 0 : k * bw);
                int from = f.graphKind == fw::GK_STACKED ? base : 0;
                for (int half = from; half < from + hh; ++half) {
                    int row = y + plotH - 1 - half / 2;
                    if (row < y) break;
                    bool upper = half % 2 == 1;
                    for (int c = 0; c < bw; ++c) {
                        Cell* cell = s.at(bx + c, row);
                        if (!cell) continue;
                        if (upper) s.put(bx + c, row, 0x2588, colour(k));
                        else s.put(bx + c, row, 0x2584, colour(k));
                    }
                }
                if (f.graphKind == fw::GK_STACKED) base += hh;
            }
        }
        // legend
        if (ns > 1) {
            int lx = plotX + 1;
            for (int k = 0; k < ns && lx < x + w - 4; ++k) {
                s.put(lx, y, 0x2588, colour(k));
                s.text(lx + 1, y, U8(" " + std::to_string(k + 1)), cFrame);
                lx += 4;
            }
        }
        char t[64];
        std::snprintf(t, sizeof t, "%s of %s", fw::graphName(f.graphKind), f.range.c_str());
        (void)t;
    }

    // ---------------------------------------------------------------- outline frames
    void outlineList(fw::Frame& f, std::vector<int>& out, std::vector<int>& depth, int d = 0) {
        for (int k : f.kids) {
            fw::Frame* kf = D.get(k);
            if (!kf) continue;
            out.push_back(k);
            depth.push_back(d);
            if (kf->type == fw::FT_OUTLINE) outlineList(*kf, out, depth, d + 1);
        }
    }
    void drawOutline(Screen& s, fw::Frame& f, int x, int y, int w, int h, bool active) {
        std::vector<int> items, depth;
        outlineList(f, items, depth);
        if (items.empty()) {
            s.text(x + 1, y, active ? "(no entries: Ins adds one)" : "(no entries)", cDim, w - 1);
            return;
        }
        f.sel = std::clamp(f.sel, 0, (int)items.size() - 1);
        if (f.sel < f.topR) f.topR = f.sel;
        if (f.sel >= f.topR + h) f.topR = f.sel - h + 1;
        for (int i = 0; i < h && f.topR + i < (int)items.size(); ++i) {
            int k = f.topR + i;
            fw::Frame* kf = D.get(items[k]);
            int yy = y + i;
            bool on = active && k == f.sel;
            uint8_t at = on ? cHi : cFrame;
            if (on) s.fill(x, yy, w, 1, U' ', cHi);
            std::u32string line = U8(D.number(items[k]) + "  " + kf->label);
            s.text(x + 1 + depth[k] * 2, yy, line, at, std::max(1, w - 2 - depth[k] * 2));
            std::u32string ty = U8(fw::typeName(kf->type));
            if (w > (int)line.size() + depth[k] * 2 + (int)ty.size() + 4) s.text(x + w - (int)ty.size() - 1, yy, ty, on ? cHi : cDim);
        }
    }

    // ---------------------------------------------------------------- bar, menus, status
    std::vector<PMenu> menus;
    void buildMenus() {
        menus.clear();
        menus.push_back({"Disk", {
            {"&Get desktop...", "", [this] { askOpen(); }},
            {"&Save desktop", "Ctrl-S", [this] { saveDesk(); }},
            {"Save desktop &as...", "", [this] { askSaveAs(); }},
            {"", "", nullptr, true},
            {"&Import text...", "", [this] { importText(); }},
            {"Import &worksheet...", "", [this] { importSheet(); }},
            {"&Export frame...", "", [this] { exportFrame(); }},
            {"", "", nullptr, true},
            {"&New desktop", "", [this] { newDesk(); }},
            {"E&xit Framework", "", [this] { exitAsk(); }},
        }});
        menus.push_back({"Create", {
            {"&Word frame", "", [this] { createFrame(fw::FT_WORD); }},
            {"&Spreadsheet frame", "", [this] { createFrame(fw::FT_SHEET); }},
            {"&Database frame", "", [this] { createFrame(fw::FT_DB); }},
            {"&Graph of the highlighted range", "F9", [this] { graphFromMark(fw::GK_BAR); }},
            {"&Outline frame", "", [this] { createFrame(fw::FT_OUTLINE); }},
            {"&Empty frame", "", [this] { createFrame(fw::FT_EMPTY); }},
        }});
        menus.push_back({"Edit", {
            {"&Label...", "F2", [this] { renameFrame(); }},
            {"&Copy frame", "F3", [this] { copyFrame(); }},
            {"&Delete frame", "Del", [this] { deleteFrame(); }},
            {"&Field names...", "", [this] { editFields(); }},
        }});
        menus.push_back({"Locate", {
            {"&Find text...", "", [this] { findAsk(); }},
            {"Find &again", "", [this] { findNext(); }},
            {"&Go to frame...", "", [this] { gotoFrame(); }},
        }});
        menus.push_back({"Frames", {
            {"&Zoom", "F6", [this] { toggleZoom(); }},
            {"&Move and size", "F7", [this] { startSize(); }},
            {"Bring to &front", "", [this] { if (sel >= 0) D.toFront(sel); }},
            {"Send to &back", "", [this] { if (sel >= 0) D.toBack(sel); }},
            {"", "", nullptr, true},
            {"&Cascade all", "", [this] { arrange(false); }},
            {"&Tile all", "", [this] { arrange(true); }},
            {"", "", nullptr, true},
            {"Colour / &monochrome", "", [this] { A.setOpt("framework.screen", scheme() ? 0 : 1); }},
        }});
        menus.push_back({"Words", {
            {"&Search...", "", [this] { findAsk(); }},
            {"&Replace...", "", [this] { replaceAsk(); }},
            {"&Word count", "", [this] { wordCount(); }},
            {"Insert &date", "", [this] { insertDate(); }},
        }});
        menus.push_back({"Numbers", {
            {"&General format", "", [this] { formatMark(sheet::F_GENERAL); }},
            {"&Fixed, 2 decimals", "", [this] { formatMark((uint8_t)(sheet::F_FIXED | 2)); }},
            {"&Currency, 2 decimals", "", [this] { formatMark((uint8_t)(sheet::F_CURRENCY | 2)); }},
            {"&Percent, 1 decimal", "", [this] { formatMark((uint8_t)(sheet::F_PERCENT | 1)); }},
            {"C&omma, 0 decimals", "", [this] { formatMark((uint8_t)(sheet::F_COMMA | 0)); }},
            {"", "", nullptr, true},
            {"Column &width...", "", [this] { colWidth(); }},
            {"&Insert row", "", [this] { insDel(false, false); }},
            {"Insert colu&mn", "", [this] { insDel(false, true); }},
            {"&Delete row", "", [this] { insDel(true, false); }},
            {"Delete co&lumn", "", [this] { insDel(true, true); }},
            {"&Sort rows of the highlight", "", [this] { sortMark(); }},
            {"&Recalculate", "F8", [this] { recalc(); }},
        }});
        menus.push_back({"Graphs", {
            {"&Bar", "", [this] { setGraph(fw::GK_BAR); }},
            {"&Stacked bar", "", [this] { setGraph(fw::GK_STACKED); }},
            {"&Line", "", [this] { setGraph(fw::GK_LINE); }},
            {"&Pie", "", [this] { setGraph(fw::GK_PIE); }},
            {"", "", nullptr, true},
            {"Series in &rows / columns", "", [this] { flipSeries(); }},
            {"Data r&ange...", "", [this] { graphRange(); }},
        }});
        menus.push_back({"Print", {
            {"&Frame to printer", "", [this] { printFrame(0); }},
            {"Frame to &document", "", [this] { printFrame(1); }},
            {"Frame to &text file...", "", [this] { printFrame(2); }},
            {"&Whole desktop to document", "", [this] { printFrame(3); }},
        }});
        menus.push_back({"DOS", {
            {"&Command prompt", "", [this] { A.runCommand(L"echo (Type EXIT to return to Framework)"); }},
            {"E&xit Framework", "", [this] { exitAsk(); }},
        }});
    }
    static std::string plain(const std::string& n) {
        std::string o;
        for (size_t i = 0; i < n.size(); ++i) {
            if (n[i] == '&' && i + 1 < n.size()) continue;
            o += n[i];
        }
        return o;
    }
    static char hot(const std::string& n) {
        size_t a = n.find('&');
        return a != std::string::npos && a + 1 < n.size() ? (char)std::toupper((unsigned char)n[a + 1]) : (char)std::toupper((unsigned char)n[0]);
    }
    void drawBar(Screen& s) {
        if (menus.empty()) buildMenus();
        s.fill(0, 0, W, 1, U' ', cBar);
        barX.clear();
        int x = 1;
        for (int i = 0; i < (int)menus.size(); ++i) {
            const std::string& n = menus[i].name;
            bool on = i == menuOpen;
            s.fill(x, 0, (int)n.size() + 2, 1, U' ', on ? cBarSel : cBar);
            s.text(x + 1, 0, n.c_str(), on ? cBarSel : cBar);
            s.put(x + 1, 0, (char32_t)n[0], on ? cBarSelHot : cBarHot);
            barX.push_back({x, (int)n.size() + 2});
            x += (int)n.size() + 2;
        }
        const char* t = "Framework";
        if (W - x > 12) s.text(W - (int)std::strlen(t) - 1, 0, t, cBar);
    }
    void drawPull(Screen& s) {
        const PMenu& m = menus[menuOpen];
        int w = 0;
        for (auto& it : m.items) w = std::max(w, (int)plain(it.name).size() + (it.key.empty() ? 0 : (int)it.key.size() + 3));
        w += 4;
        int x = std::min(barX[menuOpen].first, std::max(0, W - w - 2)), y = 1, h = (int)m.items.size() + 2;
        s.fill(x, y, w, h, U' ', cMenu);
        s.box(x, y, w, h, cMenu, false);
        if (scheme() == 0) s.shadow(x, y, w, h);
        for (int i = 0; i < (int)m.items.size(); ++i) {
            const PItem& it = m.items[i];
            int yy = y + 1 + i;
            if (it.sep) {
                for (int k = 1; k < w - 1; ++k) s.put(x + k, yy, 0x2500, cMenu);
                s.put(x, yy, 0x251C, cMenu);
                s.put(x + w - 1, yy, 0x2524, cMenu);
                continue;
            }
            bool on = i == menuItem;
            uint8_t at = on ? cMenuSel : cMenu;
            s.fill(x + 1, yy, w - 2, 1, U' ', at);
            std::string p = plain(it.name);
            s.text(x + 2, yy, p.c_str(), at);
            size_t a = it.name.find('&');
            if (a != std::string::npos) s.put(x + 2 + (int)a, yy, (char32_t)it.name[a + 1], on ? AT(YELLOW, BLACK) : cMenuHot);
            if (!it.key.empty()) s.text(x + w - 2 - (int)it.key.size(), yy, it.key.c_str(), at);
        }
    }
    void openMenu(int i) {
        if (menus.empty()) buildMenus();
        menuOpen = std::clamp(i, 0, (int)menus.size() - 1);
        menuItem = 0;
        while (menuItem < (int)menus[menuOpen].items.size() && menus[menuOpen].items[menuItem].sep) ++menuItem;
    }
    void pickItem() {
        auto f = menus[menuOpen].items[menuItem].act;
        menuOpen = -1;
        if (f) f();
    }
    void menuKey(const Key& k) {
        int n = (int)menus[menuOpen].items.size();
        auto step = [&](int d) {
            for (int g = 0; g < n; ++g) {
                menuItem = (menuItem + d + n) % n;
                if (!menus[menuOpen].items[menuItem].sep) break;
            }
        };
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(10): eatChar = true; menuOpen = -1; return;
            case VK_LEFT: openMenu((menuOpen + (int)menus.size() - 1) % (int)menus.size()); return;
            case VK_RIGHT: openMenu((menuOpen + 1) % (int)menus.size()); return;
            case VK_UP: step(-1); return;
            case VK_DOWN: step(1); return;
            case VK_HOME: menuItem = 0; step(0); return;
            case VK_RETURN: eatChar = true; pickItem(); return;
            default: break;
        }
    }
    void menuChar(char32_t c) {
        auto& items = menus[menuOpen].items;
        for (int i = 0; i < (int)items.size(); ++i)
            if (!items[i].sep && (char32_t)hot(items[i].name) == upc(c)) {
                menuItem = i;
                pickItem();
                return;
            }
    }
    bool ctrlMenu(int vk) {
        if (menus.empty()) buildMenus();
        char want = (char)vk;
        if (want == 'O') want = 'D' + 100;  // DOS is Ctrl-O (Ctrl-D is Disk)
        for (int i = 0; i < (int)menus.size(); ++i) {
            char h = menus[i].name == "DOS" ? (char)('D' + 100) : menus[i].name[0];
            if (h == want) {
                openMenu(i);
                return true;
            }
        }
        return false;
    }

    void drawStatus(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cStatus);
        std::u32string t;
        fw::Frame* f = cur();
        if (!msg.empty()) t = msg;
        else if (mode == MD_SIZE) t = U("MOVE/SIZE: arrows move the frame, Shift+arrows size it, Enter when done");
        else if (pending) t = pending == 1 ? U("COPY: move to where the copy goes, then Enter (Esc cancels)") : U("MOVE: move to where it goes, then Enter (Esc cancels)");
        else if (!f) t = U("Desktop");
        else if (stack.empty()) t = U8(f->label + "  (" + fw::typeName(f->type) + ")") + U("   Enter goes in   F6 zoom   F7 move/size   F10 menus");
        else t = inside(*f);
        s.text(1, y, t, cStatus, W - 2);
        if (entering && f && f->type == fw::FT_SHEET) {
            std::u32string pre = U8(sheet::cellName(f->curC, f->curR)) + U(": ");
            s.fill(0, y, W, 1, U' ', cStatus);
            s.text(1, y, pre, cStatus);
            int x0 = 1 + (int)pre.size(), room = W - x0 - 1;
            int sc = std::max(0, ecur - room + 1);
            s.text(x0, y, ebuf.substr(std::min((size_t)sc, ebuf.size())), cStatus, room);
            s.curOn = true;
            s.curX = x0 + ecur - sc;
            s.curY = y;
            s.curBlock = false;
        }
    }
    std::u32string inside(fw::Frame& f) {
        std::string path;
        for (int id : stack)
            if (fw::Frame* x = D.get(id)) path += (path.empty() ? "" : " > ") + x->label;
        switch (f.type) {
            case fw::FT_WORD:
            case fw::FT_EMPTY: {
                Editor& e = edFor(f);
                return U8(path) + U("   Line ") + itou(e.cur.p + 1) + U("  Col ") + itou(e.curCol() + 1) + (extend ? U("   EXTEND") : U(""));
            }
            case fw::FT_SHEET: {
                std::string c = sheet::cellName(f.curC, f.curR) + ": " + f.sheet->contents(f.curC, f.curR);
                if (hasMark) c += "   [" + sheet::rangeName(markRange(f)) + "]";
                return U8(path + "   " + c) + (extend ? U("   EXTEND") : U(""));
            }
            case fw::FT_DB:
                return U8(path) + (f.curR >= (int)f.rows.size() ? U("   New record (type to add it)") : U("   Record ") + itou(f.curR + 1) + U(" of ") + itou((long long)f.rows.size())) + U("   Field ") +
                       U8(f.fields.empty() ? std::string() : f.fields[std::min(f.curC, (int)f.fields.size() - 1)]) + U("   Ins adds a record");
            case fw::FT_GRAPH: return U8(path + "   " + fw::graphName(f.graphKind) + " of " + f.range) + U("   Graphs menu: kind, range");
            case fw::FT_OUTLINE: return U8(path) + U("   Enter opens   Ins adds   Del deletes   Alt-Up/Down moves");
        }
        return U8(path);
    }

    void drawHelp(Screen& s) {
        s.clear(cFrame);
        s.box(0, 0, W, H, cBorderSel, true);
        s.text(2, 0, " Framework Help ", cBorderSel);
        for (int i = 0; kHelpLines[i] && i < H - 2; ++i) s.text(2, 1 + i, kHelpLines[i], i == 0 ? cLabel : cFrame, W - 4);
    }

    // ============================================================ keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) return;
        msg.clear();
        if (mode == MD_HELP) {
            mode = stack.empty() ? MD_DESK : MD_IN;
            eatChar = true;
            return;
        }
        if (menuOpen >= 0) {
            menuKey(k);
            return;
        }
        if (k.vk == FK(1)) {
            mode = MD_HELP;
            return;
        }
        if (k.vk == FK(10)) {
            eatChar = true;
            openMenu(0);
            return;
        }
        if (k.ctrl && !k.alt && k.vk == 'S') {
            eatChar = true;
            saveDesk();
            return;
        }
        if (k.ctrl && !k.alt && k.vk >= 'A' && k.vk <= 'Z' && !entering) {
            if (ctrlMenu(k.vk)) {
                eatChar = true;
                return;
            }
        }
        if (mode == MD_SIZE) {
            sizeKey(k);
            return;
        }
        if (k.vk == FK(6) && !entering) {
            toggleZoom();
            return;
        }
        if (k.vk == FK(8)) {
            recalc();
            return;
        }
        if (stack.empty()) deskKey(k);
        else inKey(k);
        afterKey();
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (menuOpen >= 0) {
            menuChar(c);
            return;
        }
        if (mode != MD_DESK && mode != MD_IN) return;
        if (stack.empty()) {
            if (c == U'+') goIn();
            return;
        }
        inChar(c);
        afterKey();
    }
    void afterKey() {
        if (fw::Frame* f = cur())
            if (f->type == fw::FT_WORD || f->type == fw::FT_EMPTY) syncWords(*f);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (pr.type != Prompt::NONE) return;
        if (menuOpen >= 0) {
            const PMenu& m = menus[menuOpen];
            int w = 0;
            for (auto& it : m.items) w = std::max(w, (int)plain(it.name).size() + (it.key.empty() ? 0 : (int)it.key.size() + 3));
            w += 4;
            int mx = std::min(barX[menuOpen].first, std::max(0, W - w - 2));
            int i = y - 2;
            if (x >= mx && x < mx + w && i >= 0 && i < (int)m.items.size() && !m.items[i].sep) {
                menuItem = i;
                pickItem();
                return;
            }
        }
        if (y == 0) {
            for (int i = 0; i < (int)barX.size(); ++i)
                if (x >= barX[i].first && x < barX[i].first + barX[i].second) {
                    openMenu(i);
                    return;
                }
            menuOpen = -1;
            return;
        }
        menuOpen = -1;
        if (fullScreen() || mode == MD_SIZE) return;
        // the frontmost frame under the mouse
        for (int i = (int)D.order.size() - 1; i >= 0; --i) {
            fw::Frame* f = D.get(D.order[i]);
            if (!f) continue;
            int fx, fy, fw_, fh;
            rectOf(*f, fx, fy, fw_, fh);
            if (x >= fx && x < fx + fw_ && y >= fy && y < fy + fh) {
                if (f->id != sel) {
                    leaveFrame();
                    sel = f->id;
                    D.toFront(sel);
                }
                if (ev == ME_DBL && stack.empty()) goIn();
                return;
            }
        }
    }
    void onWheel(int lines) override {
        fw::Frame* f = cur();
        if (!f || stack.empty()) return;
        if (f->type == fw::FT_SHEET || f->type == fw::FT_DB) f->curR = std::max(0, f->curR + (lines > 0 ? -3 : 3));
        else if (f->type == fw::FT_WORD || f->type == fw::FT_EMPTY) {
            Editor& e = edFor(*f);
            if (lines > 0) e.up(false, 3);
            else e.down(false, 3);
        }
    }

    // ---------------------------------------------------------------- the desktop level
    void deskKey(const Key& k) {
        int n = (int)D.order.size();
        if (k.alt) return;
        switch (k.vk) {
            case VK_TAB:
                eatChar = true;
                if (n) {
                    int i = (int)(std::find(D.order.begin(), D.order.end(), sel) - D.order.begin());
                    sel = D.order[(i + (k.shift ? n - 1 : 1)) % n];
                }
                return;
            case VK_RIGHT:
            case VK_LEFT:
            case VK_UP:
            case VK_DOWN:
                nearestFrame(k.vk);
                return;
            case VK_RETURN:
            case VK_ADD: eatChar = true; goIn(); return;
            case VK_DELETE: deleteFrame(); return;
            case FK(2): renameFrame(); return;
            case FK(3): copyFrame(); return;
            case FK(4):
            case FK(7): startSize(); return;
            case FK(9): graphFromMark(fw::GK_BAR); return;
            case VK_ESCAPE:
                eatChar = true;
                if (zoom) zoom = false;
                return;
            default: return;
        }
    }
    // the frame whose centre is nearest in the arrow's direction
    void nearestFrame(int vk) {
        fw::Frame* c = D.get(sel);
        if (!c) {
            if (!D.order.empty()) sel = D.order.back();
            return;
        }
        int cx, cy, cw, ch;
        rectOf(*c, cx, cy, cw, ch);
        double mx = cx + cw / 2.0, my = cy + ch / 2.0;
        int best = -1;
        double bestD = 1e18;
        for (int id : D.order) {
            if (id == sel) continue;
            fw::Frame* f = D.get(id);
            int x, y, w, h;
            rectOf(*f, x, y, w, h);
            double fx = x + w / 2.0, fy = y + h / 2.0, dx = fx - mx, dy = (fy - my) * 2;  // rows are taller
            bool ok = vk == VK_RIGHT ? dx > 0.5 : vk == VK_LEFT ? dx < -0.5 : vk == VK_DOWN ? dy > 0.5 : dy < -0.5;
            if (!ok) continue;
            double along = (vk == VK_RIGHT || vk == VK_LEFT) ? std::fabs(dx) : std::fabs(dy);
            double across = (vk == VK_RIGHT || vk == VK_LEFT) ? std::fabs(dy) : std::fabs(dx);
            double d = along + across * 2;
            if (d < bestD) {
                bestD = d;
                best = id;
            }
        }
        if (best >= 0) sel = best;
    }
    void goIn() {
        fw::Frame* f = D.get(sel);
        if (!f) return;
        stack = {sel};
        mode = MD_IN;
        D.toFront(sel);
        hasMark = false;
        extend = false;
    }
    void goOut() {
        leaveFrame();
        if (stack.size() > 1) {
            stack.pop_back();
            return;
        }
        stack.clear();
        mode = MD_DESK;
    }
    void leaveFrame() {
        if (entering) commitEntry();
        if (fw::Frame* f = cur())
            if (f->type == fw::FT_WORD || f->type == fw::FT_EMPTY) syncWords(*f);
        hasMark = false;
        extend = false;
        pending = 0;
    }

    // ---------------------------------------------------------------- inside a frame
    void inKey(const Key& k) {
        fw::Frame* f = cur();
        if (!f) {
            stack.clear();
            mode = MD_DESK;
            return;
        }
        if ((k.vk == VK_ESCAPE && !entering && !pending && !extend) || k.vk == VK_SUBTRACT) {
            eatChar = true;
            goOut();
            return;
        }
        switch (f->type) {
            case fw::FT_WORD:
            case fw::FT_EMPTY: wordKey(*f, k); return;
            case fw::FT_SHEET: sheetKey(*f, k); return;
            case fw::FT_DB: dbKey(*f, k); return;
            case fw::FT_OUTLINE: outlineKey(*f, k); return;
            case fw::FT_GRAPH:
                if (k.vk == VK_ESCAPE) {
                    eatChar = true;
                    goOut();
                }
                return;
        }
    }
    void inChar(char32_t c) {
        fw::Frame* f = cur();
        if (!f) return;
        switch (f->type) {
            case fw::FT_WORD:
            case fw::FT_EMPTY: {
                if (c < 32 || pending) return;
                Editor& e = edFor(*f);
                if (e.hasSel()) e.deleteSel();
                e.typeChar(c);
                extend = false;
                return;
            }
            case fw::FT_SHEET:
            case fw::FT_DB:
                if (c < 32) return;
                if (!entering) {
                    entering = true;
                    ebuf.clear();
                    ecur = 0;
                }
                ebuf.insert(ebuf.begin() + ecur++, c);
                return;
            case fw::FT_OUTLINE:
                if (c == U'+') openEntry(*f);
                return;
            default: return;
        }
    }

    // word frames
    void wordKey(fw::Frame& f, const Key& k) {
        Editor& e = edFor(f);
        int rows = 10;
        int fx, fy, fw_, fh;
        rectOf(f, fx, fy, fw_, fh);
        rows = std::max(1, fh - 3);
        bool ext = k.shift || extend;
        if (pending) {
            if (k.vk == VK_RETURN) {
                eatChar = true;
                e.paste(e.clip);
                pending = 0;
                D.dirty = true;
                return;
            }
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                pending = 0;
                return;
            }
            ext = false;
        }
        if (k.ctrl) {
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(ext); return;
                case VK_RIGHT: e.wordRight(ext); return;
                case VK_HOME: e.docHome(ext); return;
                case VK_END: e.docEnd(ext); return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: e.left(ext); return;
            case VK_RIGHT: e.right(ext); return;
            case VK_UP: e.up(ext); return;
            case VK_DOWN: e.down(ext); return;
            case VK_HOME: e.lineHome(ext); return;
            case VK_END: e.lineEnd(ext); return;
            case VK_PRIOR: e.pageUp(rows, ext); return;
            case VK_NEXT: e.pageDown(rows, ext); return;
            default: break;
        }
        if (pending) return;
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                extend = false;
                e.selOn = false;
                return;
            case VK_RETURN: eatChar = true; if (e.hasSel()) e.deleteSel(); e.newline(); extend = false; return;
            case VK_BACK: eatChar = true; if (e.hasSel()) e.deleteSel(); else e.backspace(); return;
            case VK_DELETE: if (e.hasSel()) e.deleteSel(); else e.del(); return;
            case VK_INSERT: e.overwrite = !e.overwrite; return;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); return;
            case FK(5):
                extend = !extend;
                if (extend) e.startSel(true);
                return;
            case FK(3):
            case FK(4):
                if (!e.hasSel()) {
                    say(U("Highlight the text first (Shift+arrows, or F5 and arrows)"));
                    return;
                }
                if (k.vk == FK(4)) e.cut();
                else e.copy();
                e.selOn = false;
                extend = false;
                pending = k.vk == FK(4) ? 2 : 1;
                return;
            default: return;
        }
    }

    // spreadsheet frames
    void commitEntry() {
        fw::Frame* f = cur();
        entering = false;
        if (!f) return;
        std::string t = S8(ebuf);
        if (f->type == fw::FT_SHEET) {
            std::string err;
            if (t.empty()) f->sheet->erase(f->curC, f->curR);
            else if (!f->sheet->enter(f->curC, f->curR, t, err)) {
                error(err.empty() ? "Invalid entry" : err.c_str());
                entering = true;
                return;
            }
            f->sheet->changed();
        } else if (f->type == fw::FT_DB) {
            if (f->curR >= (int)f->rows.size()) f->rows.resize(f->curR + 1);
            auto& row = f->rows[f->curR];
            if ((int)row.size() < (int)f->fields.size()) row.resize(f->fields.size());
            row[f->curC] = t;
        }
        D.dirty = true;
    }
    bool entryEditKey(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; entering = false; return true;
            case VK_LEFT: if (ecur > 0) --ecur; return true;
            case VK_RIGHT: if (ecur < (int)ebuf.size()) ++ecur; return true;
            case VK_HOME: ecur = 0; return true;
            case VK_END: ecur = (int)ebuf.size(); return true;
            case VK_BACK: eatChar = true; if (ecur > 0) ebuf.erase(--ecur, 1); return true;
            case VK_DELETE: if (ecur < (int)ebuf.size()) ebuf.erase(ecur, 1); return true;
            default: return false;
        }
    }
    void sheetKey(fw::Frame& f, const Key& k) {
        if (entering) {
            if (entryEditKey(k)) return;
            if (k.vk == VK_RETURN || k.vk == VK_UP || k.vk == VK_DOWN || k.vk == VK_TAB) {
                eatChar = true;
                commitEntry();
                if (entering) return;
                if (k.vk == VK_UP) f.curR = std::max(0, f.curR - 1);
                else if (k.vk == VK_DOWN || k.vk == VK_RETURN) f.curR = std::min(sheet::MAXROW - 1, f.curR + (k.vk == VK_DOWN ? 1 : 0));
                else f.curC = std::min(sheet::MAXCOL - 1, f.curC + 1);
                return;
            }
            return;
        }
        bool ext = k.shift || extend;
        auto move = [&](int dc, int dr) {
            if (ext && !hasMark) {
                hasMark = true;
                markC = f.curC;
                markR = f.curR;
            } else if (!ext && !pending) {
                hasMark = false;
            }
            f.curC = std::clamp(f.curC + dc, 0, sheet::MAXCOL - 1);
            f.curR = std::clamp(f.curR + dr, 0, sheet::MAXROW - 1);
        };
        int fx, fy, fw_, fh;
        rectOf(f, fx, fy, fw_, fh);
        int page = std::max(1, fh - 4);
        switch (k.vk) {
            case VK_LEFT: move(-1, 0); return;
            case VK_RIGHT: move(1, 0); return;
            case VK_UP: move(0, -1); return;
            case VK_DOWN: move(0, 1); return;
            case VK_PRIOR: move(0, -page); return;
            case VK_NEXT: move(0, page); return;
            case VK_HOME: move(-f.curC, -f.curR); return;
            case VK_TAB: eatChar = true; move(k.shift ? -1 : 1, 0); return;
            case VK_ESCAPE:
                eatChar = true;
                if (pending) pending = 0;
                hasMark = false;
                extend = false;
                return;
            case VK_RETURN:
                eatChar = true;
                if (pending) {
                    sheet::Range from = pendRange;
                    if (pending == 2) f.sheet->move(from, f.curC, f.curR);
                    else f.sheet->copy(from, f.curC, f.curR);
                    f.sheet->recalc();
                    pending = 0;
                    hasMark = false;
                    D.dirty = true;
                }
                return;
            case VK_DELETE: {
                f.sheet->eraseRange(markRange(f));
                f.sheet->changed();
                D.dirty = true;
                return;
            }
            case FK(2):
                entering = true;
                ebuf = U8(f.sheet->contents(f.curC, f.curR));
                ecur = (int)ebuf.size();
                return;
            case FK(3):
            case FK(4):
                pendRange = markRange(f);
                pending = k.vk == FK(4) ? 2 : 1;
                hasMark = false;
                extend = false;
                return;
            case FK(5):
                extend = !extend;
                if (extend && !hasMark) {
                    hasMark = true;
                    markC = f.curC;
                    markR = f.curR;
                }
                return;
            case FK(9): graphFromMark(fw::GK_BAR); return;
            default: return;
        }
    }

    // database frames
    void dbKey(fw::Frame& f, const Key& k) {
        int nf = (int)f.fields.size();
        if (nf == 0) return;
        if (entering) {
            if (entryEditKey(k)) return;
            if (k.vk == VK_RETURN || k.vk == VK_TAB || k.vk == VK_UP || k.vk == VK_DOWN) {
                eatChar = k.vk == VK_RETURN || k.vk == VK_TAB;
                commitEntry();
                if (k.vk == VK_RETURN || k.vk == VK_TAB) {
                    if (++f.curC >= nf) {
                        f.curC = 0;
                        ++f.curR;
                    }
                } else if (k.vk == VK_UP) f.curR = std::max(0, f.curR - 1);
                else f.curR = std::min((int)f.rows.size(), f.curR + 1);
            }
            return;
        }
        int n = (int)f.rows.size();
        switch (k.vk) {
            case VK_LEFT: f.curC = std::max(0, f.curC - 1); return;
            case VK_RIGHT: f.curC = std::min(nf - 1, f.curC + 1); return;
            case VK_TAB: eatChar = true; f.curC = (f.curC + 1) % nf; return;
            case VK_UP: f.curR = std::max(0, f.curR - 1); return;
            case VK_DOWN: f.curR = std::min(n, f.curR + 1); return;
            case VK_PRIOR: f.curR = std::max(0, f.curR - 10); return;
            case VK_NEXT: f.curR = std::min(n, f.curR + 10); return;
            case VK_HOME: f.curR = 0; f.curC = 0; return;
            case VK_END: f.curR = n; return;
            case VK_INSERT:
                f.rows.insert(f.rows.begin() + std::min(f.curR, n), std::vector<std::string>(nf));
                f.curC = 0;
                D.dirty = true;
                return;
            case VK_DELETE:
                if (f.curR >= n) return;
                askYN(U("Delete record ") + itou(f.curR + 1) + U(" (Y/N)? "), [this](bool y) {
                    fw::Frame* g = cur();
                    if (!y || !g || g->curR >= (int)g->rows.size()) return;
                    g->rows.erase(g->rows.begin() + g->curR);
                    D.dirty = true;
                });
                return;
            case VK_RETURN:
            case FK(2):
                eatChar = true;
                entering = true;
                ebuf = U8(f.curR < n && f.curC < (int)f.rows[f.curR].size() ? f.rows[f.curR][f.curC] : std::string());
                ecur = (int)ebuf.size();
                return;
            default: return;
        }
    }

    // outline frames
    void openEntry(fw::Frame& f) {
        std::vector<int> items, depth;
        outlineList(f, items, depth);
        if (items.empty()) return;
        int id = items[std::clamp(f.sel, 0, (int)items.size() - 1)];
        stack.push_back(id);
        hasMark = false;
        extend = false;
    }
    void outlineKey(fw::Frame& f, const Key& k) {
        std::vector<int> items, depth;
        outlineList(f, items, depth);
        int n = (int)items.size();
        int curId = n ? items[std::clamp(f.sel, 0, n - 1)] : -1;
        if (k.alt && (k.vk == VK_UP || k.vk == VK_DOWN) && curId >= 0) {
            fw::Frame* c = D.get(curId);
            fw::Frame* p = D.get(c->parent);
            if (!p) return;
            auto& v = p->kids;
            int i = (int)(std::find(v.begin(), v.end(), curId) - v.begin());
            int j = i + (k.vk == VK_UP ? -1 : 1);
            if (j < 0 || j >= (int)v.size()) return;
            std::swap(v[i], v[j]);
            D.dirty = true;
            std::vector<int> it2, d2;
            outlineList(f, it2, d2);
            for (int q = 0; q < (int)it2.size(); ++q)
                if (it2[q] == curId) f.sel = q;
            return;
        }
        switch (k.vk) {
            case VK_UP: f.sel = std::max(0, f.sel - 1); return;
            case VK_DOWN: f.sel = std::min(std::max(0, n - 1), f.sel + 1); return;
            case VK_HOME: f.sel = 0; return;
            case VK_END: f.sel = std::max(0, n - 1); return;
            case VK_RETURN:
            case VK_ADD: eatChar = true; openEntry(f); return;
            case VK_INSERT: {
                int parent = f.id;
                askKey(U("New entry: W word, S spreadsheet, D database, O outline, E empty? "), [this, parent](char32_t c) {
                    int t = c == U'W' ? fw::FT_WORD : c == U'S' ? fw::FT_SHEET : c == U'D' ? fw::FT_DB : c == U'O' ? fw::FT_OUTLINE
                                                                                               : c == U'E' ? fw::FT_EMPTY : -1;
                    if (t < 0) return;
                    ask(U("Label: "), U(""), [this, parent, t](const std::u32string& v) {
                        std::string l = S8(v);
                        if (l.empty()) l = fw::typeName(t);
                        D.create(t, l, parent);
                        fw::Frame* p = D.get(parent);
                        std::vector<int> it2, d2;
                        if (p) outlineList(*p, it2, d2);
                        if (p) p->sel = (int)it2.size() - 1;
                    });
                });
                return;
            }
            case VK_DELETE:
                if (curId < 0) return;
                askYN(U("Delete entry ") + U8(D.get(curId)->label) + U(" and what it holds (Y/N)? "), [this, curId](bool y) {
                    if (!y) return;
                    eds.erase(curId);
                    D.remove(curId);
                });
                return;
            case FK(2):
                if (curId < 0) return;
                ask(U("Label: "), U8(D.get(curId)->label), [this, curId](const std::u32string& v) {
                    if (!v.empty()) {
                        D.get(curId)->label = S8(v);
                        D.dirty = true;
                    }
                });
                return;
            default: return;
        }
    }

    // ---------------------------------------------------------------- move / size
    void startSize() {
        if (sel < 0 || fullScreen()) return;
        leaveFrame();
        stack.clear();
        mode = MD_SIZE;
    }
    void sizeKey(const Key& k) {
        fw::Frame* f = D.get(sel);
        if (!f) {
            mode = MD_DESK;
            return;
        }
        int dx = k.vk == VK_LEFT ? -1 : k.vk == VK_RIGHT ? 1 : 0, dy = k.vk == VK_UP ? -1 : k.vk == VK_DOWN ? 1 : 0;
        if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == FK(7)) {
            eatChar = true;
            mode = MD_DESK;
            return;
        }
        if (k.shift) {
            f->w = std::clamp(f->w + dx, 8, W);
            f->h = std::clamp(f->h + dy, 3, deskH());
        } else {
            f->x = std::clamp(f->x + dx, 0, std::max(0, W - f->w));
            f->y = std::clamp(f->y + dy, 0, std::max(0, deskH() - f->h));
        }
        D.dirty = true;
    }
    void toggleZoom() {
        if (stack.size() > 1) return;
        zoom = !zoom;
    }
    void arrange(bool tile) {
        int n = (int)D.order.size();
        if (!n) return;
        if (tile) {
            int cols = n <= 2 ? n : (n <= 4 ? 2 : 3);
            int rows = (n + cols - 1) / cols;
            int cw = W / cols, rh = deskH() / rows;
            for (int i = 0; i < n; ++i) {
                fw::Frame* f = D.get(D.order[i]);
                f->x = (i % cols) * cw;
                f->y = (i / cols) * rh;
                f->w = cw;
                f->h = rh;
            }
        } else {
            for (int i = 0; i < n; ++i) {
                fw::Frame* f = D.get(D.order[i]);
                f->x = std::min(2 + i * 3, W - 20);
                f->y = std::min(i * 2, deskH() - 6);
                f->w = std::min(50, W - f->x);
                f->h = std::min(12, deskH() - f->y);
            }
        }
        D.dirty = true;
    }

    // ---------------------------------------------------------------- frame commands
    int createParent() {
        // inside an outline: a new entry of it; else on the desktop
        fw::Frame* f = cur();
        if (!stack.empty() && f && f->type == fw::FT_OUTLINE) return f->id;
        return -1;
    }
    void createFrame(int type) {
        int parent = createParent();
        ask(U("Label for the new ") + U8(fw::typeName(type)) + U(" frame: "), U(""), [this, type, parent](const std::u32string& v) {
            std::string l = S8(v);
            if (l.empty()) l = fw::typeName(type);
            int id = D.create(type, l, parent);
            if (parent < 0) {
                leaveFrame();
                sel = id;
                stack = {id};
                mode = MD_IN;
                zoom = false;
            }
        });
    }
    void renameFrame() {
        fw::Frame* f = cur();
        if (!f) return;
        int id = f->id;
        ask(U("Label: "), U8(f->label), [this, id](const std::u32string& v) {
            if (fw::Frame* g = D.get(id))
                if (!v.empty()) {
                    g->label = S8(v);
                    D.dirty = true;
                }
        });
    }
    void copyFrame() {
        if (sel < 0) return;
        leaveFrame();
        syncAll();
        int n = D.copy(sel);
        if (n >= 0) {
            sel = n;
            stack.clear();
            mode = MD_DESK;
            say(U("Copied: ") + U8(D.get(n)->label));
        }
    }
    void deleteFrame() {
        fw::Frame* f = cur();
        if (!f) return;
        int id = f->id;
        askYN(U("Delete frame ") + U8(f->label) + U(" (Y/N)? "), [this, id](bool y) {
            if (!y) return;
            eds.erase(id);
            bool top = std::find(D.order.begin(), D.order.end(), id) != D.order.end();
            D.remove(id);
            if (top) {
                stack.clear();
                mode = MD_DESK;
                zoom = false;
                sel = D.order.empty() ? -1 : D.order.back();
            } else if (!stack.empty() && stack.back() == id) {
                stack.pop_back();
            }
        });
    }
    void editFields() {
        fw::Frame* f = cur();
        if (!f || f->type != fw::FT_DB) {
            error("Go into a database frame first");
            return;
        }
        std::string list;
        for (auto& x : f->fields) list += (list.empty() ? "" : ", ") + x;
        int id = f->id;
        ask(U("Field names (separated by commas): "), U8(list), [this, id](const std::u32string& v) {
            fw::Frame* g = D.get(id);
            if (!g) return;
            std::vector<std::string> nf;
            std::string cur1, s = S8(v);
            for (char c : s + ",") {
                if (c == ',') {
                    size_t a = cur1.find_first_not_of(' '), b = cur1.find_last_not_of(' ');
                    if (a != std::string::npos) nf.push_back(cur1.substr(a, b - a + 1));
                    cur1.clear();
                } else cur1 += c;
            }
            if (nf.empty()) return;
            g->fields = nf;
            for (auto& r : g->rows) r.resize(nf.size());
            g->curC = std::min(g->curC, (int)nf.size() - 1);
            D.dirty = true;
        });
    }

    // locate
    std::u32string lastFind;
    int findFrom = -1;
    void findAsk() {
        ask(U("Find: "), lastFind, [this](const std::u32string& v) {
            if (v.empty()) return;
            lastFind = v;
            findNext();
        });
    }
    void findNext() {
        if (lastFind.empty()) return;
        syncAll();
        fw::Frame* f = cur();
        // inside a word frame: the next occurrence in it
        if (f && !stack.empty() && (f->type == fw::FT_WORD || f->type == fw::FT_EMPTY)) {
            Editor& e = edFor(*f);
            e.find.text = lastFind;
            e.find.backward = false;
            if (e.findNext()) return;
        }
        std::string needle = S8(upper(lastFind));
        std::vector<int> all = D.live();
        int start = 0;
        for (int i = 0; i < (int)all.size(); ++i)
            if (f && all[i] == f->id) start = i + 1;
        for (int k = 0; k < (int)all.size(); ++k) {
            fw::Frame* g = D.get(all[(start + k) % all.size()]);
            std::string hay = g->label + "\n" + g->text;
            for (auto& r : g->rows)
                for (auto& c : r) hay += "\n" + c;
            if (g->sheet)
                for (auto& kv : g->sheet->cells)
                    if (kv.second.kind == sheet::C_LABEL) hay += "\n" + kv.second.text;
            if (S8(upper(U8(hay))).find(needle) == std::string::npos) continue;
            showFrame(g->id);
            if (g->type == fw::FT_WORD || g->type == fw::FT_EMPTY) {
                Editor& e = edFor(*g);
                e.docHome(false);
                e.find.text = lastFind;
                e.findNext();
            }
            return;
        }
        error("Not found");
    }
    // makes a frame current: on the desktop, or opened through its outline
    void showFrame(int id) {
        leaveFrame();
        std::vector<int> chain;
        for (int x = id; x >= 0; x = D.get(x) ? D.get(x)->parent : -1) chain.insert(chain.begin(), x);
        if (chain.empty()) return;
        sel = chain.front();
        D.toFront(sel);
        stack = chain;
        mode = MD_IN;
        if (stack.size() == 1) zoom = false;
        // the outline entries point at the next one
        for (size_t i = 0; i + 1 < chain.size(); ++i) {
            fw::Frame* o = D.get(chain[i]);
            std::vector<int> it, dp;
            outlineList(*o, it, dp);
            for (int q = 0; q < (int)it.size(); ++q)
                if (it[q] == chain[i + 1]) o->sel = q;
        }
    }
    void gotoFrame() {
        ask(U("Go to the frame labelled: "), U(""), [this](const std::u32string& v) {
            int id = D.find(S8(v));
            if (id < 0) {
                std::string want = S8(upper(v));
                for (int x : D.live())
                    if (S8(upper(U8(D.get(x)->label))).rfind(want, 0) == 0) {
                        id = x;
                        break;
                    }
            }
            if (id < 0) error("No frame with that label");
            else showFrame(id);
        });
    }

    // words
    void replaceAsk() {
        fw::Frame* f = cur();
        if (!f || stack.empty() || (f->type != fw::FT_WORD && f->type != fw::FT_EMPTY)) {
            error("Go into a word frame first");
            return;
        }
        int id = f->id;
        ask(U("Replace: "), lastFind, [this, id](const std::u32string& a) {
            if (a.empty()) return;
            ask(U("With: "), U(""), [this, id, a](const std::u32string& b) {
                fw::Frame* g = D.get(id);
                if (!g) return;
                Editor& e = edFor(*g);
                e.find.text = a;
                e.find.repl = b;
                e.docHome(false);
                int n = e.replaceAll();
                syncWords(*g);
                say(itou(n) + U(" replaced"));
            });
        });
    }
    void wordCount() {
        fw::Frame* f = cur();
        if (!f) return;
        syncAll();
        std::string t = f->text;
        int words = 0;
        bool in = false;
        for (char c : t) {
            bool w = !std::isspace((unsigned char)c);
            if (w && !in) ++words;
            in = w;
        }
        say(U8(f->label) + U(": ") + itou(words) + U(" words, ") + itou((long long)U8(t).size()) + U(" characters"));
    }
    void insertDate() {
        fw::Frame* f = cur();
        if (!f || stack.empty() || (f->type != fw::FT_WORD && f->type != fw::FT_EMPTY)) {
            error("Go into a word frame first");
            return;
        }
        Editor& e = edFor(*f);
        e.insertText(fromW(A.dateTime(true, false)));
        syncWords(*f);
    }

    // numbers
    fw::Frame* sheetHere() {
        fw::Frame* f = cur();
        if (!f || stack.empty() || f->type != fw::FT_SHEET) {
            error("Go into a spreadsheet frame first");
            return nullptr;
        }
        return f;
    }
    void formatMark(uint8_t fmt) {
        fw::Frame* f = sheetHere();
        if (!f) return;
        f->sheet->formatRange(markRange(*f), fmt);
        D.dirty = true;
    }
    void colWidth() {
        fw::Frame* f = sheetHere();
        if (!f) return;
        int id = f->id;
        ask(U("Column width (1-72): "), itou(f->sheet->colWidth(f->curC)), [this, id](const std::u32string& v) {
            fw::Frame* g = D.get(id);
            int w = std::atoi(S8(v).c_str());
            if (!g || w < 1 || w > 72) return;
            sheet::Range r = markRange(*g);
            for (int c = r.c1; c <= r.c2; ++c) g->sheet->setWidth(c, w);
            D.dirty = true;
        });
    }
    void insDel(bool del, bool cols) {
        fw::Frame* f = sheetHere();
        if (!f) return;
        sheet::Range r = markRange(*f);
        if (cols) del ? f->sheet->deleteCols(r.c1, r.cols()) : f->sheet->insertCols(r.c1, r.cols());
        else del ? f->sheet->deleteRows(r.r1, r.rows()) : f->sheet->insertRows(r.r1, r.rows());
        f->sheet->recalc();
        hasMark = false;
        D.dirty = true;
    }
    void sortMark() {
        fw::Frame* f = sheetHere();
        if (!f) return;
        if (!hasMark) {
            error("Highlight the rows to sort first (Shift+arrows); the cursor's column is the key");
            return;
        }
        sheet::Range r = markRange(*f);
        f->sheet->sort(r, f->curC - r.c1, true, -1, true);
        f->sheet->recalc();
        D.dirty = true;
    }
    void recalc() {
        for (int id : D.live())
            if (fw::Frame* f = D.get(id))
                if (f->sheet) f->sheet->recalc();
        say(U("Recalculated"));
    }

    // graphs
    void graphFromMark(int kind) {
        fw::Frame* f = cur();
        if (!f || stack.empty() || f->type != fw::FT_SHEET) {
            error("Go into a spreadsheet frame and highlight the numbers to graph first");
            return;
        }
        sheet::Range r = markRange(*f);
        if (r.cols() == 1 && r.rows() == 1) {
            error("Highlight a range first (Shift+arrows): labels in the first column, numbers beside them");
            return;
        }
        int src = f->id;
        std::string rng = sheet::rangeName(r);
        std::string label = f->label + " graph";
        leaveFrame();
        int id = D.create(fw::FT_GRAPH, label, -1);
        fw::Frame* g = D.get(id);
        g->source = src;
        g->range = rng;
        g->graphKind = kind;
        stack.clear();
        mode = MD_DESK;
        zoom = false;
        sel = id;
        say(U("Graph frame made from ") + U8(rng) + U(": the Graphs menu changes its kind"));
    }
    fw::Frame* graphHere() {
        fw::Frame* f = cur();
        if (!f || f->type != fw::FT_GRAPH) {
            error("Choose a graph frame first");
            return nullptr;
        }
        return f;
    }
    void setGraph(int kind) {
        fw::Frame* f = cur();
        if (f && f->type == fw::FT_SHEET && !stack.empty()) {
            graphFromMark(kind);
            return;
        }
        if ((f = graphHere())) {
            f->graphKind = kind;
            D.dirty = true;
        }
    }
    void flipSeries() {
        if (fw::Frame* f = graphHere()) {
            f->rowsAreSeries = !f->rowsAreSeries;
            D.dirty = true;
        }
    }
    void graphRange() {
        fw::Frame* f = graphHere();
        if (!f) return;
        int id = f->id;
        std::string src = D.get(f->source) ? D.get(f->source)->label : "";
        ask(U("Spreadsheet frame: "), U8(src), [this, id](const std::u32string& v) {
            int s = D.find(S8(v));
            if (s < 0 || !D.get(s)->sheet) {
                error("No spreadsheet frame with that label");
                return;
            }
            ask(U("Range (A2..B5 or a range name): "), U8(D.get(id)->range), [this, id, s](const std::u32string& r) {
                fw::Frame* g = D.get(id);
                if (!g) return;
                g->source = s;
                g->range = S8(r);
                D.dirty = true;
            });
        });
    }

    // disk
    void askOpen() {
        ask(U("Desktop to get: "), fromW(dirOf(utf8ToW(D.path)) + L"\\"), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            if (extOf(p).empty()) p += L".fwx";
            auto go = [this, p] { openDesk(p); };
            syncAll();
            if (D.dirty) {
                askKey(U("Save the current desktop first (Y/N)? "), [this, go](char32_t c) {
                    if (c == U'Y' && !saveDesk()) return;
                    if (c == U'Y' || c == U'N') go();
                });
                return;
            }
            go();
        });
        pr.fresh = false;
    }
    void askSaveAs() {
        ask(U("Save desktop as: "), U8(D.path), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            if (extOf(p).empty()) p += L".fwx";
            syncAll();
            std::string err;
            if (!D.saveAs(wToUtf8(p), err)) error(err.c_str());
            else {
                remember();
                say(U("Saved ") + fromW(p));
            }
        });
    }
    void newDesk() {
        syncAll();
        auto go = [this] {
            std::string p = D.path;
            D.clear();
            D.path = p;
            eds.clear();
            stack.clear();
            mode = MD_DESK;
            zoom = false;
            sel = -1;
            say(U("A new, empty desktop (Disk Save as names it)"));
        };
        if (D.dirty) {
            askKey(U("Discard the changes to this desktop (Y/N)? "), [go](char32_t c) {
                if (c == U'Y') go();
            });
            return;
        }
        go();
    }
    void importText() {
        ask(U("Text file to import: "), fromW(A.cwd() + L"\\"), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            std::string data;
            if (!readAllW(p, data)) {
                error("Cannot read the file");
                return;
            }
            if (data.size() >= 3 && (unsigned char)data[0] == 0xEF) data = data.substr(3);
            std::string clean;
            for (char c : data)
                if (c != '\r') clean += c;
            std::wstring nm = fileNameOf(p);
            int id = D.create(fw::FT_WORD, wToUtf8(nm), createParent());
            D.get(id)->text = clean;
            if (createParent() < 0) sel = id;
            say(U("Imported into word frame ") + fromW(nm));
        });
        pr.fresh = false;
    }
    void importSheet() {
        ask(U("Worksheet to import (.WK1, .WKS, .CSV): "), fromW(A.cwd() + L"\\"), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            std::string data, err;
            if (!readAllW(p, data)) {
                error("Cannot read the file");
                return;
            }
            std::wstring nm = fileNameOf(p);
            int id = D.create(fw::FT_SHEET, wToUtf8(nm), createParent());
            fw::Frame* f = D.get(id);
            bool ok = extOf(p) == L".csv" ? f->sheet->loadCSV(data, 0, 0, false) : f->sheet->loadWK1(data, err);
            if (!ok) {
                D.remove(id);
                error(err.empty() ? "Not a worksheet file" : err.c_str());
                return;
            }
            f->sheet->recalc();
            if (createParent() < 0) sel = id;
            say(U("Imported into spreadsheet frame ") + fromW(nm));
        });
        pr.fresh = false;
    }
    void exportFrame() {
        fw::Frame* f = cur();
        if (!f) return;
        syncAll();
        std::wstring def = dirOf(utf8ToW(D.path)) + L"\\" + utf8ToW(f->label) +
                           (f->type == fw::FT_SHEET ? L".WK1" : f->type == fw::FT_DB ? L".CSV" : L".TXT");
        int id = f->id;
        ask(U("Export to: "), fromW(def), [this, id](const std::u32string& v) {
            fw::Frame* g = D.get(id);
            if (!g) return;
            std::wstring p = A.fullPath(toW(v));
            std::string data;
            std::wstring ext = extOf(p);
            if (g->sheet && (ext == L".wk1" || ext == L".wq1")) data = g->sheet->saveWK1(ext == L".wq1");
            else if (ext == L".csv" && (g->sheet || g->type == fw::FT_DB)) data = D.csv(id);
            else {
                for (const std::string& l : D.printLines(id, 76)) data += l + "\r\n";
            }
            if (writeAllW(p, data)) say(U("Exported to ") + fromW(p));
            else error("Cannot write the file");
        });
    }

    // print
    void printFrame(int dest) {
        syncAll();
        std::vector<std::string> lines;
        if (dest == 3) {
            for (int id : D.order) {
                fw::Frame* f = D.get(id);
                lines.push_back(f->label);
                lines.push_back(std::string(f->label.size(), '='));
                for (auto& l : D.printLines(id, 76)) lines.push_back(l);
                lines.push_back("");
            }
        } else {
            fw::Frame* f = cur();
            if (!f) return;
            lines = D.printLines(f->id, 76);
        }
        std::string text;
        for (auto& l : lines) text += l + "\n";
        if (dest == 2) {
            ask(U("Print to file: "), fromW(dirOf(utf8ToW(D.path)) + L"\\FRAME.PRN"), [this, text](const std::u32string& v) {
                std::string crlf;
                for (char c : text) {
                    if (c == '\n') crlf += '\r';
                    crlf += c;
                }
                if (writeAllW(A.fullPath(toW(v)), crlf)) say(U("Printed to ") + v);
                else error("Cannot write the file");
            });
            return;
        }
        int keep = A.curEd;
        Editor* e = A.newDoc();
        e->insertText(U8(text));
        e->docHome(false);
        if (dest == 0) {
            e->doc->dirty = false;
            std::wstring err;
            if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
            A.closeDoc(A.curEd);
            A.selectDoc(std::min(keep, (int)A.eds.size() - 1));
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            return;
        }
        e->doc->dirty = true;
        lastDoc = e->doc.get();
        lastDocPath = e->doc->path;
        say(U("The frame is in a new document: Ctrl-Shift-L and a word processor show it"));
    }
};

}  // namespace

Theme* makeFrameworkTheme(App& a) { return new FrameworkTheme(a); }
