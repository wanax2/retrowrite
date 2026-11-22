// pctools.cpp - PC Tools Deluxe 6 (Central Point Software, 1990): PC Shell and the Desktop.
//
// PC Shell is the file manager: a pull-down menu bar, the drive line, the directory tree on the
// left and the current directory's files on the right, an information line and the function-key
// bar. Files are selected with Space (each gets its number in the order chosen) and then copied,
// moved, deleted, renamed, viewed, edited, opened or searched; the Disk, Options, Applications,
// Special and Tree menus hold the rest. It works on the real disks; deleted files go to the
// Recycle Bin.
//
// Ctrl+Space (or F4) opens the Desktop, the pop-up accessories:
//   Notepads          RetroWrite's document in a PC Tools editor (menulook.h)
//   Outlines          the same, with the outline of its headings (Ctrl-Shift-J)
//   Databases         dBASE files (.DBF, apps/db/core) in a browse or a form view
//   Appointment Scheduler  a month, the day's appointments and the to-do list - the same planner
//                     and to-do list as the OS/2 Productivity look (apps/prod/core)
//   Clipboard         the clipboard's text, pasted into the document on request
//   Calculators       algebraic (with a tape), financial, programmer's, scientific (apps/pctools/core)
//   Utilities         ASCII table, hotkeys, system information
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <fstream>
#include "menulook.h"
#include "pct.h"
#include "prod.h"
#include "vgafont.h"
#include "xbase.h"
#ifndef RW_FS
#define RW_FS(p) (p)  // the Linux build (linux/winlin.h) turns a Windows-style wide path into the real one
#endif

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::u32string padTo(std::u32string s, int w) {
    if (w <= 0) return U"";
    if ((int)s.size() > w) s.resize(w);
    return s + std::u32string(w - s.size(), U' ');
}
std::u32string padL(std::u32string s, int w) {
    if ((int)s.size() >= w) return s;
    return std::u32string(w - s.size(), U' ') + s;
}
std::wstring appDir(const wchar_t* sub) {
    PWSTR p = nullptr;
    std::wstring d;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) d = p;
    if (p) CoTaskMemFree(p);
    d += L"\\RetroWrite";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\";
    d += sub;
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
std::string readFile(const std::wstring& p) {
    std::ifstream f(RW_FS(p.c_str()), std::ios::binary);
    if (!f) return "";
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
bool writeFile(const std::wstring& p, const std::string& d) {
    std::ofstream f(RW_FS(p.c_str()), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << d;
    return (bool)f;
}
int today() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return t.wYear * 10000 + t.wMonth * 100 + t.wDay;
}
std::u32string fileDate(const FILETIME& ft, bool withTime) {
    FILETIME lt;
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&ft, &lt);
    FileTimeToSystemTime(&lt, &st);
    char b[32];
    if (withTime) snprintf(b, sizeof b, "%02d-%02d-%02d %2d:%02d%c", st.wMonth, st.wDay, st.wYear % 100, st.wHour % 12 == 0 ? 12 : st.wHour % 12,
                           st.wMinute, st.wHour < 12 ? 'a' : 'p');
    else snprintf(b, sizeof b, "%02d-%02d-%02d", st.wMonth, st.wDay, st.wYear % 100);
    return U8(b);
}
void setClipboard(const std::u32string& t) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    std::wstring w;
    for (char32_t c : t) {
        if (c == U'\n') w += L'\r';
        std::u32string one(1, c);
        w += toW(one);
    }
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (h) {
        memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        SetClipboardData(CF_UNICODETEXT, h);
    }
    CloseClipboard();
}

// ---------------------------------------------------------------- colours (PC Tools 6, colour)
const uint8_t cDesk = AT(LIGHTGRAY, BLUE), cFrame = AT(WHITE, BLUE), cTitle = AT(BLACK, CYAN), cTitleOff = AT(WHITE, BLUE);
const uint8_t cItem = AT(WHITE, BLUE), cSel = AT(BLACK, CYAN), cSelDim = AT(BLACK, LIGHTGRAY), cTag = AT(YELLOW, BLUE);
const uint8_t cTagSel = AT(YELLOW, CYAN), cDir = AT(LIGHTCYAN, BLUE), cBar = AT(BLACK, LIGHTGRAY), cBarHot = AT(RED, LIGHTGRAY);
const uint8_t cBarSel = AT(WHITE, BLACK), cBarSelHot = AT(YELLOW, BLACK), cFkNum = AT(WHITE, BLACK), cFkText = AT(BLACK, CYAN);
const uint8_t cInfo = AT(BLACK, CYAN), cMsg = AT(YELLOW, BLUE), cBox = AT(BLACK, LIGHTGRAY), cBoxTitle = AT(WHITE, RED);
const uint8_t cBoxHi = AT(WHITE, BLACK), cBoxKey = AT(RED, LIGHTGRAY), cInput = AT(BLACK, CYAN), cDim = AT(DARKGRAY, LIGHTGRAY);

void shadowBox(Screen& s, int x, int y, int w, int h, uint8_t at, const std::u32string& title, uint8_t titleAt, bool dbl = true) {
    s.fill(x, y, w, h, U' ', at);
    s.box(x, y, w, h, at, dbl);
    s.shadow(x, y, w, h);
    if (!title.empty()) {
        std::u32string t = U" " + title + U" ";
        s.text(x + std::max(1, (w - (int)t.size()) / 2), y, t, titleAt, w - 2);
    }
}

// ================================================================ Notepads: the document in a PC Tools editor
const std::vector<menulook::MMenu>& noteMenus() {
    using namespace menulook;
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~N~ew", "", C_NEW}, {"~L~oad...", "F3", C_OPEN}, {"~S~ave", "F2", C_SAVE}, {"Save ~A~s...", "", C_SAVEAS},
                    {nullptr, nullptr, 0}, {"~P~rint...", "", C_PRINT}, {"~I~nsert file...", "", C_INSERTFILE}}},
        {"~E~dit", {{"~M~ark block", "F7", C_MARK}, {"Cu~t~", "Shift+Del", C_CUT}, {"~C~opy", "Ctrl+Ins", C_COPY}, {"~P~aste", "Shift+Ins", C_PASTE},
                    {"~D~elete line", "Ctrl+Y", C_DELLINE}, {"~U~ndo", "Ctrl+Z", C_UNDO}}},
        {"~S~earch", {{"~F~ind...", "F5", C_FIND}, {"Find ~a~gain", "F6", C_AGAIN}, {"~R~eplace...", "", C_REPLACE}, {"~G~o to line...", "Ctrl+G", C_GOTO}}},
        {"~C~ontrols", {{"~W~ord wrap", "", C_WRAP}, {"~S~pelling...", "", C_SPELL}, {"~T~hesaurus...", "", C_THES}, {"Wor~d~ count", "", C_WORDS},
                        {nullptr, nullptr, 0}, {"~O~ptions...", "", C_OPTIONS}}},
    };
    return m;
}
const menulook::HelpItem kNoteHelp[] = {
    {nullptr, "NOTEPADS", -1, 0},
    {"F10 or Alt", "The menus", menulook::C_MENU, 0},
    {"F2", "Save", menulook::C_SAVE, 0},
    {"F3", "Load a file", menulook::C_OPEN, 0},
    {"F5 / F6", "Find / find again", menulook::C_FIND, 0},
    {"F7", "Mark a block", menulook::C_MARK, 0},
    {"Shift+Del", "Cut", menulook::C_CUT, 0},
    {"Ctrl+Ins", "Copy", menulook::C_COPY, 0},
    {"Shift+Ins", "Paste", menulook::C_PASTE, 0},
    {"Ctrl+Y", "Delete the line", menulook::C_DELLINE, 'Y'},
    {"Ctrl+Z", "Undo", menulook::C_UNDO, 'Z'},
    {"Esc", "Back to the Desktop", menulook::C_NONE, 0},
};
const menulook::Brand kNoteBrand = {menulook::K_PCTOOLS, "pctnote.", kNoteHelp, (int)(sizeof(kNoteHelp) / sizeof(kNoteHelp[0])),
                                    "Notepads Keys", "Notepads", "Esc=Exit  F1=Help  F10=Menu",
                                    "PC Tools Notepads - look", "after PC Tools Deluxe 6 (1990)", "About", &noteMenus()};

class NotepadLook : public menulook::MenuLook {
public:
    explicit NotepadLook(App& a, bool outline) : MenuLook(a, kNoteBrand), outlines(outline) { msg.clear(); }
    const wchar_t* name() const override { return L"PC Tools Notepads"; }
    bool outlines;

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 1;
        y = 3;
        w = W - 2;
        h = H - 5;
    }
    bool altLetter(int vk) override { return menuByLetter(vk); }
    bool fkey(int n, const Key& k) override {
        using namespace menulook;
        if (k.shift || k.ctrl || k.alt) return false;
        switch (n) {
            case 2: run(C_SAVE); return true;
            case 3: run(C_OPEN); return true;
            case 5: run(C_FIND); return true;
            case 6: run(C_AGAIN); return true;
            case 7: run(C_MARK); return true;
        }
        return false;
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        Editor& e = E();
        drawMenuBar(s, modal == menulook::MD_MENU);
        s.fill(0, 1, W, 1, U' ', cTitle);
        std::u32string t = std::u32string(outlines ? U"Outlines" : U"Notepads") + U" - " +
                           (e.doc->path.empty() ? std::u32string(U"UNTITLED") : upper(docName(e))) + (e.doc->dirty ? U" *" : U"");
        s.text(std::max(0, (W - (int)t.size()) / 2), 1, t, cTitle);
        s.text(W - 18, 1, U"PC Tools Desktop", cTitle);
        s.box(0, 2, W, H - 3, P.frame, false);
    }
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cInfo);
        Editor& e = E();
        char pos[48];
        snprintf(pos, sizeof pos, "Line: %d  Col: %d  %s", e.cur.p + 1, e.curCol() + 1, e.overwrite ? "OVR" : "INS");
        std::u32string right = U(pos);
        s.text(W - (int)right.size() - 1, y, right, cInfo);
        std::u32string left = !msg.empty() ? msg : U(B->welcome);
        s.text(1, y, left, cInfo, W - (int)right.size() - 3);
    }
};

// ================================================================ PC Shell's directory tree
struct Dir {
    std::wstring name;            // "C:\" for a root
    Dir* parent = nullptr;
    std::vector<std::unique_ptr<Dir>> kids;
    bool scanned = false, open = false;
    std::wstring path() const {
        if (!parent) return name;
        std::wstring p = parent->path();
        if (p.back() != L'\\') p += L'\\';
        return p + name;
    }
    int depth() const { return parent ? parent->depth() + 1 : 0; }
};
struct FileEnt {
    std::wstring name;
    unsigned long long size = 0;
    FILETIME mtime{};
    DWORD attr = 0;
    int selOrder = 0;             // 0 = not selected; else the order it was chosen in
    bool dir() const { return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0; }
};

struct MenuDef {
    const char32_t* label;
    std::vector<std::pair<const char32_t*, int>> items;  // label ("" = separator), command
};

enum Cmd {
    X_NONE = 0,
    // File
    X_COPY, X_MOVE, X_DELETE, X_RENAME, X_VIEW, X_EDIT, X_OPEN, X_RUN, X_ATTR, X_FINDTEXT, X_SELALL, X_UNSELALL, X_EXIT,
    // Disk
    X_DISKINFO, X_SEARCH, X_DRIVE, X_MKDIR, X_RENDIR, X_RMDIR,
    // Options
    X_BRIEF, X_SORTNAME, X_SORTEXT, X_SORTSIZE, X_SORTDATE, X_HIDDEN,
    // Applications
    X_DESKTOP, X_DOS, X_LOOKS,
    // Special
    X_SYSINFO, X_UNDELETE, X_MEMORY,
    // Tree
    X_EXPAND, X_COLLAPSE, X_REFRESH,
    // Help
    X_KEYS, X_RWHELP, X_ABOUT,
};

const std::vector<MenuDef>& shellMenus() {
    static const std::vector<MenuDef> m = {
        {U"File", {{U"Copy file(s)    C", X_COPY}, {U"Move file(s)    M", X_MOVE}, {U"Delete file(s)  D", X_DELETE},
                   {U"Rename file     R", X_RENAME}, {U"", 0}, {U"View file       V", X_VIEW}, {U"Edit file       E", X_EDIT},
                   {U"Open (Windows)  O", X_OPEN}, {U"Run program     X", X_RUN}, {U"Attributes      A", X_ATTR},
                   {U"Search files for text  S", X_FINDTEXT}, {U"", 0}, {U"Select all", X_SELALL}, {U"Unselect all   F8", X_UNSELALL},
                   {U"", 0}, {U"Exit PC Shell  F3", X_EXIT}}},
        {U"Disk", {{U"Disk information", X_DISKINFO}, {U"Search disk for files  F7", X_SEARCH}, {U"Change drive  Ctrl+letter", X_DRIVE},
                   {U"", 0}, {U"Make directory", X_MKDIR}, {U"Rename directory", X_RENDIR}, {U"Remove directory", X_RMDIR}}},
        {U"Options", {{U"Brief / long display  F5", X_BRIEF}, {U"", 0}, {U"Sort by name  F6", X_SORTNAME}, {U"Sort by extension", X_SORTEXT},
                      {U"Sort by size", X_SORTSIZE}, {U"Sort by date", X_SORTDATE}, {U"", 0}, {U"Show hidden files", X_HIDDEN}}},
        {U"Applications", {{U"PC Tools Desktop  Ctrl+Space", X_DESKTOP}, {U"DOS command prompt", X_DOS}, {U"RetroWrite looks", X_LOOKS}}},
        {U"Special", {{U"System information", X_SYSINFO}, {U"Memory", X_MEMORY}, {U"Undelete (Recycle Bin)", X_UNDELETE}}},
        {U"Tree", {{U"Expand branch  +", X_EXPAND}, {U"Collapse branch  -", X_COLLAPSE}, {U"Re-read the tree", X_REFRESH}}},
        {U"Help", {{U"Keys  F1", X_KEYS}, {U"RetroWrite help  F2", X_RWHELP}, {U"", 0}, {U"About PC Shell", X_ABOUT}}},
    };
    return m;
}

}  // namespace

namespace {

struct ShellState {
    std::unique_ptr<Dir> root;
    Dir* cur = nullptr;
    int sortBy = 0;               // 0 name, 1 extension, 2 size, 3 date
    bool brief = false, hidden = false;
};
ShellState& SS() {
    static ShellState s;
    return s;
}

class PCTools : public LookBase {
public:
    explicit PCTools(App& a) : LookBase(a), S(SS()) {
        if (!S.root) {
            std::wstring start = A.cwd();
            if (start.size() < 3 || start[1] != L':') start = L"C:\\";
            logDrive(start);
        } else {
            buildVis();
            loadFiles();
        }
    }
    ~PCTools() override { np.reset(); }
    const wchar_t* name() const override { return L"PC Tools"; }
    bool idle() const override {
        if (np) return np->idle();
        return pr.type == Prompt::NONE && menu < 0 && boxLines.empty() && !inDesk && !viewing && !searching;
    }
    bool requestClose() override {
        exitCheck();
        return false;
    }

    void draw(Screen& s) override;
    void onKey(const Key& k) override;
    void onChar(char32_t c) override;
    void onMouse(int x, int y, MouseEv ev) override;
    void onWheel(int lines) override;

private:
    ShellState& S;
    // the shell
    std::vector<Dir*> vis;
    int tsel = 0, ttop = 0;
    std::vector<FileEnt> files;
    int fsel = 0, ftop = 0, nextOrder = 1;
    int focus = 1;                // 0 the tree, 1 the files
    int menu = -1, mitem = 0;     // the open pull-down
    bool menuBarFocus = false;
    // a box of text (information, help); any key closes it
    std::u32string boxTitle;
    std::vector<std::u32string> boxLines;
    int boxTop = 0;
    // a list to pick from (search results)
    std::vector<std::u32string> pickItems;
    std::function<void(int)> pickDone;
    int pickSel = 0, pickTop = 0;
    // the quick viewer
    bool viewing = false, viewHex = false;
    std::vector<std::u32string> viewLines;
    std::string viewData;
    int viewTop = 0;
    std::wstring viewName;
    // disk search
    bool searching = false;
    prod::Seek seek;
    // geometry of the last draw
    int treeX = 0, treeW = 26, listX = 26, listW = 54, boxY = 2, boxH = 20;
    std::vector<int> menuX;

    // the desktop
    bool inDesk = false;
    int deskSel = 0, subSel = 0;
    enum DeskMod { DM_MENU, DM_CALCS, DM_UTILS, DM_ALG, DM_FIN, DM_PROG, DM_SCI, DM_SCHED, DM_DB, DM_CLIP, DM_ASCII, DM_HOTKEYS };
    int dm = DM_MENU;
    std::unique_ptr<NotepadLook> np;
    prod::Calc alg;
    pct::Tvm tvm;
    int finSel = 0;
    std::u32string finEntry;
    pct::Prog prog;
    std::u32string sciLine;
    std::vector<std::pair<std::u32string, std::u32string>> sciHist;
    double sciAns = 0;
    bool sciDeg = true;
    // scheduler
    prod::Planner planner;
    prod::TodoList todo;
    int schDate = 0, schPane = 1, schSlot = 0, schTodo = 0;
    std::vector<std::pair<int, int>> schRows;  // (time or -1, planner index or -1)
    // database
    xb::Table db;
    std::wstring dbPath;
    int dbRec = 1, dbField = 0, dbTop = 0;
    bool dbForm = false;
    int asciiSel = 65;
    int clipTop = 0;

    // ---------------------------------------------------------------- the tree and the files
    void scan(Dir* d) {
        if (d->scanned) return;
        d->scanned = true;
        d->kids.clear();
        std::wstring p = d->path();
        if (p.back() != L'\\') p += L'\\';
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((p + L"*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) return;
        std::vector<std::wstring> names;
        do {
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
            if (!S.hidden && (f.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
            if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            names.push_back(f.cFileName);
        } while (FindNextFileW(h, &f));
        FindClose(h);
        std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
        for (auto& n : names) {
            auto k = std::make_unique<Dir>();
            k->name = n;
            k->parent = d;
            d->kids.push_back(std::move(k));
        }
    }
    void logDrive(const std::wstring& path) {
        S.root = std::make_unique<Dir>();
        S.root->name = path.substr(0, 2) + L"\\";
        S.root->open = true;
        scan(S.root.get());
        S.cur = S.root.get();
        // open the tree down to the path
        std::wstring rest = path.size() > 3 ? path.substr(3) : L"";
        Dir* d = S.root.get();
        size_t a = 0;
        while (a < rest.size()) {
            size_t e = rest.find(L'\\', a);
            std::wstring seg = rest.substr(a, e == std::wstring::npos ? std::wstring::npos : e - a);
            Dir* next = nullptr;
            for (auto& k : d->kids)
                if (!_wcsicmp(k->name.c_str(), seg.c_str())) next = k.get();
            if (!next) break;
            d->open = true;
            scan(next);
            d = next;
            if (e == std::wstring::npos) break;
            a = e + 1;
        }
        d->open = true;
        S.cur = d;
        buildVis();
        loadFiles();
    }
    void buildVis() {
        vis.clear();
        std::function<void(Dir*)> walk = [&](Dir* d) {
            vis.push_back(d);
            if (d->open) {
                scan(d);
                for (auto& k : d->kids) walk(k.get());
            }
        };
        if (S.root) walk(S.root.get());
        tsel = 0;
        for (int i = 0; i < (int)vis.size(); ++i)
            if (vis[i] == S.cur) tsel = i;
    }
    void sortFiles() {
        int by = S.sortBy;
        std::stable_sort(files.begin(), files.end(), [by](const FileEnt& a, const FileEnt& b) {
            auto ext = [](const std::wstring& n) {
                size_t d = n.rfind(L'.');
                return d == std::wstring::npos ? std::wstring() : n.substr(d + 1);
            };
            switch (by) {
                case 1: {
                    int c = _wcsicmp(ext(a.name).c_str(), ext(b.name).c_str());
                    if (c) return c < 0;
                    break;
                }
                case 2: if (a.size != b.size) return a.size > b.size; break;
                case 3: if (CompareFileTime(&a.mtime, &b.mtime)) return CompareFileTime(&a.mtime, &b.mtime) > 0; break;
            }
            return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
        });
    }
    void loadFiles() {
        files.clear();
        fsel = ftop = 0;
        nextOrder = 1;
        if (!S.cur) return;
        std::wstring p = S.cur->path();
        if (p.back() != L'\\') p += L'\\';
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((p + L"*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (!S.hidden && (f.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
            FileEnt e;
            e.name = f.cFileName;
            e.size = (unsigned long long)f.nFileSizeHigh << 32 | f.nFileSizeLow;
            e.mtime = f.ftLastWriteTime;
            e.attr = f.dwFileAttributes;
            files.push_back(e);
        } while (FindNextFileW(h, &f));
        FindClose(h);
        sortFiles();
    }
    void goDir(Dir* d) {
        S.cur = d;
        for (int i = 0; i < (int)vis.size(); ++i)
            if (vis[i] == d) tsel = i;
        loadFiles();
    }
    std::wstring curPath() const {
        std::wstring p = S.cur ? S.cur->path() : L"C:\\";
        return p;
    }
    std::wstring filePath(const FileEnt& f) const {
        std::wstring p = curPath();
        if (p.back() != L'\\') p += L'\\';
        return p + f.name;
    }
    // the files a command works on: the selected ones in order, or the one at the cursor
    std::vector<int> targets() const {
        std::vector<std::pair<int, int>> sel;
        for (int i = 0; i < (int)files.size(); ++i)
            if (files[i].selOrder) sel.push_back({files[i].selOrder, i});
        std::sort(sel.begin(), sel.end());
        std::vector<int> v;
        for (auto& p : sel) v.push_back(p.second);
        if (v.empty() && !files.empty()) v.push_back(std::clamp(fsel, 0, (int)files.size() - 1));
        return v;
    }
    void toggleSel(int i) {
        if (i < 0 || i >= (int)files.size()) return;
        FileEnt& f = files[i];
        if (f.selOrder) {  // later numbers move down
            int o = f.selOrder;
            f.selOrder = 0;
            for (auto& g : files)
                if (g.selOrder > o) --g.selOrder;
            --nextOrder;
        } else f.selOrder = nextOrder++;
    }
    void unselectAll() {
        for (auto& f : files) f.selOrder = 0;
        nextOrder = 1;
    }
    void showBox(const std::u32string& title, std::vector<std::u32string> lines) {
        boxTitle = title;
        boxLines = std::move(lines);
        boxTop = 0;
    }

    // ---------------------------------------------------------------- commands
    void command(int c) {
        std::vector<int> t = targets();
        int n = (int)t.size();
        auto plural = [&](int k) { return U8(std::to_string(k)) + (k == 1 ? U" file" : U" files"); };
        switch (c) {
            case X_COPY:
            case X_MOVE: {
                if (!n) return error("No files here");
                bool mv = c == X_MOVE;
                ask(std::u32string(mv ? U"Move " : U"Copy ") + plural(n) + U" to: ", fromW(curPath()), [this, t, mv](const std::u32string& to0) {
                    std::wstring to = toW(to0);
                    if (to.empty()) return;
                    if (to.size() == 2 && to[1] == L':') to += L'\\';
                    DWORD a = GetFileAttributesW(to.c_str());
                    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
                        if (t.size() > 1) return error("Copy several files to a directory");
                    }
                    bool toDir = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
                    int exist = 0;
                    for (int i : t) {
                        std::wstring dst = toDir ? (to.back() == L'\\' ? to : to + L'\\') + files[i].name : to;
                        if (GetFileAttributesW(dst.c_str()) != INVALID_FILE_ATTRIBUTES) ++exist;
                    }
                    auto go = [this, t, to, toDir, mv](bool replace) {
                        int ok = 0;
                        for (int i : t) {
                            std::wstring src = filePath(files[i]);
                            std::wstring dst = toDir ? (to.back() == L'\\' ? to : to + L'\\') + files[i].name : to;
                            if (!_wcsicmp(src.c_str(), dst.c_str())) continue;
                            BOOL r = mv ? MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_COPY_ALLOWED | (replace ? MOVEFILE_REPLACE_EXISTING : 0))
                                        : CopyFileW(src.c_str(), dst.c_str(), !replace);
                            if (r) ++ok;
                        }
                        loadFiles();
                        say(U8(std::to_string(ok)) + (mv ? U" file(s) moved" : U" file(s) copied"));
                    };
                    if (exist) askYN(U8(std::to_string(exist)) + U" file(s) already there. Replace (Y/N)? ", [go](bool y) { go(y); });
                    else go(false);
                });
                return;
            }
            case X_DELETE: {
                if (!n) return error("No files here");
                askYN(U"Delete " + plural(n) + U" (to the Recycle Bin) (Y/N)? ", [this, t](bool y) {
                    if (!y) return;
                    std::wstring list;
                    for (int i : t) {
                        list += filePath(files[i]);
                        list += L'\0';
                    }
                    list += L'\0';
                    SHFILEOPSTRUCTW op{};
                    op.wFunc = FO_DELETE;
                    op.pFrom = list.c_str();
                    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
                    int r = SHFileOperationW(&op);
                    loadFiles();
                    say(r == 0 ? U"Deleted" : U"Some files could not be deleted");
                });
                return;
            }
            case X_RENAME: {
                if (files.empty()) return;
                int i = std::clamp(fsel, 0, (int)files.size() - 1);
                ask(U"Rename " + fromW(files[i].name) + U" to: ", fromW(files[i].name), [this, i](const std::u32string& nn) {
                    if (nn.empty()) return;
                    std::wstring dst = curPath();
                    if (dst.back() != L'\\') dst += L'\\';
                    dst += toW(nn);
                    if (!MoveFileExW(filePath(files[i]).c_str(), dst.c_str(), 0)) return error("The file could not be renamed");
                    loadFiles();
                });
                return;
            }
            case X_VIEW: openViewer(); return;
            case X_EDIT: {
                if (files.empty()) return;
                std::wstring err;
                std::wstring p = filePath(files[std::clamp(fsel, 0, (int)files.size() - 1)]);
                if (!A.open(p, 0, err)) return error(err);
                enterDesk();
                np = std::make_unique<NotepadLook>(A, false);
                np->onActivate();
                return;
            }
            case X_OPEN:
                if (!files.empty()) A.openWithShell(filePath(files[std::clamp(fsel, 0, (int)files.size() - 1)]));
                return;
            case X_RUN: {
                if (files.empty()) return;
                std::wstring p = filePath(files[std::clamp(fsel, 0, (int)files.size() - 1)]);
                ask(U"Run " + fromW(files[std::clamp(fsel, 0, (int)files.size() - 1)].name) + U" with parameters: ", U"",
                    [this, p](const std::u32string& args) {
                        HINSTANCE h = ShellExecuteW(nullptr, L"open", p.c_str(), args.empty() ? nullptr : toW(args).c_str(), curPath().c_str(), SW_SHOWNORMAL);
                        if ((INT_PTR)h <= 32) error("The program could not be run");
                    });
                return;
            }
            case X_ATTR: attrLoop(); return;
            case X_FINDTEXT: {
                ask(U"Search " + (std::count_if(files.begin(), files.end(), [](const FileEnt& f) { return f.selOrder > 0; }) ? std::u32string(U"selected") : std::u32string(U"all")) +
                        U" files for: ",
                    U"", [this](const std::u32string& txt) {
                        if (txt.empty()) return;
                        std::string low = prod::lower(S8(txt));
                        bool onlySel = std::any_of(files.begin(), files.end(), [](const FileEnt& f) { return f.selOrder > 0; });
                        std::vector<int> hits;
                        for (int i = 0; i < (int)files.size(); ++i) {
                            if (onlySel && !files[i].selOrder) continue;
                            if (files[i].size > (8u << 20)) continue;
                            std::string d = prod::lower(readFile(filePath(files[i])));
                            if (d.find(low) != std::string::npos) hits.push_back(i);
                        }
                        unselectAll();
                        for (int i : hits) files[i].selOrder = nextOrder++;
                        if (!hits.empty()) fsel = hits[0];
                        say(U8(std::to_string(hits.size())) + U" file(s) contain \"" + txt + U"\" - they are selected");
                    });
                return;
            }
            case X_SELALL:
                unselectAll();
                for (auto& f : files) f.selOrder = nextOrder++;
                return;
            case X_UNSELALL: unselectAll(); return;
            case X_EXIT: exitCheck(); return;
            case X_DISKINFO: diskInfo(); return;
            case X_SEARCH:
                ask(U"Search the disk for files named: ", U"*.TXT", [this](const std::u32string& pat) {
                    if (pat.empty()) return;
                    seek.start({S8(fromW(S.root->name))}, S8(pat), "");
                    searching = true;
                });
                return;
            case X_DRIVE:
                askKey(U"Change to drive (letter): ", [this](char32_t c) {
                    if (c >= U'A' && c <= U'Z') changeDrive((char)c);
                });
                return;
            case X_MKDIR:
                ask(U"Make directory in " + fromW(curPath()) + U": ", U"", [this](const std::u32string& nm) {
                    if (nm.empty()) return;
                    std::wstring p = curPath();
                    if (p.back() != L'\\') p += L'\\';
                    if (!CreateDirectoryW((p + toW(nm)).c_str(), nullptr)) return error("The directory could not be made");
                    S.cur->scanned = false;
                    S.cur->open = true;
                    scan(S.cur);
                    buildVis();
                });
                return;
            case X_RENDIR:
                if (!S.cur || !S.cur->parent) return error("The root cannot be renamed");
                ask(U"Rename directory to: ", fromW(S.cur->name), [this](const std::u32string& nm) {
                    if (nm.empty()) return;
                    std::wstring p = S.cur->parent->path();
                    if (p.back() != L'\\') p += L'\\';
                    if (!MoveFileExW(S.cur->path().c_str(), (p + toW(nm)).c_str(), 0)) return error("The directory could not be renamed");
                    S.cur->name = toW(nm);
                    buildVis();
                });
                return;
            case X_RMDIR:
                if (!S.cur || !S.cur->parent) return error("The root cannot be removed");
                askYN(U"Remove directory " + fromW(S.cur->name) + U" (Y/N)? ", [this](bool y) {
                    if (!y) return;
                    if (!RemoveDirectoryW(S.cur->path().c_str())) return error("Only an empty directory can be removed");
                    Dir* par = S.cur->parent;
                    par->scanned = false;
                    scan(par);
                    S.cur = par;
                    buildVis();
                    loadFiles();
                });
                return;
            case X_BRIEF: S.brief = !S.brief; return;
            case X_SORTNAME: case X_SORTEXT: case X_SORTSIZE: case X_SORTDATE:
                S.sortBy = c - X_SORTNAME;
                sortFiles();
                say(std::u32string(U"Sorted by ") + (S.sortBy == 0 ? U"name" : S.sortBy == 1 ? U"extension" : S.sortBy == 2 ? U"size" : U"date"));
                return;
            case X_HIDDEN:
                S.hidden = !S.hidden;
                say(S.hidden ? U"Hidden and system files are shown" : U"Hidden and system files are not shown");
                refreshTree();
                return;
            case X_DESKTOP: enterDesk(); return;
            case X_DOS:
                A.setCwd(curPath());
                A.runCommand(L"ver");
                return;
            case X_LOOKS: A.openLookPicker(); return;
            case X_SYSINFO: sysInfo(); return;
            case X_MEMORY: memInfo(); return;
            case X_UNDELETE: ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL); return;
            case X_EXPAND:
                if (S.cur) {
                    std::function<void(Dir*, int)> all = [&](Dir* d, int lvl) {
                        d->open = true;
                        scan(d);
                        if (lvl < 2)
                            for (auto& k : d->kids) all(k.get(), lvl + 1);
                    };
                    all(S.cur, 0);
                    buildVis();
                }
                return;
            case X_COLLAPSE:
                if (S.cur) {
                    S.cur->open = false;
                    buildVis();
                }
                return;
            case X_REFRESH: refreshTree(); return;
            case X_KEYS: keysHelp(); return;
            case X_RWHELP: A.openHelp(); return;
            case X_ABOUT:
                showBox(U"About PC Shell", {U"", U"  PC Shell", U"  after PC Tools Deluxe 6 (Central Point Software, 1990)", U"",
                                            U"  A RetroWrite look. It works on your real disks;", U"  deleted files go to the Recycle Bin.", U""});
                return;
        }
    }
    void refreshTree() {
        std::wstring p = curPath();
        logDrive(p);
    }
    void changeDrive(char d) {
        if (!(GetLogicalDrives() >> (d - 'A') & 1)) return error("No such drive");
        std::wstring r = std::wstring(1, (wchar_t)d) + L":\\";
        logDrive(r);
        say(U"Drive " + std::u32string(1, (char32_t)d) + U":");
    }
    void attrLoop() {
        if (files.empty()) return;
        int i = std::clamp(fsel, 0, (int)files.size() - 1);
        DWORD a = files[i].attr;
        std::u32string st = std::u32string(U"Attributes of ") + fromW(files[i].name) + U": " + ((a & FILE_ATTRIBUTE_READONLY) ? U"R" : U"-") +
                            ((a & FILE_ATTRIBUTE_HIDDEN) ? U"H" : U"-") + ((a & FILE_ATTRIBUTE_SYSTEM) ? U"S" : U"-") +
                            ((a & FILE_ATTRIBUTE_ARCHIVE) ? U"A" : U"-") + U"   R H S A toggles, Enter done: ";
        askKey(st, [this, i](char32_t c) {
            DWORD bit = c == U'R' ? FILE_ATTRIBUTE_READONLY : c == U'H' ? FILE_ATTRIBUTE_HIDDEN : c == U'S' ? FILE_ATTRIBUTE_SYSTEM
                                                                                          : c == U'A' ? FILE_ATTRIBUTE_ARCHIVE : 0;
            if (!bit) return;
            DWORD na = files[i].attr ^ bit;
            if (!SetFileAttributesW(filePath(files[i]).c_str(), na & ~FILE_ATTRIBUTE_DIRECTORY)) return error("The attributes could not be changed");
            files[i].attr = na;
            attrLoop();
        });
    }
    void openViewer() {
        if (files.empty()) return;
        const FileEnt& f = files[std::clamp(fsel, 0, (int)files.size() - 1)];
        std::ifstream in(RW_FS(filePath(f).c_str()), std::ios::binary);
        viewData.assign(65536, '\0');
        in.read(&viewData[0], (std::streamsize)viewData.size());
        viewData.resize((size_t)in.gcount());
        viewName = f.name;
        size_t nul = viewData.find('\0');
        viewHex = nul != std::string::npos;
        buildView();
        viewing = true;
        viewTop = 0;
    }
    void buildView() {
        viewLines.clear();
        if (viewHex) {
            for (size_t a = 0; a < viewData.size(); a += 16) {
                char b[16];
                snprintf(b, sizeof b, "%06X ", (unsigned)a);
                std::u32string l = U8(b);
                std::u32string asc;
                for (size_t i = 0; i < 16; ++i) {
                    if (a + i < viewData.size()) {
                        unsigned char ch = (unsigned char)viewData[a + i];
                        snprintf(b, sizeof b, "%02X ", ch);
                        l += U8(b);
                        asc += ch < 32 ? U'.' : fromCodepage(std::string(1, (char)ch), 437)[0];
                    } else l += U"   ";
                }
                viewLines.push_back(l + U" " + asc);
            }
            return;
        }
        bool valid = true;
        std::u32string t = fromUtf8(viewData, &valid);
        if (!valid) t = fromCodepage(viewData, 1252);
        std::u32string cur;
        for (char32_t ch : t) {
            if (ch == U'\n') {
                viewLines.push_back(cur);
                cur.clear();
            } else if (ch == U'\t') {
                do cur += U' ';
                while (cur.size() % 8);
            } else if (ch != U'\r') cur += ch;
        }
        if (!cur.empty()) viewLines.push_back(cur);
    }
    void diskInfo() {
        std::wstring root = S.root ? S.root->name : L"C:\\";
        wchar_t label[MAX_PATH + 1] = {}, fs[64] = {};
        DWORD serial = 0, maxLen = 0, flags = 0;
        GetVolumeInformationW(root.c_str(), label, MAX_PATH, &serial, &maxLen, &flags, fs, 64);
        ULARGE_INTEGER freeB{}, total{}, totalFree{};
        GetDiskFreeSpaceExW(root.c_str(), &freeB, &total, &totalFree);
        DWORD spc = 0, bps = 0, fc = 0, tc = 0;
        GetDiskFreeSpaceW(root.c_str(), &spc, &bps, &fc, &tc);
        char b[96];
        std::vector<std::u32string> L;
        L.push_back(U"");
        L.push_back(U"  Volume label:     " + (label[0] ? fromW(label) : std::u32string(U"(none)")));
        snprintf(b, sizeof b, "  Serial number:    %04X-%04X", (unsigned)(serial >> 16), (unsigned)(serial & 0xFFFF));
        L.push_back(U8(b));
        L.push_back(U"  File system:      " + fromW(fs));
        L.push_back(U"");
        L.push_back(U"  " + padL(U8(pct::commas(total.QuadPart)), 18) + U"  bytes total disk space");
        L.push_back(U"  " + padL(U8(pct::commas(total.QuadPart - totalFree.QuadPart)), 18) + U"  bytes in use");
        L.push_back(U"  " + padL(U8(pct::commas(totalFree.QuadPart)), 18) + U"  bytes available");
        L.push_back(U"");
        L.push_back(U"  " + padL(U8(pct::commas((unsigned long long)spc * bps)), 18) + U"  bytes in each cluster");
        L.push_back(U"  " + padL(U8(pct::commas(tc)), 18) + U"  clusters on the disk");
        L.push_back(U"");
        showBox(U"Disk Information - " + fromW(root), L);
    }
    void sysInfo() {
        std::vector<std::u32string> L;
        char b[160];
        L.push_back(U"");
        // Windows' version, as the DOS version line of the original
        typedef LONG(WINAPI * RtlGetVersionT)(OSVERSIONINFOW*);
        OSVERSIONINFOW vi{};
        vi.dwOSVersionInfoSize = sizeof vi;
        if (auto f = (RtlGetVersionT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")) f(&vi);
        snprintf(b, sizeof b, "  Operating system:   Windows %lu.%lu (build %lu)", vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber);
        L.push_back(U8(b));
        wchar_t cn[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD cl = MAX_COMPUTERNAME_LENGTH + 1;
        GetComputerNameW(cn, &cl);
        L.push_back(U"  Computer name:      " + fromW(cn));
        // the processor
        wchar_t cpu[256] = {};
        DWORD sz = sizeof cpu, ty = 0;
        HKEY k;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &k) == ERROR_SUCCESS) {
            RegQueryValueExW(k, L"ProcessorNameString", nullptr, &ty, (BYTE*)cpu, &sz);
            RegCloseKey(k);
        }
        std::u32string cpuName = fromW(cpu);
        while (!cpuName.empty() && cpuName[0] == U' ') cpuName.erase(0, 1);
        L.push_back(U"  Processor:          " + (cpuName.empty() ? std::u32string(U"(unknown)") : cpuName));
        SYSTEM_INFO si;
        GetNativeSystemInfo(&si);
        snprintf(b, sizeof b, "  Processors:         %lu", si.dwNumberOfProcessors);
        L.push_back(U8(b));
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof ms;
        GlobalMemoryStatusEx(&ms);
        L.push_back(U"  Memory:             " + U8(pct::commas(ms.ullTotalPhys / 1024)) + U" K, " + U8(pct::commas(ms.ullAvailPhys / 1024)) + U" K free");
        snprintf(b, sizeof b, "  Display:            %d x %d", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        L.push_back(U8(b));
        L.push_back(U"");
        L.push_back(U"  Drives:");
        DWORD m = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(m >> i & 1)) continue;
            wchar_t root[] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
            UINT t = GetDriveTypeW(root);
            const char* kind = t == DRIVE_FIXED ? "fixed disk" : t == DRIVE_REMOVABLE ? "removable" : t == DRIVE_REMOTE ? "network"
                             : t == DRIVE_CDROM ? "CD-ROM" : t == DRIVE_RAMDISK ? "RAM disk" : "other";
            ULARGE_INTEGER fr{}, tot{};
            if (t == DRIVE_FIXED || t == DRIVE_REMOTE || t == DRIVE_RAMDISK) GetDiskFreeSpaceExW(root, &fr, &tot, nullptr);
            snprintf(b, sizeof b, "    %c:  %-10s %16s bytes, %16s free", 'A' + i, kind, pct::commas(tot.QuadPart).c_str(), pct::commas(fr.QuadPart).c_str());
            L.push_back(U8(b));
        }
        L.push_back(U"");
        showBox(U"System Information", L);
    }
    void memInfo() {
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof ms;
        GlobalMemoryStatusEx(&ms);
        std::vector<std::u32string> L;
        L.push_back(U"");
        L.push_back(U"  " + padL(U8(pct::commas(ms.ullTotalPhys / 1024)), 14) + U" K  physical memory");
        L.push_back(U"  " + padL(U8(pct::commas(ms.ullAvailPhys / 1024)), 14) + U" K  free");
        L.push_back(U"  " + padL(U8(pct::commas(ms.ullTotalPageFile / 1024)), 14) + U" K  memory with the page file");
        L.push_back(U"  " + padL(U8(pct::commas(ms.ullAvailPageFile / 1024)), 14) + U" K  of it free");
        L.push_back(U"  " + padL(U8(std::to_string(ms.dwMemoryLoad)), 14) + U" %  in use");
        L.push_back(U"");
        L.push_back(U"  (DOS counted its 640 K; Windows counts gigabytes.)");
        L.push_back(U"");
        showBox(U"Memory", L);
    }
    void keysHelp() {
        showBox(U"PC Shell Keys",
                {U"", U"  Tab          tree / file list          Ctrl+letter  change drive",
                 U"  Arrows       move                      Enter        into the files / view",
                 U"  Space or +   select a file (numbered)  F8           unselect all",
                 U"  C  copy      M  move      D  delete    R  rename    V  view",
                 U"  E  edit      O  open      X  run       A  attributes",
                 U"  S  search the files for text           F7  search the disk",
                 U"  F5  brief / long display    F6  sort    F9  view    F10  menus",
                 U"  + / -  open / close a branch (tree)    Backspace  parent directory",
                 U"  Ctrl+Space or F4  PC Tools Desktop     F2  RetroWrite help",
                 U"  F3  exit", U""});
    }

    // ---------------------------------------------------------------- the desktop (pctools.cpp, below)
    void enterDesk() {
        inDesk = true;
        dm = DM_MENU;
    }
    void leaveDesk() {
        inDesk = false;
        np.reset();
        loadFiles();
    }
    void drawShell(Screen& s);
    void drawDesk(Screen& s);
    bool shellKey(const Key& k);
    void deskKey(const Key& k);
    void deskChar(char32_t c);
    void openModule(int which);
    void schedBuild();
    void schedAdd();
    void dbOpen(const std::wstring& p);
    void dbSave();
    std::vector<std::u32string> clipLines();
};

}  // namespace

namespace {

// ================================================================ drawing: PC Shell
void PCTools::draw(Screen& s) {
    W = s.w;
    H = s.h;
    takeNotice();
    if (np) {
        np->draw(s);
        return;
    }
    if (searching) {  // a slice of the disk search each frame
        if (!seek.step(3000)) {
            searching = false;
            std::vector<std::u32string> items;
            for (auto& h : seek.hits) items.push_back(U8(h.path));
            if (items.empty()) say(U"No files found");
            else {
                pickItems = items;
                pickSel = pickTop = 0;
                auto hits = seek.hits;
                pickDone = [this, hits](int i) {
                    std::wstring p = toW(U8(hits[i].path));
                    size_t sl = p.find_last_of(L'\\');
                    std::wstring dir = sl <= 2 ? p.substr(0, 3) : p.substr(0, sl), name = p.substr(sl + 1);
                    logDrive(dir);
                    for (int j = 0; j < (int)files.size(); ++j)
                        if (!_wcsicmp(files[j].name.c_str(), name.c_str())) fsel = j;
                    focus = 1;
                };
            }
        }
    }
    if (inDesk) drawDesk(s);
    else drawShell(s);
    // boxes over everything
    if (!pickItems.empty()) {
        int w = std::min(W - 4, 74), h = std::min(H - 4, (int)pickItems.size() + 4);
        int x = (W - w) / 2, y = (H - h) / 2;
        shadowBox(s, x, y, w, h, cBox, U"Files Found: " + U8(std::to_string(pickItems.size())), cBoxTitle);
        int rows = h - 4;
        if (pickSel < pickTop) pickTop = pickSel;
        if (pickSel >= pickTop + rows) pickTop = pickSel - rows + 1;
        for (int r = 0; r < rows && pickTop + r < (int)pickItems.size(); ++r) {
            bool sel = pickTop + r == pickSel;
            s.fill(x + 1, y + 1 + r, w - 2, 1, U' ', sel ? cBoxHi : cBox);
            s.text(x + 2, y + 1 + r, pickItems[pickTop + r], sel ? cBoxHi : cBox, w - 4);
        }
        s.text(x + 2, y + h - 2, U"Enter: go to the file   Esc: cancel", cDim, w - 4);
    } else if (!boxLines.empty()) {
        int w = 4;
        for (auto& l : boxLines) w = std::max(w, (int)l.size() + 4);
        w = std::min(w, W - 4);
        int h = std::min(H - 4, (int)boxLines.size() + 3);
        int x = (W - w) / 2, y = (H - h) / 2;
        shadowBox(s, x, y, w, h, cBox, boxTitle, cBoxTitle);
        int rows = h - 3;
        boxTop = std::clamp(boxTop, 0, std::max(0, (int)boxLines.size() - rows));
        for (int r = 0; r < rows && boxTop + r < (int)boxLines.size(); ++r) s.text(x + 1, y + 1 + r, boxLines[boxTop + r], cBox, w - 2);
        std::u32string foot = (int)boxLines.size() > rows ? U" PgUp/PgDn  Esc " : U" Press any key ";
        s.text(x + w - (int)foot.size() - 2, y + h - 1, foot, cBox);
    }
    if (searching) {
        int w = 60, x = (W - w) / 2, y = H / 2 - 2;
        shadowBox(s, x, y, w, 5, cBox, U"Searching", cBoxTitle);
        s.text(x + 2, y + 1, U"Searching " + U8(seek.current), cBox, w - 4);
        s.text(x + 2, y + 2, U8(std::to_string(seek.matched)) + U" found in " + U8(std::to_string(seek.files)) + U" files", cBox, w - 4);
        s.text(x + 2, y + 3, U"Esc stops", cDim, w - 4);
    }
}

void PCTools::drawShell(Screen& s) {
    s.clear(cDesk);
    s.curOn = false;
    // the menu bar
    s.fill(0, 0, W, 1, U' ', cBar);
    const auto& M = shellMenus();
    menuX.clear();
    int x = 1;
    for (int i = 0; i < (int)M.size(); ++i) {
        std::u32string l = M[i].label;
        menuX.push_back(x);
        bool on = menu == i || (menuBarFocus && menu < 0 && mitem == i);
        s.fill(x, 0, (int)l.size() + 2, 1, U' ', on ? cBarSel : cBar);
        s.text(x + 1, 0, l, on ? cBarSel : cBar);
        s.put(x + 1, 0, l[0], on ? cBarSelHot : cBarHot);
        x += (int)l.size() + 2;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    char clk[32];
    snprintf(clk, sizeof clk, "PC Shell  %2d:%02d%c", t.wHour % 12 == 0 ? 12 : t.wHour % 12, t.wMinute, t.wHour < 12 ? 'a' : 'p');
    s.text(W - (int)strlen(clk) - 1, 0, U8(clk), cBar);
    // the drive line and the path
    s.fill(0, 1, W, 1, U' ', cDesk);
    s.text(1, 1, U"Drive:", cDesk);
    int dx = 8;
    DWORD dm2 = GetLogicalDrives();
    char curD = S.root ? (char)S.root->name[0] : 'C';
    for (int i = 0; i < 26 && dx < W / 2; ++i) {
        if (!(dm2 >> i & 1)) continue;
        bool on = 'A' + i == curD;
        s.text(dx, 1, U" " + std::u32string(1, (char32_t)(U'A' + i)) + U" ", on ? cSel : cItem);
        dx += 3;
    }
    std::u32string path = fromW(curPath());
    s.text(std::max(dx + 2, W / 2), 1, U"Path: " + path, cDesk, W - std::max(dx + 2, W / 2) - 1);

    // the two windows
    boxY = 2;
    boxH = H - 5;
    treeX = 0;
    treeW = std::max(20, W * 32 / 100);
    listX = treeW;
    listW = W - treeW;
    bool tf = focus == 0 && !viewing, lf = focus == 1 || viewing;
    s.box(treeX, boxY, treeW, boxH, tf ? cFrame : cDesk, true);
    s.text(treeX + 2, boxY, U" " + (S.root ? fromW(S.root->name) : U"") + U" ", tf ? cTitle : cTitleOff, treeW - 4);
    int rows = boxH - 2;
    if (tsel < ttop) ttop = tsel;
    if (tsel >= ttop + rows) ttop = tsel - rows + 1;
    for (int r = 0; r < rows && ttop + r < (int)vis.size(); ++r) {
        Dir* d = vis[ttop + r];
        int dep = d->depth();
        std::u32string line;
        if (dep) {
            // the tree lines: for each ancestor, a bar if it has later siblings
            std::vector<Dir*> chain;
            for (Dir* p = d; p->parent; p = p->parent) chain.insert(chain.begin(), p);
            for (size_t i = 0; i < chain.size(); ++i) {
                Dir* c = chain[i];
                bool last = c->parent->kids.back().get() == c;
                if (i + 1 < chain.size()) line += last ? U"   " : U"\x2502  ";
                else line += last ? U"\x2514\x2500\x2500" : U"\x251C\x2500\x2500";
            }
        }
        std::u32string nm = dep ? fromW(d->name) : fromW(d->name);
        bool sel = ttop + r == tsel;
        int y = boxY + 1 + r;
        s.text(treeX + 1, y, line, tf ? cDir : cDesk, treeW - 2);
        int nx = treeX + 1 + (int)line.size();
        if (nx < treeX + treeW - 1) {
            uint8_t at = sel ? (tf ? cSel : cSelDim) : cItem;
            s.text(nx, y, nm + (d->scanned && !d->kids.empty() && !d->open ? U" +" : U""), at, treeX + treeW - 1 - nx);
        }
    }
    // the file list, or the viewer
    s.box(listX, boxY, listW, boxH, lf ? cFrame : cDesk, true);
    if (viewing) {
        s.text(listX + 2, boxY, U" View: " + fromW(viewName) + (viewHex ? U" (hex) " : U" "), cTitle, listW - 4);
        int vr = boxH - 2;
        viewTop = std::clamp(viewTop, 0, std::max(0, (int)viewLines.size() - vr));
        for (int r = 0; r < vr && viewTop + r < (int)viewLines.size(); ++r) s.text(listX + 1, boxY + 1 + r, viewLines[viewTop + r], cItem, listW - 2);
    } else {
        std::u32string spec = fromW(curPath());
        if (spec.back() != U'\\') spec += U'\\';
        s.text(listX + 2, boxY, U" " + spec + U"*.* ", lf ? cTitle : cTitleOff, listW - 4);
        int fr = boxH - 2;
        int nameW = std::max(12, listW - 2 - 4 - 34);
        int perRow = S.brief ? std::max(1, (listW - 2) / 20) : 1;
        int visRows = fr;
        int curRow = fsel / perRow;
        if (curRow < ftop) ftop = curRow;
        if (curRow >= ftop + visRows) ftop = curRow - visRows + 1;
        for (int r = 0; r < visRows; ++r)
            for (int c = 0; c < perRow; ++c) {
                int i = (ftop + r) * perRow + c;
                if (i >= (int)files.size()) break;
                const FileEnt& f = files[i];
                bool sel = i == fsel && lf;
                int y = boxY + 1 + r, x0 = listX + 1 + c * 20;
                uint8_t at = sel ? (f.selOrder ? cTagSel : cSel) : f.selOrder ? cTag : cItem;
                std::u32string mark = f.selOrder ? padL(U8(std::to_string(f.selOrder)), 3) + U"\x221A" : U"    ";
                std::u32string row;
                if (S.brief) row = mark + padTo(fromW(f.name), 15);
                else {
                    row = mark + padTo(fromW(f.name), nameW) + padL(U8(pct::commas(f.size)), 13) + U"  " + fileDate(f.mtime, true);
                    row = padTo(row, listW - 2);
                }
                s.text(x0, y, row, at, S.brief ? 19 : listW - 2);
            }
        if (files.empty()) s.text(listX + 3, boxY + 2, U"No files in this directory", cItem);
    }
    // the information line
    int iy = H - 3;
    s.fill(0, iy, W, 1, U' ', cInfo);
    unsigned long long tot = 0, selB = 0;
    int nSel = 0;
    for (auto& f : files) {
        tot += f.size;
        if (f.selOrder) {
            ++nSel;
            selB += f.size;
        }
    }
    ULARGE_INTEGER fr{};
    GetDiskFreeSpaceExW(curPath().c_str(), &fr, nullptr, nullptr);
    std::u32string info = U" " + U8(std::to_string(files.size())) + U" files " + U8(pct::commas(tot)) + U" bytes   Selected: " +
                          U8(std::to_string(nSel)) + U" files " + U8(pct::commas(selB)) + U" bytes   Free: " + U8(pct::commas(fr.QuadPart));
    s.text(0, iy, info, cInfo, W);
    // the message / prompt line
    int my = H - 2;
    s.fill(0, my, W, 1, U' ', cDesk);
    if (pr.type != Prompt::NONE) drawPrompt(s, 1, my, cMsg, cInput, W - 2);
    else if (!msg.empty()) s.text(1, my, msg, cMsg, W - 2);
    else if (viewing) s.text(1, my, U"Viewing - PgUp/PgDn scroll   H hex/text   Esc or F9 back to the files", cDesk, W - 2);
    else s.text(1, my, focus == 0 ? U"Tree: arrows move, + / - open and close, Enter or Tab to the files"
                                   : U"Files: Space selects; C copy  M move  D delete  R rename  V view  E edit  O open", cDesk, W - 2);
    // the function keys
    static const char32_t* fk[] = {U"Help", U"Index", U"Exit", U"Desk", U"Brief", U"Sort", U"Search", U"Unsel", U"View", U"Menu"};
    int fy = H - 1;
    s.fill(0, fy, W, 1, U' ', cFkText);
    int cw = W / 10;
    for (int i = 0; i < 10; ++i) {
        int fx = i * cw;
        std::u32string num = U8(std::to_string(i + 1));
        s.text(fx, fy, num, cFkNum);
        s.text(fx + (int)num.size(), fy, padTo(fk[i], cw - (int)num.size()), cFkText);
    }
    // a pull-down
    if (menu >= 0) {
        const MenuDef& md = M[menu];
        int w = 0;
        for (auto& it : md.items) w = std::max(w, (int)std::u32string(it.first).size());
        w += 4;
        int mx = std::min(menuX[menu], W - w - 1), h = (int)md.items.size() + 2;
        shadowBox(s, mx, 1, w, h, cBox, U"", cBox, false);
        for (int i = 0; i < (int)md.items.size(); ++i) {
            std::u32string l = md.items[i].first;
            int y = 2 + i;
            if (l.empty()) {
                s.put(mx, y, 0x251C, cBox);
                for (int k = 1; k < w - 1; ++k) s.put(mx + k, y, 0x2500, cBox);
                s.put(mx + w - 1, y, 0x2524, cBox);
                continue;
            }
            bool on = i == mitem;
            s.fill(mx + 1, y, w - 2, 1, U' ', on ? cBoxHi : cBox);
            s.text(mx + 2, y, l, on ? cBoxHi : cBox, w - 3);
            s.put(mx + 2, y, l[0], on ? cBarSelHot : cBoxKey);
        }
    }
}

// ================================================================ keys
void PCTools::onKey(const Key& k) {
    if (np) {
        // Esc with nothing open in the notepad: back to the desktop
        if (k.vk == VK_ESCAPE && np->idle() && !k.ctrl && !k.alt && !k.shift) {
            np.reset();
            dm = DM_MENU;
            return;
        }
        np->onKey(k);
        return;
    }
    eatChar = false;
    if (searching) {
        if (k.vk == VK_ESCAPE) {
            seek.stop();
            searching = false;
            say(U"Search stopped");
        }
        eatChar = true;
        return;
    }
    if (!pickItems.empty()) {
        int n = (int)pickItems.size();
        switch (k.vk) {
            case VK_UP: pickSel = std::max(0, pickSel - 1); break;
            case VK_DOWN: pickSel = std::min(n - 1, pickSel + 1); break;
            case VK_PRIOR: pickSel = std::max(0, pickSel - 10); break;
            case VK_NEXT: pickSel = std::min(n - 1, pickSel + 10); break;
            case VK_RETURN: {
                auto f = pickDone;
                int i = pickSel;
                pickItems.clear();
                if (f) f(i);
                break;
            }
            case VK_ESCAPE: pickItems.clear(); break;
        }
        eatChar = true;
        return;
    }
    if (!boxLines.empty()) {
        if (k.vk == VK_PRIOR) boxTop = std::max(0, boxTop - 10);
        else if (k.vk == VK_NEXT) boxTop += 10;
        else if (k.vk == VK_UP) boxTop = std::max(0, boxTop - 1);
        else if (k.vk == VK_DOWN) ++boxTop;
        else boxLines.clear();
        eatChar = true;
        return;
    }
    if (promptKey(k)) return;
    msg.clear();
    // Ctrl+Space: the desktop (and back)
    if (k.ctrl && !k.alt && k.vk == VK_SPACE) {
        eatChar = true;
        if (inDesk) leaveDesk();
        else enterDesk();
        return;
    }
    if (inDesk) {
        deskKey(k);
        return;
    }
    if (shellKey(k)) eatChar = true;
}

bool PCTools::shellKey(const Key& k) {
    const auto& M = shellMenus();
    // the menus
    if (menu >= 0 || menuBarFocus) {
        int n = (int)M.size();
        if (menu < 0) {  // the bar has the focus
            switch (k.vk) {
                case VK_LEFT: mitem = (mitem + n - 1) % n; return true;
                case VK_RIGHT: mitem = (mitem + 1) % n; return true;
                case VK_DOWN: case VK_RETURN: menu = mitem; mitem = 0; return true;
                case VK_ESCAPE: case VK_F10: menuBarFocus = false; return true;
            }
            for (int i = 0; i < n; ++i)
                if (k.vk == (int)M[i].label[0] && !k.ctrl) {
                    menu = i;
                    mitem = 0;
                    return true;
                }
            return true;
        }
        const MenuDef& md = M[menu];
        int ni = (int)md.items.size();
        auto step = [&](int d) {
            for (int q = 0; q < ni; ++q) {
                mitem = (mitem + d + ni) % ni;
                if (!std::u32string(md.items[mitem].first).empty()) break;
            }
        };
        switch (k.vk) {
            case VK_UP: step(-1); return true;
            case VK_DOWN: step(1); return true;
            case VK_LEFT: menu = (menu + n - 1) % n; mitem = 0; return true;
            case VK_RIGHT: menu = (menu + 1) % n; mitem = 0; return true;
            case VK_ESCAPE: case VK_F10:
                menu = -1;
                menuBarFocus = false;
                return true;
            case VK_RETURN: {
                int c = md.items[mitem].second;
                menu = -1;
                menuBarFocus = false;
                if (c) command(c);
                return true;
            }
        }
        // the first letter of an item
        for (int i = 0; i < ni; ++i) {
            std::u32string l = md.items[i].first;
            if (!l.empty() && (int)towupper((wint_t)l[0]) == k.vk) {
                int c = md.items[i].second;
                menu = -1;
                menuBarFocus = false;
                if (c) command(c);
                return true;
            }
        }
        return true;
    }
    if (k.alt && !k.ctrl) {
        for (int i = 0; i < (int)M.size(); ++i)
            if (k.vk == (int)M[i].label[0]) {
                menu = i;
                mitem = 0;
                return true;
            }
        return false;
    }
    if (k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {  // Ctrl+letter: that drive
        changeDrive((char)k.vk);
        return true;
    }
    if (!k.ctrl && !k.alt && k.vk >= VK_F1 && k.vk <= VK_F10) {
        switch (k.vk - VK_F1 + 1) {
            case 1: command(X_KEYS); return true;
            case 2: command(X_RWHELP); return true;
            case 3: command(X_EXIT); return true;
            case 4: command(X_DESKTOP); return true;
            case 5: command(X_BRIEF); return true;
            case 6:
                S.sortBy = (S.sortBy + 1) % 4;
                command(X_SORTNAME + S.sortBy);
                return true;
            case 7: command(X_SEARCH); return true;
            case 8: command(X_UNSELALL); return true;
            case 9:
                if (viewing) viewing = false;
                else command(X_VIEW);
                return true;
            case 10:
                menuBarFocus = true;
                mitem = 0;
                return true;
        }
    }
    if (viewing) {
        int page = std::max(1, boxH - 3);
        switch (k.vk) {
            case VK_UP: viewTop = std::max(0, viewTop - 1); return true;
            case VK_DOWN: ++viewTop; return true;
            case VK_PRIOR: viewTop = std::max(0, viewTop - page); return true;
            case VK_NEXT: viewTop += page; return true;
            case VK_HOME: viewTop = 0; return true;
            case VK_END: viewTop = (int)viewLines.size(); return true;
            case VK_ESCAPE: viewing = false; return true;
            case 'H':
                viewHex = !viewHex;
                buildView();
                viewTop = 0;
                return true;
        }
        return true;
    }
    if (k.vk == VK_TAB) {
        focus = 1 - focus;
        return true;
    }
    if (focus == 0) {  // the tree
        int n = (int)vis.size();
        int page = std::max(1, boxH - 3);
        int old = tsel;
        switch (k.vk) {
            case VK_UP: tsel = std::max(0, tsel - 1); break;
            case VK_DOWN: tsel = std::min(n - 1, tsel + 1); break;
            case VK_PRIOR: tsel = std::max(0, tsel - page); break;
            case VK_NEXT: tsel = std::min(n - 1, tsel + page); break;
            case VK_HOME: tsel = 0; break;
            case VK_END: tsel = n - 1; break;
            case VK_RETURN: focus = 1; return true;
            case VK_ADD: case VK_OEM_PLUS: case VK_RIGHT:
                if (S.cur) {
                    S.cur->open = true;
                    buildVis();
                }
                return true;
            case VK_SUBTRACT: case VK_OEM_MINUS: case VK_LEFT:
                if (S.cur) {
                    if (S.cur->open && !S.cur->kids.empty()) S.cur->open = false;
                    else if (S.cur->parent) S.cur = S.cur->parent;
                    buildVis();
                    loadFiles();
                }
                return true;
            default: return false;
        }
        if (tsel != old && tsel >= 0 && tsel < n) goDir(vis[tsel]);
        return true;
    }
    // the files
    int n = (int)files.size();
    int perRow = S.brief ? std::max(1, (listW - 2) / 20) : 1;
    int page = std::max(1, (boxH - 3) * perRow);
    switch (k.vk) {
        case VK_UP: fsel = std::max(0, fsel - perRow); return true;
        case VK_DOWN: fsel = std::min(std::max(0, n - 1), fsel + perRow); return true;
        case VK_LEFT: if (S.brief) fsel = std::max(0, fsel - 1); return true;
        case VK_RIGHT: if (S.brief) fsel = std::min(std::max(0, n - 1), fsel + 1); return true;
        case VK_PRIOR: fsel = std::max(0, fsel - page); return true;
        case VK_NEXT: fsel = std::min(std::max(0, n - 1), fsel + page); return true;
        case VK_HOME: fsel = 0; return true;
        case VK_END: fsel = std::max(0, n - 1); return true;
        case VK_SPACE: case VK_ADD: case VK_OEM_PLUS:
            toggleSel(fsel);
            fsel = std::min(std::max(0, n - 1), fsel + 1);
            return true;
        case VK_RETURN: command(X_VIEW); return true;
        case VK_DELETE: command(X_DELETE); return true;
        case VK_BACK:
            if (S.cur && S.cur->parent) {
                goDir(S.cur->parent);
                buildVis();
            }
            return true;
        case VK_ESCAPE: focus = 0; return true;
    }
    if (k.ctrl || k.alt) return false;
    switch (k.vk) {
        case 'C': command(X_COPY); return true;
        case 'M': command(X_MOVE); return true;
        case 'D': command(X_DELETE); return true;
        case 'R': command(X_RENAME); return true;
        case 'V': command(X_VIEW); return true;
        case 'E': command(X_EDIT); return true;
        case 'O': command(X_OPEN); return true;
        case 'X': command(X_RUN); return true;
        case 'A': command(X_ATTR); return true;
        case 'S': command(X_FINDTEXT); return true;
    }
    return false;
}

void PCTools::onChar(char32_t c) {
    if (np) {
        np->onChar(c);
        return;
    }
    if (eatChar) {
        eatChar = false;
        return;
    }
    if (promptChar(c)) return;
    if (inDesk) deskChar(c);
}

void PCTools::onWheel(int lines) {
    if (np) {
        np->onWheel(lines);
        return;
    }
    if (!boxLines.empty()) {
        boxTop = std::max(0, boxTop + lines);
        return;
    }
    if (inDesk) return;
    if (viewing) viewTop = std::max(0, viewTop + lines);
    else if (focus == 0) {
        tsel = std::clamp(tsel + lines, 0, std::max(0, (int)vis.size() - 1));
        if (!vis.empty()) goDir(vis[tsel]);
    } else fsel = std::clamp(fsel + lines, 0, std::max(0, (int)files.size() - 1));
}

void PCTools::onMouse(int x, int y, MouseEv ev) {
    if (np) {
        np->onMouse(x, y, ev);
        return;
    }
    if (ev != ME_DOWN && ev != ME_DBL) return;
    if (!boxLines.empty()) {
        boxLines.clear();
        return;
    }
    if (inDesk || pr.type != Prompt::NONE || !pickItems.empty()) return;
    const auto& M = shellMenus();
    if (y == 0) {  // the menu bar
        for (int i = (int)menuX.size() - 1; i >= 0; --i)
            if (x >= menuX[i]) {
                menu = menu == i ? -1 : i;
                mitem = 0;
                return;
            }
        return;
    }
    if (menu >= 0) {
        const MenuDef& md = M[menu];
        int w = 0;
        for (auto& it : md.items) w = std::max(w, (int)std::u32string(it.first).size());
        w += 4;
        int mx = std::min(menuX[menu], W - w - 1);
        int i = y - 2;
        if (x >= mx && x < mx + w && i >= 0 && i < (int)md.items.size()) {
            int c = md.items[i].second;
            menu = -1;
            if (c) command(c);
        } else menu = -1;
        return;
    }
    if (y == H - 1) {  // the function keys
        Key k;
        k.vk = VK_F1 + std::clamp(x / std::max(1, W / 10), 0, 9);
        shellKey(k);
        return;
    }
    if (y <= boxY || y >= boxY + boxH - 1) return;
    int r = y - boxY - 1;
    if (x < listX) {
        focus = 0;
        int i = ttop + r;
        if (i >= 0 && i < (int)vis.size()) {
            tsel = i;
            goDir(vis[i]);
            if (ev == ME_DBL) {
                vis[i]->open = !vis[i]->open;
                buildVis();
            }
        }
    } else if (!viewing) {
        focus = 1;
        int perRow = S.brief ? std::max(1, (listW - 2) / 20) : 1;
        int c = S.brief ? std::min(perRow - 1, (x - listX - 1) / 20) : 0;
        int i = (ftop + r) * perRow + c;
        if (i >= 0 && i < (int)files.size()) {
            if (fsel == i && ev == ME_DOWN) toggleSel(i);
            fsel = i;
            if (ev == ME_DBL) command(X_VIEW);
        }
    }
}

}  // namespace

namespace {

// ================================================================ the Desktop
const char32_t* kDeskItems[] = {U"Notepads", U"Outlines", U"Databases", U"Appointment Scheduler", U"Clipboard", U"Calculators  \x10",
                                U"Utilities  \x10", U"Exit Desktop"};
const char32_t* kCalcItems[] = {U"Algebraic", U"Financial", U"Programmer's", U"Scientific"};
const char32_t* kUtilItems[] = {U"ASCII Table", U"Hotkeys", U"System Information"};
const int kDeskN = 8, kCalcN = 4, kUtilN = 3;

void moduleBox(Screen& s, int x, int y, int w, int h, const std::u32string& title, const std::u32string& keys) {
    shadowBox(s, x, y, w, h, cBox, U"", cBox, true);
    s.fill(x + 1, y, w - 2, 1, U' ', cTitle);
    s.text(x + std::max(1, (w - (int)title.size()) / 2), y, title, cTitle, w - 2);
    s.fill(x + 1, y + h - 1, w - 2, 1, U' ', cInfo);
    s.text(x + 2, y + h - 1, keys, cInfo, w - 4);
}

void PCTools::drawDesk(Screen& s) {
    drawShell(s);
    // the desktop's own top and bottom lines over the shell
    s.fill(0, 0, W, 1, U' ', cTitle);
    s.text(2, 0, U"PC Tools Desktop", cTitle);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char clk[48];
    snprintf(clk, sizeof clk, "%02d-%02d-%02d  %2d:%02d%c", t.wMonth, t.wDay, t.wYear % 100, t.wHour % 12 == 0 ? 12 : t.wHour % 12, t.wMinute,
             t.wHour < 12 ? 'a' : 'p');
    s.text(W - (int)strlen(clk) - 2, 0, U8(clk), cTitle);
    s.fill(0, H - 2, W, 1, U' ', cDesk);
    s.fill(0, H - 1, W, 1, U' ', cFkText);
    s.text(1, H - 1, U"F1 Help   Enter Select   Esc Exit   Ctrl+Space back to PC Shell", cFkText, W - 2);
    // the main menu, always there behind the modules
    int mx = 2, my = 2, mw = 30;
    shadowBox(s, mx, my, mw, kDeskN + 2, cBox, U"Desktop", cBoxTitle);
    for (int i = 0; i < kDeskN; ++i) {
        bool on = i == deskSel && (dm == DM_MENU || ((dm == DM_CALCS || dm == DM_UTILS) && (i == 5 || i == 6)));
        s.fill(mx + 1, my + 1 + i, mw - 2, 1, U' ', on ? cBoxHi : cBox);
        s.text(mx + 2, my + 1 + i, kDeskItems[i], on ? cBoxHi : cBox, mw - 4);
        s.put(mx + 2, my + 1 + i, kDeskItems[i][0], on ? cBarSelHot : cBoxKey);
    }
    if (dm == DM_CALCS || dm == DM_UTILS) {
        const char32_t** items = dm == DM_CALCS ? kCalcItems : kUtilItems;
        int n = dm == DM_CALCS ? kCalcN : kUtilN;
        int sx = mx + mw - 2, sy = my + 1 + deskSel, sw = 24;
        shadowBox(s, sx, sy, sw, n + 2, cBox, U"", cBox);
        for (int i = 0; i < n; ++i) {
            bool on = i == subSel;
            s.fill(sx + 1, sy + 1 + i, sw - 2, 1, U' ', on ? cBoxHi : cBox);
            s.text(sx + 2, sy + 1 + i, items[i], on ? cBoxHi : cBox, sw - 4);
            s.put(sx + 2, sy + 1 + i, items[i][0], on ? cBarSelHot : cBoxKey);
        }
    }
    char b[160];
    switch (dm) {
        case DM_ALG: {
            int w = 64, h = 18, x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Algebraic Calculator", U"Esc Exit  Del Clear entry  Bksp  M M+  R recall  T total  C clear");
            s.fill(x + 3, y + 2, 26, 3, U' ', AT(BLACK, GREEN));
            std::u32string d = U8(alg.display());
            s.text(x + 3 + 26 - 1 - (int)d.size(), y + 3, d, AT(BLACK, GREEN));
            if (alg.memory()) s.text(x + 4, y + 2, U"M", AT(BLACK, GREEN));
            static const char* keys[] = {"  7   8   9   /", "  4   5   6   *", "  1   2   3   -", "  0   .   =   +", "", " %  N(+/-)  S(sqrt)"};
            for (int i = 0; i < 6; ++i) s.text(x + 3, y + 6 + i * 1 + (i > 3 ? 1 : 0), U8(keys[i]), cBox);
            // the tape
            int tx = x + 32, tw = w - 35;
            s.fill(tx, y + 2, tw, h - 4, U' ', AT(BLACK, WHITE));
            int rows = h - 4, n = (int)alg.tape.size();
            for (int r = 0; r < rows && r < n; ++r) {
                std::u32string l = U8(alg.tape[std::max(0, n - rows) + r]);
                s.text(tx + tw - 1 - std::min(tw - 1, (int)l.size()), y + 2 + r, l, AT(BLACK, WHITE), tw - 1);
            }
            break;
        }
        case DM_FIN: {
            int w = 58, h = 14, x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Financial Calculator", U"Esc Exit  Up/Down field  Enter store  F5 compute the field");
            static const char32_t* nm[] = {U"N     number of periods", U"I%    interest per period", U"PV    present value",
                                           U"PMT   payment", U"FV    future value"};
            for (int i = 0; i < 5; ++i) {
                bool on = i == finSel;
                s.text(x + 3, y + 2 + i * 2, nm[i], cBox);
                std::u32string v = on && !finEntry.empty() ? finEntry : U8(pct::fmt(tvm.get(i), 10));
                s.fill(x + 32, y + 2 + i * 2, 20, 1, U' ', on ? cInput : cBoxHi);
                s.text(x + 32 + 19 - (int)v.size(), y + 2 + i * 2, v, on ? cInput : cBoxHi);
            }
            s.text(x + 3, y + h - 2, U"Money paid out is negative: a loan has PV + and PMT -.", cDim, w - 6);
            break;
        }
        case DM_PROG: {
            int w = 56, h = 15, x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Programmer's Calculator", U"Esc Exit  F5 Hex F6 Dec F7 Oct F8 Bin  Del clear  ! negate");
            static const int bases[] = {16, 10, 8, 2};
            static const char32_t* bn[] = {U"Hex", U"Dec", U"Oct", U"Bin"};
            for (int i = 0; i < 4; ++i) {
                bool on = prog.base == bases[i];
                s.text(x + 3, y + 2 + i, std::u32string(on ? U"\x10 " : U"  ") + bn[i], on ? cBoxHi : cBox);
                std::u32string v = U8(prog.in(bases[i]));
                s.fill(x + 10, y + 2 + i, w - 13, 1, U' ', on ? cInput : cBox);
                s.text(x + 10 + w - 14 - std::min(w - 14, (int)v.size()), y + 2 + i, v, on ? cInput : cBox, w - 14);
            }
            static const char* ops[] = {"+ - * /   %  mod", "& and   | or   ^ xor   ~ not", "< shift left   > shift right", "= or Enter   Bksp the last digit"};
            for (int i = 0; i < 4; ++i) s.text(x + 3, y + 7 + i, U8(ops[i]), cBox);
            s.text(x + 3, y + 12, U"32-bit integers", cDim);
            break;
        }
        case DM_SCI: {
            int w = std::min(W - 4, 70), h = 16, x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Scientific Calculator", std::u32string(U"Esc Exit  Enter evaluate  F5 ") + (sciDeg ? U"degrees" : U"radians") + U"  ans = last");
            int rows = h - 6, n = (int)sciHist.size();
            for (int r = 0; r < rows && r < n; ++r) {
                auto& e = sciHist[std::max(0, n - rows) + r];
                s.text(x + 2, y + 2 + r, e.first, cBox, w - 20);
                s.text(x + w - 2 - std::min(16, (int)e.second.size()), y + 2 + r, e.second, cBoxHi, 16);
            }
            s.text(x + 2, y + h - 3, U"sin cos tan asin acos atan ln log sqrt exp abs int  ^  !  pi e", cDim, w - 4);
            s.fill(x + 2, y + h - 2, w - 4, 1, U' ', cInput);
            s.text(x + 2, y + h - 2, sciLine, cInput, w - 4);
            s.curX = x + 2 + std::min(w - 5, (int)sciLine.size());
            s.curY = y + h - 2;
            s.curOn = true;
            s.curBlock = false;
            break;
        }
        case DM_SCHED: {
            schedBuild();
            int w = std::min(W - 2, 78), h = std::min(H - 2, 22), x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Appointment Scheduler", U"Esc Exit  Tab pane  Ins add  Del delete  Space done  PgUp/PgDn month");
            int yy, mm, dd;
            prod::split(schDate, yy, mm, dd);
            // the month
            int cx = x + 2, cy = y + 2;
            snprintf(b, sizeof b, "%s %d", prod::monthName(mm), yy);
            s.text(cx + (22 - (int)strlen(b)) / 2, cy, U8(b), schPane == 0 ? cBoxHi : cBoxKey);
            s.text(cx, cy + 1, U" Su Mo Tu We Th Fr Sa", cDim);
            int lead = prod::weekday(prod::ymd(yy, mm, 1)), days = prod::daysInMonth(yy, mm);
            for (int d = 1; d <= days; ++d) {
                int i = lead + d - 1, date = prod::ymd(yy, mm, d);
                snprintf(b, sizeof b, "%3d", d);
                uint8_t at = date == schDate ? (schPane == 0 ? cBoxHi : cSel) : planner.countOn(date) ? AT(RED, LIGHTGRAY) : cBox;
                if (date == today() && date != schDate) at = AT(BLUE, LIGHTGRAY);
                s.text(cx + (i % 7) * 3, cy + 2 + i / 7, U8(b), at);
            }
            // the to-do list under it
            int ty = cy + 9;
            s.text(cx, ty, U"To-Do List", schPane == 2 ? cBoxHi : cBoxKey);
            int trows = y + h - 2 - (ty + 1);
            for (int r = 0; r < trows && r < (int)todo.items.size(); ++r) {
                const prod::Todo& td = todo.items[r];
                bool on = schPane == 2 && r == schTodo;
                std::u32string l = U8(std::to_string(td.prio)) + U" " + U8(td.text);
                uint8_t at = on ? cBoxHi : td.due && td.due < today() ? AT(RED, LIGHTGRAY) : cBox;
                s.fill(cx, ty + 1 + r, 24, 1, U' ', at);
                s.text(cx, ty + 1 + r, l, at, 24);
            }
            // the day
            int ax = x + 28, aw = w - 30;
            s.text(ax, cy, U8(prod::longDate(schDate)), schPane == 1 ? cBoxHi : cBoxKey, aw);
            int arows = h - 5;
            int top = std::max(0, schSlot - arows + 1);
            for (int r = 0; r < arows && top + r < (int)schRows.size(); ++r) {
                auto& row = schRows[top + r];
                bool on = schPane == 1 && top + r == schSlot;
                std::u32string tm = row.first >= 0 ? U8(prod::timeText(row.first)) : U"";
                std::u32string txt;
                bool done = false;
                if (row.second >= 0) {
                    const prod::PlanEntry& e = planner.items[row.second];
                    txt = U8(e.text) + (e.end >= 0 ? U"  (to " + U8(prod::timeText(e.end)) + U")" : U"");
                    done = e.done;
                }
                uint8_t at = on ? cBoxHi : row.second >= 0 ? (done ? cDim : AT(BLUE, LIGHTGRAY)) : cBox;
                s.fill(ax, cy + 2 + r, aw, 1, U' ', at);
                s.text(ax, cy + 2 + r, padL(tm, 7) + U"  " + txt, at, aw);
            }
            break;
        }
        case DM_DB: {
            int w = std::min(W - 2, 78), h = std::min(H - 2, 22), x = (W - w) / 2, y = (H - h) / 2;
            std::u32string title = U"Databases - " + fromW(fileNameOf(dbPath));
            moduleBox(s, x, y, w, h, title, U"Esc Exit  F5 Form/Browse  Enter edit  Ins add  Del delete mark  F2 save  F3 open");
            int n = db.count(), nf = (int)db.fields.size();
            if (!nf) {
                s.text(x + 3, y + 3, U"No database open. F3 opens a .DBF file.", cBox);
                break;
            }
            dbRec = std::clamp(dbRec, 1, std::max(1, n));
            dbField = std::clamp(dbField, 0, nf - 1);
            snprintf(b, sizeof b, "Record %d of %d%s", n ? dbRec : 0, n, n && db.deleted(dbRec) ? "  (deleted)" : "");
            s.text(x + 2, y + 1, U8(b), cBoxKey);
            auto shown = [&](int rec, int f) {
                std::string r = xb::trimR(db.raw(rec, f));
                if (db.fields[f].type == 'D' && r.size() == 8) r = r.substr(4, 2) + "/" + r.substr(6, 2) + "/" + r.substr(2, 2);
                return U8(r);
            };
            if (dbForm) {
                for (int f = 0; f < nf && f < h - 4; ++f) {
                    bool on = f == dbField;
                    s.text(x + 3, y + 3 + f, padTo(U8(db.fields[f].name), 12), cBoxKey);
                    int fw = std::min(db.fields[f].len + 1, w - 20);
                    s.fill(x + 16, y + 3 + f, fw, 1, U' ', on ? cInput : cBoxHi);
                    if (n) s.text(x + 16, y + 3 + f, shown(dbRec, f), on ? cInput : cBoxHi, fw);
                }
            } else {
                // columns as wide as the fields (at most 20), from the current field on if they do not fit
                std::vector<std::pair<int, int>> cols;
                int cxp = x + 2, first = 0, used = 0;
                for (int f = 0; f < nf; ++f) used += std::min(20, std::max((int)db.fields[f].name.size(), db.fields[f].len)) + 1;
                if (used > w - 4) first = dbField;
                for (int f = first; f < nf; ++f) {
                    int cw = std::min(20, std::max((int)db.fields[f].name.size(), db.fields[f].len)) + 1;
                    if (cxp + cw > x + w - 2) break;
                    cols.push_back({f, cxp});
                    s.text(cxp, y + 2, U8(db.fields[f].name), cBoxKey, cw - 1);
                    cxp += cw;
                }
                int rows = h - 5;
                if (dbRec - 1 < dbTop) dbTop = dbRec - 1;
                if (dbRec - 1 >= dbTop + rows) dbTop = dbRec - rows;
                for (int r = 0; r < rows && dbTop + r < n; ++r) {
                    int rec = dbTop + r + 1;
                    bool cur = rec == dbRec;
                    s.put(x + 1, y + 3 + r, db.deleted(rec) ? U'*' : U' ', AT(RED, LIGHTGRAY));
                    for (auto& c : cols) {
                        int cw = std::min(20, std::max((int)db.fields[c.first].name.size(), db.fields[c.first].len));
                        uint8_t at = cur && c.first == dbField ? cBoxHi : cur ? cSel : cBox;
                        s.fill(c.second, y + 3 + r, cw, 1, U' ', at);
                        s.text(c.second, y + 3 + r, shown(rec, c.first), at, cw);
                    }
                }
            }
            break;
        }
        case DM_CLIP: {
            int w = std::min(W - 4, 72), h = std::min(H - 4, 18), x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Clipboard", U"Esc Exit  P paste into the document  Up/Down scroll");
            auto L = clipLines();
            if (L.empty()) s.text(x + 3, y + 3, U"The clipboard holds no text.", cBox);
            int rows = h - 3;
            clipTop = std::clamp(clipTop, 0, std::max(0, (int)L.size() - rows));
            for (int r = 0; r < rows && clipTop + r < (int)L.size(); ++r) s.text(x + 2, y + 1 + r, L[clipTop + r], cBox, w - 4);
            break;
        }
        case DM_ASCII: {
            int w = 56, h = 21, x = (W - w) / 2, y = std::max(1, (H - h) / 2);
            moduleBox(s, x, y, w, h, U"ASCII Table", U"Esc Exit  arrows choose  Enter put it in the document");
            for (int c = 0; c < 256; ++c) {
                int r = c / 16, col = c % 16;
                char32_t ch = c == 0 ? U' ' : fromCodepage(std::string(1, (char)c), 437)[0];
                if (c < 32) ch = cp437_to_uni[c];
                bool on = c == asciiSel;
                s.put(x + 3 + col * 3, y + 2 + r, ch, on ? cBoxHi : cBox);
            }
            snprintf(b, sizeof b, "Dec %3d   Hex %02X   Oct %03o", asciiSel, asciiSel, asciiSel);
            s.text(x + 3, y + h - 2, U8(b), cBoxKey);
            break;
        }
        case DM_HOTKEYS: {
            int w = 60, h = 15, x = (W - w) / 2, y = (H - h) / 2;
            moduleBox(s, x, y, w, h, U"Hotkeys", U"Esc Exit");
            static const char* L[] = {"Ctrl+Space   the Desktop (and back to PC Shell)", "Esc          close a Desktop window",
                                      "F10          PC Shell's menus", "Ctrl+letter  change drive in PC Shell",
                                      "F1           PC Shell's keys", "F2           RetroWrite help for this look",
                                      "Ctrl+Shift+F1  RetroWrite help (every look)", "Ctrl+Shift+L   other RetroWrite looks",
                                      "Ctrl+Shift+K   SideKick", "", "In Notepads: F10 the menus, F2 save, Esc back"};
            for (int i = 0; i < 11; ++i) s.text(x + 3, y + 2 + i, U8(L[i]), cBox, w - 6);
            break;
        }
        default: break;
    }
    if (pr.type != Prompt::NONE) {
        s.fill(0, H - 2, W, 1, U' ', cDesk);
        drawPrompt(s, 1, H - 2, cMsg, cInput, W - 2);
    } else if (!msg.empty()) {
        s.fill(0, H - 2, W, 1, U' ', cDesk);
        s.text(1, H - 2, msg, cMsg, W - 2);
    }
}

std::vector<std::u32string> PCTools::clipLines() {
    std::vector<std::u32string> L;
    std::u32string t = A.clipboardText(), cur;
    for (char32_t c : t) {
        if (c == U'\n') {
            L.push_back(cur);
            cur.clear();
        } else if (c == U'\t') cur += U"    ";
        else if (c != U'\r') cur += c;
    }
    if (!cur.empty()) L.push_back(cur);
    return L;
}

void PCTools::openModule(int which) {
    msg.clear();
    switch (which) {
        case 0:
        case 1:
            np = std::make_unique<NotepadLook>(A, which == 1);
            np->onActivate();
            if (which == 1) A.openOutline(A.ed());
            return;
        case 2:
            dm = DM_DB;
            if (!db.fields.size()) dbOpen(appDir(L"PCTools") + L"\\ADDRESS.DBF");
            return;
        case 3: {
            dm = DM_SCHED;
            std::wstring d = appDir(L"Productivity");
            planner.load(readFile(d + L"\\PLANNER.DAT"));
            todo.load(readFile(d + L"\\TODO.DAT"));
            if (!schDate) schDate = today();
            schPane = 1;
            schSlot = 0;
            return;
        }
        case 4: dm = DM_CLIP; clipTop = 0; return;
        case 5: dm = DM_CALCS; subSel = 0; return;
        case 6: dm = DM_UTILS; subSel = 0; return;
        case 7: leaveDesk(); return;
    }
}

void PCTools::schedBuild() {
    schRows.clear();
    std::vector<int> on = planner.on(schDate);
    std::vector<bool> used(on.size(), false);
    for (int t = 8 * 60; t < 18 * 60; t += 30) {
        int idx = -1;
        for (size_t i = 0; i < on.size(); ++i)
            if (!used[i] && planner.items[on[i]].start == t) {
                idx = on[i];
                used[i] = true;
                break;
            }
        schRows.push_back({t, idx});
    }
    // entries without a time, or at other times, go in their place in the day
    for (size_t i = 0; i < on.size(); ++i) {
        if (used[i]) continue;
        const prod::PlanEntry& e = planner.items[on[i]];
        size_t at = 0;
        while (at < schRows.size() && schRows[at].first >= 0 && schRows[at].first <= e.start) ++at;
        if (e.start < 0) at = 0;
        schRows.insert(schRows.begin() + at, {e.start, on[i]});
    }
    schSlot = std::clamp(schSlot, 0, std::max(0, (int)schRows.size() - 1));
    schTodo = std::clamp(schTodo, 0, std::max(0, (int)todo.items.size() - 1));
}

void PCTools::dbOpen(const std::wstring& p) {
    std::string err;
    xb::Table t;
    if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // the first time: a small address book to start from
        std::vector<xb::Field> f(6);
        f[0] = {"NAME", 'C', 25, 0, 0};
        f[1] = {"COMPANY", 'C', 25, 0, 0};
        f[2] = {"PHONE", 'C', 14, 0, 0};
        f[3] = {"CITY", 'C', 20, 0, 0};
        f[4] = {"BIRTHDAY", 'D', 8, 0, 0};
        f[5] = {"NOTES", 'C', 40, 0, 0};
        if (!xb::Table::create(toUtf8(fromW(p)), f, err)) return error(err.c_str());
        if (t.load(toUtf8(fromW(p)), err)) {
            const char* rows[][4] = {{"Central Point Software", "Central Point Software", "503-690-8090", "Beaverton, OR"},
                                     {"Smith, Pat", "Acme Widgets", "555-0100", "Buffalo, NY"}};
            for (auto& r : rows) {
                int rec = t.appendBlank();
                for (int i = 0; i < 4; ++i) t.put(rec, i, xb::Val::C(r[i]));
            }
            t.save(err);
        }
    }
    if (!t.load(toUtf8(fromW(p)), err)) return error(err.c_str());
    db = std::move(t);
    dbPath = p;
    dbRec = 1;
    dbField = 0;
    dbTop = 0;
}

void PCTools::dbSave() {
    std::string err;
    if (!db.save(err)) error(err.c_str());
}

void PCTools::schedAdd() {
    if (schRows.empty()) return;
    auto row = schRows[schSlot];
    int date = schDate;
    if (row.second >= 0) {  // change the description
        int idx = row.second;
        ask(U"Appointment: ", U8(planner.items[idx].text), [this, idx](const std::u32string& t) {
            if (t.empty()) return;
            planner.items[idx].text = S8(t);
            writeFile(appDir(L"Productivity") + L"\\PLANNER.DAT", planner.save());
        });
        return;
    }
    ask(U"Appointment at " + U8(prod::timeText(row.first)) + U": ", U"", [this, row, date](const std::u32string& t) {
        if (t.empty()) return;
        prod::PlanEntry e;
        e.date = date;
        e.start = row.first;
        e.end = row.first >= 0 ? row.first + 30 : -1;
        e.text = S8(t);
        planner.add(e);
        writeFile(appDir(L"Productivity") + L"\\PLANNER.DAT", planner.save());
    });
}

void PCTools::deskKey(const Key& k) {
    if (k.vk == VK_F1 && !k.ctrl && !k.alt && !k.shift && dm != DM_SCI) {
        command(X_RWHELP);
        return;
    }
    switch (dm) {
        case DM_MENU:
            switch (k.vk) {
                case VK_UP: deskSel = (deskSel + kDeskN - 1) % kDeskN; break;
                case VK_DOWN: deskSel = (deskSel + 1) % kDeskN; break;
                case VK_RETURN: case VK_RIGHT: openModule(deskSel); break;
                case VK_ESCAPE: leaveDesk(); break;
                default:
                    for (int i = 0; i < kDeskN; ++i)
                        if ((int)kDeskItems[i][0] == k.vk && !k.ctrl && !k.alt) {
                            deskSel = i;
                            openModule(i);
                            eatChar = true;
                        }
            }
            return;
        case DM_CALCS:
        case DM_UTILS: {
            int n = dm == DM_CALCS ? kCalcN : kUtilN;
            const char32_t** items = dm == DM_CALCS ? kCalcItems : kUtilItems;
            int pick = -1;
            switch (k.vk) {
                case VK_UP: subSel = (subSel + n - 1) % n; return;
                case VK_DOWN: subSel = (subSel + 1) % n; return;
                case VK_ESCAPE: case VK_LEFT: dm = DM_MENU; return;
                case VK_RETURN: pick = subSel; break;
                default:
                    for (int i = 0; i < n; ++i)
                        if ((int)items[i][0] == k.vk) pick = i;
            }
            if (pick < 0) return;
            eatChar = true;
            if (dm == DM_CALCS) dm = pick == 0 ? DM_ALG : pick == 1 ? DM_FIN : pick == 2 ? DM_PROG : DM_SCI;
            else if (pick == 0) dm = DM_ASCII;
            else if (pick == 1) dm = DM_HOTKEYS;
            else {
                dm = DM_MENU;
                sysInfo();
            }
            finEntry.clear();
            return;
        }
        case DM_ALG:
            switch (k.vk) {
                case VK_ESCAPE: dm = DM_MENU; return;
                case VK_RETURN: alg.key('='); eatChar = true; return;
                case VK_BACK: alg.key('B'); eatChar = true; return;
                case VK_DELETE: alg.key('E'); return;
            }
            return;
        case DM_FIN:
            switch (k.vk) {
                case VK_ESCAPE: dm = DM_MENU; return;
                case VK_UP: finSel = (finSel + 4) % 5; finEntry.clear(); return;
                case VK_DOWN: case VK_TAB: finSel = (finSel + 1) % 5; finEntry.clear(); return;
                case VK_BACK: if (!finEntry.empty()) finEntry.pop_back(); eatChar = true; return;
                case VK_RETURN:
                    if (!finEntry.empty()) tvm.set(finSel, atof(S8(finEntry).c_str()));
                    finEntry.clear();
                    finSel = (finSel + 1) % 5;
                    eatChar = true;
                    return;
                case VK_F5:
                    if (!finEntry.empty()) finEntry.clear();
                    if (tvm.solve(finSel)) say(U"Computed");
                    else error("That cannot be computed from the other values");
                    return;
            }
            return;
        case DM_PROG:
            switch (k.vk) {
                case VK_ESCAPE: dm = DM_MENU; return;
                case VK_F5: prog.base = 16; return;
                case VK_F6: prog.base = 10; return;
                case VK_F7: prog.base = 8; return;
                case VK_F8: prog.base = 2; return;
                case VK_RETURN: prog.key('='); eatChar = true; return;
                case VK_BACK: prog.key('\b'); eatChar = true; return;
                case VK_DELETE: prog.key('#'); return;
            }
            return;
        case DM_SCI:
            switch (k.vk) {
                case VK_ESCAPE: dm = DM_MENU; return;
                case VK_F5: sciDeg = !sciDeg; return;
                case VK_BACK: if (!sciLine.empty()) sciLine.pop_back(); eatChar = true; return;
                case VK_RETURN: {
                    eatChar = true;
                    if (sciLine.empty()) return;
                    std::string err;
                    double v = pct::eval(S8(sciLine), sciDeg, sciAns, err);
                    if (!err.empty()) {
                        error(err.c_str());
                        return;
                    }
                    sciAns = v;
                    sciHist.push_back({sciLine, U"= " + U8(pct::fmt(v))});
                    sciLine.clear();
                    return;
                }
                case VK_UP:
                    if (!sciHist.empty()) sciLine = sciHist.back().first;
                    return;
            }
            return;
        case DM_SCHED: {
            if (k.vk == VK_ESCAPE) {
                dm = DM_MENU;
                return;
            }
            if (k.vk == VK_TAB) {
                schPane = (schPane + (k.shift ? 2 : 1)) % 3;
                return;
            }
            if (k.vk == VK_PRIOR) {
                schDate = prod::addMonths(schDate, -1);
                return;
            }
            if (k.vk == VK_NEXT) {
                schDate = prod::addMonths(schDate, 1);
                return;
            }
            std::wstring dir = appDir(L"Productivity");
            if (schPane == 0) {
                int d = k.vk == VK_LEFT ? -1 : k.vk == VK_RIGHT ? 1 : k.vk == VK_UP ? -7 : k.vk == VK_DOWN ? 7 : 0;
                if (d) schDate = prod::addDays(schDate, d);
                if (k.vk == VK_RETURN) schPane = 1;
                if (k.vk == VK_HOME) schDate = today();
                return;
            }
            if (schPane == 1) {
                int n = (int)schRows.size();
                switch (k.vk) {
                    case VK_UP: schSlot = std::max(0, schSlot - 1); return;
                    case VK_DOWN: schSlot = std::min(n - 1, schSlot + 1); return;
                    case VK_LEFT: schDate = prod::addDays(schDate, -1); return;
                    case VK_RIGHT: schDate = prod::addDays(schDate, 1); return;
                    case VK_INSERT: case VK_RETURN: schedAdd(); eatChar = true; return;
                    case VK_DELETE:
                        if (n && schRows[schSlot].second >= 0) {
                            planner.remove(schRows[schSlot].second);
                            writeFile(dir + L"\\PLANNER.DAT", planner.save());
                        }
                        return;
                    case VK_SPACE:
                        if (n && schRows[schSlot].second >= 0) {
                            planner.items[schRows[schSlot].second].done = !planner.items[schRows[schSlot].second].done;
                            writeFile(dir + L"\\PLANNER.DAT", planner.save());
                        }
                        eatChar = true;
                        return;
                }
                return;
            }
            int n = (int)todo.items.size();
            switch (k.vk) {
                case VK_UP: schTodo = std::max(0, schTodo - 1); return;
                case VK_DOWN: schTodo = std::min(std::max(0, n - 1), schTodo + 1); return;
                case VK_INSERT: case VK_RETURN:
                    eatChar = true;
                    ask(U"To do: ", U"", [this](const std::u32string& t) {
                        if (t.empty()) return;
                        prod::Todo td;
                        td.text = S8(t);
                        td.created = today();
                        todo.add(td);
                        writeFile(appDir(L"Productivity") + L"\\TODO.DAT", todo.save());
                    });
                    return;
                case VK_SPACE:
                    eatChar = true;
                    if (n) {
                        todo.complete(schTodo, today());
                        writeFile(dir + L"\\TODO.DAT", todo.save());
                    }
                    return;
                case VK_DELETE:
                    if (n) {
                        todo.items.erase(todo.items.begin() + schTodo);
                        writeFile(dir + L"\\TODO.DAT", todo.save());
                    }
                    return;
            }
            return;
        }
        case DM_DB: {
            int n = db.count(), nf = (int)db.fields.size();
            switch (k.vk) {
                case VK_ESCAPE:
                    if (db.dirty) dbSave();
                    dm = DM_MENU;
                    return;
                case VK_F5: dbForm = !dbForm; return;
                case VK_F2: dbSave(); say(U"Saved"); return;
                case VK_F3:
                    askFile(U"Open database (.DBF): ", [this](const std::wstring& p) { dbOpen(p); });
                    return;
                case VK_UP:
                    if (dbForm) dbField = std::max(0, dbField - 1);
                    else dbRec = std::max(1, dbRec - 1);
                    return;
                case VK_DOWN:
                    if (dbForm) dbField = std::min(nf - 1, dbField + 1);
                    else dbRec = std::min(std::max(1, n), dbRec + 1);
                    return;
                case VK_LEFT: if (!dbForm) dbField = std::max(0, dbField - 1); return;
                case VK_RIGHT: case VK_TAB: if (!dbForm) dbField = std::min(nf - 1, dbField + 1); return;
                case VK_PRIOR: dbRec = std::max(1, dbRec - (dbForm ? 1 : 10)); return;
                case VK_NEXT: dbRec = std::min(std::max(1, n), dbRec + (dbForm ? 1 : 10)); return;
                case VK_HOME: dbRec = 1; return;
                case VK_END: dbRec = std::max(1, n); return;
                case VK_INSERT:
                    if (!nf) return;
                    dbRec = db.appendBlank();
                    dbField = 0;
                    dbForm = true;
                    dbSave();
                    return;
                case VK_DELETE:
                    if (n) {
                        db.setDeleted(dbRec, !db.deleted(dbRec));
                        dbSave();
                    }
                    return;
                case VK_RETURN: {
                    if (!n || !nf) return;
                    eatChar = true;
                    const xb::Field& f = db.fields[dbField];
                    std::string cur = xb::trimR(db.raw(dbRec, dbField));
                    if (f.type == 'D' && cur.size() == 8) cur = cur.substr(4, 2) + "/" + cur.substr(6, 2) + "/" + cur.substr(0, 4);
                    int rec = dbRec, fi = dbField;
                    ask(U8(f.name) + U": ", U8(cur), [this, rec, fi](const std::u32string& v) {
                        const xb::Field& fd = db.fields[fi];
                        std::string s8 = S8(v);
                        xb::Val val;
                        if (fd.type == 'N') val = xb::Val::N(atof(s8.c_str()), fd.dec);
                        else if (fd.type == 'L') val = xb::Val::L(!s8.empty() && strchr("TtYy", s8[0]));
                        else if (fd.type == 'D') {
                            int d = 0;
                            if (s8.empty()) val = xb::Val::D(0);
                            else if (prod::parseDate(s8, today() / 10000, d)) val = xb::Val::D(xb::julian(d / 10000, d / 100 % 100, d % 100));
                            else return error("Type the date as mm/dd/yy");
                        } else val = xb::Val::C(s8);
                        db.put(rec, fi, val);
                        dbSave();
                    });
                    return;
                }
            }
            return;
        }
        case DM_CLIP:
            switch (k.vk) {
                case VK_ESCAPE: dm = DM_MENU; return;
                case VK_UP: clipTop = std::max(0, clipTop - 1); return;
                case VK_DOWN: ++clipTop; return;
                case 'P': {
                    std::u32string t = A.clipboardText();
                    if (t.empty()) return error("The clipboard holds no text");
                    A.ed().insertText(t);
                    say(U"Pasted into the document");
                    eatChar = true;
                    return;
                }
            }
            return;
        case DM_ASCII:
            switch (k.vk) {
                case VK_ESCAPE: dm = DM_MENU; return;
                case VK_LEFT: asciiSel = (asciiSel + 255) % 256; return;
                case VK_RIGHT: asciiSel = (asciiSel + 1) % 256; return;
                case VK_UP: asciiSel = (asciiSel + 240) % 256; return;
                case VK_DOWN: asciiSel = (asciiSel + 16) % 256; return;
                case VK_RETURN: {
                    char32_t ch = asciiSel < 32 ? cp437_to_uni[asciiSel] : fromCodepage(std::string(1, (char)asciiSel), 437)[0];
                    A.ed().insertText(std::u32string(1, ch));
                    say(U"Put in the document");
                    eatChar = true;
                    return;
                }
            }
            return;
        case DM_HOTKEYS:
            if (k.vk == VK_ESCAPE || k.vk == VK_RETURN) dm = DM_MENU;
            return;
    }
}

void PCTools::deskChar(char32_t c) {
    switch (dm) {
        case DM_ALG: {
            char ch = (char)c;
            if (c == U'x' || c == U'X') ch = '*';
            if (c == U'c' || c == U'C') ch = 'C';
            if (c == U'n' || c == U'N') ch = 'N';
            if (c == U's' || c == U'S') ch = 'S';
            if (c == U't' || c == U'T') ch = 'T';
            if (c == U'r' || c == U'R') ch = 'R';
            if (c == U'z' || c == U'Z') ch = 'Z';
            if (c == U'm') ch = 'M';
            if (c == U'M') ch = 'm';
            if (c < 128) alg.key(ch);
            return;
        }
        case DM_FIN:
            if ((c >= U'0' && c <= U'9') || c == U'.' || (c == U'-' && finEntry.empty())) finEntry += c;
            return;
        case DM_PROG:
            if (c == U'!') prog.key('_');
            else if (c < 128 && c > U' ') prog.key((char)c);
            return;
        case DM_SCI:
            if (c >= U' ' && c < 127) sciLine += c;
            return;
        default: return;
    }
}

}  // namespace

Theme* makePCToolsTheme(App& a) { return new PCTools(a); }
