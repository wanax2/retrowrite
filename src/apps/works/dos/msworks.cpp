// msworks.cpp - Microsoft Works 2.0 for DOS (1989): word processor, spreadsheet with charts,
// database and communications in one program, each document full screen in its own window,
// with a menu bar (Alt or a mouse click) and dialog boxes.
//
//   Word processor   the document every RetroWrite look edits, a ruler above it; Ctrl+B/I/U,
//                    Ctrl+Space plain, Ctrl+L/E/R/J alignment; F8 extends the selection,
//                    F3 moves and Shift+F3 copies it (to where you press Enter).
//   Spreadsheet      the 1-2-3 worksheet with formulas typed the Works way, =SUM(A1:A5),
//                    shown in the formula bar; Shift+arrows select, F2 edits, F9 recalculates,
//                    View Chart (F10) draws a bar, stacked or line chart of the selection.
//   Database         .DBF tables (the Paradox look's kind): Form view and List view (F9),
//                    Query (criteria per field: Smith, >100, <>CA, A*), Sort, a Report.
//   Communications   the terminal session of the QModem looks: Connect Dial, Hang up.
//
// Files: documents .RTF (the formatting kept), spreadsheets .WK1, databases .DBF, in
// %APPDATA%\RetroWrite\MSWorks unless you give another folder.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include "look.h"
#include "pdx.h"
#include "pmsheet.h"
#include "session.h"
#include "sheet.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring worksDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\MSWorks";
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
std::wstring lowerExt(const std::wstring& p) {
    std::wstring e = extOf(p);
    for (auto& c : e) c = (wchar_t)towlower(c);
    return e;
}
std::string padR(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s.resize(w);
    return s + std::string(w - s.size(), ' ');
}
std::string padL(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s = s.substr(s.size() - w);
    return std::string(w - s.size(), ' ') + s;
}

enum Kind { K_WP = 0, K_SS, K_DB, K_COMM };
const char* kindName(int k) {
    static const char* n[] = {"Word Processor", "Spreadsheet", "Database", "Communications"};
    return n[k];
}

// ---------------------------------------------------------------- documents
struct SView {
    int cc = 0, cr = 0, top = 0, left = 0;
    bool sel = false;
    int ac = 0, ar = 0;
    bool editing = false;
    bool f8 = false;         // F8: the arrows extend the selection
    bool f2 = false;         // editing with F2: Left/Right move in the entry
    std::u32string buf;
    int caret = 0;
    sheet::Range range() const {
        if (!sel) return sheet::Range(cc, cr, cc, cr);
        return sheet::Range(std::min(ac, cc), std::min(ar, cr), std::max(ac, cc), std::max(ar, cr));
    }
};
struct DView {
    bool list = false;      // List view (else Form view)
    int rec = 0, fld = 0;   // current record (index into rows) and field
    int top = 0, left = 0;
    bool editing = false;
    std::u32string buf;
    int caret = 0;
    std::vector<std::string> crit;   // the query, one per field ("" = any)
    std::vector<int> shown;          // rows that match the query
    bool filtered = false;
};
struct Doc {
    int kind = K_WP;
    std::wstring path;
    std::string name;        // WORD1.RTF, SHEET1.WK1, DATA1.DBF, COMM1
    std::unique_ptr<Editor> ed;
    sheet::Sheet sh;
    SView sv;
    bool chart = false;      // the spreadsheet's chart is on the screen
    int chartType = 0;       // 0 bar, 1 stacked, 2 line
    pdx::Table tb;
    DView dv;
    bool dirty = false;
    // the word processor's move/copy in progress (F3 / Shift+F3)
    int pending = 0;         // 0, 1 move, 2 copy
    std::u32string held;
};

struct State {
    bool init = false;
    std::vector<std::unique_ptr<Doc>> docs;
    int cur = -1;
    int counter[4] = {0, 0, 0, 0};
};
State& ST() {
    static State s;
    return s;
}

// ---------------------------------------------------------------- dialog boxes
enum CtlType { CT_LABEL, CT_TEXT, CT_LIST, CT_RADIO, CT_CHECK, CT_BUTTON };
struct Ctl {
    int type = CT_LABEL;
    int x = 0, y = 0, w = 10, h = 1;
    std::string label;
    std::u32string text;
    int caret = 0;
    bool fresh = true;
    std::vector<std::string> items;
    int sel = 0, top = 0;
    bool on = false;
    int id = 0;   // buttons: 1 OK (the default), 2 Cancel, others
};
struct Dlg {
    bool open = false;
    std::string title;
    int w = 50, h = 10;
    std::vector<Ctl> c;
    int focus = 0;
    std::function<bool(Dlg&, int)> done;   // button id; false keeps it open
    Ctl* find(int id) {
        for (auto& k : c)
            if (k.id == id) return &k;
        return nullptr;
    }
    std::u32string text(int id) {
        Ctl* k = find(id);
        return k ? k->text : U"";
    }
};

// ================================================================ the look
class MSWorksTheme : public LookBase {
public:
    explicit MSWorksTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            makeSamples();
        }
        if (S.docs.empty()) newFileDialog();
    }
    const wchar_t* name() const override { return L"Microsoft Works"; }
    bool idle() const override { return pr.type == Prompt::NONE && !dlg.open && menuOpen < 0; }
    bool requestClose() override {
        exitWorks();
        return false;
    }

private:
    State& S;
    Dlg dlg;
    int menuOpen = -1, menuSel = 0;
    bool menuBarActive = false;   // Alt pressed: letters pick a menu
    bool help = false;
    int helpTop = 0;
    std::vector<std::string> reportLines;
    bool report = false;
    int reportTop = 0, reportLeft = 0;

    // colours
    const uint8_t cBar = AT(BLACK, LIGHTGRAY), cBarHot = AT(RED, LIGHTGRAY), cBarSel = AT(WHITE, BLACK),
                  cWork = AT(WHITE, BLUE), cFrame = AT(LIGHTCYAN, BLUE), cTitle = AT(BLUE, LIGHTCYAN),
                  cStatus = AT(BLACK, CYAN), cMsg = AT(LIGHTGRAY, BLACK), cDlg = AT(BLACK, LIGHTGRAY),
                  cDlgTitle = AT(WHITE, BLUE), cField = AT(BLACK, CYAN), cFieldOn = AT(WHITE, BLACK),
                  cSel = AT(BLUE, LIGHTGRAY), cHead = AT(BLACK, CYAN), cCell = AT(BLACK, LIGHTCYAN), cDim = AT(LIGHTGRAY, BLUE);

    Doc* D() { return S.cur >= 0 && S.cur < (int)S.docs.size() ? S.docs[S.cur].get() : nullptr; }
    void errS(const std::string& m) { error(m.c_str()); }

    // ============================================================ files
    void makeSamples() {
        std::wstring dir = worksDir();
        std::string err;
        if (!fileExists(dir + L"\\ADDRESS.DBF")) {
            pdx::Table t;
            t.sample("CUSTOMER");
            t.path = wToUtf8(dir + L"\\ADDRESS.DBF");
            t.name = "ADDRESS";
            t.save(err);
        }
        if (!fileExists(dir + L"\\BUDGET.WK1")) {
            sheet::Sheet s;
            const char* rows[][5] = {{"Budget", "Jan", "Feb", "Mar", "Total"},
                                     {"Rent", "850", "850", "850", ""},
                                     {"Food", "320", "295", "340", ""},
                                     {"Utilities", "140", "155", "120", ""},
                                     {"Car", "210", "190", "260", ""}};
            for (int r = 0; r < 5; ++r)
                for (int c = 0; c < 5; ++c)
                    if (*rows[r][c]) s.enter(c, r, rows[r][c], err);
            for (int r = 1; r < 5; ++r) s.enter(4, r, "@SUM(B" + std::to_string(r + 1) + "..D" + std::to_string(r + 1) + ")", err);
            s.enter(0, 6, "Total", err);
            for (int c = 1; c < 5; ++c) {
                std::string L = sheet::colName(c);
                s.enter(c, 6, "@SUM(" + L + "2.." + L + "5)", err);
            }
            s.formatRange(sheet::Range(1, 1, 4, 6), sheet::F_COMMA | 0);
            s.labelRange(sheet::Range(1, 0, 4, 0), '"');
            s.recalc();
            writeAllW(dir + L"\\BUDGET.WK1", s.saveWK1());
        }
    }
    std::wstring defaultPath(const std::string& name) { return worksDir() + L"\\" + utf8ToW(name); }
    Doc* newDoc(int kind) {
        auto d = std::make_unique<Doc>();
        d->kind = kind;
        int n = ++S.counter[kind];
        static const char* base[] = {"WORD", "SHEET", "DATA", "COMM"};
        static const char* ext[] = {".RTF", ".WK1", ".DBF", ""};
        d->name = base[kind] + std::to_string(n) + ext[kind];
        if (kind == K_WP) {
            d->ed = std::make_unique<Editor>(std::make_shared<Document>());
            setLayout(*d->ed, true, 65, 5, 54, true);
        }
        if (kind == K_DB) {
            d->tb.fields = {{"Name", "A25"}, {"Address", "A30"}, {"City", "A20"}, {"Phone", "A14"}};
            d->tb.name = "DATA" + std::to_string(n);
            d->tb.rows.push_back(d->tb.blankRow());
            d->dv.crit.assign(d->tb.fields.size(), "");
            d->dv.fld = 0;
        }
        if (kind == K_COMM) Session::get().init(A.hwnd);
        S.docs.push_back(std::move(d));
        S.cur = (int)S.docs.size() - 1;
        if (kind == K_DB) refilter(*D());
        return D();
    }
    bool openPath(const std::wstring& p) {
        std::wstring ext = lowerExt(p);
        // already open?
        for (int i = 0; i < (int)S.docs.size(); ++i)
            if (!S.docs[i]->path.empty() && _wcsicmp(S.docs[i]->path.c_str(), p.c_str()) == 0) {
                S.cur = i;
                return true;
            }
        auto d = std::make_unique<Doc>();
        d->path = p;
        d->name = wToUtf8(fileNameOf(p));
        for (auto& c : d->name) c = (char)toupper((unsigned char)c);
        std::string err;
        if (ext == L".wk1" || ext == L".wks" || ext == L".csv") {
            d->kind = K_SS;
            std::string bytes;
            if (!readAllW(p, bytes)) {
                error("Can't read the file");
                return false;
            }
            bool ok = ext == L".csv" ? d->sh.loadCSV(bytes, 0, 0, false) : d->sh.loadWK1(bytes, err);
            if (!ok) {
                errS(err.empty() ? "Not a spreadsheet file" : err);
                return false;
            }
            d->sh.recalc();
        } else if (ext == L".dbf") {
            d->kind = K_DB;
            if (!d->tb.load(wToUtf8(p), err)) {
                errS(err);
                return false;
            }
            if (d->tb.rows.empty()) d->tb.rows.push_back(d->tb.blankRow());
            d->dv.crit.assign(d->tb.fields.size(), "");
        } else {
            d->kind = K_WP;
            d->ed = std::make_unique<Editor>(std::make_shared<Document>());
            std::wstring e;
            if (!A.openInto(*d->ed, p, e)) {
                error(e);
                return false;
            }
            d->ed->doc->dirty = false;
            setLayout(*d->ed, true, 65, 5, 54, true);
        }
        S.docs.push_back(std::move(d));
        S.cur = (int)S.docs.size() - 1;
        if (D()->kind == K_DB) refilter(*D());
        return true;
    }
    bool saveDoc(Doc& d, const std::wstring& path0) {
        std::wstring p = path0.empty() ? d.path : path0;
        if (p.empty()) p = defaultPath(d.name);
        std::string err;
        bool ok = true;
        switch (d.kind) {
            case K_WP: {
                std::wstring e;
                FileFmt f = lowerExt(p) == L".txt" ? FMT_TXT : lowerExt(p) == L".docx" ? FMT_DOCX : FMT_RTF;
                ok = A.save(*d.ed, p, e, f);
                if (!ok) error(e);
                break;
            }
            case K_SS:
                ok = writeAllW(p, d.sh.saveWK1());
                if (!ok) error("Can't write the file");
                break;
            case K_DB:
                d.tb.path = wToUtf8(p);
                ok = d.tb.save(err);
                if (!ok) errS(err);
                break;
            default: return true;
        }
        if (ok) {
            d.path = p;
            d.name = wToUtf8(fileNameOf(p));
            for (auto& c : d.name) c = (char)toupper((unsigned char)c);
            d.dirty = false;
            if (d.ed) d.ed->doc->dirty = false;
            say(U("Saved ") + U8(d.name));
        }
        return ok;
    }
    bool isDirty(Doc& d) { return d.dirty || (d.ed && d.ed->doc->dirty); }
    void closeDocAsk(std::function<void()> then) {
        Doc* d = D();
        if (!d) {
            if (then) then();
            return;
        }
        auto go = [this, then] {
            S.docs.erase(S.docs.begin() + S.cur);
            S.cur = std::min(S.cur, (int)S.docs.size() - 1);
            if (then) then();
        };
        if (!isDirty(*d) || d->kind == K_COMM) {
            go();
            return;
        }
        askKey(U8("Save changes to " + d->name + "? (Y/N, Esc cancels) "), [this, go](char32_t c) {
            if (c == U'Y') {
                if (saveDoc(*D(), L"")) go();
            } else if (c == U'N') go();
        });
    }
    void exitWorks() {
        if (S.docs.empty()) {
            exitCheck();
            return;
        }
        closeDocAsk([this] { exitWorks(); });
    }

    // ============================================================ dialogs
    void openDlg(const std::string& title, int w, int h, std::vector<Ctl> ctls, std::function<bool(Dlg&, int)> done) {
        dlg = Dlg{};
        dlg.open = true;
        dlg.title = title;
        dlg.w = w;
        dlg.h = h;
        dlg.c = std::move(ctls);
        dlg.done = std::move(done);
        dlg.focus = 0;
        while (dlg.focus < (int)dlg.c.size() && dlg.c[dlg.focus].type == CT_LABEL) ++dlg.focus;
        for (auto& k : dlg.c) k.caret = (int)k.text.size();
    }
    static Ctl label(int x, int y, const std::string& t) {
        Ctl c;
        c.type = CT_LABEL;
        c.x = x;
        c.y = y;
        c.label = t;
        return c;
    }
    static Ctl text(int x, int y, int w, const std::u32string& v, int id) {
        Ctl c;
        c.type = CT_TEXT;
        c.x = x;
        c.y = y;
        c.w = w;
        c.text = v;
        c.id = id;
        return c;
    }
    static Ctl list(int x, int y, int w, int h, std::vector<std::string> items, int id, int sel = 0) {
        Ctl c;
        c.type = CT_LIST;
        c.x = x;
        c.y = y;
        c.w = w;
        c.h = h;
        c.items = std::move(items);
        c.id = id;
        c.sel = sel;
        return c;
    }
    static Ctl radio(int x, int y, std::vector<std::string> items, int id, int sel = 0) {
        Ctl c;
        c.type = CT_RADIO;
        c.x = x;
        c.y = y;
        c.items = std::move(items);
        c.h = (int)c.items.size();
        c.id = id;
        c.sel = sel;
        return c;
    }
    static Ctl check(int x, int y, const std::string& t, bool on, int id) {
        Ctl c;
        c.type = CT_CHECK;
        c.x = x;
        c.y = y;
        c.label = t;
        c.on = on;
        c.id = id;
        return c;
    }
    static Ctl button(int x, int y, const std::string& t, int id) {
        Ctl c;
        c.type = CT_BUTTON;
        c.x = x;
        c.y = y;
        c.label = t;
        c.id = id;
        return c;
    }
    // OK and Cancel along the bottom
    static void okCancel(std::vector<Ctl>& v, int w, int h, const char* ok = "OK") {
        v.push_back(button(w / 2 - 12, h - 2, ok, 1));
        v.push_back(button(w / 2 + 2, h - 2, "Cancel", 2));
    }
    void drawDlg(Screen& s) {
        int w = std::min(dlg.w, W - 2), h = std::min(dlg.h, H - 2);
        int x0 = (W - w) / 2, y0 = std::max(1, (H - h) / 2);
        s.fill(x0, y0, w, h, U' ', cDlg);
        s.box(x0, y0, w, h, cDlg, false);
        s.shadow(x0, y0, w, h);
        std::string t = " " + dlg.title + " ";
        s.text(x0 + (w - (int)t.size()) / 2, y0, U8(t), cDlg);
        for (int i = 0; i < (int)dlg.c.size(); ++i) {
            Ctl& c = dlg.c[i];
            bool f = i == dlg.focus;
            int x = x0 + c.x, y = y0 + c.y;
            switch (c.type) {
                case CT_LABEL: s.text(x, y, U8(c.label), cDlg, w - c.x - 1); break;
                case CT_TEXT: {
                    s.fill(x, y, c.w, 1, U' ', f ? cFieldOn : cField);
                    int sc = std::max(0, c.caret - c.w + 1);
                    s.text(x, y, c.text.substr(std::min((size_t)sc, c.text.size())), f ? cFieldOn : cField, c.w);
                    if (f && pr.type == Prompt::NONE) {
                        s.curX = x + c.caret - sc;
                        s.curY = y;
                        s.curOn = true;
                        s.curBlock = false;
                    }
                    break;
                }
                case CT_LIST: {
                    s.box(x - 1, y - 1, c.w + 2, c.h + 2, cDlg, false);
                    if (c.sel < c.top) c.top = c.sel;
                    if (c.sel >= c.top + c.h) c.top = c.sel - c.h + 1;
                    for (int r = 0; r < c.h; ++r) {
                        int k = c.top + r;
                        bool on = k == c.sel;
                        uint8_t at = on ? (f ? cFieldOn : cField) : cDlg;
                        s.fill(x, y + r, c.w, 1, U' ', at);
                        if (k < (int)c.items.size()) s.text(x, y + r, U8(c.items[k]), at, c.w);
                    }
                    break;
                }
                case CT_RADIO:
                    for (int r = 0; r < (int)c.items.size(); ++r) {
                        bool on = r == c.sel;
                        s.text(x, y + r, on ? U"(•) " : U"( ) ", cDlg);
                        s.text(x + 4, y + r, U8(c.items[r]), f && on ? cFieldOn : cDlg);
                    }
                    if (f) {
                        s.curX = x + 1;
                        s.curY = y + c.sel;
                        s.curOn = true;
                    }
                    break;
                case CT_CHECK:
                    s.text(x, y, c.on ? U"[X] " : U"[ ] ", cDlg);
                    s.text(x + 4, y, U8(c.label), f ? cFieldOn : cDlg);
                    break;
                case CT_BUTTON: {
                    std::string b = "< " + c.label + " >";
                    s.text(x, y, U8(b), f ? cFieldOn : (c.id == 1 ? AT(WHITE, LIGHTGRAY) : cDlg));
                    break;
                }
            }
        }
    }
    void dlgFinish(int id) {
        if (id == 2) {
            dlg.open = false;
            return;
        }
        auto f = dlg.done;
        Dlg keep = dlg;
        dlg.open = false;
        if (f && !f(keep, id)) {
            // the callback refused: back to the dialog, unless it opened another
            if (!dlg.open) {
                dlg = keep;
                dlg.open = true;
            }
        }
    }
    bool dlgKey(const Key& k) {
        if (!dlg.open) return false;
        int n = (int)dlg.c.size();
        Ctl& c = dlg.c[dlg.focus];
        auto next = [&](int d) {
            for (int i = 0; i < n; ++i) {
                dlg.focus = (dlg.focus + d + n) % n;
                if (dlg.c[dlg.focus].type != CT_LABEL) break;
            }
        };
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; dlg.open = false; return true;
            case VK_TAB: eatChar = true; next(k.shift ? -1 : 1); return true;
            case VK_RETURN:
                eatChar = true;
                dlgFinish(c.type == CT_BUTTON ? c.id : 1);
                return true;
        }
        if (c.type == CT_TEXT) {
            switch (k.vk) {
                case VK_LEFT: if (c.caret > 0) --c.caret; c.fresh = false; return true;
                case VK_RIGHT: if (c.caret < (int)c.text.size()) ++c.caret; c.fresh = false; return true;
                case VK_HOME: c.caret = 0; c.fresh = false; return true;
                case VK_END: c.caret = (int)c.text.size(); c.fresh = false; return true;
                case VK_BACK:
                    if (c.fresh) { c.text.clear(); c.caret = 0; }
                    else if (c.caret > 0) c.text.erase(--c.caret, 1);
                    c.fresh = false;
                    return true;
                case VK_DELETE:
                    if (c.caret < (int)c.text.size()) c.text.erase(c.caret, 1);
                    c.fresh = false;
                    return true;
                case VK_DOWN:
                case VK_UP: {
                    // into a list below the field (the Open dialog)
                    next(k.vk == VK_DOWN ? 1 : -1);
                    return true;
                }
            }
            return true;
        }
        if (c.type == CT_LIST) {
            int m = (int)c.items.size();
            switch (k.vk) {
                case VK_UP: if (c.sel > 0) --c.sel; break;
                case VK_DOWN: if (c.sel < m - 1) ++c.sel; break;
                case VK_PRIOR: c.sel = std::max(0, c.sel - c.h); break;
                case VK_NEXT: c.sel = std::min(m - 1, c.sel + c.h); break;
                case VK_HOME: c.sel = 0; break;
                case VK_END: c.sel = m - 1; break;
                default: return true;
            }
            // a list beside a text field fills it in (file names)
            for (auto& o : dlg.c)
                if (o.type == CT_TEXT && o.id == c.id + 100 && c.sel >= 0 && c.sel < m) {
                    o.text = U8(c.items[c.sel]);
                    o.caret = (int)o.text.size();
                }
            return true;
        }
        if (c.type == CT_RADIO) {
            int m = (int)c.items.size();
            if (k.vk == VK_UP) c.sel = (c.sel + m - 1) % m;
            if (k.vk == VK_DOWN) c.sel = (c.sel + 1) % m;
            return true;
        }
        if (c.type == CT_CHECK && k.vk == VK_SPACE) {
            eatChar = true;
            c.on = !c.on;
            return true;
        }
        if (c.type == CT_BUTTON && k.vk == VK_SPACE) {
            eatChar = true;
            dlgFinish(c.id);
            return true;
        }
        if (k.vk == VK_LEFT || k.vk == VK_UP) next(-1);
        if (k.vk == VK_RIGHT || k.vk == VK_DOWN) next(1);
        return true;
    }
    bool dlgChar(char32_t ch) {
        if (!dlg.open) return false;
        Ctl& c = dlg.c[dlg.focus];
        if (ch < 32) return true;
        if (c.type == CT_TEXT) {
            if (c.fresh) { c.text.clear(); c.caret = 0; c.fresh = false; }
            c.text.insert(c.text.begin() + c.caret, ch);
            ++c.caret;
        } else if (c.type == CT_LIST) {
            char32_t u = upc(ch);
            int m = (int)c.items.size();
            for (int d = 1; d <= m; ++d) {
                int i = (c.sel + d) % m;
                if (!c.items[i].empty() && upc((char32_t)(unsigned char)c.items[i][0]) == u) {
                    c.sel = i;
                    break;
                }
            }
        } else if (c.type == CT_RADIO) {
            char32_t u = upc(ch);
            for (int i = 0; i < (int)c.items.size(); ++i) {
                std::string it = c.items[i];
                size_t sp = it.find("New ");
                char32_t first = (char32_t)(unsigned char)(sp == 0 && it.size() > 4 ? it[4] : it[0]);
                if (upc(first) == u) c.sel = i;
            }
        }
        return true;
    }
    void dlgMouse(int mx, int my, bool dbl) {
        int w = std::min(dlg.w, W - 2), h = std::min(dlg.h, H - 2);
        int x0 = (W - w) / 2, y0 = std::max(1, (H - h) / 2);
        for (int i = 0; i < (int)dlg.c.size(); ++i) {
            Ctl& c = dlg.c[i];
            int x = x0 + c.x, y = y0 + c.y;
            int cw = c.type == CT_BUTTON ? (int)c.label.size() + 4 : c.type == CT_CHECK ? (int)c.label.size() + 4
                     : c.type == CT_RADIO ? 30 : c.w;
            int ch = c.type == CT_LIST || c.type == CT_RADIO ? c.h : 1;
            if (mx < x || mx >= x + cw || my < y || my >= y + ch || c.type == CT_LABEL) continue;
            dlg.focus = i;
            if (c.type == CT_LIST) {
                c.sel = std::min((int)c.items.size() - 1, c.top + my - y);
                for (auto& o : dlg.c)
                    if (o.type == CT_TEXT && o.id == c.id + 100 && c.sel >= 0) {
                        o.text = U8(c.items[c.sel]);
                        o.caret = (int)o.text.size();
                    }
                if (dbl) dlgFinish(1);
            } else if (c.type == CT_RADIO) {
                c.sel = my - y;
                if (dbl) dlgFinish(1);
            } else if (c.type == CT_CHECK) c.on = !c.on;
            else if (c.type == CT_BUTTON) dlgFinish(c.id);
            return;
        }
    }

    // the dialogs
    void newFileDialog() {
        std::vector<Ctl> v = {label(3, 2, "Create New File:"),
                              radio(5, 4, {"New Word Processor", "New Spreadsheet", "New Database", "New Communications"}, 10)};
        v.push_back(button(6, 9, "New", 1));
        v.push_back(button(16, 9, "Open...", 3));
        v.push_back(button(29, 9, "Cancel", 2));
        openDlg("Create New File", 42, 11, v, [this](Dlg& d, int id) {
            if (id == 3) {
                openFileDialog();
                return true;
            }
            newDoc(d.find(10)->sel);
            return true;
        });
        dlg.focus = 1;
    }
    std::vector<std::string> filesIn(const std::wstring& dir) {
        std::vector<std::string> v;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return v;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring e = lowerExt(fd.cFileName);
            if (e == L".rtf" || e == L".txt" || e == L".docx" || e == L".wk1" || e == L".wks" || e == L".csv" || e == L".dbf") {
                std::string n = wToUtf8(fd.cFileName);
                for (auto& c : n) c = (char)toupper((unsigned char)c);
                v.push_back(n);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(v.begin(), v.end());
        return v;
    }
    void openFileDialog() {
        std::wstring dir = worksDir();
        auto files = filesIn(dir);
        std::vector<Ctl> v = {label(2, 2, "File name:"), text(14, 2, 34, U"", 110), label(2, 4, "Directory: ...\\RetroWrite\\MSWorks"),
                              list(3, 6, 30, 8, files, 10)};
        v.push_back(button(38, 7, "OK", 1));
        v.push_back(button(38, 9, "Cancel", 2));
        openDlg("Open Existing File", 52, 17, v, [this, dir](Dlg& d, int) {
            std::wstring n = toW(d.text(110));
            if (n.empty()) {
                Ctl* l = d.find(10);
                if (l && !l->items.empty()) n = utf8ToW(l->items[l->sel]);
            }
            if (n.empty()) return false;
            std::wstring p = n.find_first_of(L"\\/:") == std::wstring::npos ? dir + L"\\" + n : A.fullPath(n);
            return openPath(p);
        });
        if (!files.empty()) dlg.c[1].text = U8(files[0]);
        dlg.c[1].caret = (int)dlg.c[1].text.size();
    }
    void saveAsDialog() {
        Doc* d = D();
        if (!d || d->kind == K_COMM) return;
        std::u32string def = U8(d->path.empty() ? d->name : wToUtf8(d->path));
        std::vector<Ctl> v = {label(2, 2, "Save file as:"), text(2, 3, 50, def, 10),
                              label(2, 5, d->kind == K_WP ? "(.RTF keeps the formatting; .TXT, .DOCX)" : d->kind == K_SS ? "(.WK1 - 1-2-3 and Works read it)" : "(.DBF)")};
        okCancel(v, 56, 9);
        openDlg("Save As", 56, 9, v, [this](Dlg& dd, int) {
            std::wstring p = toW(dd.text(10));
            if (p.empty()) return false;
            if (p.find_first_of(L"\\/:") == std::wstring::npos) p = worksDir() + L"\\" + p;
            if (extOf(p).empty()) {
                static const wchar_t* e[] = {L".RTF", L".WK1", L".DBF", L""};
                p += e[D()->kind];
            }
            return saveDoc(*D(), p);
        });
    }
    void save() {
        Doc* d = D();
        if (!d || d->kind == K_COMM) return;
        if (d->path.empty()) saveAsDialog();
        else saveDoc(*d, L"");
    }

    // ============================================================ menus
    struct MItem {
        std::string label, key;
        std::function<void()> act;
    };
    struct MDef {
        std::string title;
        std::vector<MItem> items;
    };
    std::vector<MDef> menuDefs() {
        std::vector<MDef> m;
        Doc* d = D();
        int k = d ? d->kind : -1;
        m.push_back({"File", {{"Create New File...", "", [this] { newFileDialog(); }},
                              {"Open Existing File...", "", [this] { openFileDialog(); }},
                              {"Save", "", [this] { save(); }},
                              {"Save As...", "", [this] { saveAsDialog(); }},
                              {"Close", "", [this] { closeDocAsk([this] { if (S.docs.empty()) newFileDialog(); }); }},
                              {"Print...", "", [this] { printCurrent(); }},
                              {"Exit Works", "", [this] { exitWorks(); }}}});
        if (k == K_WP) {
            m.push_back({"Edit", {{"Undo", "Ctrl+Z", [this] { D()->ed->undo(); }},
                                  {"Move", "F3", [this] { wpHold(1); }},
                                  {"Copy", "Shift+F3", [this] { wpHold(2); }},
                                  {"Delete", "Del", [this] { if (D()->ed->hasSel()) D()->ed->deleteSel(); }},
                                  {"Insert Date", "", [this] { D()->ed->insertText(fromW(A.dateTime(true, false))); }},
                                  {"Insert Time", "", [this] { D()->ed->insertText(fromW(A.dateTime(false, true))); }},
                                  {"Insert Page Break", "Ctrl+Enter", [this] { D()->ed->hardPage(); }}}});
            m.push_back({"Select", {{"Text", "F8", [this] { D()->ed->startSel(true); say(U("EXTEND: select with the arrow keys")); }},
                                    {"All", "", [this] { Editor& e = *D()->ed; e.docHome(false); e.docEnd(true); }},
                                    {"Search...", "", [this] { findDialog(false); }},
                                    {"Replace...", "", [this] { findDialog(true); }},
                                    {"Go To...", "F5", [this] { gotoDialog(); }}}});
            m.push_back({"Format", {{"Plain Text", "Ctrl+Space", [this] { D()->ed->setAttr(A_FORMAT, false); }},
                                    {"Bold", "Ctrl+B", [this] { D()->ed->toggleAttr(A_BOLD); }},
                                    {"Underline", "Ctrl+U", [this] { D()->ed->toggleAttr(A_UNDER); }},
                                    {"Italic", "Ctrl+I", [this] { D()->ed->toggleAttr(A_ITALIC); }},
                                    {"Left", "Ctrl+L", [this] { D()->ed->setAlign(AL_LEFT); }},
                                    {"Center", "Ctrl+E", [this] { D()->ed->setAlign(AL_CENTER); }},
                                    {"Right", "Ctrl+R", [this] { D()->ed->setAlign(AL_RIGHT); }},
                                    {"Justified", "Ctrl+J", [this] { D()->ed->setAlign(AL_JUSTIFY); }},
                                    {"Indents...", "", [this] { indentDialog(); }}}});
            m.push_back({"Options", {{"Check Spelling", "", [this] { spellNext(); }},
                                     {"Thesaurus", "", [this] { thesaurus(); }},
                                     {"Word Count", "", [this] {
                                          App::WordStats st = A.wordStats(*D()->ed);
                                          say(itou(st.words) + U(" words"));
                                      }}}});
        } else if (k == K_SS) {
            m.push_back({"Edit", {{"Move", "F3", [this] { ssHold(1); }},
                                  {"Copy", "Shift+F3", [this] { ssHold(2); }},
                                  {"Clear", "Del", [this] { ssClear(); }},
                                  {"Insert Row", "", [this] { ssInsDel(true, true); }},
                                  {"Insert Column", "", [this] { ssInsDel(true, false); }},
                                  {"Delete Row", "", [this] { ssInsDel(false, true); }},
                                  {"Delete Column", "", [this] { ssInsDel(false, false); }},
                                  {"Fill Right", "", [this] { ssFill(true); }},
                                  {"Fill Down", "", [this] { ssFill(false); }}}});
            m.push_back({"Select", {{"Cells", "F8", [this] { SView& v = D()->sv; if (!v.sel) { v.sel = true; v.ac = v.cc; v.ar = v.cr; } }},
                                    {"Row", "", [this] { SView& v = D()->sv; v.sel = true; v.ac = 0; v.ar = v.cr; v.cc = 25; }},
                                    {"Column", "", [this] { SView& v = D()->sv; v.sel = true; v.ar = 0; v.ac = v.cc; v.cr = 99; }},
                                    {"All", "", [this] { SView& v = D()->sv; sheet::Range r = D()->sh.extent(); v.sel = true; v.ac = r.c1; v.ar = r.r1; v.cc = r.c2; v.cr = r.r2; }},
                                    {"Go To...", "F5", [this] { gotoDialog(); }},
                                    {"Sort Rows...", "", [this] { sortDialog(); }}}});
            m.push_back({"Format", {{"General", "", [this] { ssFormat(sheet::F_GENERAL, false); }},
                                    {"Fixed...", "", [this] { ssFormat(sheet::F_FIXED, true); }},
                                    {"Dollar...", "", [this] { ssFormat(sheet::F_CURRENCY, true); }},
                                    {"Comma...", "", [this] { ssFormat(sheet::F_COMMA, true); }},
                                    {"Percent...", "", [this] { ssFormat(sheet::F_PERCENT, true); }},
                                    {"Exponential...", "", [this] { ssFormat(sheet::F_SCI, true); }},
                                    {"Time/Date", "", [this] { ssFormat(sheet::F_D4, false); }},
                                    {"Left", "", [this] { D()->sh.labelRange(D()->sv.range(), '\''); D()->dirty = true; }},
                                    {"Right", "", [this] { D()->sh.labelRange(D()->sv.range(), '"'); D()->dirty = true; }},
                                    {"Center", "", [this] { D()->sh.labelRange(D()->sv.range(), '^'); D()->dirty = true; }},
                                    {"Width...", "", [this] { widthDialog(); }}}});
            m.push_back({"Options", {{"Manual Calculation", "", [this] { Doc* d = D(); d->sh.autoCalc = !d->sh.autoCalc; say(d->sh.autoCalc ? U("Automatic calculation") : U("Manual calculation: F9 calculates")); }},
                                     {"Calculate Now", "F9", [this] { D()->sh.recalc(); }}}});
            m.push_back({"View", {{"Chart", "F10", [this] { showChart(); }},
                                  {"Chart Type...", "", [this] { chartTypeDialog(); }},
                                  {"Spreadsheet", "", [this] { D()->chart = false; }}}});
        } else if (k == K_DB) {
            m.push_back({"Edit", {{"Insert Record", "", [this] { dbInsertRecord(); }},
                                  {"Delete Record", "", [this] { dbDeleteRecord(); }},
                                  {"Clear Field", "Del", [this] { dbClearField(); }},
                                  {"Insert Field...", "", [this] { fieldDialog(); }},
                                  {"Delete Field", "", [this] { dbDeleteField(); }}}});
            m.push_back({"Select", {{"Go To...", "F5", [this] { gotoDialog(); }},
                                    {"Search...", "", [this] { findDialog(false); }},
                                    {"Sort...", "", [this] { sortDialog(); }}}});
            m.push_back({"View", {{"Form", "F9", [this] { D()->dv.list = false; }},
                                  {"List", "F9", [this] { D()->dv.list = true; }},
                                  {"Report", "", [this] { dbReport(); }}}});
            m.push_back({"Query", {{"Define...", "", [this] { queryDialog(); }},
                                   {"Apply Query", "", [this] { Doc* d = D(); refilter(*d); say(U8(std::to_string(d->dv.shown.size()) + " records match")); }},
                                   {"Show All Records", "", [this] { Doc* d = D(); for (auto& c : d->dv.crit) c.clear(); refilter(*d); }}}});
        } else if (k == K_COMM) {
            m.push_back({"Connect", {{"Dial...", "", [this] { dialDialog(); }},
                                     {"Hang Up", "", [this] { Session::get().hangup(); say(U("Disconnected")); }},
                                     {"Send Text File...", "", [this] { sendTextDialog(); }}}});
            m.push_back({"Options", {{"Local Echo", "", [this] { Session& s = Session::get(); s.localEcho = !s.localEcho; say(s.localEcho ? U("Local echo on") : U("Local echo off")); }}}});
        }
        MDef win{"Window", {}};
        for (int i = 0; i < (int)S.docs.size() && i < 9; ++i)
            win.items.push_back({std::to_string(i + 1) + " " + S.docs[i]->name, "", [this, i] { S.cur = i; }});
        win.items.push_back({"Next Window", "Ctrl+F6", [this] { nextWindow(); }});
        m.push_back(win);
        m.push_back({"Help", {{"Using Works", "F1", [this] { help = true; helpTop = 0; }}}});
        return m;
    }
    void nextWindow() {
        if (S.docs.size() > 1) S.cur = (S.cur + 1) % (int)S.docs.size();
    }
    int menuX(const std::vector<MDef>& m, int i) {
        int x = 1;
        for (int j = 0; j < i; ++j) x += (int)m[j].title.size() + 2;
        return x;
    }
    void drawMenuBar(Screen& s) {
        auto m = menuDefs();
        s.fill(0, 0, W, 1, U' ', cBar);
        for (int i = 0; i < (int)m.size(); ++i) {
            int x = menuX(m, i);
            bool on = i == menuOpen;
            s.text(x, 0, U8(" " + m[i].title + " "), on ? cBarSel : cBar);
            if (!on && (menuBarActive || true)) s.put(x + 1, 0, (char32_t)m[i].title[0], menuBarActive ? cBarHot : cBar);
        }
        if (menuOpen < 0 || menuOpen >= (int)m.size()) return;
        const MDef& md = m[menuOpen];
        int w = 0;
        for (auto& it : md.items) w = std::max(w, (int)(it.label.size() + it.key.size()) + 6);
        int x = std::min(menuX(m, menuOpen), W - w - 2), y = 1, h = (int)md.items.size() + 2;
        s.fill(x, y, w, h, U' ', cBar);
        s.box(x, y, w, h, cBar, false);
        s.shadow(x, y, w, h);
        for (int i = 0; i < (int)md.items.size(); ++i) {
            uint8_t at = i == menuSel ? cBarSel : cBar;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', at);
            s.text(x + 2, y + 1 + i, U8(md.items[i].label), at);
            s.put(x + 2, y + 1 + i, (char32_t)md.items[i].label[0], i == menuSel ? at : cBarHot);
            s.text(x + w - 2 - (int)md.items[i].key.size(), y + 1 + i, U8(md.items[i].key), at);
        }
    }
    bool menuKey(const Key& k) {
        if (menuOpen < 0 && !menuBarActive) return false;
        auto m = menuDefs();
        int n = (int)m.size();
        if (menuOpen < 0) {
            // the bar is active (Alt was pressed): a letter or Enter opens a menu
            if (k.vk == VK_ESCAPE) { eatChar = true; menuBarActive = false; return true; }
            if (k.vk == VK_LEFT || k.vk == VK_RIGHT) return true;
            if (k.vk >= 'A' && k.vk <= 'Z') {
                for (int i = 0; i < n; ++i)
                    if (m[i].title[0] == k.vk) {
                        menuOpen = i;
                        menuSel = 0;
                        eatChar = true;
                        return true;
                    }
            }
            if (k.vk == VK_RETURN || k.vk == VK_DOWN) {
                menuOpen = 0;
                menuSel = 0;
                eatChar = true;
                return true;
            }
            menuBarActive = false;
            return false;
        }
        int ni = (int)m[menuOpen].items.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; menuOpen = -1; menuBarActive = false; return true;
            case VK_LEFT: menuOpen = (menuOpen + n - 1) % n; menuSel = 0; return true;
            case VK_RIGHT: menuOpen = (menuOpen + 1) % n; menuSel = 0; return true;
            case VK_UP: menuSel = (menuSel + ni - 1) % ni; return true;
            case VK_DOWN: menuSel = (menuSel + 1) % ni; return true;
            case VK_RETURN: {
                eatChar = true;
                auto f = m[menuOpen].items[menuSel].act;
                menuOpen = -1;
                menuBarActive = false;
                if (f) f();
                return true;
            }
        }
        if ((k.vk >= 'A' && k.vk <= 'Z') || (k.vk >= '0' && k.vk <= '9')) {
            eatChar = true;
            for (int i = 0; i < ni; ++i)
                if (upc((char32_t)(unsigned char)m[menuOpen].items[i].label[0]) == (char32_t)k.vk) {
                    auto f = m[menuOpen].items[i].act;
                    menuOpen = -1;
                    menuBarActive = false;
                    if (f) f();
                    return true;
                }
        }
        return true;
    }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        adoptDocument();
        s.clear(cWork);
        s.curOn = false;
        Doc* d = D();
        if (help) drawHelp(s);
        else if (report) drawReport(s);
        else if (!d) {
            s.fill(0, 1, W, H - 2, U'░', AT(LIGHTGRAY, BLUE));
            const char* t = "Microsoft Works";
            s.text((W - 15) / 2, H / 2 - 4, t, AT(WHITE, BLUE));
        } else {
            switch (d->kind) {
                case K_WP: drawWP(s, *d); break;
                case K_SS: if (d->chart) drawChart(s, *d); else drawSS(s, *d); break;
                case K_DB: drawDB(s, *d); break;
                case K_COMM: drawComm(s, *d); break;
            }
        }
        drawStatus(s);
        drawMenuBar(s);
        if (dlg.open) drawDlg(s);
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 1, W, 1, U' ', cMsg);
            drawPrompt(s, 1, H - 1, AT(WHITE, BLACK), AT(YELLOW, BLACK), W - 2);
        }
    }

private:
    // the window frame: a double line with the file name, scroll bar on the right
    void frame(Screen& s, const std::string& title, int y0, int y1, int pos, int total) {
        s.fill(0, y0, W, 1, 0x2550, cFrame);
        std::string t = " " + title + " ";
        s.text((W - (int)t.size()) / 2, y0, U8(t), cTitle);
        s.text(W - 4, y0, U"[↕]", cFrame);
        for (int y = y0 + 1; y < y1; ++y) s.put(W - 1, y, 0x2591, cFrame);
        if (y1 - y0 > 3) {
            s.put(W - 1, y0 + 1, 0x2191, cFrame);
            s.put(W - 1, y1 - 1, 0x2193, cFrame);
            int span = y1 - y0 - 3;
            int th = y0 + 2 + (total > 0 ? (int)((long long)std::clamp(pos, 0, total) * std::max(0, span - 1) / std::max(1, total)) : 0);
            s.put(W - 1, std::min(th, y1 - 2), 0x2588, cFrame);
        }
    }
    void drawStatus(Screen& s) {
        Doc* d = D();
        int y = H - 2;
        s.fill(0, y, W, 1, U' ', cStatus);
        s.fill(0, H - 1, W, 1, U' ', cMsg);
        std::u32string m = msg.empty() ? U("Press ALT to choose commands, or F10 to use the menu.") : msg;
        if (!msg.empty() || !dlg.open) s.text(1, H - 1, m, msg.empty() ? cMsg : AT(YELLOW, BLACK), W - 2);
        if (!d) return;
        std::string left;
        if (d->kind == K_WP) {
            Editor& e = *d->ed;
            e.ensureLayout();
            int line = e.lay.lineOf(e.cur), pages = 1 + (int)e.lay.lines.size() / 54;
            left = "Pg " + std::to_string(1 + line / 54) + "/" + std::to_string(pages);
            if (d->pending) left += d->pending == 1 ? "   MOVE" : "   COPY";
            else if (e.selSticky) left += "   EXTEND";
        } else if (d->kind == K_SS) {
            left = sheet::cellName(d->sv.cc, d->sv.cr);
            if (d->pending) left += d->pending == 1 ? "   MOVE" : "   COPY";
            if (d->sh.needCalc) left += "   CALC";
        } else if (d->kind == K_DB) {
            int n = (int)d->dv.shown.size();
            left = std::to_string(std::min(d->dv.rec + 1, std::max(1, n))) + "/" + std::to_string(n) +
                   (d->dv.filtered ? "  QUERY" : "") + (d->dv.list ? "   LIST" : "   FORM");
        } else {
            Session& c = Session::get();
            left = c.online() ? "Connected " + c.connName + "  " + c.elapsed() : c.dialing() ? "Calling " + c.connName : "OFFLINE";
        }
        s.text(1, y, U8(left), cStatus, W / 2);
        std::string right = std::string(A.capsLock() ? "CAPS  " : "") + d->name;
        s.text(W - (int)right.size() - 1, y, U8(right), cStatus);
    }

    // ------------------------------------------------------------ word processor
    void drawWP(Screen& s, Doc& d) {
        Editor& e = *d.ed;
        setLayout(e, true, 65, 5, 54, true);
        // the ruler
        s.fill(0, 1, W, 1, U' ', cWork);
        std::u32string r = U"[";
        for (int c = 1; c < 65; ++c) r += c % 10 == 0 ? (char32_t)(U'0' + c / 10 % 10) : c % 5 == 0 ? U':' : U'.';
        r += U"]";
        s.text(0, 1, r, cDim);
        frame(s, d.name, 2, H - 2, e.top, (int)e.lay.lines.size());
        TextStyle st;
        st.text = AT(LIGHTGRAY, BLUE);
        st.bold = AT(WHITE, BLUE);
        st.under = AT(LIGHTCYAN, BLUE);
        st.ital = AT(LIGHTGREEN, BLUE);
        st.boldUnder = AT(YELLOW, BLUE);
        st.sel = cSel;
        st.softPage = U'»';
        st.softPage = 0;
        st.hardPage = U'»';
        st.pageAttr = cDim;
        bool cursor = !dlg.open && menuOpen < 0 && pr.type == Prompt::NONE;
        drawText(s, e, 1, 3, W - 2, H - 5, st, cursor);
        // bold shows bright: drawText's bold colour
    }
    void wpHold(int kind) {
        Doc& d = *D();
        Editor& e = *d.ed;
        if (!e.hasSel()) {
            error("Select the text first (F8 or Shift+arrows)");
            return;
        }
        Pos a, b;
        e.selRange(a, b);
        d.held = e.doc->text(a, b);
        if (kind == 1) e.deleteSel();
        else e.endSel();
        e.selSticky = false;
        d.pending = kind;
        say(U8(kind == 1 ? "Move to where? Select new location and press ENTER or ESC to cancel"
                         : "Copy to where? Select new location and press ENTER or ESC to cancel"));
    }
    void wpKey(const Key& k, Doc& d) {
        Editor& e = *d.ed;
        int rows = std::max(1, H - 5);
        bool sh = k.shift || e.selSticky;
        if (d.pending) {
            if (k.vk == VK_RETURN) {
                eatChar = true;
                e.insertText(d.held);
                d.pending = 0;
                msg.clear();
                return;
            }
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                if (d.pending == 1) e.insertText(d.held);   // the moved text goes back
                d.pending = 0;
                msg.clear();
                return;
            }
        }
        if (k.vk == FK(8)) {
            if (!e.selSticky) e.startSel(true);
            else {
                // F8 again: a word, then the sentence ... the word at the cursor
                Pos a, b;
                if (e.wordAt(a, b)) {
                    e.moveTo(a, false);
                    e.moveTo(b, true);
                }
            }
            return;
        }
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            e.selSticky = false;
            e.endSel();
            return;
        }
        if (k.vk == FK(3)) {
            wpHold(k.shift ? 2 : 1);
            return;
        }
        if (k.vk == FK(5)) {
            gotoDialog();
            return;
        }
        if (k.vk == FK(7)) {
            if (e.find.text.empty()) findDialog(false);
            else if (!e.findNext()) error("Search item not found");
            return;
        }
        if (k.ctrl) {
            eatChar = true;
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: e.docHome(sh); return;
                case VK_END: e.docEnd(sh); return;
                case VK_RETURN: e.hardPage(); return;
                case VK_SPACE: e.setAttr(A_FORMAT, false); return;
                case 'B': e.toggleAttr(A_BOLD); return;
                case 'U': e.toggleAttr(A_UNDER); return;
                case 'I': e.toggleAttr(A_ITALIC); return;
                case 'L': e.setAlign(AL_LEFT); return;
                case 'E': e.setAlign(AL_CENTER); return;
                case 'R': e.setAlign(AL_RIGHT); return;
                case 'J': e.setAlign(AL_JUSTIFY); return;
                case 'Z': e.undo(); return;
                case 'C': A.copy(e); return;
                case 'X': A.cut(e); return;
                case 'V': A.paste(e); return;
            }
            eatChar = false;
            return;
        }
        if (k.shift && k.vk == VK_DELETE) { A.cut(e); return; }
        if (k.shift && k.vk == VK_INSERT) { eatChar = true; A.paste(e); return; }
        switch (k.vk) {
            case VK_LEFT: e.left(sh); break;
            case VK_RIGHT: e.right(sh); break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_PRIOR: e.pageUp(rows, sh); break;
            case VK_NEXT: e.pageDown(rows, sh); break;
            case VK_RETURN: eatChar = true; e.selSticky = false; e.newline(); break;
            case VK_BACK: eatChar = true; e.selSticky = false; if (e.hasSel()) e.deleteSel(); else e.backspace(); break;
            case VK_DELETE: e.selSticky = false; if (e.hasSel()) e.deleteSel(); else e.del(); break;
            case VK_INSERT: e.overwrite = !e.overwrite; break;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); break;
        }
    }
    void wpChar(char32_t c, Doc& d) {
        if (c < 32) return;
        Editor& e = *d.ed;
        if (e.selSticky) {
            e.selSticky = false;
            if (e.hasSel()) e.deleteSel();
        }
        e.typeChar(c);
    }
    void indentDialog() {
        Editor& e = *D()->ed;
        const Para& p = e.doc->paras[e.cur.p];
        std::vector<Ctl> v = {label(2, 2, "Left indent:"), text(20, 2, 5, itou(p.indL), 10), label(2, 3, "Right indent:"),
                              text(20, 3, 5, itou(p.indR), 11), label(2, 5, "(characters; for the paragraph or selection)")};
        okCancel(v, 50, 9);
        openDlg("Indents", 50, 9, v, [this](Dlg& d, int) {
            Editor& e = *D()->ed;
            const Para& p = e.doc->paras[e.cur.p];
            int l = std::atoi(S8(d.text(10)).c_str()), r = std::atoi(S8(d.text(11)).c_str());
            e.indent(l - p.indL, r - p.indR);
            return true;
        });
    }
    void spellNext() {
        Pos a, b;
        std::u32string word;
        std::vector<std::u32string> sugg;
        Editor& e = *D()->ed;
        if (!nextMisspelling(e.cur, a, b, word, sugg)) {
            say(U("Spelling check finished"));
            return;
        }
        e.moveTo(a, false);
        e.moveTo(b, true);
        std::vector<std::string> items;
        for (auto& s : sugg) items.push_back(S8(s));
        std::vector<Ctl> v = {label(2, 2, "Misspelled word: " + S8(word)), label(2, 3, "Replace with:"), text(17, 3, 24, sugg.empty() ? word : sugg[0], 110),
                              list(3, 6, 24, 6, items, 10)};
        v.push_back(button(31, 6, "Change", 1));
        v.push_back(button(31, 8, "Ignore", 3));
        v.push_back(button(31, 10, "Cancel", 2));
        openDlg("Check Spelling", 46, 14, v, [this, a, b](Dlg& d, int id) {
            Editor& e = *D()->ed;
            if (id == 1) e.replaceWord(a, b, d.text(110));
            else e.moveTo(b, false);
            spellNext();
            return true;
        });
    }
    void thesaurus() {
        Pos a, b;
        std::u32string head;
        std::vector<std::u32string> words;
        if (!synonyms(a, b, head, words)) {
            error("No synonyms for the word at the cursor");
            return;
        }
        std::vector<std::string> items;
        for (auto& w : words) items.push_back(S8(w));
        std::vector<Ctl> v = {label(2, 2, "Synonyms for " + S8(head) + ":"), list(3, 4, 28, 8, items, 10)};
        okCancel(v, 40, 15, "Change");
        openDlg("Thesaurus", 40, 15, v, [this, a, b](Dlg& d, int) {
            Ctl* l = d.find(10);
            if (l && !l->items.empty()) D()->ed->replaceWord(a, b, U8(l->items[l->sel]));
            return true;
        });
    }

    // ------------------------------------------------------------ search / go to (all three)
    void findDialog(bool replace) {
        Doc* d = D();
        if (d->kind == K_SS) {
            error("Spreadsheets: use Go To (F5)");
            return;
        }
        std::vector<Ctl> v = {label(2, 2, "Search for:"), text(16, 2, 30, d->kind == K_WP ? d->ed->find.text : U"", 10)};
        int h = 8;
        if (replace) {
            v.push_back(label(2, 3, "Replace with:"));
            v.push_back(text(16, 3, 30, U"", 11));
            h = 9;
        }
        if (d->kind == K_WP) v.push_back(check(2, h - 4, "Match upper/lowercase", d->ed->find.matchCase, 12));
        v.push_back(button(8, h - 2, replace ? "Replace All" : "OK", 1));
        v.push_back(button(30, h - 2, "Cancel", 2));
        openDlg(replace ? "Replace" : "Search", 52, h, v, [this, replace](Dlg& g, int) {
            Doc* d = D();
            std::u32string t = g.text(10);
            if (t.empty()) return false;
            if (d->kind == K_DB) {
                dbSearch(S8(t));
                return true;
            }
            Editor& e = *d->ed;
            Ctl* mc = g.find(12);
            e.find.text = t;
            e.find.matchCase = mc && mc->on;
            e.find.wholeWord = false;
            e.find.backward = false;
            if (replace) {
                e.find.repl = g.text(11);
                int n = e.replaceAll();
                say(U8(std::to_string(n) + " replaced"));
            } else if (!e.findNext()) error("Search item not found");
            return true;
        });
    }
    void gotoDialog() {
        Doc* d = D();
        std::string what = d->kind == K_WP ? "Go to page:" : d->kind == K_SS ? "Go to cell:" : "Go to record:";
        std::vector<Ctl> v = {label(2, 2, what), text(17, 2, 12, U"", 10)};
        okCancel(v, 36, 6);
        openDlg("Go To", 36, 6, v, [this](Dlg& g, int) {
            Doc* d = D();
            std::string t = S8(g.text(10));
            if (d->kind == K_WP) {
                int pg = std::max(1, std::atoi(t.c_str()));
                Editor& e = *d->ed;
                e.ensureLayout();
                int li = std::min((pg - 1) * 54, (int)e.lay.lines.size() - 1);
                const VLine& vl = e.lay.lines[std::max(0, li)];
                e.moveTo(Pos{vl.p, 0}, false);
            } else if (d->kind == K_SS) {
                sheet::Range r;
                if (!d->sh.rangeOf(pdx::upper(t), r)) {
                    error("Not a cell reference");
                    return false;
                }
                d->sv.cc = r.c1;
                d->sv.cr = r.r1;
                d->sv.sel = false;
            } else {
                int n = std::atoi(t.c_str());
                if (n < 1 || n > (int)d->dv.shown.size()) {
                    error("No such record");
                    return false;
                }
                d->dv.rec = n - 1;
            }
            return true;
        });
    }

    // ------------------------------------------------------------ spreadsheet
    int ssRows() const { return std::max(1, H - 7); }
    std::u32string cellShown(Doc& d, int c, int r) {
        std::string t = d.sh.contents(c, r);
        const sheet::Cell* cl = d.sh.get(c, r);
        if (cl && cl->kind == sheet::C_FORMULA) t = pmsheet::toWorks(t);
        else if (cl && cl->kind == sheet::C_LABEL && !t.empty() && t[0] == '\'') t = t.substr(1);
        return U8(t);
    }
    void drawSS(Screen& s, Doc& d) {
        sheet::Sheet& sh = d.sh;
        SView& v = d.sv;
        int y0 = 3, rowW = 4, rows = ssRows();
        if (v.cr < v.top) v.top = v.cr;
        if (v.cr >= v.top + rows) v.top = v.cr - rows + 1;
        if (v.cc < v.left) v.left = v.cc;
        for (;;) {
            int cx = rowW, last = v.left - 1;
            for (int c = v.left; c < sheet::MAXCOL; ++c) {
                int cw = sh.colWidth(c);
                if (cw <= 0) continue;
                if (cx + cw > W - 1) break;
                cx += cw;
                last = c;
            }
            if (v.cc <= last || v.left >= v.cc) break;
            ++v.left;
        }
        // the formula bar
        s.fill(0, 1, W, 1, U' ', cWork);
        if (v.editing) {
            s.text(1, 1, v.buf, AT(WHITE, BLUE), W - 2);
            if (!dlg.open && menuOpen < 0) {
                s.curX = 1 + v.caret;
                s.curY = 1;
                s.curOn = true;
                s.curBlock = false;
            }
        } else s.text(1, 1, cellShown(d, v.cc, v.cr), AT(WHITE, BLUE), W - 2);
        frame(s, d.name, 2, H - 2, v.top, std::max(1, sh.extent().r2 + 1));
        std::vector<std::pair<int, int>> cols;
        int cx = rowW;
        for (int c = v.left; c < sheet::MAXCOL && cx < W - 1; ++c) {
            int cw = sh.colWidth(c);
            if (cw <= 0) continue;
            cols.push_back({c, cx});
            cx += cw;
        }
        s.fill(0, y0, W - 1, 1, U' ', cHead);
        for (auto& cp : cols) {
            std::string l = sheet::colName(cp.first);
            s.text(cp.second + (sh.colWidth(cp.first) - (int)l.size()) / 2, y0, l.c_str(), cHead);
        }
        sheet::Range mr = v.range();
        for (int i = 0; i < rows; ++i) {
            int r = v.top + i, y = y0 + 1 + i;
            s.fill(0, y, rowW, 1, U' ', cHead);
            s.text(0, y, padL(std::to_string(r + 1), 3).c_str(), cHead);
            if (!cols.empty()) s.text(cols.front().second, y, U8(sh.rowText(r, cols.front().first, cols.back().first)), cWork, W - 1 - cols.front().second);
            for (auto& cp : cols) {
                bool cur = cp.first == v.cc && r == v.cr;
                bool in = v.sel && mr.contains(cp.first, r);
                if (!cur && !in) continue;
                int cw = std::min(sh.colWidth(cp.first), W - 1 - cp.second);
                for (int k = 0; k < cw; ++k) s.attr(cp.second + k, y, cur ? AT(BLUE, LIGHTGRAY) : cCell);
            }
        }
    }
    bool ssCommit(Doc& d) {
        SView& v = d.sv;
        if (!v.editing) return true;
        std::string t = S8(v.buf), err;
        std::string entry = pmsheet::fromWorks(t);
        // a typed word is a label, as Works takes it
        if (!t.empty() && t[0] != '=' && t[0] != '"' && t[0] != '\'' && t[0] != '^') {
            bool num = true;
            std::string tt = t;
            char* end = nullptr;
            std::strtod(tt.c_str(), &end);
            num = end && *end == 0;
            if (!num && !(t[0] == '+' || t[0] == '-' || t[0] == '(' || t[0] == '@')) entry = "'" + t;
        }
        if (t.empty()) {
            d.sh.erase(v.cc, v.cr);
            d.sh.changed();
        } else if (!d.sh.enter(v.cc, v.cr, entry, err)) {
            errS("Error: " + err);
            return false;
        } else d.sh.changed();
        v.editing = false;
        d.dirty = true;
        return true;
    }
    void ssMove(Doc& d, int dc, int dr, bool extend) {
        SView& v = d.sv;
        if (extend && !v.sel) {
            v.sel = true;
            v.ac = v.cc;
            v.ar = v.cr;
        }
        if (!extend) v.sel = false;
        v.cc = std::clamp(v.cc + dc, 0, sheet::MAXCOL - 1);
        v.cr = std::clamp(v.cr + dr, 0, sheet::MAXROW - 1);
    }
    void ssHold(int kind) {
        Doc& d = *D();
        d.pending = kind;
        holdRange = d.sv.range();
        d.sv.sel = false;
        say(U8(kind == 1 ? "Select new location and press ENTER or ESC to cancel" : "Select new location and press ENTER or ESC to cancel"));
    }
    sheet::Range holdRange;
    void ssClear() {
        Doc& d = *D();
        d.sh.eraseRange(d.sv.range());
        d.sh.changed();
        d.dirty = true;
    }
    void ssInsDel(bool ins, bool row) {
        Doc& d = *D();
        sheet::Range r = d.sv.range();
        if (row) {
            if (ins) d.sh.insertRows(r.r1, r.rows());
            else d.sh.deleteRows(r.r1, r.rows());
        } else {
            if (ins) d.sh.insertCols(r.c1, r.cols());
            else d.sh.deleteCols(r.c1, r.cols());
        }
        d.sh.changed();
        d.dirty = true;
    }
    void ssFill(bool right) {
        Doc& d = *D();
        sheet::Range r = d.sv.range();
        if (right && r.cols() > 1) d.sh.copyTo(sheet::Range(r.c1, r.r1, r.c1, r.r2), sheet::Range(r.c1 + 1, r.r1, r.c2, r.r2));
        else if (!right && r.rows() > 1) d.sh.copyTo(sheet::Range(r.c1, r.r1, r.c2, r.r1), sheet::Range(r.c1, r.r1 + 1, r.c2, r.r2));
        else {
            error("Select the cells to fill first");
            return;
        }
        d.sh.changed();
        d.dirty = true;
    }
    void ssFormat(uint8_t f, bool decimals) {
        if (!decimals) {
            D()->sh.formatRange(D()->sv.range(), f);
            D()->dirty = true;
            return;
        }
        std::vector<Ctl> v = {label(2, 2, "Number of decimals:"), text(24, 2, 3, U"2", 10)};
        okCancel(v, 36, 6);
        openDlg("Format", 36, 6, v, [this, f](Dlg& g, int) {
            int n = std::clamp(std::atoi(S8(g.text(10)).c_str()), 0, 15);
            D()->sh.formatRange(D()->sv.range(), (uint8_t)(f | n));
            D()->dirty = true;
            return true;
        });
    }
    void widthDialog() {
        Doc& d = *D();
        std::vector<Ctl> v = {label(2, 2, "Width:"), text(12, 2, 4, itou(d.sh.colWidth(d.sv.cc)), 10)};
        okCancel(v, 34, 6);
        openDlg("Column Width", 34, 6, v, [this](Dlg& g, int) {
            Doc& d = *D();
            int w = std::atoi(S8(g.text(10)).c_str());
            if (w < 1 || w > 79) {
                error("Width must be 1 to 79");
                return false;
            }
            sheet::Range r = d.sv.range();
            for (int c = r.c1; c <= r.c2; ++c) d.sh.setWidth(c, w);
            d.dirty = true;
            return true;
        });
    }
    void sortDialog() {
        Doc& d = *D();
        if (d.kind == K_DB) {
            std::vector<std::string> names;
            for (auto& f : d.tb.fields) names.push_back(f.name);
            std::vector<Ctl> v = {label(2, 2, "Sort by field:"), list(3, 4, 24, 6, names, 10, d.dv.fld),
                                  radio(31, 4, {"Ascend", "Descend"}, 11)};
            okCancel(v, 46, 14);
            openDlg("Sort", 46, 14, v, [this](Dlg& g, int) {
                Doc& d = *D();
                int f = g.find(10)->sel;
                bool desc = g.find(11)->sel == 1;
                std::stable_sort(d.tb.rows.begin(), d.tb.rows.end(), [f, desc](const std::vector<pdx::V>& a, const std::vector<pdx::V>& b) {
                    int c = pdx::compare(a[f], b[f]);
                    return desc ? c > 0 : c < 0;
                });
                d.dirty = true;
                refilter(d);
                return true;
            });
            return;
        }
        sheet::Range r = d.sv.range();
        if (!d.sv.sel) r = d.sh.extent();
        std::vector<Ctl> v = {label(2, 2, "Sort rows " + sheet::rangeName(r)), label(2, 4, "1st column:"),
                              text(16, 4, 4, U8(sheet::colName(d.sv.cc)), 10), radio(24, 4, {"Ascend", "Descend"}, 11)};
        okCancel(v, 44, 9);
        openDlg("Sort Rows", 44, 9, v, [this, r](Dlg& g, int) {
            Doc& d = *D();
            sheet::Range c;
            std::string col = pdx::upper(S8(g.text(10)));
            if (!d.sh.rangeOf(col + "1", c)) {
                error("Type a column letter");
                return false;
            }
            d.sh.sort(r, c.c1, g.find(11)->sel == 0, -1, true);
            d.sh.changed();
            d.dirty = true;
            return true;
        });
    }
    void showChart() {
        Doc& d = *D();
        if (d.sv.sel) {
            if (!pmsheet::autoGraph(d.sh, d.sv.range())) {
                error("Select the chart's data first (labels in the first row and column)");
                return;
            }
            d.sh.graph.type = sheet::G_BAR;
        }
        std::vector<std::vector<double>> ser;
        std::vector<std::u32string> xl, lg;
        std::vector<int> which;
        if (!pmsheet::graphData(d.sh, ser, xl, lg, which)) {
            error("Select the chart's data first (labels in the first row and column)");
            return;
        }
        d.chart = true;
    }
    void chartTypeDialog() {
        Doc& d = *D();
        std::vector<Ctl> v = {radio(4, 2, {"Bar", "Stacked Bar", "Line"}, 10, d.chartType)};
        okCancel(v, 34, 8);
        openDlg("Chart Type", 34, 8, v, [this](Dlg& g, int) {
            D()->chartType = g.find(10)->sel;
            showChart();
            return true;
        });
    }
    void drawChart(Screen& s, Doc& d) {
        std::vector<std::vector<double>> ser;
        std::vector<std::u32string> xl, lg;
        std::vector<int> which;
        pmsheet::graphData(d.sh, ser, xl, lg, which);
        s.fill(0, 1, W, H - 3, U' ', AT(WHITE, BLACK));
        std::string title = d.sh.graph.title1.empty() ? "Chart of " + d.name : d.sh.graph.title1;
        s.text((W - (int)title.size()) / 2, 2, U8(title), AT(WHITE, BLACK));
        if (ser.empty()) return;
        size_t n = 0;
        for (auto& v : ser) n = std::max(n, v.size());
        bool stacked = d.chartType == 1;
        double mx = 0, mn = 0;
        for (size_t i = 0; i < n; ++i) {
            double sum = 0;
            for (auto& v : ser) {
                double x = i < v.size() ? v[i] : 0;
                if (stacked) sum += std::max(0.0, x);
                else mx = std::max(mx, x), mn = std::min(mn, x);
            }
            if (stacked) mx = std::max(mx, sum);
        }
        if (mx <= 0) mx = 1;
        {
            double step = std::pow(10.0, std::floor(std::log10(mx / 4)));
            for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
                if (m * step * 4 >= mx * 1.02) {
                    mx = m * step * 4;
                    break;
                }
        }
        int left = 10, top = 4, bottom = H - 6, right = W - 16;
        int ph = bottom - top;
        static const uint8_t colors[] = {LIGHTCYAN, LIGHTMAGENTA, YELLOW, LIGHTGREEN, LIGHTRED, WHITE};
        // the axis and its scale
        for (int y = top; y <= bottom; ++y) s.put(left - 1, y, 0x2502, AT(LIGHTGRAY, BLACK));
        s.fill(left - 1, bottom + 1, right - left + 2, 1, 0x2500, AT(LIGHTGRAY, BLACK));
        s.put(left - 1, bottom + 1, 0x2514, AT(LIGHTGRAY, BLACK));
        for (int t = 0; t <= 4; ++t) {
            double val = mx * t / 4;
            int y = bottom - (int)std::lround(ph * t / 4.0);
            char b[32];
            std::snprintf(b, sizeof b, "%8.0f", val);
            s.text(0, y, b, AT(LIGHTGRAY, BLACK));
        }
        int groupW = std::max(1, (right - left) / (int)std::max<size_t>(1, n));
        int barW = d.chartType == 0 ? std::max(1, (groupW - 1) / (int)ser.size()) : std::max(1, groupW - 2);
        for (size_t i = 0; i < n; ++i) {
            int gx = left + (int)i * groupW;
            double base = 0;
            for (size_t k = 0; k < ser.size(); ++k) {
                double val = i < ser[k].size() ? ser[k][i] : 0;
                uint8_t at = AT(colors[k % 6], BLACK);
                if (d.chartType == 2) {
                    int y = bottom - (int)std::lround(ph * std::max(0.0, val) / mx);
                    s.put(gx + groupW / 2, y, U'■', at);
                    if (i + 1 < n) {
                        double nv = i + 1 < ser[k].size() ? ser[k][i + 1] : 0;
                        int y2 = bottom - (int)std::lround(ph * std::max(0.0, nv) / mx);
                        for (int x = 1; x < groupW; ++x) {
                            int yy = y + (y2 - y) * x / groupW;
                            if (s.at(gx + groupW / 2 + x, yy) && s.at(gx + groupW / 2 + x, yy)->ch == U' ') s.put(gx + groupW / 2 + x, yy, U'·', at);
                        }
                    }
                    continue;
                }
                int h = (int)std::lround(ph * std::max(0.0, val) / mx);
                int b0 = stacked ? (int)std::lround(ph * base / mx) : 0;
                int x = stacked ? gx + 1 : gx + (int)k * barW;
                for (int yy = 0; yy < h; ++yy)
                    for (int xx = 0; xx < barW; ++xx) s.put(x + xx, bottom - b0 - yy, 0x2588, at);
                base += std::max(0.0, val);
            }
            if (i < xl.size()) s.text(gx, bottom + 2, xl[i], AT(WHITE, BLACK), groupW);
        }
        for (size_t k = 0; k < ser.size(); ++k) {
            s.put(right + 3, top + 1 + (int)k, 0x2588, AT(colors[k % 6], BLACK));
            s.text(right + 5, top + 1 + (int)k, k < lg.size() && !lg[k].empty() ? lg[k] : U8("Series " + std::to_string(k + 1)),
                   AT(LIGHTGRAY, BLACK), W - right - 6);
        }
        s.text(1, H - 3, "Esc returns to the spreadsheet", AT(DARKGRAY, BLACK));
    }
    void ssKey(const Key& k, Doc& d) {
        SView& v = d.sv;
        if (d.chart) {
            if (k.vk == VK_ESCAPE || k.vk == FK(10)) {
                eatChar = true;
                d.chart = false;
            }
            return;
        }
        if (d.pending) {
            if (k.vk == VK_RETURN) {
                eatChar = true;
                if (d.pending == 1) d.sh.move(holdRange, v.cc, v.cr);
                else d.sh.copy(holdRange, v.cc, v.cr);
                d.sh.changed();
                d.dirty = true;
                d.pending = 0;
                msg.clear();
                return;
            }
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                d.pending = 0;
                msg.clear();
                return;
            }
        }
        if (v.editing) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; v.editing = false; return;
                case VK_RETURN: eatChar = true; ssCommit(d); return;
                case VK_LEFT:
                case VK_RIGHT:
                    if (v.f2) {
                        if (k.vk == VK_LEFT && v.caret > 0) --v.caret;
                        if (k.vk == VK_RIGHT && v.caret < (int)v.buf.size()) ++v.caret;
                        return;
                    }
                    [[fallthrough]];
                case VK_UP:
                case VK_DOWN:
                case VK_TAB: {
                    int dc = k.vk == VK_TAB ? (k.shift ? -1 : 1) : k.vk == VK_LEFT ? -1 : k.vk == VK_RIGHT ? 1 : 0;
                    int dr = k.vk == VK_UP ? -1 : k.vk == VK_DOWN ? 1 : 0;
                    if (ssCommit(d)) ssMove(d, dc, dr, false);
                    eatChar = true;
                    return;
                }
                case VK_HOME: v.caret = 0; return;
                case VK_END: v.caret = (int)v.buf.size(); return;
                case VK_BACK: eatChar = true; if (v.caret > 0) v.buf.erase(--v.caret, 1); return;
                case VK_DELETE: if (v.caret < (int)v.buf.size()) v.buf.erase(v.caret, 1); return;
            }
            return;
        }
        bool ext = k.shift || v.f8;
        switch (k.vk) {
            case VK_LEFT: ssMove(d, -1, 0, ext); return;
            case VK_RIGHT: ssMove(d, 1, 0, ext); return;
            case VK_UP: ssMove(d, 0, -1, ext); return;
            case VK_DOWN: ssMove(d, 0, 1, ext); return;
            case VK_TAB: eatChar = true; ssMove(d, k.shift ? -1 : 1, 0, false); return;
            case VK_PRIOR: ssMove(d, 0, -ssRows(), ext); return;
            case VK_NEXT: ssMove(d, 0, ssRows(), ext); return;
            case VK_HOME:
                if (k.ctrl) { v.cc = 0; v.cr = 0; }
                else v.cc = 0;
                if (!ext) v.sel = false;
                return;
            case VK_END: {
                sheet::Range e = d.sh.extent();
                if (k.ctrl) v.cr = e.r2;
                v.cc = e.c2;
                if (!ext) v.sel = false;
                return;
            }
            case VK_ESCAPE: eatChar = true; v.sel = false; v.f8 = false; return;
            case VK_DELETE: ssClear(); return;
            case VK_RETURN: eatChar = true; return;
            case FK(2):
                v.editing = true;
                v.f2 = true;
                v.buf = cellShown(d, v.cc, v.cr);
                v.caret = (int)v.buf.size();
                return;
            case FK(3): ssHold(k.shift ? 2 : 1); return;
            case FK(5): gotoDialog(); return;
            case FK(8):
                v.f8 = !v.f8;
                if (v.f8 && !v.sel) {
                    v.sel = true;
                    v.ac = v.cc;
                    v.ar = v.cr;
                }
                return;
            case FK(9): d.sh.recalc(); d.sh.needCalc = false; return;
            case FK(10): showChart(); return;
        }
    }
    void ssChar(char32_t c, Doc& d) {
        if (c < 32 || d.chart) return;
        SView& v = d.sv;
        if (!v.editing) {
            v.editing = true;
            v.f2 = false;
            v.buf.clear();
            v.caret = 0;
            v.sel = false;
            v.f8 = false;
        }
        v.buf.insert(v.buf.begin() + v.caret, c);
        ++v.caret;
    }

    // ------------------------------------------------------------ database
    bool matches(const pdx::V& v, const pdx::Field& f, const std::string& crit0) {
        std::string crit = pdx::trim(crit0);
        if (crit.empty()) return true;
        std::string op;
        for (const char* o : {"<>", "<=", ">=", "<", ">", "="})
            if (crit.compare(0, std::strlen(o), o) == 0) {
                op = o;
                crit = pdx::trim(crit.substr(op.size()));
                break;
            }
        if (op.empty()) {
            // text: * and ? wildcards, any case; numbers and dates exactly
            if (f.kind() != 'A') op = "=";
            else {
                std::string a = pdx::upper(pdx::show(v, f)), p = pdx::upper(crit);
                a = pdx::trim(a);
                if (p.find_first_of("*?") == std::string::npos) return a == p;
                std::function<bool(size_t, size_t)> m = [&](size_t i, size_t j) -> bool {
                    if (j == p.size()) return i == a.size();
                    if (p[j] == '*') return m(i, j + 1) || (i < a.size() && m(i + 1, j));
                    if (i < a.size() && (p[j] == '?' || p[j] == a[i])) return m(i + 1, j + 1);
                    return false;
                };
                return m(0, 0);
            }
        }
        pdx::V want;
        std::string err;
        if (!pdx::parse(crit, f, want, err)) return false;
        int c = pdx::compare(v, want);
        if (op == "=") return c == 0;
        if (op == "<>") return c != 0;
        if (op == "<") return c < 0;
        if (op == ">") return c > 0;
        if (op == "<=") return c <= 0;
        return c >= 0;
    }
    void refilter(Doc& d) {
        DView& v = d.dv;
        v.crit.resize(d.tb.fields.size());
        v.shown.clear();
        v.filtered = false;
        for (auto& c : v.crit)
            if (!pdx::trim(c).empty()) v.filtered = true;
        for (int i = 0; i < (int)d.tb.rows.size(); ++i) {
            bool ok = true;
            for (int f = 0; f < (int)d.tb.fields.size() && ok; ++f) ok = matches(d.tb.rows[i][f], d.tb.fields[f], v.crit[f]);
            if (ok) v.shown.push_back(i);
        }
        v.rec = std::clamp(v.rec, 0, std::max(0, (int)v.shown.size() - 1));
    }
    int rowOf(Doc& d) {
        if (d.dv.shown.empty()) return -1;
        return d.dv.shown[std::clamp(d.dv.rec, 0, (int)d.dv.shown.size() - 1)];
    }
    void drawDB(Screen& s, Doc& d) {
        DView& v = d.dv;
        // the entry line
        s.fill(0, 1, W, 1, U' ', cWork);
        int row = rowOf(d);
        if (v.editing) {
            s.text(1, 1, v.buf, AT(WHITE, BLUE), W - 2);
            if (!dlg.open && menuOpen < 0) {
                s.curX = 1 + v.caret;
                s.curY = 1;
                s.curOn = true;
                s.curBlock = false;
            }
        } else if (row >= 0 && v.fld < (int)d.tb.fields.size())
            s.text(1, 1, U8(pdx::editText(d.tb.rows[row][v.fld], d.tb.fields[v.fld])), AT(WHITE, BLUE), W - 2);
        frame(s, d.name, 2, H - 2, v.rec, (int)v.shown.size());
        if (v.list) {
            // List view: a record per row
            int y0 = 3, rows = H - 6;
            if (v.rec < v.top) v.top = v.rec;
            if (v.rec >= v.top + rows) v.top = v.rec - rows + 1;
            if (v.fld < v.left) v.left = v.fld;
            int x = 5;
            std::vector<std::pair<int, int>> cols;
            for (int f = v.left; f < (int)d.tb.fields.size(); ++f) {
                int w = std::min(30, d.tb.fields[f].width()) + 1;
                if (x + w > W - 1 && !cols.empty()) {
                    if (f <= v.fld) {
                        ++v.left;
                        return;   // scroll right; drawn next time
                    }
                    break;
                }
                cols.push_back({f, x});
                x += w;
            }
            s.fill(0, y0, W - 1, 1, U' ', cHead);
            for (auto& c : cols) s.text(c.second, y0, U8(d.tb.fields[c.first].name), cHead, std::min(30, d.tb.fields[c.first].width()));
            for (int i = 0; i < rows; ++i) {
                int ri = v.top + i, y = y0 + 1 + i;
                s.fill(0, y, 4, 1, U' ', cHead);
                if (ri >= (int)v.shown.size()) continue;
                s.text(0, y, padL(std::to_string(ri + 1), 3).c_str(), cHead);
                int tr = v.shown[ri];
                for (auto& c : cols) {
                    int w = std::min(30, d.tb.fields[c.first].width());
                    bool on = ri == v.rec && c.first == v.fld;
                    std::string t = pdx::show(d.tb.rows[tr][c.first], d.tb.fields[c.first]);
                    if (on) s.fill(c.second, y, w, 1, U' ', AT(BLUE, LIGHTGRAY));
                    s.text(c.second, y, U8(t), on ? AT(BLUE, LIGHTGRAY) : cWork, w);
                }
            }
        } else {
            // Form view: "Field: value" lines
            if (row < 0) {
                s.text(4, 5, "No records match the query. Query, Show All Records brings them back.", cDim);
                return;
            }
            int lw = 0;
            for (auto& f : d.tb.fields) lw = std::max(lw, (int)f.name.size());
            for (int f = 0; f < (int)d.tb.fields.size() && 4 + f * 2 < H - 3; ++f) {
                int y = 4 + f * 2;
                const pdx::Field& fd = d.tb.fields[f];
                s.text(4, y, U8(fd.name + ":"), cWork);
                int w = std::min(W - lw - 10, std::max(8, fd.kind() == 'A' ? fd.alen() : 12));
                bool on = f == v.fld;
                std::string t = pdx::show(d.tb.rows[row][f], fd);
                s.fill(6 + lw, y, w, 1, U'_', on ? AT(BLUE, LIGHTGRAY) : cDim);
                s.text(6 + lw, y, U8(pdx::trim(t)), on ? AT(BLUE, LIGHTGRAY) : AT(WHITE, BLUE), w);
            }
        }
    }
    void dbCommit(Doc& d) {
        DView& v = d.dv;
        if (!v.editing) return;
        int row = rowOf(d);
        if (row < 0) {
            d.tb.rows.push_back(d.tb.blankRow());
            refilter(d);
            v.rec = (int)v.shown.size() - 1;
            row = rowOf(d);
        }
        pdx::V val;
        std::string err;
        if (!pdx::parse(S8(v.buf), d.tb.fields[v.fld], val, err)) {
            errS(err);
            return;
        }
        d.tb.rows[row][v.fld] = val;
        v.editing = false;
        d.dirty = true;
        // typing into the last record keeps a blank one after it (List view's next row)
        bool lastBlank = true;
        for (auto& x : d.tb.rows.back()) lastBlank = lastBlank && x.blank();
        if (!lastBlank && !v.filtered) {
            d.tb.rows.push_back(d.tb.blankRow());
            refilter(d);
        }
    }
    void dbInsertRecord() {
        Doc& d = *D();
        int row = rowOf(d);
        d.tb.rows.insert(d.tb.rows.begin() + (row < 0 ? d.tb.rows.size() : row), d.tb.blankRow());
        d.dirty = true;
        refilter(d);
    }
    void dbDeleteRecord() {
        Doc& d = *D();
        int row = rowOf(d);
        if (row < 0) return;
        d.tb.rows.erase(d.tb.rows.begin() + row);
        if (d.tb.rows.empty()) d.tb.rows.push_back(d.tb.blankRow());
        d.dirty = true;
        refilter(d);
    }
    void dbClearField() {
        Doc& d = *D();
        int row = rowOf(d);
        if (row < 0) return;
        d.tb.rows[row][d.dv.fld] = pdx::V();
        d.dirty = true;
    }
    void fieldDialog() {
        std::vector<Ctl> v = {label(2, 2, "Field name:"), text(16, 2, 24, U"", 10), label(2, 4, "Type:"),
                              radio(16, 4, {"Text", "Number", "Dollars", "Date"}, 11), label(2, 9, "Width:"), text(16, 9, 4, U"20", 12)};
        okCancel(v, 46, 13);
        openDlg("Insert Field", 46, 13, v, [this](Dlg& g, int) {
            Doc& d = *D();
            std::string n = pdx::trim(S8(g.text(10)));
            if (n.empty() || d.tb.field(n) >= 0) {
                error(n.empty() ? "Type a field name" : "There is already a field with that name");
                return false;
            }
            int t = g.find(11)->sel;
            int w = std::clamp(std::atoi(S8(g.text(12)).c_str()), 1, 255);
            std::string type = t == 0 ? "A" + std::to_string(w) : t == 1 ? "N" : t == 2 ? "$" : "D";
            int at = std::min(d.dv.fld + 1, (int)d.tb.fields.size());
            d.tb.fields.insert(d.tb.fields.begin() + at, {n, type});
            for (auto& r : d.tb.rows) r.insert(r.begin() + at, pdx::V());
            d.dv.crit.insert(d.dv.crit.begin() + at, "");
            d.dv.fld = at;
            d.dirty = true;
            return true;
        });
    }
    void dbDeleteField() {
        Doc& d = *D();
        if (d.tb.fields.size() <= 1) {
            error("A database needs a field");
            return;
        }
        askYN(U8("Delete field " + d.tb.fields[d.dv.fld].name + " and its data? (Y/N) "), [this](bool y) {
            if (!y) return;
            Doc& d = *D();
            int f = d.dv.fld;
            d.tb.fields.erase(d.tb.fields.begin() + f);
            for (auto& r : d.tb.rows) r.erase(r.begin() + f);
            d.dv.crit.erase(d.dv.crit.begin() + f);
            d.dv.fld = std::min(f, (int)d.tb.fields.size() - 1);
            d.dirty = true;
            refilter(d);
        });
    }
    void queryDialog() {
        Doc& d = *D();
        std::vector<Ctl> v;
        int n = (int)d.tb.fields.size(), lw = 0;
        for (auto& f : d.tb.fields) lw = std::max(lw, (int)f.name.size());
        int shown = std::min(n, std::max(1, H - 10));
        for (int i = 0; i < shown; ++i) {
            v.push_back(label(2, 2 + i, d.tb.fields[i].name + ":"));
            v.push_back(text(4 + lw, 2 + i, 24, U8(d.dv.crit[i]), 10 + i));
        }
        v.push_back(label(2, 3 + shown, "Smith   >100   <>CA   A*   <=12/31/89"));
        okCancel(v, std::max(48, lw + 34), shown + 7);
        openDlg("Query", std::max(48, lw + 34), shown + 7, v, [this, shown](Dlg& g, int) {
            Doc& d = *D();
            for (int i = 0; i < shown; ++i) d.dv.crit[i] = S8(g.text(10 + i));
            refilter(d);
            say(U8(std::to_string(d.dv.shown.size()) + " records match"));
            return true;
        });
    }
    void dbSearch(const std::string& t) {
        Doc& d = *D();
        std::string u = pdx::upper(t);
        int n = (int)d.dv.shown.size();
        for (int k = 1; k <= n; ++k) {
            int i = (d.dv.rec + k) % n;
            for (int f = 0; f < (int)d.tb.fields.size(); ++f)
                if (pdx::upper(pdx::show(d.tb.rows[d.dv.shown[i]][f], d.tb.fields[f])).find(u) != std::string::npos) {
                    d.dv.rec = i;
                    d.dv.fld = f;
                    return;
                }
        }
        error("Search item not found");
    }
    void dbReport() {
        Doc& d = *D();
        std::vector<std::string> L;
        std::string title = d.name + " - Report";
        L.push_back(std::string(std::max(0, (76 - (int)title.size()) / 2), ' ') + title);
        L.push_back("");
        std::string head, rule;
        std::vector<int> w;
        for (auto& f : d.tb.fields) {
            int fw = std::min(20, f.width());
            w.push_back(fw);
            head += padR(f.name, fw) + " ";
            rule += std::string(fw, '-') + " ";
        }
        L.push_back(head);
        L.push_back(rule);
        std::vector<double> sum(d.tb.fields.size(), 0);
        int count = 0;
        for (int ri : d.dv.shown) {
            bool blank = true;
            for (auto& x : d.tb.rows[ri]) blank = blank && x.blank();
            if (blank) continue;
            ++count;
            std::string line;
            for (int f = 0; f < (int)d.tb.fields.size(); ++f) {
                const pdx::V& x = d.tb.rows[ri][f];
                std::string t = pdx::trim(pdx::show(x, d.tb.fields[f]));
                line += (d.tb.fields[f].kind() == 'N' ? padL(t, w[f]) : padR(t, w[f])) + " ";
                if (x.t == 'N') sum[f] += x.n;
            }
            L.push_back(line);
        }
        L.push_back(rule);
        std::string tot;
        for (int f = 0; f < (int)d.tb.fields.size(); ++f) {
            std::string t;
            if (d.tb.fields[f].kind() == 'N') {
                pdx::V v = pdx::V::N(sum[f]);
                t = pdx::trim(pdx::show(v, d.tb.fields[f]));
            }
            tot += (d.tb.fields[f].kind() == 'N' && f ? padL(t, w[f]) : padR(t, w[f])) + " ";
        }
        L.push_back(tot);
        L.push_back("");
        L.push_back("Records: " + std::to_string(count));
        reportLines = L;
        reportLeft = 0;
        report = true;
        reportTop = 0;
    }
    void drawReport(Screen& s) {
        s.fill(0, 1, W, H - 3, U' ', AT(BLACK, LIGHTGRAY));
        for (int i = 0; i + 2 < H - 3 && reportTop + i < (int)reportLines.size(); ++i)
        {
            const std::string& l = reportLines[reportTop + i];
            s.text(1, 2 + i, U8(reportLeft < (int)l.size() ? l.substr(reportLeft) : ""), AT(BLACK, LIGHTGRAY), W - 2);
        }
        s.text(1, H - 3, "Esc returns   arrows, PgUp/PgDn scroll   Ctrl+P prints", AT(DARKGRAY, LIGHTGRAY));
    }
    void dbKey(const Key& k, Doc& d) {
        DView& v = d.dv;
        int nf = (int)d.tb.fields.size();
        if (v.editing) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; v.editing = false; return;
                case VK_RETURN:
                case VK_TAB:
                    eatChar = true;
                    dbCommit(d);
                    if (!v.editing) {
                        if (k.vk == VK_TAB) v.fld = (v.fld + (k.shift ? nf - 1 : 1)) % nf;
                        else if (!v.list) v.fld = std::min(nf - 1, v.fld + 1);
                    }
                    return;
                case VK_UP:
                case VK_DOWN:
                    dbCommit(d);
                    if (!v.editing) {
                        if (v.list) v.rec = std::clamp(v.rec + (k.vk == VK_UP ? -1 : 1), 0, std::max(0, (int)v.shown.size() - 1));
                        else v.fld = std::clamp(v.fld + (k.vk == VK_UP ? -1 : 1), 0, nf - 1);
                    }
                    return;
                case VK_LEFT: if (v.caret > 0) --v.caret; return;
                case VK_RIGHT: if (v.caret < (int)v.buf.size()) ++v.caret; return;
                case VK_HOME: v.caret = 0; return;
                case VK_END: v.caret = (int)v.buf.size(); return;
                case VK_BACK: eatChar = true; if (v.caret > 0) v.buf.erase(--v.caret, 1); return;
                case VK_DELETE: if (v.caret < (int)v.buf.size()) v.buf.erase(v.caret, 1); return;
            }
            return;
        }
        int n = (int)v.shown.size();
        auto recBy = [&](int dd) { v.rec = std::clamp(v.rec + dd, 0, std::max(0, n - 1)); };
        switch (k.vk) {
            case FK(9): v.list = !v.list; return;
            case FK(2): {
                int row = rowOf(d);
                v.editing = true;
                v.buf = row >= 0 ? U8(pdx::editText(d.tb.rows[row][v.fld], d.tb.fields[v.fld])) : U"";
                v.caret = (int)v.buf.size();
                return;
            }
            case FK(5): gotoDialog(); return;
            case VK_DELETE: dbClearField(); return;
            case VK_TAB: eatChar = true; v.fld = (v.fld + (k.shift ? nf - 1 : 1)) % nf; return;
            case VK_RETURN: eatChar = true; return;
            case VK_ESCAPE: eatChar = true; return;
        }
        if (v.list) {
            switch (k.vk) {
                case VK_UP: recBy(-1); return;
                case VK_DOWN: recBy(1); return;
                case VK_LEFT: v.fld = std::max(0, v.fld - 1); return;
                case VK_RIGHT: v.fld = std::min(nf - 1, v.fld + 1); return;
                case VK_PRIOR: recBy(-(H - 6)); return;
                case VK_NEXT: recBy(H - 6); return;
                case VK_HOME: v.fld = 0; if (k.ctrl) v.rec = 0; return;
                case VK_END: v.fld = nf - 1; if (k.ctrl) v.rec = std::max(0, n - 1); return;
            }
        } else {
            switch (k.vk) {
                case VK_UP: v.fld = std::max(0, v.fld - 1); return;
                case VK_DOWN: v.fld = std::min(nf - 1, v.fld + 1); return;
                case VK_PRIOR: recBy(-1); return;   // Ctrl+PgUp in Works; PgUp works too
                case VK_NEXT:
                    if (v.rec >= n - 1 && !v.filtered) {
                        // past the last record: a blank one to fill in
                        bool blank = true;
                        if (n) for (auto& x : d.tb.rows[v.shown.back()]) blank = blank && x.blank();
                        if (!blank || !n) {
                            d.tb.rows.push_back(d.tb.blankRow());
                            refilter(d);
                        }
                    }
                    recBy(1);
                    return;
                case VK_HOME: if (k.ctrl) v.rec = 0; else v.fld = 0; return;
                case VK_END: if (k.ctrl) v.rec = std::max(0, n - 1); else v.fld = nf - 1; return;
            }
        }
    }
    void dbChar(char32_t c, Doc& d) {
        if (c < 32) return;
        DView& v = d.dv;
        if (!v.editing) {
            v.editing = true;
            v.buf.clear();
            v.caret = 0;
        }
        v.buf.insert(v.buf.begin() + v.caret, c);
        ++v.caret;
    }

    // ------------------------------------------------------------ communications
    void drawComm(Screen& s, Doc& d) {
        Session& C = Session::get();
        C.init(A.hwnd);
        C.poll();
        frame(s, d.name, 1, H - 2, 0, 1);
        int rows = H - 4, cols = W - 1;
        C.resize(cols, rows);
        Terminal& t = C.term;
        for (int y = 0; y < rows && y < t.rows; ++y)
            for (int x = 0; x < cols && x < t.cols; ++x) {
                const TCell& c = t.at(x, y);
                s.put(x, 2 + y, c.ch, c.at, c.fx);
            }
        if (!dlg.open && menuOpen < 0 && pr.type == Prompt::NONE && t.cursorOn) {
            s.curOn = true;
            s.curX = std::min(t.cx, cols - 1);
            s.curY = 2 + t.cy;
            s.curBlock = false;
        }
    }
    void dialDialog() {
        Session& C = Session::get();
        std::vector<std::string> names;
        for (auto& e : C.book.entries) names.push_back(e.name);
        std::vector<Ctl> v = {label(2, 2, "Address (host:port, or a phone number):"), text(2, 3, 44, U"", 110),
                              label(2, 5, "Or choose from the dialing directory:"), list(3, 7, 40, 6, names, 10)};
        okCancel(v, 50, 16, "Dial");
        openDlg("Dial", 50, 16, v, [this](Dlg& g, int) {
            Session& C = Session::get();
            std::string a = pdx::trim(S8(g.text(110)));
            Ctl* l = g.find(10);
            bool ok;
            if (!a.empty() && (!l || l->items.empty() || a != l->items[l->sel])) ok = C.dialAddress(a);
            else if (l && !l->items.empty()) ok = C.dial(l->sel);
            else return false;
            if (!ok) errS(C.lastError.empty() ? "Can't dial" : C.lastError);
            return true;
        });
    }
    void sendTextDialog() {
        std::vector<Ctl> v = {label(2, 2, "Send text file:"), text(2, 3, 44, U"", 10)};
        okCancel(v, 50, 7);
        openDlg("Send Text", 50, 7, v, [this](Dlg& g, int) {
            std::wstring p = toW(g.text(10));
            if (p.find_first_of(L"\\/:") == std::wstring::npos) p = worksDir() + L"\\" + p;
            std::string data;
            if (!readAllW(p, data)) {
                error("Can't read the file");
                return false;
            }
            Session::get().send(data);
            return true;
        });
    }
    void commKey(const Key& k) {
        Session& C = Session::get();
        if (C.key(k.vk, k.shift, k.ctrl, k.alt)) eatChar = true;
    }

    // ------------------------------------------------------------ print
    void printCurrent() {
        Doc* d = D();
        if (!d) return;
        std::u32string text;
        if (d->kind == K_WP) {
            std::wstring err;
            if (!A.print(*d->ed, 0, 0, true, err) && !err.empty()) error(err);
            return;
        }
        if (d->kind == K_SS) {
            for (auto& l : d->sh.printLines(d->sh.extent(), false)) text += U8(l) + U"\n";
        } else if (d->kind == K_DB) {
            bool was = report;
            dbReport();
            report = was;
            for (auto& l : reportLines) text += U8(l) + U"\n";
        } else return;
        Editor* e = A.newDoc();
        e->insertText(text);
        e->doc->dirty = false;
        std::wstring err;
        if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
        A.closeDoc(A.curEd);
    }

    // ------------------------------------------------------------ help
    void drawHelp(Screen& s) {
        static const char* lines[] = {
            "USING WORKS",
            "",
            "  Alt or F10        the menu bar; a letter opens a menu, Esc leaves it",
            "  Ctrl+F6           the next window          F1   this help",
            "",
            "WORD PROCESSOR",
            "  F8 (or Shift+arrows) selects; F3 moves the selection, Shift+F3 copies it -",
            "  move the cursor to the new place and press Enter",
            "  Ctrl+B bold  Ctrl+U underline  Ctrl+I italic  Ctrl+Space plain text",
            "  Ctrl+L left  Ctrl+E center  Ctrl+R right  Ctrl+J justified",
            "  Ctrl+Enter page break   F5 go to a page   F7 search again",
            "",
            "SPREADSHEET",
            "  Type a number, a label or a formula: =SUM(B2:B5)  =B2*1.05  =AVG(C2:C9)",
            "  Enter or an arrow puts it in the cell; F2 edits; Del clears; F9 calculates",
            "  Shift+arrows or F8 select; Format sets the number style; Edit Fill Right/Down",
            "  F10 or View Chart: a chart of the selection (labels in the first row/column)",
            "",
            "DATABASE",
            "  F9 switches Form and List view; type into a field, Enter or Tab stores it",
            "  Form view: PgDn / PgUp next and previous record (PgDn past the end adds one)",
            "  Query Define: Smith  >100  <>CA  A* (wildcards)  <=12/31/89;  Show All Records",
            "  View Report: the records with totals of number fields",
            "",
            "COMMUNICATIONS",
            "  Connect Dial: a telnet address (bbs.example.com:23) or a directory entry",
            "",
            "Press Esc to return.",
        };
        int n = (int)(sizeof lines / sizeof *lines);
        s.fill(0, 1, W, H - 3, U' ', AT(BLACK, LIGHTGRAY));
        helpTop = std::clamp(helpTop, 0, std::max(0, n - (H - 4)));
        for (int i = 0; i < H - 4 && helpTop + i < n; ++i) {
            const char* l = lines[helpTop + i];
            bool head = l[0] && l[0] != ' ' && l[1] && std::isupper((unsigned char)l[1]);
            s.text(2, 2 + i, l, head ? AT(BLUE, LIGHTGRAY) : AT(BLACK, LIGHTGRAY), W - 4);
        }
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_CAPITAL) return;
        if (k.vk == VK_MENU) {
            // Alt by itself activates the menu bar (on release in Works; here on press)
            if (!dlg.open && pr.type == Prompt::NONE) {
                menuBarActive = !menuBarActive && menuOpen < 0;
                if (!menuBarActive) menuOpen = -1;
            }
            return;
        }
        eatChar = false;
        if (promptKey(k)) return;
        if (!msg.empty() && k.vk != VK_RETURN) msg.clear();
        if (dlgKey(k)) return;
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            auto m = menuDefs();
            for (int i = 0; i < (int)m.size(); ++i)
                if (m[i].title[0] == k.vk) {
                    menuOpen = i;
                    menuSel = 0;
                    menuBarActive = true;
                    eatChar = true;
                    return;
                }
        }
        if (menuKey(k)) return;
        if (help) {
            if (k.vk == VK_ESCAPE || k.vk == FK(1)) { eatChar = true; help = false; }
            else if (k.vk == VK_DOWN || k.vk == VK_NEXT) helpTop += k.vk == VK_NEXT ? H - 5 : 1;
            else if (k.vk == VK_UP || k.vk == VK_PRIOR) helpTop -= k.vk == VK_PRIOR ? H - 5 : 1;
            return;
        }
        if (report) {
            if (k.vk == VK_ESCAPE) { eatChar = true; report = false; }
            else if (k.vk == VK_DOWN || k.vk == VK_NEXT) reportTop = std::min((int)reportLines.size() - 1, reportTop + (k.vk == VK_NEXT ? H - 6 : 1));
            else if (k.vk == VK_UP || k.vk == VK_PRIOR) reportTop = std::max(0, reportTop - (k.vk == VK_PRIOR ? H - 6 : 1));
            else if (k.ctrl && k.vk == 'P') printCurrent();
            else if (k.vk == VK_RIGHT) reportLeft = std::min(200, reportLeft + 8);
            else if (k.vk == VK_LEFT) reportLeft = std::max(0, reportLeft - 8);
            return;
        }
        if (k.vk == FK(1)) { help = true; helpTop = 0; return; }
        if (k.vk == FK(10) && (!D() || D()->kind != K_SS)) {
            menuOpen = 0;
            menuSel = 0;
            menuBarActive = true;
            return;
        }
        if (k.ctrl && k.vk == FK(6)) { nextWindow(); return; }
        Doc* d = D();
        if (!d) return;
        if (k.ctrl && k.vk == 'S' && d->kind != K_COMM) { eatChar = true; save(); return; }
        switch (d->kind) {
            case K_WP: wpKey(k, *d); break;
            case K_SS: ssKey(k, *d); break;
            case K_DB: dbKey(k, *d); break;
            case K_COMM: commKey(k); break;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (dlgChar(c)) return;
        if (menuOpen >= 0 || menuBarActive) {
            // a letter on the active bar opens that menu (handled by the key); swallow it
            if (menuBarActive && menuOpen < 0) {
                auto m = menuDefs();
                for (int i = 0; i < (int)m.size(); ++i)
                    if (upc((char32_t)(unsigned char)m[i].title[0]) == upc(c)) {
                        menuOpen = i;
                        menuSel = 0;
                        return;
                    }
                menuBarActive = false;
            } else return;
        }
        if (help || report) return;
        Doc* d = D();
        if (!d) return;
        switch (d->kind) {
            case K_WP: wpChar(c, *d); break;
            case K_SS: ssChar(c, *d); break;
            case K_DB: dbChar(c, *d); break;
            case K_COMM: Session::get().typeChar(c); break;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (dlg.open) {
            dlgMouse(x, y, ev == ME_DBL);
            return;
        }
        auto m = menuDefs();
        if (y == 0) {
            for (int i = 0; i < (int)m.size(); ++i) {
                int mx = menuX(m, i);
                if (x >= mx && x < mx + (int)m[i].title.size() + 2) {
                    menuOpen = menuOpen == i ? -1 : i;
                    menuSel = 0;
                    menuBarActive = menuOpen >= 0;
                    return;
                }
            }
            return;
        }
        if (menuOpen >= 0) {
            const MDef& md = m[menuOpen];
            int w = 0;
            for (auto& it : md.items) w = std::max(w, (int)(it.label.size() + it.key.size()) + 6);
            int mx = std::min(menuX(m, menuOpen), W - w - 2);
            int i = y - 2;
            if (x >= mx && x < mx + w && i >= 0 && i < (int)md.items.size()) {
                auto f = md.items[i].act;
                menuOpen = -1;
                menuBarActive = false;
                if (f) f();
            } else {
                menuOpen = -1;
                menuBarActive = false;
            }
            return;
        }
        Doc* d = D();
        if (!d) return;
        if (d->kind == K_WP && y >= 3 && y < H - 2) {
            Editor& e = *d->ed;
            e.moveTo(posAt(e, 1, 3, x, y), false);
        } else if (d->kind == K_SS && y >= 4 && y < H - 2 && !d->chart) {
            int cx = 4;
            for (int c = d->sv.left; c < sheet::MAXCOL && cx < W - 1; ++c) {
                int cw = d->sh.colWidth(c);
                if (cw <= 0) continue;
                if (x >= cx && x < cx + cw) {
                    if (d->sv.editing) ssCommit(*d);
                    d->sv.cc = c;
                    d->sv.cr = d->sv.top + y - 4;
                    d->sv.sel = false;
                    break;
                }
                cx += cw;
            }
        } else if (d->kind == K_DB && !d->dv.list && y >= 4) {
            int f = (y - 4) / 2;
            if (f < (int)d->tb.fields.size()) d->dv.fld = f;
        } else if (d->kind == K_DB && d->dv.list && y >= 4) {
            int r = d->dv.top + y - 4;
            if (r < (int)d->dv.shown.size()) d->dv.rec = r;
        }
    }
    void onWheel(int lines) override {
        Doc* d = D();
        if (!d || dlg.open) return;
        if (d->kind == K_WP) {
            if (lines > 0) d->ed->up(false, 3);
            else d->ed->down(false, 3);
        } else if (d->kind == K_SS) d->sv.cr = std::max(0, d->sv.cr - lines * 3);
        else if (d->kind == K_DB) d->dv.rec = std::clamp(d->dv.rec - lines, 0, std::max(0, (int)d->dv.shown.size() - 1));
    }

private:
    // a document opened from the command line / Explorer joins Works' windows
    const Document* lastDoc = nullptr;
    std::wstring lastPath;
    void adoptDocument() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastPath) return;
        lastDoc = e.doc.get();
        lastPath = e.doc->path;
        if (e.doc->path.empty()) return;
        std::wstring ext = lowerExt(e.doc->path);
        if (ext != L".dbf" && ext != L".wk1" && ext != L".wks" && ext != L".csv" && ext != L".rtf" && ext != L".txt" &&
            ext != L".docx")
            return;
        if (!openPath(e.doc->path)) return;
        dlg.open = false;
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }
};

}  // namespace

Theme* makeMSWorksTheme(App& a) { return new MSWorksTheme(a); }
