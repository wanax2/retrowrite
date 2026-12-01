// gemdesk.cpp - the GEM Desktop (Digital Research, GEM/3, 1988) and GEM Write. The desktop: the
// menu bar (Desk, File, View, Options), the green desktop with the disk icons down the right, and
// GEM/2's two windows, one above the other, each showing a folder of a real disk as icons or as
// text. Click to select, Shift-click for more, double-click to open; drag icons to the other
// window, to a folder or to a disk icon to copy them. GEM was not a multitasker: opening a
// document starts GEM Write, which takes the whole screen until you quit it.
//
// GEM Write edits RetroWrite's document in GEM's system font: bold, italic (GEM's skewed type)
// and underline as GEM showed them, alignment, the ruler, Find and Replace, printing. The Desk
// menu's accessories, the Calculator and the Clock, work over either.
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "editor.h"
#include "gem.h"
#include "prod.h"
#include "util.h"

void venturaOpenChapter(const std::wstring& path);  // apps/ventura/gem/ventura.cpp
void gemPaintOpen(const std::wstring& path);        // apps/gem/gem/gempaint.cpp (empty: no picture)
void gemDrawOpen(const std::wstring& path);         // apps/gem/gem/gemdraw.cpp (empty: a new drawing)

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::u32string WU(const std::wstring& s) { return fromW(s); }
std::u32string upperU(std::u32string s) {
    for (auto& c : s)
        if (c >= U'a' && c <= U'z') c -= 32;
    return s;
}
std::u32string commas(unsigned long long v) {
    std::string s = std::to_string(v), o;
    int n = 0;
    for (size_t i = s.size(); i-- > 0;) {
        o.insert(o.begin(), s[i]);
        if (++n % 3 == 0 && i > 0) o.insert(o.begin(), ',');
    }
    return U8(o);
}

const uint32_t kDesk = 0x00AA00;   // GEM's green desktop (EGA)
const uint32_t W_ = gem::WHITE, B_ = gem::BLACK;

enum Cmd {
    // the desktop
    D_INFO = 1, D_CALC, D_CLOCK, D_PAINT, D_DRAW,
    F_OPEN, F_SHOWINFO, F_NEWFOLDER, F_DELETE, F_FORMAT, F_OUTPUT, F_EXIT,
    V_ICONS, V_TEXT, V_NAME, V_DATE, V_SIZE, V_TYPE,
    O_INSTALLDISK, O_INSTALLAPP, O_PREFS, O_SAVE, O_DOS,
    // GEM Write
    W_INFO = 100, W_NEW, W_OPEN, W_SAVE, W_SAVEAS, W_PRINT, W_QUIT,
    W_UNDO, W_CUT, W_COPY, W_PASTE, W_CLEAR, W_SELALL,
    W_FIND, W_FINDNEXT, W_REPLACE,
    W_NORMAL, W_BOLD, W_ITALIC, W_UNDER,
    W_LEFT, W_CENTER, W_RIGHT, W_JUSTIFY, W_PAGE,
    // 1st Word Plus
    W_FKEYS = 150, W_GOTOP, W_GOEND, W_WORDS, W_DELLINE, W_INSERT,
};

struct Ent {
    std::wstring name;
    bool dir = false;
    unsigned long long size = 0;
    FILETIME ft{};
    bool sel = false;
};

enum IconKind { IK_FOLDER, IK_DOC, IK_APP, IK_FLOPPY, IK_DISK, IK_WRITE };

IconKind kindOf(const Ent& e) {
    if (e.dir) return IK_FOLDER;
    std::wstring x = extOf(e.name);
    if (x == L".exe" || x == L".com" || x == L".bat" || x == L".cmd" || x == L".app" || x == L".prg") return IK_APP;
    return IK_DOC;
}
bool isDocument(const std::wstring& name) {
    static const wchar_t* ext[] = {L".txt", L".doc", L".docx", L".rtf", L".wp", L".wpd", L".wp5", L".ws", L".md", L".htm", L".html",
                                   L".ini", L".log", L".csv", L".c", L".cpp", L".h", L".pas", L".bas", L".asm", L".bat", L".me", L".1st",
                                   L".odt", L".xml", L".json", L".prg", L".msg", L".asc", L""};
    std::wstring x = extOf(name);
    for (const wchar_t* e : ext)
        if (x == e) return true;
    return false;
}

struct DeskSession {  // the windows, kept while RetroWrite runs (another look comes and goes)
    bool have = false;
    std::wstring path[2];
    int act = 0;
} gSession;

struct GWin {
    bool open = false;
    std::wstring path;          // "C:\" or "C:\DIR\SUB"
    std::vector<Ent> ents;
    int top = 0;                // first row shown
    // from the last paint
    int x = 0, y = 0, w = 0, h = 0;
    int wx = 0, wy = 0, ww = 0, wh = 0;   // the work area
    int sbx = 0;                // the scroll bar's left edge
    int cols = 1, rows = 1, cellW = 1, cellH = 1, totalRows = 0;
    bool visible = false;
};

class GemDesk : public Theme {
public:
    explicit GemDesk(App& a, bool firstWord = false) : A(a), fwp(firstWord) {
        buildMenus();
        if (fwp) {  // 1st Word Plus runs on its own: the document, no desktop
            writing = true;
            showFkeys = A.opt("1st.fkeys", 1) != 0;
            return;
        }
        textView = A.opt("gem.text", 0) != 0;
        sortBy = A.opt("gem.sort", 0);
        confirmDel = A.opt("gem.confirmdel", 1) != 0;
        confirmCopy = A.opt("gem.confirmcopy", 1) != 0;
        // back from a program (GEM Write, Ventura): the windows as they were
        if (gSession.have) {
            for (int i = 0; i < 2; ++i)
                if (!gSession.path[i].empty()) openAt(win[i], gSession.path[i]);
            act = gSession.act;
            if (!win[act].open) act = win[1 - act].open ? 1 - act : 0;
        } else loadDesktop();
    }
    ~GemDesk() override {
        if (fwp) return;
        gSession.have = true;
        for (int i = 0; i < 2; ++i) gSession.path[i] = win[i].open ? win[i].path : L"";
        gSession.act = act;
    }
    const wchar_t* name() const override { return fwp ? L"1st Word Plus" : L"GEM Desktop"; }
    bool idle() const override { return !dlg && !curBar().active() && !acc; }
    bool requestClose() override {
        if (writing) {
            askSave([this] { A.quit(); });
            return false;
        }
        return true;
    }
    void onActivate() override {
        for (auto& w : win)
            if (w.open) load(w);
    }

private:
    App& A;
    bool fwp = false;           // 1st Word Plus (GST, 1987): this editor with its menus and function keys
    bool showFkeys = true;      // 1st Word Plus: the function key panel
    int pendingLook = -1;       // switch looks once the event is over
    std::vector<std::pair<int, int>> fkRects;  // 1st Word Plus: x, width of each function key box
    int fkY = 0, fkH = 0;
    gem::MenuBar mbDesk, mbWrite;
    std::unique_ptr<gem::Dialog> dlg, pending;
    GWin win[2];
    int act = 0;
    bool full = false;          // the active window fills the desktop
    bool textView = false;
    int sortBy = 0;             // 0 name, 1 date, 2 size, 3 type
    bool confirmDel = true, confirmCopy = true;
    bool writing = false;       // GEM Write is running
    // painting
    int W = 0, H = 0, p = 1, cw = 8, chh = 16, mbH = 0;
    struct DiskIcon {
        wchar_t letter;         // 0: the GEM Write icon
        int x, y, w, h;
        bool sel;
    };
    std::vector<DiskIcon> disks;
    // mouse
    bool down = false, dragging = false;
    int downX = 0, downY = 0, curX = 0, curY = 0, dragWin = -1;
    int sbDrag = -1;            // the window whose slider is being dragged
    // accessories
    int acc = 0;                // 0 none, 1 the calculator, 2 the clock
    prod::Calc calc;
    int accX = 0, accY = 0, accW = 0, accH = 0;
    struct Btn {
        int x, y, w, h;
        char key;
        std::u32string label;
    };
    std::vector<Btn> accBtns;
    std::u32string note;        // GEM Write: a message in the info line

    gem::MenuBar& curBar() { return writing ? mbWrite : mbDesk; }
    const gem::MenuBar& curBar() const { return writing ? mbWrite : mbDesk; }

    // ---------------------------------------------------------------- menus
    static gem::MenuItem it(const char* l, int id, const char* key = "") {
        gem::MenuItem m;
        m.label = U8(l);
        m.id = id;
        m.key = U8(key);
        return m;
    }
    static gem::MenuItem sep() {
        gem::MenuItem m;
        m.sep = true;
        return m;
    }
    void buildMenus() {
        auto desk = [](int info, const char* what) {
            return gem::Menu{U"Desk", {it(what, info), sep(), it("Calculator", D_CALC), it("Clock", D_CLOCK), it("GEM Paint", D_PAINT),
                                       it("GEM Draw", D_DRAW)}};
        };
        mbDesk.menus = {
            desk(D_INFO, "Desktop Info..."),
            {U"File", {it("Open", F_OPEN), it("Info/Rename...", F_SHOWINFO), it("New Folder...", F_NEWFOLDER), it("Delete...", F_DELETE),
                       it("Format...", F_FORMAT), sep(), it("To Output", F_OUTPUT), it("Exit to DOS", F_EXIT)}},
            {U"View", {it("Show as Icons", V_ICONS), it("Show as Text", V_TEXT), sep(), it("Sort by Name", V_NAME), it("Sort by Date", V_DATE),
                       it("Sort by Size", V_SIZE), it("Sort by Type", V_TYPE)}},
            {U"Options", {it("Install Disk Drive...", O_INSTALLDISK), it("Install Application...", O_INSTALLAPP), sep(),
                          it("Set Preferences...", O_PREFS), it("Save Desktop", O_SAVE), it("Enter DOS Commands", O_DOS)}},
        };
        mbDesk.onOpen = [this](int i) {
            for (auto& m : mbDesk.menus[i].items) {
                if (m.id == V_ICONS) m.checked = !textView;
                if (m.id == V_TEXT) m.checked = textView;
                if (m.id >= V_NAME && m.id <= V_TYPE) m.checked = sortBy == m.id - V_NAME;
                if (m.id == F_FORMAT || m.id == F_OUTPUT || m.id == O_INSTALLDISK || m.id == O_INSTALLAPP) m.disabled = true;
                if (m.id == F_SHOWINFO) m.disabled = selCount() != 1;
                if (m.id == F_DELETE) m.disabled = selCount() == 0;
                if (m.id == F_NEWFOLDER) m.disabled = !win[act].open;
            }
        };
        mbWrite.menus = {
            desk(W_INFO, "GEM Write Info..."),
            {U"File", {it("New", W_NEW), it("Open...", W_OPEN, "^O"), it("Save", W_SAVE, "^S"), it("Save As...", W_SAVEAS), sep(),
                       it("Print...", W_PRINT, "^P"), sep(), it("Quit", W_QUIT, "^Q")}},
            {U"Edit", {it("Undo", W_UNDO, "^Z"), sep(), it("Cut", W_CUT, "^X"), it("Copy", W_COPY, "^C"), it("Paste", W_PASTE, "^V"),
                       it("Clear", W_CLEAR, "Del"), sep(), it("Select All", W_SELALL, "^A")}},
            {U"Search", {it("Find...", W_FIND, "^F"), it("Find Next", W_FINDNEXT, "F3"), it("Replace...", W_REPLACE, "^R")}},
            {U"Style", {it("Normal", W_NORMAL, "^N"), sep(), it("Bold", W_BOLD, "^B"), it("Italic", W_ITALIC, "^I"),
                        it("Underline", W_UNDER, "^U")}},
            {U"Format", {it("Flush Left", W_LEFT), it("Centered", W_CENTER), it("Flush Right", W_RIGHT), it("Justified", W_JUSTIFY), sep(),
                         it("Page Break", W_PAGE, "^Enter")}},
        };
        if (fwp)
            mbWrite.menus = {
                gem::Menu{U"Desk", {it("1st Word Plus Info...", W_INFO), sep(), it("Calculator", D_CALC), it("Clock", D_CLOCK)}},
                {U"File", {it("New", W_NEW), it("Open...", W_OPEN, "^O"), it("Save", W_SAVE, "F9"), it("Save As...", W_SAVEAS), sep(),
                           it("Print...", W_PRINT, "^P"), sep(), it("Quit", W_QUIT, "F10")}},
                {U"Edit", {it("Undo", W_UNDO, "Undo"), sep(), it("Cut Block", W_CUT, "^X"), it("Copy Block", W_COPY, "^C"),
                           it("Paste Block", W_PASTE, "^V"), it("Delete Block", W_CLEAR, "Del"), it("Select All", W_SELALL, "^A"), sep(),
                           it("Delete Line", W_DELLINE, "^Y"), it("Insert Mode", W_INSERT, "Ins"), sep(),
                           it("Find...", W_FIND, "F5"), it("Find Again", W_FINDNEXT, "F6"), it("Replace...", W_REPLACE, "F7"), sep(),
                           it("Go to Top", W_GOTOP, "^Home"), it("Go to End", W_GOEND, "^End")}},
                {U"Style", {it("Normal", W_NORMAL, "F4"), sep(), it("Bold", W_BOLD, "F1"), it("Underlined", W_UNDER, "F2"),
                            it("Italic", W_ITALIC, "F3")}},
                {U"Layout", {it("Left", W_LEFT), it("Centre", W_CENTER), it("Right", W_RIGHT), it("Justify", W_JUSTIFY), sep(),
                             it("Page Break", W_PAGE, "F8")}},
                {U"Options", {it("Function Keys", W_FKEYS), it("Word Count", W_WORDS)}},
            };
        mbWrite.onOpen = [this](int i) {
            Editor& e = A.ed();
            uint8_t at = e.attrAtCursor();
            uint8_t al = e.doc->paras[e.cur.p].align;
            for (auto& m : mbWrite.menus[i].items) {
                if (m.id == W_BOLD) m.checked = (at & A_BOLD) != 0;
                if (m.id == W_ITALIC) m.checked = (at & A_ITALIC) != 0;
                if (m.id == W_UNDER) m.checked = (at & A_UNDER) != 0;
                if (m.id == W_NORMAL) m.checked = (at & A_FORMAT) == 0;
                if (m.id == W_LEFT) m.checked = al == AL_LEFT;
                if (m.id == W_CENTER) m.checked = al == AL_CENTER;
                if (m.id == W_RIGHT) m.checked = al == AL_RIGHT;
                if (m.id == W_JUSTIFY) m.checked = al == AL_JUSTIFY;
                if (m.id == W_CUT || m.id == W_COPY || m.id == W_CLEAR) m.disabled = !e.hasSel();
                if (m.id == W_INSERT) m.checked = !e.overwrite;
                if (m.id == W_FKEYS) m.checked = showFkeys;
            }
        };
    }

    // ---------------------------------------------------------------- the disks
    static std::wstring gemDir() {
        wchar_t buf[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
        std::wstring d = (n && n < MAX_PATH) ? std::wstring(buf) + L"\\RetroWrite" : L".";
        CreateDirectoryW(d.c_str(), nullptr);
        d += L"\\GEM";
        CreateDirectoryW(d.c_str(), nullptr);
        return d;
    }
    void loadDesktop() {
        // DESKTOP.INF: the two windows' folders (empty = closed), as Save Desktop wrote them
        std::wstring inf = gemDir() + L"\\DESKTOP.INF";
        std::wstring p0, p1;
        bool have = false;
        if (FILE* f = _wfopen(inf.c_str(), L"rb")) {
            char line[1024];
            int n = 0;
            while (fgets(line, sizeof line, f)) {
                std::string s = line;
                while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
                if (s.rfind("#W", 0) == 0 && s.size() > 3) {
                    std::wstring w = utf8ToW(s.substr(3));
                    if (n == 0) p0 = w;
                    else if (n == 1) p1 = w;
                    ++n;
                    have = true;
                }
            }
            fclose(f);
        }
        if (!have) {
            p0 = L"C:\\";
            wchar_t prof[MAX_PATH];
            DWORD n = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
            p1 = (n && n < MAX_PATH) ? std::wstring(prof) : L"C:\\";
            std::wstring docs = p1 + L"\\Documents";
            if (GetFileAttributesW(docs.c_str()) != INVALID_FILE_ATTRIBUTES) p1 = docs;
        }
        if (!p0.empty() && openAt(win[0], p0)) {}
        if (!p1.empty() && openAt(win[1], p1)) {}
    }
    void saveDesktop() {
        std::wstring inf = gemDir() + L"\\DESKTOP.INF";
        std::string s = "#R GEM Desktop 3.0 (RetroWrite)\r\n";
        for (auto& w : win) s += "#W " + (w.open ? wToUtf8(w.path) : std::string("")) + "\r\n";
        if (FILE* f = _wfopen(inf.c_str(), L"wb")) {
            fwrite(s.data(), 1, s.size(), f);
            fclose(f);
        }
        A.setOpt("gem.text", textView);
        A.setOpt("gem.sort", sortBy);
        A.setOpt("gem.confirmdel", confirmDel);
        A.setOpt("gem.confirmcopy", confirmCopy);
    }
    static std::wstring join(const std::wstring& dir, const std::wstring& name) {
        if (!dir.empty() && dir.back() == L'\\') return dir + name;
        return dir + L"\\" + name;
    }
    static std::wstring parentOf(const std::wstring& p) {
        if (p.size() <= 3) return L"";
        size_t s = p.find_last_of(L'\\');
        if (s == std::wstring::npos) return L"";
        if (s <= 2) return p.substr(0, 3);
        return p.substr(0, s);
    }
    bool openAt(GWin& w, const std::wstring& path) {
        DWORD a = GetFileAttributesW(path.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return false;
        w.path = path;
        if (w.path.size() == 2 && w.path[1] == L':') w.path += L'\\';
        if (w.path.size() > 3 && w.path.back() == L'\\') w.path.pop_back();
        w.open = true;
        w.top = 0;
        load(w);
        return true;
    }
    void load(GWin& w) {
        std::vector<std::wstring> keep;
        for (auto& e : w.ents)
            if (e.sel) keep.push_back(e.name);
        w.ents.clear();
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(join(w.path, L"*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                std::wstring n = fd.cFileName;
                if (n == L"." || n == L"..") continue;
                if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
                Ent e;
                e.name = n;
                e.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                e.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                e.ft = fd.ftLastWriteTime;
                e.sel = std::find(keep.begin(), keep.end(), n) != keep.end();
                w.ents.push_back(e);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        sortEnts(w);
    }
    void sortEnts(GWin& w) {
        int by = sortBy;
        std::sort(w.ents.begin(), w.ents.end(), [by](const Ent& a, const Ent& b) {
            if (a.dir != b.dir) return a.dir;  // folders first, as GEM listed them
            switch (by) {
                case 1: {
                    long c = CompareFileTime(&a.ft, &b.ft);
                    if (c) return c > 0;
                    break;
                }
                case 2:
                    if (a.size != b.size) return a.size > b.size;
                    break;
                case 3: {
                    int c = lstrcmpiW(extOf(a.name).c_str(), extOf(b.name).c_str());
                    if (c) return c < 0;
                    break;
                }
            }
            return lstrcmpiW(a.name.c_str(), b.name.c_str()) < 0;
        });
    }
    int selCount() const {
        int n = 0;
        for (auto& w : win)
            for (auto& e : w.ents) n += e.sel;
        for (bool d : diskSel) n += d;
        return n;
    }
    void deselectAll() {
        for (auto& w : win)
            for (auto& e : w.ents) e.sel = false;
        for (auto& d : disks) d.sel = false;
        for (auto& d : diskSel) d = false;
    }
    std::u32string titleOf(const GWin& w) const { return upperU(WU(join(w.path, L"*.*"))); }

    // ---------------------------------------------------------------- dialogs
    void show(std::unique_ptr<gem::Dialog> d) {
        if (d && d->focus < 0) d->focusFirst();
        pending = std::move(d);
    }
    void settle() {
        if (dlg && dlg->done) dlg.reset();
        if (pending) {
            dlg = std::move(pending);
            if (dlg->focus < 0) dlg->focusFirst();
        }
    }
    void alert(int icon, const std::u32string& t) { show(gem::alert(icon, t, {U"OK"}, nullptr)); }

    // ---------------------------------------------------------------- icons
    void drawIcon(Canvas& c, int x, int y, IconKind k, bool inv, wchar_t letter = 0) {
        // a 32 x 24 picture (font pixels) at (x, y)
        uint32_t fg = inv ? W_ : B_, bg = inv ? B_ : W_;
        auto R = [&](int a, int b, int w, int h, uint32_t col) { c.fill(x + a * p, y + b * p, w * p, h * p, col); };
        auto box = [&](int a, int b, int w, int h) {
            R(a, b, w, h, bg);
            R(a, b, w, 1, fg);
            R(a, b + h - 1, w, 1, fg);
            R(a, b, 1, h, fg);
            R(a + w - 1, b, 1, h, fg);
        };
        switch (k) {
            case IK_FOLDER:
                box(5, 4, 10, 4);       // the tab
                box(4, 7, 24, 16);
                R(5, 8, 22, 1, bg);
                R(4, 10, 24, 1, fg);
                break;
            case IK_DOC:
                box(8, 1, 17, 22);
                R(20, 1, 5, 5, bg);     // the folded corner
                for (int i = 0; i < 5; ++i) R(20 + i, 1 + i, 1, 1, fg);
                R(20, 1, 1, 5, fg);
                R(20, 5, 5, 1, fg);
                for (int l = 0; l < 5; ++l) R(11, 8 + l * 3, l == 4 ? 7 : 11, 1, fg);
                break;
            case IK_APP:
                box(4, 3, 24, 19);
                R(4, 7, 24, 1, fg);     // a window with a title bar
                for (int i = 0; i < 24; i += 2) R(4 + i, 4, 1, 3, fg);
                box(8, 10, 8, 8);
                box(18, 12, 7, 6);
                break;
            case IK_FLOPPY:
                box(6, 1, 21, 22);
                box(11, 1, 11, 7);      // the shutter
                R(17, 2, 3, 5, fg);
                box(9, 12, 15, 10);     // the label
                break;
            case IK_DISK:
                box(2, 6, 28, 14);
                R(3, 15, 26, 1, fg);
                R(24, 17, 3, 1, fg);    // the light
                box(5, 8, 7, 4);
                break;
            case IK_WRITE:
                box(6, 2, 20, 20);
                for (int l = 0; l < 4; ++l) R(9, 6 + l * 3, l == 3 ? 8 : 14, 1, fg);
                for (int i = 0; i < 9; ++i) R(18 + i / 2, 21 - i, 2, 1, fg);  // a pen
                break;
        }
        if (letter && (k == IK_FLOPPY || k == IK_DISK))
            gem::glyph(c, x + (k == IK_DISK ? 15 : 13) * p, y + (k == IK_DISK ? 4 : 8) * p, (char32_t)letter, fg, p, true);
    }
    void iconLabel(Canvas& c, int cx, int y, const std::u32string& t, bool inv, int maxChars) {
        std::u32string s = t.size() > (size_t)maxChars ? t.substr(0, maxChars) : t;
        int tw = (int)s.size() * cw;
        int x = cx - tw / 2;
        c.fill(x - p, y, tw + 2 * p, chh, inv ? B_ : W_);
        gem::text(c, x, y, s, inv ? W_ : B_);
    }

    // ---------------------------------------------------------------- painting: the desktop
    void drawWin(Canvas& c, GWin& w, bool active) {
        int x = w.x, y = w.y, ww = w.w, wh = w.h;
        c.fill(x, y, ww, wh, W_);
        c.frame(x, y, ww, wh, B_, p);
        int th = chh + 2 * p;
        // the title bar: the close box, the title, the full box
        if (active) gem::dither(c, x + p, y + p, ww - 2 * p, th - p, W_, B_);
        c.fill(x, y + th, ww, p, B_);
        int bw = 2 * cw + 2 * p;
        c.fill(x + p, y + p, bw - p, th - p, W_);
        c.fill(x + bw, y, p, th, B_);
        if (active) gem::glyph(c, x + p + cw / 2 + p, y + 2 * p, U'\x25A0', B_, p);
        c.fill(x + ww - bw, y + p, bw - p, th - p, W_);
        c.fill(x + ww - bw - p, y, p, th, B_);
        if (active) gem::glyph(c, x + ww - bw + cw / 2 + p, y + 2 * p, U'\x25C6', B_, p);
        std::u32string t = U" " + titleOf(w) + U" ";
        int maxT = ww - 2 * bw - 4 * cw;
        if ((int)t.size() * cw > maxT) t = U" ..." + t.substr(t.size() - std::max(4, maxT / cw - 4));
        int tw = (int)t.size() * cw;
        int tx = x + (ww - tw) / 2;
        c.fill(tx, y + p, tw, th - p, W_);
        gem::text(c, tx, y + 2 * p, t, B_);
        // the info line
        unsigned long long used = 0;
        for (auto& e : w.ents) used += e.size;
        int iy = y + th + p;
        std::u32string info = commas(used) + U" bytes used in " + itou((long long)w.ents.size()) + U" item" + (w.ents.size() == 1 ? U"." : U"s.");
        int sel = 0;
        for (auto& e : w.ents) sel += e.sel;
        if (sel) info = itou(sel) + U" selected  \x2502  " + info;
        gem::text(c, x + cw, iy, info, B_, ww - 2 * cw);
        c.fill(x, iy + chh, ww, p, B_);
        // the work area and the scroll bar
        int sbw = cw + 4 * p;
        w.wx = x + p;
        w.wy = iy + chh + p;
        w.ww = ww - 2 * p - sbw;
        w.wh = y + wh - p - w.wy;
        w.sbx = x + ww - p - sbw;
        c.fill(w.sbx, w.wy, p, w.wh, B_);
        // the contents
        if (textView) {
            w.cellW = w.ww;
            w.cellH = chh;
            w.cols = 1;
        } else {
            w.cellW = 12 * cw;
            w.cellH = 26 * p + chh + 6 * p;
            w.cols = std::max(1, (w.ww - 2 * p) / w.cellW);
        }
        w.rows = std::max(1, w.wh / w.cellH);
        int n = (int)w.ents.size();
        w.totalRows = (n + w.cols - 1) / w.cols;
        w.top = std::clamp(w.top, 0, std::max(0, w.totalRows - w.rows));
        c.clip(w.wx, w.wy, w.ww, w.wh);
        for (int i = w.top * w.cols; i < n; ++i) {
            int r = i / w.cols - w.top, col = i % w.cols;
            if (r > w.rows) break;
            const Ent& e = w.ents[i];
            int cx0 = w.wx + 2 * p + col * w.cellW, cy0 = w.wy + p + r * w.cellH;
            if (textView) {
                std::u32string nm = upperU(WU(e.name));
                if (nm.size() > 28) nm = nm.substr(0, 27) + U"~";
                std::u32string line = (e.dir ? U"\x25A0 " : U"  ") + nm;
                while (line.size() < 32) line += U' ';
                std::u32string sz = e.dir ? U"" : commas(e.size);
                while (sz.size() < 13) sz = U" " + sz;
                SYSTEMTIME st{}, lt{};
                FileTimeToSystemTime(&e.ft, &st);
                SystemTimeToTzSpecificLocalTime(nullptr, &st, &lt);
                char b[40];
                snprintf(b, sizeof b, "  %02d-%02d-%02d  %02d:%02d", lt.wMonth, lt.wDay, lt.wYear % 100, lt.wHour, lt.wMinute);
                line += sz + U8(b);
                if (e.sel) c.fill(w.wx, cy0, w.ww, chh, B_);
                gem::text(c, w.wx + cw, cy0, line, e.sel ? W_ : B_);
            } else {
                int ix = cx0 + (w.cellW - 32 * p) / 2;
                drawIcon(c, ix, cy0 + 2 * p, kindOf(e), e.sel);
                iconLabel(c, cx0 + w.cellW / 2, cy0 + 26 * p, upperU(WU(e.name)), e.sel, 11);
            }
        }
        c.unclip();
        // the scroll bar: arrows, the grey track, the slider
        int ax = w.sbx + p, aw = sbw - p;
        c.fill(ax, w.wy, aw, chh, W_);
        gem::glyph(c, ax + 2 * p, w.wy, U'\x2191', B_, p);
        c.fill(ax, w.wy + chh, aw, p, B_);
        c.fill(ax, w.wy + w.wh - chh - p, aw, p, B_);
        c.fill(ax, w.wy + w.wh - chh, aw, chh, W_);
        gem::glyph(c, ax + 2 * p, w.wy + w.wh - chh, U'\x2193', B_, p);
        int ty = w.wy + chh + p, tht = w.wh - 2 * chh - 2 * p;
        if (tht > 0) {
            gem::dither(c, ax, ty, aw, tht, W_, B_);
            int total = std::max(w.totalRows, w.rows);
            int sh = std::max(chh / 2, tht * w.rows / std::max(1, total));
            int sy = ty + (total > w.rows ? (tht - sh) * w.top / std::max(1, total - w.rows) : 0);
            c.fill(ax, sy, aw, sh, W_);
            c.frame(ax, sy, aw, sh, B_, p);
        }
    }
    void paintDesk(Canvas& c) {
        c.fill(0, 0, W, H, kDesk);
        mbDesk.draw(c, 0, W);
        int iconColW = 11 * cw;
        int areaX = 2 * p, areaY = mbH + 3 * p, areaW = W - iconColW - 4 * p, areaH = H - areaY - 3 * p;
        // the disks, down the right
        disks.clear();
        DWORD mask = GetLogicalDrives();
        int dy = areaY + 2 * p;
        int dx = W - iconColW + (iconColW - 32 * p) / 2;
        for (int i = 0; i < 26; ++i) {
            if (!(mask & (1u << i))) continue;
            wchar_t L = (wchar_t)(L'A' + i);
            if (dy + 26 * p + chh > H) break;
            disks.push_back({L, W - iconColW, dy, iconColW, 26 * p + chh, diskSel[i]});
            dy += 26 * p + chh + 6 * p;
        }
        if (dy + 26 * p + chh < H) disks.push_back({0, W - iconColW, dy, iconColW, 26 * p + chh, diskSel[26]});
        for (auto& d : disks) {
            bool fl = d.letter == L'A' || d.letter == L'B';
            UINT t = d.letter ? GetDriveTypeW((std::wstring(1, d.letter) + L":\\").c_str()) : 0;
            bool floppy = fl || t == DRIVE_REMOVABLE;
            drawIcon(c, dx, d.y, d.letter ? (floppy ? IK_FLOPPY : IK_DISK) : IK_WRITE, d.sel, d.letter);
            std::u32string lab = !d.letter ? U"GEM WRITE" : floppy ? U"FLOPPY DISK" : t == DRIVE_CDROM ? U"CD-ROM" : t == DRIVE_REMOTE ? U"NETWORK" : U"HARD DISK";
            iconLabel(c, W - iconColW / 2, d.y + 24 * p, lab, d.sel, 11);
        }
        // the windows
        for (auto& w : win) w.visible = false;
        if (full && win[act].open) {
            GWin& w = win[act];
            w.x = areaX, w.y = areaY, w.w = areaW, w.h = areaH;
            w.visible = true;
            drawWin(c, w, true);
        } else {
            int half = (areaH - 3 * p) / 2;
            for (int i = 0; i < 2; ++i) {
                GWin& w = win[i];
                w.x = areaX;
                w.y = areaY + i * (half + 3 * p);
                w.w = areaW;
                w.h = half;
                if (!w.open) continue;
                w.visible = true;
                drawWin(c, w, i == act);
            }
        }
        // icons being dragged: their outlines follow the mouse
        if (dragging) {
            int ddx = curX - downX, ddy = curY - downY;
            for (auto& r : dragRects) {
                int x = r.first + ddx, y = r.second + ddy;
                for (int i = 0; i < 32 * p; i += 2 * p) {
                    c.fill(x + i, y, p, p, B_);
                    c.fill(x + i, y + 24 * p, p, p, B_);
                }
                for (int j = 0; j < 24 * p; j += 2 * p) {
                    c.fill(x, y + j, p, p, B_);
                    c.fill(x + 32 * p, y + j, p, p, B_);
                }
            }
        }
    }
    bool diskSel[27] = {};
    std::vector<std::pair<int, int>> dragRects;

    // ---------------------------------------------------------------- painting: GEM Write
    int tx0 = 0, ty0 = 0, tW = 0, tH = 0, tRows = 1, tCols = 1, wsbx = 0;
    bool wDrag = false, follow = true;
    void paintWrite(Canvas& c) {
        Editor& e = A.ed();
        c.fill(0, 0, W, H, kDesk);
        mbWrite.draw(c, 0, W);
        int x = 0, y = mbH + 2 * p, ww = W, wh = H - y;
        fkRects.clear();
        if (fwp && showFkeys) {  // the function key panel along the bottom of the screen
            fkH = chh + 4 * p;
            fkY = H - fkH;
            wh -= fkH + p;
            static const char* names[10] = {"Bold", "Underline", "Italic", "Normal", "Find", "Again", "Replace", "Page", "Save", "Quit"};
            int bw = W / 10;
            c.fill(0, fkY - p, W, fkH + p, kDesk);
            for (int i = 0; i < 10; ++i) {
                int bx = i * bw + p, bwid = bw - 2 * p;
                c.fill(bx, fkY, bwid, fkH - p, W_);
                c.frame(bx, fkY, bwid, fkH - p, B_, p);
                std::u32string t = U"F" + itou(i + 1);
                gem::text(c, bx + cw / 2, fkY + 2 * p, t, B_, -1, true);
                gem::text(c, bx + cw / 2 + (int)(t.size() + 1) * cw, fkY + 2 * p, U8(names[i]), B_, bwid - (int)(t.size() + 2) * cw);
                fkRects.push_back({bx, bwid});
            }
        }
        c.fill(x, y, ww, wh, W_);
        c.frame(x, y, ww, wh, B_, p);
        int th = chh + 2 * p, bw = 2 * cw + 2 * p;
        gem::dither(c, x + p, y + p, ww - 2 * p, th - p, W_, B_);
        c.fill(x, y + th, ww, p, B_);
        c.fill(x + p, y + p, bw - p, th - p, W_);
        c.fill(x + bw, y, p, th, B_);
        gem::glyph(c, x + p + cw / 2 + p, y + 2 * p, U'\x25A0', B_, p);
        c.fill(x + ww - bw, y + p, bw - p, th - p, W_);
        c.fill(x + ww - bw - p, y, p, th, B_);
        gem::glyph(c, x + ww - bw + cw / 2 + p, y + 2 * p, U'\x25C6', B_, p);
        std::u32string nm = e.doc->path.empty() ? U"UNTITLED.DOC" : upperU(WU(fileNameOf(e.doc->path)));
        if (fwp && e.doc->path.empty()) nm = U"UNTITLED.DOC";
        std::u32string t = (fwp ? U" " : U" GEM WRITE - ") + nm + (e.doc->dirty ? U" *" : U"") + U" ";
        int tw = (int)t.size() * cw, tx = x + (ww - tw) / 2;
        c.fill(tx, y + p, tw, th - p, W_);
        gem::text(c, tx, y + 2 * p, t, B_);
        // the info line: where the cursor is
        int iy = y + th + p;
        e.lp.wrap = true;
        int sbw = cw + 4 * p;
        tCols = std::max(20, (ww - 2 * p - sbw - 2 * cw) / cw);
        e.lp.width = std::min(65, tCols - 1);
        e.lp.tab = 5;
        e.lp.linesPerPage = 54;
        e.lp.showPageLines = true;
        e.ensureLayout();
        int line = e.curLine();
        int pg = line < (int)e.lay.lines.size() ? e.lay.lines[line].page : 1;
        int lip = line < (int)e.lay.lines.size() ? e.lay.lines[line].lineInPage : 1;
        std::u32string info = U"Page " + itou(pg) + U"   Line " + itou(lip) + U"   Column " + itou(e.curCol() + 1) +
                              (e.overwrite ? U"   Overwrite" : U"   Insert");
        if (fwp) info = U"Page " + itou(pg) + U"  Line " + itou(lip) + U"  Col " + itou(e.curCol() + 1) + U"   " +
                        (e.overwrite ? U"Overwrite" : U"Insert") + U"   1st Word Plus";
        if (!note.empty()) info += U"   \x2502  " + note;
        gem::text(c, x + cw, iy, info, B_, ww - 2 * cw);
        c.fill(x, iy + chh, ww, p, B_);
        // the ruler: margins and the tab stops
        int ry = iy + chh + p;
        tx0 = x + p + cw;
        for (int i = 0; i <= e.lp.width; ++i) {
            char32_t ch = i == 0 ? U'[' : i == e.lp.width ? U']' : i % 5 == 0 ? U'\x25BC' : U'.';
            if (i % 10 == 0 && i > 0 && i < e.lp.width) ch = U'0' + (i / 10) % 10;
            if (fwp) ch = i == 0 ? U'[' : i == e.lp.width ? U']' : i % e.lp.tab == 0 ? U'\x25BA' : U'-';
            gem::glyph(c, tx0 + i * cw, ry, ch, B_, p);
        }
        c.fill(x, ry + chh, ww, p, B_);
        // the text
        ty0 = ry + chh + 2 * p;
        tW = ww - 2 * p - sbw;
        tH = y + wh - p - ty0;
        tRows = std::max(1, tH / chh);
        wsbx = x + ww - p - sbw;
        if (follow) e.scrollToCursor(tRows, tCols - 1);
        follow = true;
        Pos sa, sb2;
        bool sel = e.hasSel();
        if (sel) e.selRange(sa, sb2);
        std::vector<RowCell> cells;
        const Layout& L = e.lay;
        c.clip(x + p, ty0, tW, tH);
        for (int r = 0; r <= tRows; ++r) {
            int li = e.top + r;
            if (li >= (int)L.lines.size()) break;
            const VLine& v = L.lines[li];
            int yy = ty0 + r * chh;
            if (v.kind == LK_SOFTPAGE || v.kind == LK_HARDPAGE) {  // GEM Write's page break line
                for (int i = 0; i < e.lp.width * cw; i += 4 * p) c.fill(tx0 + i, yy + chh / 2, 2 * p, p, B_);
                continue;
            }
            if (v.kind != LK_TEXT) continue;
            L.rowCells(*e.doc, li, cells);
            for (int col = 0; col < (int)cells.size(); ++col) {
                const RowCell& rc = cells[col];
                int cx = tx0 + (col - e.leftCol) * cw;
                if (col < e.leftCol) continue;
                if (cx > x + ww) break;
                bool inSel = sel && rc.p >= 0 && Pos{rc.p, rc.o} >= sa && Pos{rc.p, rc.o} < sb2;
                uint32_t fg = inSel ? W_ : B_;
                if (inSel) c.fill(cx, yy, cw, chh, B_);
                if (rc.kind == RC_TEXT || rc.kind == RC_NOTE) {
                    gem::glyph(c, cx, yy, rc.ch, fg, p, (rc.a & A_BOLD) != 0, (rc.a & A_ITALIC) != 0);
                    if (rc.a & A_UNDER) c.fill(cx, yy + 14 * p, cw, p, fg);
                }
            }
        }
        // the cursor: a thin bar (insert) or a block (overwrite)
        if (c.caretOn && !curBar().active() && !dlg && !acc) {
            int cr = line - e.top, cc = e.curCol() - e.leftCol;
            if (cr >= 0 && cr < tRows && cc >= 0) {
                int cx = tx0 + cc * cw, cy = ty0 + cr * chh;
                if (e.overwrite) c.fill(cx, cy + chh - 3 * p, cw, 3 * p, B_);
                else c.fill(cx, cy, std::max(1, p), chh, B_);
            }
        }
        c.unclip();
        // the scroll bar
        c.fill(wsbx, ty0 - p, p, tH + p, B_);
        int ax = wsbx + p, aw = sbw - p;
        c.fill(ax, ty0, aw, chh, W_);
        gem::glyph(c, ax + 2 * p, ty0, U'\x2191', B_, p);
        c.fill(ax, ty0 + chh, aw, p, B_);
        c.fill(ax, ty0 + tH - chh - p, aw, p, B_);
        c.fill(ax, ty0 + tH - chh, aw, chh, W_);
        gem::glyph(c, ax + 2 * p, ty0 + tH - chh, U'\x2193', B_, p);
        int sty = ty0 + chh + p, sth = tH - 2 * chh - 2 * p;
        if (sth > 0) {
            gem::dither(c, ax, sty, aw, sth, W_, B_);
            int total = std::max((int)L.lines.size(), tRows);
            int sh = std::max(chh / 2, sth * tRows / std::max(1, total));
            int sy = sty + (total > tRows ? (sth - sh) * e.top / std::max(1, total - tRows) : 0);
            c.fill(ax, sy, aw, sh, W_);
            c.frame(ax, sy, aw, sh, B_, p);
        }
    }

    // ---------------------------------------------------------------- accessories
    void paintAcc(Canvas& c) {
        accBtns.clear();
        int th = chh + 2 * p;
        if (acc == 1) {
            accW = 26 * cw;
            accH = th + chh * 2 + 5 * (chh + 8 * p) + 8 * p;
        } else {
            accW = 30 * cw;
            accH = th + 5 * chh;
        }
        if (accX == 0 && accY == 0) {
            accX = (W - accW) / 2;
            accY = mbH + (H - mbH - accH) / 3;
        }
        accX = std::clamp(accX, 0, std::max(0, W - accW));
        accY = std::clamp(accY, mbH, std::max(mbH, H - accH));
        int x = accX, y = accY;
        c.fill(x + 2 * p, y + 2 * p, accW, accH, B_);
        c.fill(x, y, accW, accH, W_);
        c.frame(x, y, accW, accH, B_, p);
        gem::dither(c, x + p, y + p, accW - 2 * p, th - p, W_, B_);
        c.fill(x, y + th, accW, p, B_);
        int bw = 2 * cw + 2 * p;
        c.fill(x + p, y + p, bw - p, th - p, W_);
        c.fill(x + bw, y, p, th, B_);
        gem::glyph(c, x + p + cw / 2 + p, y + 2 * p, U'\x25A0', B_, p);
        std::u32string t = acc == 1 ? U" CALCULATOR " : U" CLOCK ";
        int tw = (int)t.size() * cw, tx = x + (accW - tw) / 2;
        c.fill(tx, y + p, tw, th - p, W_);
        gem::text(c, tx, y + 2 * p, t, B_);
        if (acc == 1) {
            // the display, right-aligned, with M when the memory holds something
            int dy = y + th + 6 * p;
            c.frame(x + cw, dy - 2 * p, accW - 2 * cw, chh + 4 * p, B_, p);
            std::u32string d = U8(calc.error() ? std::string("Error") : calc.display());
            gem::text(c, x + accW - 2 * cw - (int)d.size() * cw, dy, d, B_);
            if (calc.memory()) gem::text(c, x + 2 * cw, dy, U"M", B_);
            static const char* rows[5][5] = {{"C", "CE", "M+", "M-", "MR"},
                                             {"7", "8", "9", "/", "\xE2\x88\x9A"},
                                             {"4", "5", "6", "*", "%"},
                                             {"1", "2", "3", "-", "\xC2\xB1"},
                                             {"0", ".", "=", "+", "MC"}};
            static const char keys[5][5] = {{'C', 'E', 'M', 'm', 'R'}, {'7', '8', '9', '/', 'S'}, {'4', '5', '6', '*', '%'},
                                            {'1', '2', '3', '-', 'N'}, {'0', '.', '=', '+', 'Z'}};
            int by = dy + chh + 10 * p;
            int bwid = (accW - 2 * cw - 4 * 3 * p) / 5;
            for (int r = 0; r < 5; ++r)
                for (int k = 0; k < 5; ++k) {
                    int bx = x + cw + k * (bwid + 3 * p), byy = by + r * (chh + 8 * p);
                    c.frame(bx, byy, bwid, chh + 4 * p, B_, p);
                    std::u32string l = U8(rows[r][k]);
                    gem::text(c, bx + (bwid - (int)l.size() * cw) / 2, byy + 2 * p, l, B_);
                    accBtns.push_back({bx, byy, bwid, chh + 4 * p, keys[r][k], l});
                }
        } else {
            SYSTEMTIME st;
            GetLocalTime(&st);
            char b[64];
            snprintf(b, sizeof b, "%2d:%02d:%02d %s", st.wHour % 12 == 0 ? 12 : st.wHour % 12, st.wMinute, st.wSecond, st.wHour < 12 ? "am" : "pm");
            std::u32string tm = U8(b);
            int gp = 2 * p;
            int tx2 = x + (accW - (int)tm.size() * 8 * gp) / 2;
            for (size_t i = 0; i < tm.size(); ++i) gem::glyph(c, tx2 + (int)i * 8 * gp, y + th + chh / 2, tm[i], B_, gp, true);
            static const char* days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
            static const char* months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
            snprintf(b, sizeof b, "%s, %s %d, %d", days[st.wDayOfWeek], months[st.wMonth - 1], st.wDay, st.wYear);
            std::u32string dt = U8(b);
            gem::text(c, x + (accW - (int)dt.size() * cw) / 2, y + th + chh * 3 + 2 * p, dt, B_);
        }
    }
    bool accKey(const Key& k) {
        if (!acc) return false;
        if (k.vk == VK_ESCAPE) {
            acc = 0;
            return true;
        }
        if (acc == 1) {
            switch (k.vk) {
                case VK_RETURN: calc.key('='); return true;
                case VK_BACK: calc.key('B'); return true;
                case VK_DELETE: calc.key('E'); return true;
            }
        }
        return acc == 2 || (!k.ctrl && !k.alt);
    }
    bool accChar(char32_t ch) {
        if (!acc) return false;
        if (acc == 1) {
            char k = (char)ch;
            if (ch == U'c' || ch == U'C') k = 'C';
            else if (ch == U'x' || ch == U'X') k = '*';
            if ((k >= '0' && k <= '9') || strchr(".+-*/=%C", k)) calc.key(k);
        }
        return true;
    }
    bool accMouse(int x, int y, MouseEv ev) {
        if (!acc) return false;
        static bool moving = false;
        static int mdx = 0, mdy = 0;
        if (moving) {
            if (ev == ME_MOVE) {
                accX = x - mdx;
                accY = y - mdy;
            } else if (ev == ME_UP) moving = false;
            return true;
        }
        bool inside = x >= accX && x < accX + accW && y >= accY && y < accY + accH;
        if (!inside) return false;
        if (ev != ME_DOWN && ev != ME_DBL) return true;
        int th = chh + 2 * p;
        if (y < accY + th) {
            if (x < accX + 2 * cw + 2 * p) acc = 0;  // the close box
            else {
                moving = true;
                mdx = x - accX;
                mdy = y - accY;
            }
            return true;
        }
        for (auto& b : accBtns)
            if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) calc.key(b.key);
        return true;
    }

public:
    void paint(Canvas& c) override {
        W = c.w;
        H = c.h;
        p = gem::px(c);
        cw = gem::cw(c);
        chh = gem::ch(c);
        settle();
        mbH = curBar().height(c);
        if (writing) paintWrite(c);
        else paintDesk(c);
        if (acc) paintAcc(c);
        curBar().drawDrop(c);
        if (dlg) dlg->draw(c);
    }

private:
    // ---------------------------------------------------------------- desktop commands
    struct Sel {
        int w;      // window (-1: a disk icon)
        int i;      // entry, or index in disks
    };
    std::vector<Sel> selection() {
        std::vector<Sel> v;
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < (int)win[k].ents.size(); ++i)
                if (win[k].ents[i].sel) v.push_back({k, i});
        for (int i = 0; i < (int)disks.size(); ++i)
            if (diskSel[disks[i].letter ? disks[i].letter - L'A' : 26]) v.push_back({-1, i});
        return v;
    }
    void openDisk(wchar_t L) {
        if (!L) {  // the GEM Write icon: the current document
            startWrite();
            return;
        }
        std::wstring root = std::wstring(1, L) + L":\\";
        int target = act;
        if (!win[0].open) target = 0;
        else if (!win[1].open) target = 1;
        if (!openAt(win[target], root)) {
            alert(3, U"The disk in drive " + std::u32string(1, (char32_t)L) + U": is not\nready, or not formatted.");
            return;
        }
        act = target;
    }
    void openEnt(int k, int i) {
        GWin& w = win[k];
        if (i < 0 || i >= (int)w.ents.size()) return;
        Ent e = w.ents[i];
        std::wstring path = join(w.path, e.name);
        if (e.dir) {
            act = k;
            openAt(w, path);
            return;
        }
        if (extOf(e.name) == L".img") {  // a GEM picture: GEM Paint
            gemPaintOpen(path);
            pendingLook = TH_GEMPAINT;  // switched once the event is over
            return;
        }
        if (extOf(e.name) == L".gem") {  // a GEM metafile: GEM Draw
            gemDrawOpen(path);
            pendingLook = TH_GEMDRAW;
            return;
        }
        if (extOf(e.name) == L".chp") {  // a Ventura chapter: Ventura Publisher, which ran on GEM
            venturaOpenChapter(path);
            pendingLook = TH_VENTURA;  // switched once the event is over
            return;
        }
        IconKind kind = kindOf(e);
        if (kind == IK_APP) {
            HINSTANCE h = ShellExecuteW((HWND)A.hwnd, L"open", path.c_str(), nullptr, w.path.c_str(), SW_SHOWNORMAL);
            if ((INT_PTR)h <= 32) alert(3, U"This application cannot be\nstarted.");
            return;
        }
        if (isDocument(e.name)) {
            std::wstring err;
            if (!A.open(path, 0, err)) {
                alert(3, U"GEM Write cannot open\n" + upperU(WU(e.name)) + U".");
                return;
            }
            startWrite();
            return;
        }
        // other documents: the Windows program that owns them
        A.openWithShell(path);
    }
    void startWrite() {
        writing = true;
        deselectAll();
        note.clear();
        follow = true;
        mbDesk.close();
    }
    void up(int k) {
        GWin& w = win[k];
        std::wstring par = parentOf(w.path);
        if (par.empty()) {  // closing the root closes the window
            w.open = false;
            w.ents.clear();
            if (full && act == k) full = false;
            if (win[1 - k].open) act = 1 - k;
            return;
        }
        std::wstring was = w.path;
        openAt(w, par);
        // the folder we came from stays selected
        for (auto& e : w.ents)
            if (lstrcmpiW(join(w.path, e.name).c_str(), was.c_str()) == 0) e.sel = true;
    }
    void fileOp(UINT func, const std::vector<std::wstring>& from, const std::wstring& to) {
        std::wstring list;
        for (auto& f : from) {
            list += f;
            list += L'\0';
        }
        list += L'\0';
        std::wstring dst = to;
        dst += L'\0';
        SHFILEOPSTRUCTW op{};
        op.hwnd = (HWND)A.hwnd;
        op.wFunc = func;
        op.pFrom = list.c_str();
        op.pTo = func == FO_DELETE ? nullptr : dst.c_str();
        op.fFlags = FOF_NOCONFIRMMKDIR | FOF_SILENT | FOF_NOERRORUI | (func == FO_DELETE ? FOF_ALLOWUNDO | FOF_NOCONFIRMATION : FOF_RENAMEONCOLLISION | FOF_NOCONFIRMATION);
        int r = SHFileOperationW(&op);
        for (auto& w : win)
            if (w.open) load(w);
        if (r != 0) alert(3, func == FO_DELETE ? U"Some items could not be\ndeleted." : U"Some items could not be\ncopied.");
    }
    void copyTo(const std::vector<Sel>& what, const std::wstring& dest) {
        std::vector<std::wstring> from;
        int folders = 0, items = 0;
        for (auto& s : what) {
            if (s.w < 0) continue;  // a disk onto a disk: GEM's disk copy - not here
            const Ent& e = win[s.w].ents[s.i];
            std::wstring src = join(win[s.w].path, e.name);
            if (lstrcmpiW(win[s.w].path.c_str(), dest.c_str()) == 0) continue;  // onto itself
            if (e.dir && (lstrcmpiW(src.c_str(), dest.c_str()) == 0 ||
                          (dest.size() > src.size() && _wcsnicmp(dest.c_str(), (src + L"\\").c_str(), src.size() + 1) == 0)))
                continue;  // a folder into itself
            from.push_back(src);
            if (e.dir) ++folders;
            else ++items;
        }
        if (from.empty()) return;
        auto go = [this, from, dest] { fileOp(FO_COPY, from, dest); };
        if (!confirmCopy) {
            go();
            return;
        }
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"COPY FOLDERS/ITEMS";
        d->w = 40;
        d->h = 9;
        d->add(gem::label(3, 2, U"Number of folders:  " + itou(folders)));
        d->add(gem::label(3, 3, U"Number of items:    " + itou(items)));
        std::u32string to = upperU(WU(dest));
        if (to.size() > 30) to = U"..." + to.substr(to.size() - 27);
        d->add(gem::label(3, 4, U"To: " + to));
        d->add(gem::button(1, 8, 6, 10, U"OK", true));
        d->add(gem::button(2, 22, 6, 10, U"Cancel", false, true));
        d->onCommand = [go](gem::Dialog&, int id) {
            if (id == 1) go();
        };
        show(std::move(d));
    }
    void deleteSel() {
        std::vector<std::wstring> from;
        for (auto& s : selection())
            if (s.w >= 0) from.push_back(join(win[s.w].path, win[s.w].ents[s.i].name));
        if (from.empty()) return;
        auto go = [this, from] { fileOp(FO_DELETE, from, L""); };
        if (!confirmDel) {
            go();
            return;
        }
        show(gem::alert(1, U"Delete " + itou((long long)from.size()) + (from.size() == 1 ? U" item" : U" items") +
                               U"?\n(They go to the Recycle Bin.)",
                        {U"OK", U"Cancel"}, [go](int b) {
                            if (b == 0) go();
                        }));
    }
    void showInfo() {
        auto v = selection();
        if (v.size() != 1) return;
        if (v[0].w < 0) {
            wchar_t L = disks[v[0].i].letter;
            if (!L) {
                alert(1, U"GEM Write 1.1\nDigital Research, 1987\n\nIt edits RetroWrite's document.");
                return;
            }
            std::wstring root = std::wstring(1, L) + L":\\";
            ULARGE_INTEGER fre{}, tot{};
            GetDiskFreeSpaceExW(root.c_str(), &fre, &tot, nullptr);
            wchar_t label[64] = L"";
            GetVolumeInformationW(root.c_str(), label, 64, nullptr, nullptr, nullptr, nullptr, 0);
            auto d = std::make_unique<gem::Dialog>();
            d->title = U"DISK INFORMATION";
            d->w = 40;
            d->h = 10;
            d->add(gem::label(3, 2, U"Drive identifier:  " + std::u32string(1, (char32_t)L) + U":"));
            d->add(gem::label(3, 3, U"Disk label:        " + upperU(WU(label))));
            d->add(gem::label(3, 4, U"Bytes used:        " + commas(tot.QuadPart - fre.QuadPart)));
            d->add(gem::label(3, 5, U"Bytes available:   " + commas(fre.QuadPart)));
            d->add(gem::button(1, 15, 7, 10, U"OK", true, true));
            show(std::move(d));
            return;
        }
        GWin& w = win[v[0].w];
        Ent e = w.ents[v[0].i];
        std::wstring dir = w.path;
        SYSTEMTIME st{}, lt{};
        FileTimeToSystemTime(&e.ft, &st);
        SystemTimeToTzSpecificLocalTime(nullptr, &st, &lt);
        char b[64];
        snprintf(b, sizeof b, "%02d-%02d-%02d     Time:  %02d:%02d", lt.wMonth, lt.wDay, lt.wYear % 100, lt.wHour, lt.wMinute);
        auto d = std::make_unique<gem::Dialog>();
        d->title = e.dir ? U"FOLDER INFORMATION" : U"ITEM INFORMATION/RENAME";
        d->w = 46;
        d->h = 10;
        d->add(gem::label(3, 2, U"Name:"));
        d->add(gem::entry(1, 10, 2, 32, WU(e.name), 200));
        if (!e.dir) d->add(gem::label(3, 4, U"Size in bytes:  " + commas(e.size)));
        d->add(gem::label(3, 5, U"Date:  " + U8(b)));
        d->add(gem::button(2, 10, 7, 10, U"OK", true));
        d->add(gem::button(3, 26, 7, 10, U"Cancel", false, true));
        d->onCommand = [this, dir, e](gem::Dialog& dd, int id) {
            if (id != 2) return;
            std::wstring nn = toW(dd.textOf(1));
            if (nn.empty() || nn == e.name) return;
            if (!MoveFileExW(join(dir, e.name).c_str(), join(dir, nn).c_str(), 0)) alert(3, U"The item could not be\nrenamed.");
            for (auto& ww : win)
                if (ww.open) load(ww);
        };
        show(std::move(d));
    }
    void newFolder() {
        if (!win[act].open) return;
        std::wstring dir = win[act].path;
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"NEW FOLDER";
        d->w = 40;
        d->h = 7;
        d->add(gem::label(3, 2, U"Name:"));
        d->add(gem::entry(1, 10, 2, 26, U"", 200));
        d->add(gem::button(2, 8, 4, 10, U"OK", true));
        d->add(gem::button(3, 22, 4, 10, U"Cancel", false, true));
        d->onCommand = [this, dir](gem::Dialog& dd, int id) {
            if (id != 2) return;
            std::wstring nn = toW(dd.textOf(1));
            if (nn.empty()) return;
            if (!CreateDirectoryW(join(dir, nn).c_str(), nullptr)) alert(3, U"The folder could not be\ncreated.");
            for (auto& ww : win)
                if (ww.open) load(ww);
        };
        show(std::move(d));
    }
    void prefs() {
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"SET PREFERENCES";
        d->w = 40;
        d->h = 8;
        d->add(gem::check(1, 4, 2, 30, U"Confirm deletes", confirmDel));
        d->add(gem::check(2, 4, 3, 30, U"Confirm copies", confirmCopy));
        d->add(gem::button(3, 8, 5, 10, U"OK", true));
        d->add(gem::button(4, 22, 5, 10, U"Cancel", false, true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 3) return;
            confirmDel = dd.isOn(1);
            confirmCopy = dd.isOn(2);
            A.setOpt("gem.confirmdel", confirmDel);
            A.setOpt("gem.confirmcopy", confirmCopy);
        };
        show(std::move(d));
    }
    void deskCommand(int id) {
        switch (id) {
            case D_INFO:
                alert(1, U"GEM Desktop 3.0\nCopyright 1988 Digital Research\n\nRetroWrite's GEM: the disks are\nyour own.");
                return;
            case D_CALC: acc = acc == 1 ? 0 : 1; accX = accY = 0; return;
            case D_CLOCK: acc = acc == 2 ? 0 : 2; accX = accY = 0; return;
            case D_PAINT:
                gemPaintOpen(L"");
                pendingLook = TH_GEMPAINT;  // switched once the event is over
                return;
            case D_DRAW:
                gemDrawOpen(L"");
                pendingLook = TH_GEMDRAW;
                return;
            case F_OPEN: {
                auto v = selection();
                if (v.empty()) return;
                if (v[0].w < 0) openDisk(disks[v[0].i].letter);
                else openEnt(v[0].w, v[0].i);
                return;
            }
            case F_SHOWINFO: showInfo(); return;
            case F_NEWFOLDER: newFolder(); return;
            case F_DELETE: deleteSel(); return;
            case F_EXIT:
                show(gem::alert(2, U"Leave the GEM Desktop?", {U"OK", U"Cancel"}, [this](int b) {
                    if (b == 0) A.quit();
                }));
                return;
            case V_ICONS: textView = false; A.setOpt("gem.text", 0); return;
            case V_TEXT: textView = true; A.setOpt("gem.text", 1); return;
            case V_NAME: case V_DATE: case V_SIZE: case V_TYPE:
                sortBy = id - V_NAME;
                A.setOpt("gem.sort", sortBy);
                for (auto& w : win) sortEnts(w);
                return;
            case O_PREFS: prefs(); return;
            case O_SAVE: saveDesktop(); return;
            case O_DOS:
                if (win[act].open) A.setCwd(win[act].path);
                A.runCommand(L"");
                return;
        }
    }

    // ---------------------------------------------------------------- GEM Write commands
    void askSave(std::function<void()> then) {
        Editor& e = A.ed();
        if (!e.doc->dirty) {
            then();
            return;
        }
        std::u32string nm = e.doc->path.empty() ? U"UNTITLED.DOC" : upperU(WU(fileNameOf(e.doc->path)));
        show(gem::alert(2, U"Save the changes to\n" + nm + U"?", {U"Save", U"Abandon", U"Cancel"}, [this, then](int b) {
            if (b == 0) {
                if (A.ed().doc->path.empty()) saveAs(then);
                else if (saveTo(A.ed().doc->path)) then();
            } else if (b == 1) then();
        }));
    }
    bool saveTo(const std::wstring& path) {
        std::wstring err;
        if (!A.save(A.ed(), path, err)) {
            alert(3, U"The document could not be\nsaved.\n" + WU(err));
            return false;
        }
        note = U"Saved";
        return true;
    }
    std::wstring docDir() {
        Editor& e = A.ed();
        if (!e.doc->path.empty()) return dirOf(e.doc->path);
        if (win[act].open) return win[act].path;
        return A.cwd();
    }
    void saveAs(std::function<void()> then = nullptr) {
        Editor& e = A.ed();
        std::wstring nm = e.doc->path.empty() ? L"UNTITLED.DOC" : fileNameOf(e.doc->path);
        show(gem::fileSelector(U"Save the document as:", docDir(), L"*.*", nm, [this, then](const std::wstring& p) {
            if (saveTo(p) && then) then();
        }));
    }
    void findDialog(bool replace) {
        Editor& e = A.ed();
        auto d = std::make_unique<gem::Dialog>();
        d->title = replace ? U"REPLACE" : U"FIND";
        d->w = 44;
        d->h = replace ? 11 : 9;
        d->add(gem::label(3, 2, U"Find:"));
        d->add(gem::entry(1, 13, 2, 28, e.find.text, 120));
        int y = 4;
        if (replace) {
            d->add(gem::label(3, 4, U"Replace:"));
            d->add(gem::entry(2, 13, 4, 28, e.find.repl, 120));
            y = 6;
        }
        d->add(gem::check(3, 3, y, 20, U"Match case", e.find.matchCase));
        d->add(gem::check(4, 24, y, 18, U"Whole words", e.find.wholeWord));
        if (replace) d->add(gem::check(5, 3, y + 1, 20, U"Replace all", false));
        d->add(gem::button(6, 8, d->h - 2, 12, replace ? U"Replace" : U"Find", true));
        d->add(gem::button(7, 24, d->h - 2, 12, U"Cancel", false, true));
        d->onCommand = [this, replace](gem::Dialog& dd, int id) {
            if (id != 6) return;
            Editor& ed = A.ed();
            ed.find.text = dd.textOf(1);
            if (replace) ed.find.repl = dd.textOf(2);
            ed.find.matchCase = dd.isOn(3);
            ed.find.wholeWord = dd.isOn(4);
            ed.find.backward = false;
            if (ed.find.text.empty()) return;
            if (replace && dd.isOn(5)) {
                int n = ed.replaceAll();
                note = itou(n) + U" replaced";
                return;
            }
            if (!ed.findNext()) {
                note = U"Not found";
                return;
            }
            if (replace) ed.replaceCurrent();
        };
        show(std::move(d));
    }
    void writeCommand(int id) {
        Editor& e = A.ed();
        note.clear();
        switch (id) {
            case D_CALC: acc = acc == 1 ? 0 : 1; accX = accY = 0; return;
            case D_CLOCK: acc = acc == 2 ? 0 : 2; accX = accY = 0; return;
            case D_PAINT:
                gemPaintOpen(L"");
                pendingLook = TH_GEMPAINT;  // switched once the event is over
                return;
            case D_DRAW:
                gemDrawOpen(L"");
                pendingLook = TH_GEMDRAW;
                return;
            case W_INFO:
                if (fwp) alert(1, U"1st Word Plus\nGST Software, 1987-88\n\nA RetroWrite look, built\nfrom memory of the program.");
                else alert(1, U"GEM Write 1.1\nCopyright 1987 Digital Research");
                return;
            case W_FKEYS: showFkeys = !showFkeys; A.setOpt("1st.fkeys", showFkeys); return;
            case W_GOTOP: e.docHome(false); return;
            case W_GOEND: e.docEnd(false); return;
            case W_INSERT: e.overwrite = !e.overwrite; return;
            case W_DELLINE:
                e.lineHome(false);
                e.lineEnd(true);
                if (e.hasSel()) e.deleteSel();
                e.del();
                return;
            case W_WORDS: {
                long words = 0;
                for (auto& pp : e.doc->paras) {
                    bool in = false;
                    for (auto& ch : pp.t) {
                        bool sp = ch.c == U' ' || ch.c == U'\t';
                        if (!sp && !in) ++words;
                        in = !sp;
                    }
                }
                alert(1, U"The document has\n" + commas(words) + U" words in " + commas(e.doc->paras.size()) + U"\nparagraphs.");
                return;
            }
            case W_NEW:
                A.newDoc();
                return;
            case W_OPEN:
                show(gem::fileSelector(U"Open a document:", docDir(), L"*.*", L"", [this](const std::wstring& p) {
                    std::wstring err;
                    if (!A.open(p, 0, err)) alert(3, U"The document could not be\nopened.\n" + WU(err));
                }));
                return;
            case W_SAVE:
                if (e.doc->path.empty()) saveAs();
                else saveTo(e.doc->path);
                return;
            case W_SAVEAS: saveAs(); return;
            case W_PRINT: {
                std::wstring err;
                if (!A.print(e, 0, 0, true, err) && !err.empty()) alert(3, U"The document could not be\nprinted.\n" + WU(err));
                return;
            }
            case W_QUIT:
                if (fwp) {  // back to the GEM Desktop it was started from
                    askSave([this] { pendingLook = TH_GEMDESK; });
                    return;
                }
                askSave([this] {
                    writing = false;
                    mbWrite.close();
                    for (auto& w : win)
                        if (w.open) load(w);
                });
                return;
            case W_UNDO: e.undo(); break;
            case W_CUT: if (e.hasSel()) A.cut(e); break;
            case W_COPY: if (e.hasSel()) A.copy(e); break;
            case W_PASTE: A.paste(e); break;
            case W_CLEAR: if (e.hasSel()) e.deleteSel(); break;
            case W_SELALL:
                e.docHome(false);
                e.startSel(false);
                e.docEnd(true);
                break;
            case W_FIND: findDialog(false); return;
            case W_REPLACE: findDialog(true); return;
            case W_FINDNEXT:
                if (e.find.text.empty()) findDialog(false);
                else if (!e.findNext()) note = U"Not found";
                break;
            case W_NORMAL: e.setAttr(A_FORMAT, false); break;
            case W_BOLD: e.toggleAttr(A_BOLD); break;
            case W_ITALIC: e.toggleAttr(A_ITALIC); break;
            case W_UNDER: e.toggleAttr(A_UNDER); break;
            case W_LEFT: e.setAlign(AL_LEFT); break;
            case W_CENTER: e.setAlign(AL_CENTER); break;
            case W_RIGHT: e.setAlign(AL_RIGHT); break;
            case W_JUSTIFY: e.setAlign(AL_JUSTIFY); break;
            case W_PAGE: e.hardPage(); break;
        }
    }
    void command(int id) {
        if (id == D_CALC || id == D_CLOCK) {
            if (writing) writeCommand(id);
            else deskCommand(id);
            return;
        }
        if (writing) writeCommand(id);
        else deskCommand(id);
    }

    // ---------------------------------------------------------------- keys
    bool altMenu(const Key& k) {
        if (!k.alt || k.ctrl || k.vk < 'A' || k.vk > 'Z') return false;
        gem::MenuBar& mb = curBar();
        for (int i = 0; i < (int)mb.menus.size(); ++i)
            if (!mb.menus[i].title.empty() && (char32_t)toupper((int)mb.menus[i].title[0]) == (char32_t)k.vk) {
                mb.openMenu(i);
                return true;
            }
        return false;
    }
    int cursorIn(int k) {
        GWin& w = win[k];
        for (int i = 0; i < (int)w.ents.size(); ++i)
            if (w.ents[i].sel) return i;
        return -1;
    }
    void selectOnly(int k, int i) {
        deselectAll();
        GWin& w = win[k];
        if (w.ents.empty()) return;
        i = std::clamp(i, 0, (int)w.ents.size() - 1);
        w.ents[i].sel = true;
        int r = i / std::max(1, w.cols);
        if (r < w.top) w.top = r;
        if (r >= w.top + w.rows) w.top = r - w.rows + 1;
    }
    void deskKey(const Key& k) {
        if (k.ctrl && k.vk == 'Q') {
            deskCommand(F_EXIT);
            return;
        }
        GWin& w = win[act];
        int cur = cursorIn(act);
        int cols = std::max(1, w.cols);
        switch (k.vk) {
            case VK_TAB:
                if (win[1 - act].open) act = 1 - act;
                return;
            case VK_LEFT: if (w.open) selectOnly(act, cur < 0 ? 0 : cur - 1); return;
            case VK_RIGHT: if (w.open) selectOnly(act, cur < 0 ? 0 : cur + 1); return;
            case VK_UP: if (w.open) selectOnly(act, cur < 0 ? 0 : cur - cols); return;
            case VK_DOWN: if (w.open) selectOnly(act, cur < 0 ? 0 : cur + cols); return;
            case VK_HOME: if (w.open) selectOnly(act, 0); return;
            case VK_END: if (w.open) selectOnly(act, (int)w.ents.size() - 1); return;
            case VK_PRIOR: w.top = std::max(0, w.top - w.rows); return;
            case VK_NEXT: w.top += w.rows; return;
            case VK_RETURN: deskCommand(F_OPEN); return;
            case VK_BACK:
            case VK_ESCAPE:
                if (w.open) up(act);
                return;
            case VK_DELETE: deskCommand(F_DELETE); return;
            case VK_F5:
                for (auto& ww : win)
                    if (ww.open) load(ww);
                return;
        }
    }
    void deskChar(char32_t ch) {
        // a letter selects the next item that starts with it
        GWin& w = win[act];
        if (!w.open || w.ents.empty() || ch < 32) return;
        char32_t u = ch >= U'a' && ch <= U'z' ? ch - 32 : ch;
        int n = (int)w.ents.size(), cur = cursorIn(act);
        for (int d = 1; d <= n; ++d) {
            int i = (cur + d + n) % n;
            char32_t f = w.ents[i].name.empty() ? 0 : (char32_t)towupper(w.ents[i].name[0]);
            if (f == u) {
                selectOnly(act, i);
                return;
            }
        }
    }
    void writeKey(const Key& k) {
        Editor& e = A.ed();
        bool sh = k.shift;
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: e.docHome(sh); return;
                case VK_END: e.docEnd(sh); return;
                case VK_RETURN: writeCommand(W_PAGE); return;
                case 'O': writeCommand(W_OPEN); return;
                case 'S': writeCommand(W_SAVE); return;
                case 'P': writeCommand(W_PRINT); return;
                case 'Q': writeCommand(W_QUIT); return;
                case 'Z': writeCommand(W_UNDO); return;
                case 'Y': if (fwp) writeCommand(W_DELLINE); return;
                case 'X': writeCommand(W_CUT); return;
                case 'C': case VK_INSERT: writeCommand(W_COPY); return;
                case 'V': writeCommand(W_PASTE); return;
                case 'A': writeCommand(W_SELALL); return;
                case 'F': writeCommand(W_FIND); return;
                case 'R': writeCommand(W_REPLACE); return;
                case 'N': writeCommand(W_NORMAL); return;
                case 'B': writeCommand(W_BOLD); return;
                case 'I': writeCommand(W_ITALIC); return;
                case 'U': writeCommand(W_UNDER); return;
            }
            return;
        }
        if (k.alt) return;
        note.clear();
        if (fwp && !k.ctrl && k.vk >= VK_F1 && k.vk <= VK_F10) {
            static const int fk[10] = {W_BOLD, W_UNDER, W_ITALIC, W_NORMAL, W_FIND, W_FINDNEXT, W_REPLACE, W_PAGE, W_SAVE, W_QUIT};
            writeCommand(fk[k.vk - VK_F1]);
            return;
        }
        switch (k.vk) {
            case VK_LEFT: e.left(sh); break;
            case VK_RIGHT: e.right(sh); break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_PRIOR: e.pageUp(tRows, sh); break;
            case VK_NEXT: e.pageDown(tRows, sh); break;
            case VK_RETURN: e.newline(); break;
            case VK_TAB: e.typeChar(U'\t'); break;
            case VK_BACK:
                if (e.hasSel()) e.deleteSel();
                else e.backspace();
                break;
            case VK_DELETE:
                if (sh) writeCommand(W_CUT);
                else if (e.hasSel()) e.deleteSel();
                else e.del();
                break;
            case VK_INSERT:
                if (sh) writeCommand(W_PASTE);
                else e.overwrite = !e.overwrite;
                break;
            case VK_F3: writeCommand(W_FINDNEXT); break;
            case VK_ESCAPE: e.selOn = false; break;
        }
    }

public:
    void onKey(const Key& k) override {
        onKey0(k);
        afterEvent();
    }
    void onChar(char32_t ch) override {
        onChar0(ch);
        afterEvent();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (fwp && writing && !dlg && !curBar().active() && ev == ME_DOWN && showFkeys && y >= fkY && y < fkY + fkH) {
            static const int fk[10] = {W_BOLD, W_UNDER, W_ITALIC, W_NORMAL, W_FIND, W_FINDNEXT, W_REPLACE, W_PAGE, W_SAVE, W_QUIT};
            for (int i = 0; i < (int)fkRects.size(); ++i)
                if (x >= fkRects[i].first && x < fkRects[i].first + fkRects[i].second) writeCommand(fk[i]);
            afterEvent();
            return;
        }
        onMouse0(x, y, ev);
        afterEvent();
    }
    void afterEvent() {
        if (pendingLook >= 0) {
            int id = pendingLook;
            pendingLook = -1;
            A.switchTheme(id);  // this look is gone: nothing may follow
        }
    }
    void onKey0(const Key& k) {
        if (dlg) {
            dlg->key(k);
            return;
        }
        gem::MenuBar& mb = curBar();
        if (int r = mb.key(k)) {
            if (r > 0) command(r);
            return;
        }
        if (altMenu(k)) return;
        if (accKey(k)) return;
        if (writing) writeKey(k);
        else deskKey(k);
    }
    void onChar0(char32_t ch) {
        if (dlg) {
            dlg->chr(ch);
            return;
        }
        if (curBar().active()) return;
        if (accChar(ch)) return;
        if (writing) {
            Editor& e = A.ed();
            if (e.hasSel()) e.deleteSel();
            e.selOn = false;
            e.typeChar(ch);
            note.clear();
            return;
        }
        deskChar(ch);
    }
    void onWheel(int lines) override {
        if (dlg) return;
        if (writing) {
            Editor& e = A.ed();
            e.top = std::clamp(e.top - lines * 3, 0, std::max(0, (int)e.lay.lines.size() - 1));
            follow = false;
            return;
        }
        GWin& w = win[act];
        w.top = std::max(0, w.top - lines);
    }
    void onMouse0(int x, int y, MouseEv ev) {
        if (dlg) {
            dlg->mouse(x, y, ev);
            return;
        }
        gem::MenuBar& mb = curBar();
        if (int r = mb.mouse(x, y, ev)) {
            if (r > 0) command(r);
            return;
        }
        if (accMouse(x, y, ev)) return;
        if (writing) writeMouse(x, y, ev);
        else deskMouse(x, y, ev);
    }

private:
    // ---------------------------------------------------------------- the mouse
    int scrollHit(GWin& w, int x, int y) {  // 0 no, 1 up arrow, 2 down arrow, 3 page up, 4 page down, 5 slider
        if (!w.visible || x < w.sbx || x >= w.x + w.w || y < w.wy || y >= w.wy + w.wh) return 0;
        if (y < w.wy + chh) return 1;
        if (y >= w.wy + w.wh - chh) return 2;
        int tht = w.wh - 2 * chh - 2 * p, ty = w.wy + chh + p;
        int total = std::max(w.totalRows, w.rows);
        int sh = std::max(chh / 2, tht * w.rows / std::max(1, total));
        int sy = ty + (total > w.rows ? (tht - sh) * w.top / std::max(1, total - w.rows) : 0);
        if (y < sy) return 3;
        if (y >= sy + sh) return 4;
        return 5;
    }
    int entAt(GWin& w, int x, int y) {
        if (!w.visible || x < w.wx || x >= w.wx + w.ww || y < w.wy || y >= w.wy + w.wh) return -1;
        int col = (x - w.wx - 2 * p) / std::max(1, w.cellW), row = (y - w.wy - p) / std::max(1, w.cellH);
        if (col < 0 || col >= w.cols || row < 0) return -1;
        int i = (w.top + row) * w.cols + col;
        if (i >= (int)w.ents.size()) return -1;
        if (!textView) {  // the icon itself or its label, not the space round it
            int cx0 = w.wx + 2 * p + col * w.cellW, cy0 = w.wy + p + row * w.cellH;
            int lx = x - cx0, ly = y - cy0;
            int lw = std::min(11, (int)w.ents[i].name.size()) * cw;
            bool onIcon = lx >= (w.cellW - 32 * p) / 2 && lx < (w.cellW + 32 * p) / 2 && ly < 26 * p;
            bool onLabel = ly >= 26 * p && ly < 26 * p + chh && std::abs(lx - w.cellW / 2) <= lw / 2 + p;
            if (!onIcon && !onLabel) return -1;
        }
        return i;
    }
    int winAt(int x, int y) {
        for (int k = 0; k < 2; ++k) {
            GWin& w = win[k];
            if (w.visible && x >= w.x && x < w.x + w.w && y >= w.y && y < w.y + w.h) return k;
        }
        return -1;
    }
    int diskAt(int x, int y) {
        for (int i = 0; i < (int)disks.size(); ++i) {
            auto& d = disks[i];
            if (x >= d.x && x < d.x + d.w && y >= d.y && y < d.y + d.h) return i;
        }
        return -1;
    }
    void deskMouse(int x, int y, MouseEv ev) {
        curX = x;
        curY = y;
        if (ev == ME_MOVE) {
            if (sbDrag >= 0) {
                GWin& w = win[sbDrag];
                int tht = w.wh - 2 * chh - 2 * p, ty = w.wy + chh + p;
                int total = std::max(w.totalRows, w.rows);
                if (tht > 0) w.top = std::clamp((y - ty) * total / tht - w.rows / 2, 0, std::max(0, total - w.rows));
                return;
            }
            if (down && !dragging && dragWin >= 0 && (std::abs(x - downX) > 4 * p || std::abs(y - downY) > 4 * p)) {
                dragging = true;
                // outlines of the selected icons in that window
                dragRects.clear();
                GWin& w = win[dragWin];
                for (int i = 0; i < (int)w.ents.size(); ++i) {
                    if (!w.ents[i].sel) continue;
                    int r = i / w.cols - w.top, col = i % w.cols;
                    if (r < 0 || r > w.rows) continue;
                    int cx0 = w.wx + 2 * p + col * w.cellW, cy0 = w.wy + p + r * w.cellH;
                    if (textView) dragRects.push_back({x - 16 * p, y - 12 * p + (int)dragRects.size() * 2 * p});
                    else dragRects.push_back({cx0 + (w.cellW - 32 * p) / 2, cy0 + 2 * p});
                }
            }
            return;
        }
        if (ev == ME_UP) {
            sbDrag = -1;
            if (dragging) drop(x, y);
            dragging = false;
            down = false;
            dragWin = -1;
            return;
        }
        if (ev != ME_DOWN && ev != ME_DBL && ev != ME_RDOWN) return;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        // the disk icons
        int di = diskAt(x, y);
        if (di >= 0) {
            if (ev == ME_DBL) {
                openDisk(disks[di].letter);
                return;
            }
            if (!shift) deselectAll();
            int slot = disks[di].letter ? disks[di].letter - L'A' : 26;
            diskSel[slot] = shift ? !diskSel[slot] : true;
            for (int i = 0; i < 27; ++i)
                if (!shift && i != slot) diskSel[i] = false;
            return;
        }
        int k = winAt(x, y);
        if (k < 0) {
            if (!shift) {
                deselectAll();
                for (auto& s : diskSel) s = false;
            }
            return;
        }
        GWin& w = win[k];
        if (k != act) act = k;
        int th = chh + 2 * p, bw = 2 * cw + 2 * p;
        if (y < w.y + th) {  // the title bar: the close box goes up a folder, the full box fills the desktop
            if (x < w.x + bw) up(k);
            else if (x >= w.x + w.w - bw) full = !full;
            return;
        }
        if (int s = scrollHit(w, x, y)) {
            switch (s) {
                case 1: w.top = std::max(0, w.top - 1); break;
                case 2: w.top += 1; break;
                case 3: w.top = std::max(0, w.top - w.rows); break;
                case 4: w.top += w.rows; break;
                case 5: sbDrag = k; break;
            }
            return;
        }
        int i = entAt(w, x, y);
        if (i < 0) {
            if (!shift) {
                deselectAll();
                for (auto& s : diskSel) s = false;
            }
            return;
        }
        if (ev == ME_DBL) {
            openEnt(k, i);
            return;
        }
        if (shift) w.ents[i].sel = !w.ents[i].sel;
        else if (!w.ents[i].sel) {
            deselectAll();
            for (auto& s : diskSel) s = false;
            w.ents[i].sel = true;
        }
        down = true;
        downX = x;
        downY = y;
        dragWin = k;
    }
    void drop(int x, int y) {
        std::vector<Sel> what;
        GWin& from = win[dragWin];
        for (int i = 0; i < (int)from.ents.size(); ++i)
            if (from.ents[i].sel) what.push_back({dragWin, i});
        if (what.empty()) return;
        int di = diskAt(x, y);
        if (di >= 0) {
            if (!disks[di].letter) {  // onto GEM Write: open the document there
                if (what.size() == 1 && !from.ents[what[0].i].dir) {
                    std::wstring err;
                    if (A.open(join(from.path, from.ents[what[0].i].name), 0, err)) startWrite();
                }
                return;
            }
            copyTo(what, std::wstring(1, disks[di].letter) + L":\\");
            return;
        }
        int k = winAt(x, y);
        if (k < 0) return;
        GWin& to = win[k];
        int i = entAt(to, x, y);
        if (i >= 0 && to.ents[i].dir && !to.ents[i].sel) {  // onto a folder
            copyTo(what, join(to.path, to.ents[i].name));
            return;
        }
        if (k != dragWin) copyTo(what, to.path);
    }
    void writeMouse(int x, int y, MouseEv ev) {
        Editor& e = A.ed();
        int th = chh + 2 * p, bw = 2 * cw + 2 * p, wy = mbH + 2 * p;
        if (ev == ME_DOWN && y >= wy && y < wy + th) {
            if (x < bw) writeCommand(W_QUIT);
            return;
        }
        if (x >= wsbx && y >= ty0 && y < ty0 + tH) {
            if (ev != ME_DOWN) return;
            int n = (int)e.lay.lines.size();
            if (y < ty0 + chh) e.top = std::max(0, e.top - 1);
            else if (y >= ty0 + tH - chh) e.top = std::min(std::max(0, n - 1), e.top + 1);
            else e.top = std::clamp((y - ty0 - chh) * n / std::max(1, tH - 2 * chh) - tRows / 2, 0, std::max(0, n - tRows));
            follow = false;
            return;
        }
        if (ev == ME_UP) {
            wDrag = false;
            return;
        }
        if (y < ty0 || y >= ty0 + tH) return;
        if (ev == ME_MOVE && !wDrag) return;
        int line = e.top + std::max(0, (y - ty0) / std::max(1, chh));
        int col = e.leftCol + std::max(0, (x - tx0 + cw / 2) / std::max(1, cw));
        line = std::clamp(line, 0, std::max(0, (int)e.lay.lines.size() - 1));
        Pos ps = e.lay.posAt(*e.doc, line, col);
        if (ev == ME_DOWN) {
            if (GetKeyState(VK_SHIFT) & 0x8000) e.moveTo(ps, true);
            else {
                e.moveTo(ps, false);
                e.startSel(false);
            }
            wDrag = true;
        } else if (ev == ME_MOVE) {
            e.moveTo(ps, true);
        } else if (ev == ME_DBL) {
            Pos a, b;
            e.moveTo(ps, false);
            if (e.wordAt(a, b)) {
                e.moveTo(a, false);
                e.startSel(false);
                e.moveTo(b, true);
            }
        }
    }
};

}  // namespace

Theme* makeGemDeskTheme(App& a) { return new GemDesk(a); }
Theme* makeFirstWordTheme(App& a) { return new GemDesk(a, true); }
