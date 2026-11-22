// nc.cpp - The Norton Commander 3.0 (Peter Norton Computing, 1986-89): the two blue file panels,
// the DOS command line under them and the function-key bar at the bottom.
//
//   Tab               the other panel          Enter   go into a directory / open a file /
//   Ins               select a file                    run the command line
//   Gray + - *        select / unselect / invert a group
//   F3 View  F4 Edit  F5 Copy  F6 Rename or move  F7 Make directory  F8 Delete
//   F9 the pull-down menus (Left Files Commands Options Right)   F10 Quit
//   Alt-F1 / Alt-F2   drive of the left / right panel     Alt-F7 find file   Alt-F8 history
//   Ctrl-O            panels off (the output of the commands run)   Ctrl-U swap panels
//   Ctrl-P            the other panel on / off     Ctrl-Q quick view   Ctrl-R re-read
//   Ctrl-F3..F6       sort by name, extension, time, size     Ctrl-Enter the file name to the
//   command line
// File Commander/2 (makeFC2Theme) is the same look as the OS/2 Commander: its own panels, the
// [C:\DIR] prompt, the clock, full listings by default and Ctrl-A for the file attributes.
// Commands typed at the prompt run with cmd.exe in the panel's directory; their output shows on
// the user screen (Ctrl-O). F4 edits with the Commander's own editor; Enter on a document opens it
// with its Windows program.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <map>
#include <set>
#include <functional>
#include <thread>
#include "look.h"

using namespace look;

namespace {

std::u32string W32(const std::wstring& w) { return fromW(w); }

std::wstring lowerW2(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}
std::wstring joinPath(const std::wstring& d, const std::wstring& n) {
    if (d.empty()) return n;
    if (d.back() == L'\\') return d + n;
    return d + L"\\" + n;
}
std::wstring parentOf(const std::wstring& d) {
    if (d.size() <= 3) return d;  // C:\ .
    size_t s = d.find_last_of(L'\\', d.back() == L'\\' ? d.size() - 2 : std::wstring::npos);
    if (s == std::wstring::npos) return d;
    if (s == 2) return d.substr(0, 3);
    return d.substr(0, s);
}
std::wstring extW(const std::wstring& n) {
    size_t d = n.find_last_of(L'.');
    if (d == std::wstring::npos || d == 0) return L"";
    return lowerW2(n.substr(d + 1));
}
bool wildMatch(const std::wstring& pat, const std::wstring& s) {
    std::wstring p = lowerW2(pat), t = lowerW2(s);
    size_t pi = 0, ti = 0, star = std::wstring::npos, mark = 0;
    while (ti < t.size()) {
        if (pi < p.size() && (p[pi] == L'?' || p[pi] == t[ti])) {
            ++pi;
            ++ti;
        } else if (pi < p.size() && p[pi] == L'*') {
            star = pi++;
            mark = ti;
        } else if (star != std::wstring::npos) {
            pi = star + 1;
            ti = ++mark;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == L'*') ++pi;
    return pi == p.size();
}
std::u32string sizeStr(unsigned long long n) {
    std::u32string s = itou((long long)n), o;
    int c = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        o.insert(o.begin(), s[i]);
        if (++c % 3 == 0 && i > 0) o.insert(o.begin(), U',');
    }
    return o;
}
void dateTime(unsigned long long ft, std::u32string& date, std::u32string& time) {
    FILETIME f, lf;
    f.dwLowDateTime = (DWORD)ft;
    f.dwHighDateTime = (DWORD)(ft >> 32);
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&f, &lf);
    FileTimeToSystemTime(&lf, &st);
    char b[32];
    std::snprintf(b, sizeof b, "%02d-%02d-%02d", st.wMonth, st.wDay, st.wYear % 100);
    date = U(b);
    int h = st.wHour % 12 == 0 ? 12 : st.wHour % 12;
    std::snprintf(b, sizeof b, "%2d:%02d%c", h, st.wMinute, st.wHour < 12 ? 'a' : 'p');
    time = U(b);
}

// ---------------------------------------------------------------- file operations
bool copyTree(const std::wstring& from, const std::wstring& to, std::wstring& err) {
    DWORD a = GetFileAttributesW(from.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) {
        err = L"Cannot find " + from;
        return false;
    }
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        CreateDirectoryW(to.c_str(), nullptr);
        for (const DirEntry& e : listDir(from, L"*")) {
            if (e.name == L"..") continue;
            if (!copyTree(joinPath(from, e.name), joinPath(to, e.name), err)) return false;
        }
        return true;
    }
    if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) {
        err = L"Cannot copy " + fileNameOf(from);
        return false;
    }
    return true;
}
bool deleteTree(const std::wstring& p, std::wstring& err) {
    DWORD a = GetFileAttributesW(p.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return true;
    if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(p.c_str(), a & ~FILE_ATTRIBUTE_READONLY);
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        for (const DirEntry& e : listDir(p, L"*")) {
            if (e.name == L"..") continue;
            if (!deleteTree(joinPath(p, e.name), err)) return false;
        }
        if (!RemoveDirectoryW(p.c_str())) {
            err = L"Cannot remove " + fileNameOf(p);
            return false;
        }
        return true;
    }
    if (!DeleteFileW(p.c_str())) {
        err = L"Cannot delete " + fileNameOf(p);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- running commands
struct Runner {
    std::mutex mu;
    std::vector<std::u32string> lines{U""};
    std::atomic<bool> running{false};
    std::thread th;
    HWND wnd = nullptr;
    void add(const std::string& bytes) {
        std::lock_guard<std::mutex> g(mu);
        for (char c : bytes) {
            unsigned char u = (unsigned char)c;
            if (c == '\r') continue;
            if (c == '\n') {
                lines.emplace_back();
                if (lines.size() > 2000) lines.erase(lines.begin(), lines.begin() + 500);
                continue;
            }
            // the console's code page is OEM (437 on most systems)
            lines.back() += u < 0x80 ? (char32_t)u : (char32_t)u;
        }
    }
    void say(const std::u32string& t) {
        std::lock_guard<std::mutex> g(mu);
        if (!lines.back().empty()) lines.emplace_back();
        lines.back() = t;
        lines.emplace_back();
    }
    void start(const std::wstring& cmd, const std::wstring& dir) {
        if (running) return;
        if (th.joinable()) th.join();
        running = true;
        th = std::thread([this, cmd, dir] {
            SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
            HANDLE rd = nullptr, wr = nullptr;
            CreatePipe(&rd, &wr, &sa, 0);
            SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
            HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, nullptr);
            STARTUPINFOW si = {};
            si.cb = sizeof si;
            si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            si.hStdOutput = wr;
            si.hStdError = wr;
            si.hStdInput = nul;
            PROCESS_INFORMATION pi = {};
            std::wstring line = L"cmd.exe /c " + cmd;
            std::vector<wchar_t> buf(line.begin(), line.end());
            buf.push_back(0);
            BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi);
            CloseHandle(wr);
            if (!ok) {
                add("Bad command or file name\n");
            } else {
                char b[4096];
                DWORD n;
                while (ReadFile(rd, b, sizeof b, &n, nullptr) && n) {
                    add(std::string(b, n));
                    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
                }
                WaitForSingleObject(pi.hProcess, INFINITE);
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
            CloseHandle(rd);
            if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
            running = false;
            if (wnd) InvalidateRect(wnd, nullptr, FALSE);
        });
    }
    ~Runner() {
        if (th.joinable()) th.detach();
    }
};

// ================================================================ panels
struct Panel {
    std::wstring dir;
    std::vector<DirEntry> items;
    std::set<std::wstring> sel;
    int cur = 0, top = 0;
    int mode = 0;          // 0 brief, 1 full
    int sort = 0;          // 0 name, 1 extension, 2 time, 3 size, 4 unsorted
    bool on = true;
    std::wstring mask = L"*";
};

struct State {
    Panel p[2];
    int act = 0;
    bool init = false;
    bool panelsOff = false;
    std::vector<std::wstring> history;
    Runner run;
    bool mono = false;
};
State& ST(bool fc2 = false) {
    static State s, s2;  // File Commander/2 keeps its own panels
    return fc2 ? s2 : s;
}

struct PItem {
    std::string name, key;
    std::function<void()> act;
};

// ================================================================ the look
class NortonTheme : public LookBase {
public:
    explicit NortonTheme(App& a, bool fc2_ = false) : LookBase(a), S(ST(fc2_)), fc2(fc2_) {
        if (!S.init) {
            S.init = true;
            std::wstring d = A.cwd();
            S.p[0].dir = d;
            S.p[1].dir = d.substr(0, 3);
            S.mono = A.opt(fc2 ? "fc2.mono" : "nc.mono", 0) != 0;
            if (fc2) S.p[0].mode = S.p[1].mode = 1;  // FC/2 starts with the full listing (HPFS long names)
            reread(0);
            reread(1);
        }
        S.run.wnd = (HWND)A.hwnd;
    }
    const wchar_t* name() const override { return fc2 ? L"File Commander/2" : L"Norton Commander"; }
    bool idle() const override { return pr.type == Prompt::NONE && mode == M_PANELS && menuOpen < 0; }
    bool requestClose() override {
        quitAsk();
        return false;
    }

private:
    State& S;
    bool fc2 = false;  // File Commander/2: the Commander for OS/2
    enum Mode { M_PANELS, M_VIEW, M_EDIT, M_FIND, M_HELP, M_USER };
    Mode mode = M_PANELS;
    std::u32string cmd;
    int ccur = 0, histSel = -1;
    bool quickView = false;
    // colours
    uint8_t cPanel = AT(LIGHTCYAN, BLUE), cDir = AT(WHITE, BLUE), cFrame = AT(LIGHTCYAN, BLUE), cHead = AT(YELLOW, BLUE),
            cCursor = AT(BLACK, CYAN), cSelF = AT(YELLOW, BLUE), cSelCur = AT(YELLOW, CYAN), cKeyN = AT(WHITE, BLACK),
            cKeyL = AT(BLACK, CYAN), cCmd = AT(LIGHTGRAY, BLACK), cMenu = AT(BLACK, CYAN), cMenuSel = AT(WHITE, BLACK),
            cDlg = AT(BLACK, LIGHTGRAY), cDlgHi = AT(WHITE, LIGHTGRAY), cErr = AT(WHITE, RED);
    void colors() {
        if (S.mono) {
            cPanel = AT(LIGHTGRAY, BLACK);
            cDir = AT(WHITE, BLACK);
            cFrame = AT(LIGHTGRAY, BLACK);
            cHead = AT(WHITE, BLACK);
            cCursor = AT(BLACK, LIGHTGRAY);
            cSelF = AT(WHITE, BLACK);
            cSelCur = AT(WHITE, LIGHTGRAY);
            cKeyL = AT(BLACK, LIGHTGRAY);
            cMenu = AT(BLACK, LIGHTGRAY);
            cMenuSel = AT(LIGHTGRAY, BLACK);
            cDlg = AT(BLACK, LIGHTGRAY);
            cDlgHi = AT(WHITE, LIGHTGRAY);
            cErr = AT(BLACK, LIGHTGRAY);
        } else {
            cPanel = AT(LIGHTCYAN, BLUE);
            cDir = AT(WHITE, BLUE);
            cFrame = AT(LIGHTCYAN, BLUE);
            cHead = AT(YELLOW, BLUE);
            cCursor = AT(BLACK, CYAN);
            cSelF = AT(YELLOW, BLUE);
            cSelCur = AT(YELLOW, CYAN);
            cKeyL = AT(BLACK, CYAN);
            cMenu = AT(BLACK, CYAN);
            cMenuSel = AT(WHITE, BLACK);
            cDlg = AT(BLACK, LIGHTGRAY);
            cDlgHi = AT(WHITE, LIGHTGRAY);
            cErr = AT(WHITE, RED);
        }
    }

    // ============================================================ directories
    Panel& P() { return S.p[S.act]; }
    Panel& O() { return S.p[1 - S.act]; }
    void reread(int i, const std::wstring& keepName = L"") {
        Panel& p = S.p[i];
        std::wstring keep = keepName;
        if (keep.empty() && p.cur < (int)p.items.size()) keep = p.items[p.cur].name;
        std::vector<DirEntry> v = listDir(p.dir, L"*");
        std::vector<DirEntry> out;
        bool root = p.dir.size() <= 3;
        bool hasUp = false;
        for (DirEntry& e : v) {
            if (e.name == L"..") {
                if (root) continue;
                hasUp = true;
                continue;
            }
            if (!e.dir && p.mask != L"*" && p.mask != L"*.*" && !wildMatch(p.mask, e.name)) continue;
            out.push_back(e);
        }
        auto cmp = [&](const DirEntry& a, const DirEntry& b) {
            if (a.dir != b.dir) return a.dir;
            switch (p.sort) {
                case 1: {
                    std::wstring ea = extW(a.name), eb = extW(b.name);
                    if (ea != eb) return ea < eb;
                    break;
                }
                case 2:
                    if (a.mtime != b.mtime) return a.mtime > b.mtime;
                    break;
                case 3:
                    if (a.size != b.size) return a.size > b.size;
                    break;
                case 4: return false;
                default: break;
            }
            return lowerW2(a.name) < lowerW2(b.name);
        };
        if (p.sort != 4) std::stable_sort(out.begin(), out.end(), cmp);
        if (!root || hasUp) {
            DirEntry up;
            up.name = L"..";
            up.dir = true;
            if (!root) out.insert(out.begin(), up);
        }
        p.items = out;
        p.cur = 0;
        for (int k = 0; k < (int)p.items.size(); ++k)
            if (lowerW2(p.items[k].name) == lowerW2(keep)) p.cur = k;
        // the selection keeps only names that are still there
        std::set<std::wstring> keepSel;
        for (auto& e : p.items)
            if (p.sel.count(e.name)) keepSel.insert(e.name);
        p.sel = keepSel;
    }
    void rereadBoth() {
        reread(0);
        reread(1);
    }
    void chdirTo(int i, const std::wstring& d0, const std::wstring& focus = L"") {
        std::wstring d = d0;
        if (d.size() == 2 && d[1] == L':') d += L'\\';
        if (!isDir(d)) {
            err(U("Path not found: ") + W32(d));
            return;
        }
        // canonical form
        wchar_t buf[MAX_PATH * 2];
        DWORD n = GetFullPathNameW(d.c_str(), MAX_PATH * 2, buf, nullptr);
        if (n && n < MAX_PATH * 2) d = buf;
        if (d.size() > 3 && d.back() == L'\\') d.pop_back();
        Panel& p = S.p[i];
        p.dir = d;
        p.sel.clear();
        p.top = 0;
        reread(i, focus);
        if (i == S.act) A.setCwd(d);
    }
    std::wstring curPath() {
        Panel& p = P();
        if (p.cur >= (int)p.items.size()) return L"";
        return joinPath(p.dir, p.items[p.cur].name);
    }
    // the files an operation acts on: the selection, or the file under the cursor
    std::vector<std::wstring> targets() {
        Panel& p = P();
        std::vector<std::wstring> r;
        for (auto& e : p.items)
            if (p.sel.count(e.name)) r.push_back(e.name);
        if (r.empty() && p.cur < (int)p.items.size() && p.items[p.cur].name != L"..") r.push_back(p.items[p.cur].name);
        return r;
    }

    // ============================================================ drawing
    int panelH() const { return H - 2; }
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        colors();
        s.clear(cCmd);
        s.curOn = false;
        switch (mode) {
            case M_VIEW: drawViewer(s); return;
            case M_EDIT: drawEditor(s); return;
            case M_HELP: drawHelp(s); return;
            default: break;
        }
        bool running = S.run.running;
        if (S.panelsOff || running || mode == M_USER) drawUser(s);
        else {
            int half = W / 2;
            if (S.p[0].on) drawPanel(s, 0, 0, half);
            else drawUserPart(s, 0, half);
            if (quickView && S.act == 0) drawQuick(s, half, W - half);
            else if (quickView && S.act == 1) drawQuick(s, 0, half);
            if (S.p[1].on && !(quickView && S.act == 0)) drawPanel(s, 1, half, W - half);
            else if (!S.p[1].on) drawUserPart(s, half, W - half);
        }
        if (fc2 && !S.panelsOff && !running && mode != M_USER && menuOpen < 0) {
            // FC/2's clock in the top right corner
            SYSTEMTIME t;
            GetLocalTime(&t);
            char b[16];
            std::snprintf(b, sizeof b, " %2d:%02d%c ", t.wHour % 12 ? t.wHour % 12 : 12, t.wMinute, t.wHour < 12 ? 'a' : 'p');
            s.text(W - 9, 0, b, cCursor);
        }
        if (mode == M_FIND) drawFind(s);
        drawCmdLine(s);
        drawKeys(s);
        if (menuOpen >= 0) drawMenu(s);
        if (pr.type != Prompt::NONE) drawDialog(s);
        if (!msg.empty() && pr.type == Prompt::NONE) {
            int w = std::min(W - 4, (int)msg.size() + 6), x = (W - w) / 2, y = H / 2 - 2;
            s.fill(x, y, w, 5, U' ', cErr);
            s.box(x, y, w, 5, cErr, true);
            s.text(x + 3, y + 2, fitMsg(msg, w - 6), cErr, w - 6);
        }
    }
    void drawUserPart(Screen& s, int x0, int w) {
        std::lock_guard<std::mutex> g(S.run.mu);
        auto& L = S.run.lines;
        int rows = panelH();
        int start = std::max(0, (int)L.size() - rows);
        for (int i = 0; i < rows && start + i < (int)L.size(); ++i) s.text(x0, i, L[start + i].substr(0, std::max(0, w)), cCmd, w);
    }
    void drawUser(Screen& s) { drawUserPart(s, 0, W); }

    void drawPanel(Screen& s, int i, int x0, int w) {
        Panel& p = S.p[i];
        int h = panelH();
        bool active = i == S.act;
        s.fill(x0, 0, w, h, U' ', cPanel);
        s.box(x0, 0, w, h, cFrame, true);
        int listY = 2, listH = h - 5;  // header row, items, separator, mini status
        int sepY = h - 3;
        for (int x = x0 + 1; x < x0 + w - 1; ++x) s.put(x, sepY, 0x2500, cFrame);
        s.put(x0, sepY, 0x255F, cFrame);
        s.put(x0 + w - 1, sepY, 0x2562, cFrame);
        // columns
        std::vector<std::pair<int, int>> cols;  // x, width
        if (p.mode == 0) {
            int cw = (w - 2) / 3;
            for (int c = 0; c < 3; ++c) cols.push_back({x0 + 1 + c * cw, c == 2 ? w - 2 - 2 * cw : cw});
        } else {
            cols.push_back({x0 + 1, w - 2});
        }
        for (size_t c = 0; c < cols.size(); ++c) {
            if (c > 0)
                for (int y = 1; y < sepY; ++y) s.put(cols[c].first - 1, y, 0x2502, cFrame);
            if (c > 0) {
                s.put(cols[c].first - 1, 0, 0x2564, cFrame);
                s.put(cols[c].first - 1, sepY, 0x2534, cFrame);
            }
        }
        int fullNameW = std::max(8, w - 2 - 30);
        if (p.mode == 0)
            for (auto& c : cols) s.text(c.first + (c.second - 4) / 2, 1, "Name", cHead);
        else {
            s.text(x0 + 1 + (fullNameW - 4) / 2, 1, "Name", cHead);
            int sx = x0 + 1 + fullNameW;
            s.put(sx, 1, 0x2502, cFrame);
            s.text(sx + 3, 1, "Size", cHead);
            s.put(sx + 10, 1, 0x2502, cFrame);
            s.text(sx + 12, 1, "Date", cHead);
            s.put(sx + 21, 1, 0x2502, cFrame);
            s.text(sx + 23, 1, "Time", cHead);
            for (int y = 2; y < sepY; ++y) {
                s.put(sx, y, 0x2502, cFrame);
                s.put(sx + 10, y, 0x2502, cFrame);
                s.put(sx + 21, y, 0x2502, cFrame);
            }
            for (int x : {sx, sx + 10, sx + 21}) {
                s.put(x, 0, 0x2564, cFrame);
                s.put(x, sepY, 0x2534, cFrame);
            }
        }
        int per = p.mode == 0 ? listH * 3 : listH;
        int n = (int)p.items.size();
        p.cur = std::clamp(p.cur, 0, std::max(0, n - 1));
        if (p.cur < p.top) p.top = p.mode == 0 ? (p.cur / listH) * listH : p.cur;
        if (p.cur >= p.top + per) p.top = p.mode == 0 ? (p.cur / listH - 2) * listH : p.cur - per + 1;
        p.top = std::max(0, p.top);
        for (int k = 0; k < per && p.top + k < n; ++k) {
            int idx = p.top + k;
            const DirEntry& e = p.items[idx];
            int col = p.mode == 0 ? k / listH : 0, row = p.mode == 0 ? k % listH : k;
            int x = cols[col].first, cw = p.mode == 0 ? cols[col].second : fullNameW;
            int y = listY + row;
            bool selF = p.sel.count(e.name) > 0;
            bool isCur = active && idx == p.cur;
            uint8_t at = isCur ? (selF ? cSelCur : cCursor) : selF ? cSelF : e.dir ? cDir : cPanel;
            std::u32string nm = W32(e.name);
            if (e.dir && e.name != L"..") nm = upper(nm);
            if (isCur) s.fill(x, y, p.mode == 0 ? cw : w - 2, 1, U' ', at);
            s.text(x, y, nm, at, cw);
            if ((int)nm.size() > cw && cw > 1) s.put(x + cw - 1, y, U'}', at);
            if (p.mode == 1) {
                int sx = x0 + 1 + fullNameW;
                std::u32string sz = e.dir ? (e.name == L".." ? U("UP--DIR") : U("SUB-DIR")) : sizeStr(e.size);
                if (sz.size() > 9) sz = itou((long long)(e.size / 1024)) + U("K");
                std::u32string d, t;
                if (e.mtime) dateTime(e.mtime, d, t);
                uint8_t at2 = isCur ? at : (selF ? cSelF : cPanel);
                s.text(sx + 10 - (int)sz.size(), y, sz, at2);
                s.text(sx + 12, y, d, at2);
                s.text(sx + 22, y, t, at2);
            }
        }
        // the path in the top border
        std::u32string title = U(" ") + W32(p.dir.size() == 2 ? p.dir + L"\\" : p.dir) + U(" ");
        if ((int)title.size() > w - 4) title = U(" ...") + title.substr(title.size() - (w - 8));
        s.text(x0 + (w - (int)title.size()) / 2, 0, title, active ? cCursor : cFrame);
        // mini status: the current file, or what is selected
        std::u32string mini;
        if (!p.sel.empty()) {
            unsigned long long bytes = 0;
            for (auto& e : p.items)
                if (p.sel.count(e.name) && !e.dir) bytes += e.size;
            mini = sizeStr(bytes) + U(" bytes in ") + itou((long long)p.sel.size()) + U(" selected file") + (p.sel.size() == 1 ? U("") : U("s"));
            s.text(x0 + 1 + std::max(0, (w - 2 - (int)mini.size()) / 2), h - 2, mini, cSelF, w - 2);
        } else if (p.cur < n) {
            const DirEntry& e = p.items[p.cur];
            std::u32string d, t;
            if (e.mtime) dateTime(e.mtime, d, t);
            std::u32string sz = e.dir ? (e.name == L".." ? U("UP--DIR") : U("SUB-DIR")) : sizeStr(e.size);
            int nw = std::max(4, w - 2 - 30);
            s.text(x0 + 1, h - 2, W32(e.name), cPanel, nw);
            s.text(x0 + 1 + nw + 9 - (int)sz.size(), h - 2, sz, cPanel);
            s.text(x0 + w - 20, h - 2, d, cPanel);
            s.text(x0 + w - 10, h - 2, t, cPanel);
        }
        // free space in the bottom border of the active panel
        if (active) {
            ULARGE_INTEGER fb;
            if (GetDiskFreeSpaceExW(p.dir.c_str(), &fb, nullptr, nullptr)) {
                std::u32string f = U(" ") + sizeStr(fb.QuadPart) + U(" bytes free ");
                if ((int)f.size() < w - 4) s.text(x0 + (w - (int)f.size()) / 2, h - 1, f, cFrame);
            }
        }
    }

    void drawQuick(Screen& s, int x0, int w) {
        int h = panelH();
        s.fill(x0, 0, w, h, U' ', cPanel);
        s.box(x0, 0, w, h, cFrame, true);
        s.text(x0 + 2, 0, " Quick View ", cHead);
        std::wstring p = curPath();
        if (p.empty() || isDir(p)) {
            Panel& pp = P();
            if (!p.empty()) {
                unsigned long long bytes = 0;
                int files = 0, dirs = 0;
                for (const DirEntry& e : listDir(p, L"*")) {
                    if (e.name == L"..") continue;
                    if (e.dir) ++dirs;
                    else {
                        ++files;
                        bytes += e.size;
                    }
                }
                s.text(x0 + 2, 2, U("Directory ") + W32(fileNameOf(p)), cHead, w - 4);
                s.text(x0 + 2, 4, itou(files) + U(" files, ") + itou(dirs) + U(" directories"), cPanel, w - 4);
                s.text(x0 + 2, 5, sizeStr(bytes) + U(" bytes"), cPanel, w - 4);
            }
            (void)pp;
            return;
        }
        FILE* f = _wfopen(p.c_str(), L"rb");
        if (!f) return;
        char buf[8192];
        size_t n = std::fread(buf, 1, sizeof buf, f);
        std::fclose(f);
        int y = 1, x = 0;
        for (size_t i = 0; i < n && y < h - 1; ++i) {
            unsigned char c = (unsigned char)buf[i];
            if (c == '\n') {
                ++y;
                x = 0;
                continue;
            }
            if (c == '\r') continue;
            if (x < w - 2) s.put(x0 + 1 + x, y, c < 32 ? U'.' : (char32_t)c, cPanel);
            ++x;
        }
    }

    void drawCmdLine(Screen& s) {
        int y = H - 2;
        s.fill(0, y, W, 1, U' ', cCmd);
        std::u32string where = W32(P().dir.size() == 2 ? P().dir + L"\\" : P().dir);
        std::u32string prompt = fc2 ? U("[") + where + U("]") : where + U(">");  // OS/2's prompt: [C:\OS2]
        int x = s.text(0, y, prompt, cCmd, W - 10);
        int room = W - x - 1;
        int sc = std::max(0, ccur - room + 1);
        s.text(x, y, cmd.substr(std::min((size_t)sc, cmd.size())), cCmd, room);
        if (pr.type == Prompt::NONE && menuOpen < 0 && mode != M_FIND) {
            s.curOn = true;
            s.curX = x + ccur - sc;
            s.curY = y;
            s.curBlock = false;
        }
    }
    void drawKeys(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cCmd);
        static const char* labels[] = {"Help", "Menu", "View", "Edit", "Copy", "RenMov", "Mkdir", "Delete", "PullDn", "Quit"};
        int slot = W / 10, x = 0;
        for (int i = 0; i < 10; ++i) {
            std::string n = std::to_string(i + 1);
            s.text(x, y, n.c_str(), cKeyN);
            s.fill(x + (int)n.size(), y, slot - (int)n.size() - (i < 9 ? 1 : 0), 1, U' ', cKeyL);
            s.text(x + (int)n.size(), y, labels[i], cKeyL, slot - (int)n.size() - 1);
            x += slot;
        }
    }

    // ============================================================ the dialogs (prompts)
    void drawDialog(Screen& s) {
        int w = std::min(W - 6, std::max(50, (int)pr.label.size() + 8)), h = pr.type == Prompt::TEXT ? 6 : 5;
        int x = (W - w) / 2, y = H / 2 - 4;
        s.fill(x, y, w, h, U' ', cDlg);
        s.box(x, y, w, h, cDlg, true);
        if (W > 40) s.shadow(x, y, w, h);
        if (pr.type == Prompt::TEXT) {
            s.text(x + 3, y + 1, pr.label, cDlg, w - 6);
            s.fill(x + 3, y + 2, w - 6, 1, U' ', cCursor);
            int room = w - 7;
            int sc = std::max(0, pr.icur - room + 1);
            s.text(x + 3, y + 2, pr.input.substr(std::min((size_t)sc, pr.input.size())), cCursor, room);
            s.curX = x + 3 + pr.icur - sc;
            s.curY = y + 2;
            s.curOn = true;
            s.text(x + 3, y + 4, "Enter: OK   Esc: cancel", cDlgHi, w - 6);
        } else {
            s.text(x + 3, y + 2, pr.label, cDlg, w - 6);
            s.curX = std::min(x + 3 + (int)pr.label.size(), x + w - 3);
            s.curY = y + 2;
            s.curOn = true;
        }
        s.curBlock = false;
    }
    void err(const std::u32string& m) {
        msg = m;
        A.beep();
    }

    // ============================================================ keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) return;
        if (!msg.empty()) {
            msg.clear();
            eatChar = true;
            return;
        }
        if (menuOpen >= 0) {
            menuKey(k);
            return;
        }
        switch (mode) {
            case M_VIEW: viewKey(k); return;
            case M_EDIT: editKey(k); return;
            case M_HELP: eatChar = true; mode = M_PANELS; return;
            case M_FIND: findKey(k); return;
            case M_USER:
                eatChar = true;
                mode = M_PANELS;
                S.panelsOff = false;
                return;
            default: break;
        }
        if (S.run.running) {
            eatChar = true;
            return;
        }
        panelKey(k);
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
        if (mode == M_EDIT) {
            if (c >= 32) {
                ed->overwrite = edOver;
                ed->typeChar(c);
            }
            return;
        }
        if (mode == M_VIEW) {
            if (c == U'/' ) {}
            return;
        }
        if (mode != M_PANELS || S.run.running) return;
        if (c < 32) return;
        // gray + - * with an empty command line select groups
        if (cmd.empty() && (c == U'+' || c == U'-' || c == U'*')) {
            groupSelect(c);
            return;
        }
        cmd.insert(cmd.begin() + ccur++, c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (pr.type != Prompt::NONE) return;
        if (menuOpen >= 0) {
            menuMouse(x, y);
            return;
        }
        if (mode != M_PANELS || S.panelsOff) return;
        if (y == H - 1) {
            int slot = W / 10, f = x / std::max(1, slot);
            Key k;
            k.vk = FK(f + 1);
            panelKey(k);
            return;
        }
        if (y >= panelH()) return;
        int half = W / 2;
        int i = x < half ? 0 : 1;
        if (!S.p[i].on) return;
        S.act = i;
        A.setCwd(P().dir);
        Panel& p = P();
        int x0 = i == 0 ? 0 : half, w = i == 0 ? half : W - half;
        int listH = panelH() - 5, row = y - 2;
        if (row < 0 || row >= listH) return;
        int idx;
        if (p.mode == 0) {
            int cw = (w - 2) / 3, col = std::min(2, (x - x0 - 1) / std::max(1, cw));
            idx = p.top + col * listH + row;
        } else {
            idx = p.top + row;
        }
        if (idx < (int)p.items.size()) {
            p.cur = idx;
            if (ev == ME_DBL) enter();
        }
    }
    void onWheel(int lines) override {
        if (mode == M_VIEW) {
            vTop = std::max(0, vTop - lines * 3);
            return;
        }
        if (mode != M_PANELS) return;
        Panel& p = P();
        p.cur = std::clamp(p.cur - lines, 0, std::max(0, (int)p.items.size() - 1));
    }

    void panelKey(const Key& k) {
        Panel& p = P();
        int n = (int)p.items.size();
        int listH = panelH() - 5;
        if (k.alt && !k.ctrl) {
            eatChar = true;
            switch (k.vk) {
                case FK(1):
                case FK(2): driveMenu(k.vk == FK(1) ? 0 : 1); return;
                case FK(7): findAsk(); return;
                case FK(8): historyMenu(); return;
                case FK(10): treeAsk(); return;
                default: eatChar = false; return;
            }
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'O':
                    eatChar = true;
                    S.panelsOff = !S.panelsOff;
                    if (S.panelsOff) mode = M_USER;
                    return;
                case 'U':
                    eatChar = true;
                    std::swap(S.p[0], S.p[1]);
                    S.act = 1 - S.act;
                    return;
                case 'P':
                    eatChar = true;
                    O().on = !O().on;
                    return;
                case 'Q':
                    eatChar = true;
                    quickView = !quickView;
                    return;
                case 'R':
                    eatChar = true;
                    reread(S.act);
                    return;
                case 'L':
                    eatChar = true;
                    infoBox();
                    return;
                case 'A':
                    if (!fc2) break;
                    eatChar = true;
                    attribAsk();
                    return;
                case VK_RETURN:
                    eatChar = true;
                    if (p.cur < n) {
                        std::u32string nm = W32(p.items[p.cur].name);
                        if (nm.find(U' ') != std::u32string::npos) nm = U("\"") + nm + U("\"");
                        cmd.insert(ccur, nm + U(" "));
                        ccur += (int)nm.size() + 1;
                    }
                    return;
                case 'E':
                case 'X':
                    eatChar = true;
                    historyStep(k.vk == 'E' ? 1 : -1);
                    return;
                case 'Y':
                    eatChar = true;
                    cmd.clear();
                    ccur = 0;
                    return;
                case FK(1):
                case FK(2):
                    S.p[k.vk == FK(1) ? 0 : 1].on = !S.p[k.vk == FK(1) ? 0 : 1].on;
                    return;
                case FK(3): setSort(0); return;
                case FK(4): setSort(1); return;
                case FK(5): setSort(2); return;
                case FK(6): setSort(3); return;
                case FK(7): setSort(4); return;
                case VK_LEFT:
                    while (ccur > 0 && cmd[ccur - 1] == U' ') --ccur;
                    while (ccur > 0 && cmd[ccur - 1] != U' ') --ccur;
                    return;
                case VK_RIGHT:
                    while (ccur < (int)cmd.size() && cmd[ccur] != U' ') ++ccur;
                    while (ccur < (int)cmd.size() && cmd[ccur] == U' ') ++ccur;
                    return;
                case VK_PRIOR: chdirTo(S.act, parentOf(p.dir), fileNameOf(p.dir)); return;
                case VK_NEXT:
                    if (p.cur < n && p.items[p.cur].dir) enter();
                    return;
                case '\\': chdirTo(S.act, p.dir.substr(0, 3)); return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_TAB:
                eatChar = true;
                if (O().on) {
                    S.act = 1 - S.act;
                    A.setCwd(P().dir);
                }
                return;
            case VK_UP: p.cur = std::max(0, p.cur - 1); return;
            case VK_DOWN: p.cur = std::min(n - 1, p.cur + 1); return;
            case VK_LEFT:
                if (!cmd.empty()) {
                    if (ccur > 0) --ccur;
                    return;
                }
                if (p.mode == 0) p.cur = std::max(0, p.cur - listH);
                return;
            case VK_RIGHT:
                if (!cmd.empty()) {
                    if (ccur < (int)cmd.size()) ++ccur;
                    return;
                }
                if (p.mode == 0) p.cur = std::min(n - 1, p.cur + listH);
                return;
            case VK_HOME:
                if (!cmd.empty()) ccur = 0;
                else p.cur = 0;
                return;
            case VK_END:
                if (!cmd.empty()) ccur = (int)cmd.size();
                else p.cur = n - 1;
                return;
            case VK_PRIOR: p.cur = std::max(0, p.cur - (p.mode == 0 ? listH * 3 - 1 : listH - 1)); return;
            case VK_NEXT: p.cur = std::min(n - 1, p.cur + (p.mode == 0 ? listH * 3 - 1 : listH - 1)); return;
            case VK_INSERT:
                if (p.cur < n && p.items[p.cur].name != L"..") {
                    const std::wstring& nm = p.items[p.cur].name;
                    if (p.sel.count(nm)) p.sel.erase(nm);
                    else p.sel.insert(nm);
                }
                p.cur = std::min(n - 1, p.cur + 1);
                return;
            case VK_ADD:
            case VK_SUBTRACT:
            case VK_MULTIPLY:
                if (cmd.empty()) {
                    eatChar = true;
                    groupSelect(k.vk == VK_ADD ? U'+' : k.vk == VK_SUBTRACT ? U'-' : U'*');
                }
                return;
            case VK_RETURN:
                eatChar = true;
                if (!cmd.empty()) runCmd();
                else enter();
                return;
            case VK_BACK:
                eatChar = true;
                if (ccur > 0) cmd.erase(--ccur, 1);
                return;
            case VK_DELETE:
                if (!cmd.empty()) {
                    if (ccur < (int)cmd.size()) cmd.erase(ccur, 1);
                }
                return;
            case VK_ESCAPE:
                eatChar = true;
                cmd.clear();
                ccur = 0;
                return;
            case FK(1): mode = M_HELP; return;
            case FK(2): userMenu(); return;
            case FK(3): view(); return;
            case FK(4): edit(); return;
            case FK(5): copyMove(false); return;
            case FK(6): copyMove(true); return;
            case FK(7): mkdirAsk(); return;
            case FK(8): deleteAsk(); return;
            case FK(9): openMenu(S.act == 0 ? 0 : 4); return;
            case FK(10): quitAsk(); return;
            default: return;
        }
    }

    void setSort(int s) {
        P().sort = s;
        reread(S.act);
    }
    void groupSelect(char32_t op) {
        Panel& p = P();
        if (op == U'*') {
            for (auto& e : p.items) {
                if (e.dir) continue;
                if (p.sel.count(e.name)) p.sel.erase(e.name);
                else p.sel.insert(e.name);
            }
            return;
        }
        ask(op == U'+' ? U("Select the files: ") : U("Unselect the files: "), U("*.*"), [this, op](const std::u32string& v) {
            std::wstring pat = toW(v);
            if (pat == L"*.*") pat = L"*";
            Panel& pp = P();
            for (auto& e : pp.items) {
                if (e.dir || !wildMatch(pat, e.name)) continue;
                if (op == U'+') pp.sel.insert(e.name);
                else pp.sel.erase(e.name);
            }
        });
    }
    void enter() {
        Panel& p = P();
        if (p.cur >= (int)p.items.size()) return;
        const DirEntry& e = p.items[p.cur];
        if (e.name == L"..") {
            chdirTo(S.act, parentOf(p.dir), fileNameOf(p.dir));
            return;
        }
        std::wstring full = joinPath(p.dir, e.name);
        if (e.dir) {
            chdirTo(S.act, full);
            return;
        }
        std::wstring x = extW(e.name);
        if (x == L"exe" || x == L"com" || x == L"bat" || x == L"cmd") {
            std::wstring c = L"\"" + full + L"\"";
            S.history.push_back(c);
            if (x == L"exe" || x == L"com") ShellExecuteW((HWND)A.hwnd, L"open", full.c_str(), nullptr, p.dir.c_str(), SW_SHOWNORMAL);
            else runLine(c);
            return;
        }
        A.openWithShell(full);
    }

    // ---------------------------------------------------------------- the command line
    void runLine(const std::wstring& c) {
        S.run.say(W32(P().dir + L">" + c));
        S.run.start(c, P().dir);
    }
    void runCmd() {
        std::wstring c = toW(cmd);
        cmd.clear();
        ccur = 0;
        histSel = -1;
        while (!c.empty() && c.back() == L' ') c.pop_back();
        while (!c.empty() && c.front() == L' ') c.erase(0, 1);
        if (c.empty()) return;
        S.history.push_back(c);
        if (S.history.size() > 50) S.history.erase(S.history.begin());
        std::wstring lc = lowerW2(c);
        // cd and drive changes act on the panel
        if (c.size() == 2 && c[1] == L':') {
            chdirTo(S.act, c + L"\\");
            return;
        }
        if (lc == L"cd" || lc.rfind(L"cd ", 0) == 0 || lc.rfind(L"cd\\", 0) == 0 || lc.rfind(L"cd..", 0) == 0 || lc.rfind(L"chdir ", 0) == 0) {
            std::wstring arg = lc == L"cd" ? L"" : c.substr(lc.rfind(L"chdir ", 0) == 0 ? 6 : 2);
            while (!arg.empty() && arg.front() == L' ') arg.erase(0, 1);
            if (arg.size() >= 2 && arg.front() == L'"' && arg.back() == L'"') arg = arg.substr(1, arg.size() - 2);
            if (arg.empty()) {
                S.run.say(W32(P().dir));
                return;
            }
            std::wstring target = (arg.size() > 1 && arg[1] == L':') || arg[0] == L'\\' ? (arg[0] == L'\\' ? P().dir.substr(0, 2) + arg : arg) : joinPath(P().dir, arg);
            chdirTo(S.act, target);
            return;
        }
        if (lc == L"cls") {
            std::lock_guard<std::mutex> g(S.run.mu);
            S.run.lines.assign(1, U"");
            return;
        }
        if (lc == L"exit") {
            quitAsk();
            return;
        }
        runLine(c);
    }
    void historyStep(int d) {
        if (S.history.empty()) return;
        int n = (int)S.history.size();
        histSel = histSel < 0 ? (d > 0 ? n - 1 : 0) : std::clamp(histSel + (d > 0 ? -1 : 1), 0, n - 1);
        cmd = W32(S.history[histSel]);
        ccur = (int)cmd.size();
    }

    // ---------------------------------------------------------------- file commands
    void copyMove(bool move) {
        std::vector<std::wstring> t = targets();
        if (t.empty()) return;
        std::wstring dest = O().dir;
        std::u32string what = t.size() == 1 ? W32(t[0]) : itou((long long)t.size()) + U(" files");
        ask((move ? U("Rename or move ") : U("Copy ")) + what + U(" to:"), W32(dest), [this, t, move](const std::u32string& v) {
            std::wstring to = toW(v);
            if (to.empty()) return;
            if (to.size() < 2 || (to[1] != L':' && to[0] != L'\\')) to = joinPath(P().dir, to);
            bool toDir = isDir(to);
            if (t.size() > 1 && !toDir) {
                err(U("The target must be a directory"));
                return;
            }
            std::wstring e;
            for (const std::wstring& nm : t) {
                std::wstring from = joinPath(P().dir, nm);
                std::wstring target = toDir ? joinPath(to, nm) : to;
                if (lowerW2(from) == lowerW2(target)) continue;
                bool ok;
                if (move) {
                    ok = MoveFileExW(from.c_str(), target.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING) != 0;
                    if (!ok && isDir(from)) {  // across drives
                        ok = copyTree(from, target, e) && deleteTree(from, e);
                    }
                    if (!ok && e.empty()) e = L"Cannot move " + nm;
                } else {
                    ok = copyTree(from, target, e);
                }
                if (!ok) {
                    err(W32(e));
                    break;
                }
            }
            P().sel.clear();
            rereadBoth();
        });
        pr.fresh = false;
    }
    void mkdirAsk() {
        ask(U("Create the directory:"), U(""), [this](const std::u32string& v) {
            std::wstring n = toW(v);
            if (n.empty()) return;
            std::wstring full = n.size() > 1 && (n[1] == L':' || n[0] == L'\\') ? n : joinPath(P().dir, n);
            if (!CreateDirectoryW(full.c_str(), nullptr)) {
                err(U("Cannot create the directory ") + v);
                return;
            }
            reread(S.act, fileNameOf(full));
            reread(1 - S.act);
        });
    }
    void deleteAsk() {
        std::vector<std::wstring> t = targets();
        if (t.empty()) return;
        std::u32string what = t.size() == 1 ? W32(t[0]) : itou((long long)t.size()) + U(" files");
        askYN(U("Delete ") + what + U("? (Y/N) "), [this, t](bool y) {
            if (!y) return;
            std::wstring e;
            for (const std::wstring& nm : t) {
                std::wstring full = joinPath(P().dir, nm);
                if (isDir(full)) {
                    // a directory with files asks again, as the Commander did
                    bool empty = true;
                    for (const DirEntry& d : listDir(full, L"*"))
                        if (d.name != L"..") empty = false;
                    if (!empty && t.size() == 1) {
                        askYN(U("The directory ") + W32(nm) + U(" is not empty. Delete it and all it holds? (Y/N) "), [this, full](bool y2) {
                            if (!y2) return;
                            std::wstring e2;
                            if (!deleteTree(full, e2)) err(W32(e2));
                            rereadBoth();
                        });
                        return;
                    }
                }
                if (!deleteTree(full, e)) {
                    err(W32(e));
                    break;
                }
            }
            P().sel.clear();
            rereadBoth();
        });
    }
    void infoBox() {
        Panel& p = P();
        unsigned long long bytes = 0;
        int files = 0;
        for (auto& e : p.items)
            if (!e.dir) {
                ++files;
                bytes += e.size;
            }
        ULARGE_INTEGER fb, tb;
        std::u32string free;
        if (GetDiskFreeSpaceExW(p.dir.c_str(), &fb, &tb, nullptr)) free = sizeStr(fb.QuadPart) + U(" bytes free of ") + sizeStr(tb.QuadPart);
        msg = itou(files) + U(" files use ") + sizeStr(bytes) + U(" bytes.  ") + free;
    }
    void driveMenu(int panel) {
        std::vector<std::wstring> d = listDrives();
        std::vector<PItem> items;
        for (const std::wstring& x : d) {
            std::string label = wToUtf8(x.substr(0, 2));
            items.push_back({"&" + label, "", [this, panel, x] {
                                 S.act = panel;
                                 S.p[panel].on = true;
                                 chdirTo(panel, x);
                             }});
        }
        popup = {"Drive", items};
        menuOpen = 99;
        menuItem = 0;
        for (int i = 0; i < (int)d.size(); ++i)
            if (towupper(S.p[panel].dir[0]) == towupper(d[i][0])) menuItem = i;
        popupX = panel == 0 ? 2 : W / 2 + 2;
    }
    void historyMenu() {
        if (S.history.empty()) {
            err(U("The history is empty"));
            return;
        }
        std::vector<PItem> items;
        int n = (int)S.history.size();
        for (int i = std::max(0, n - 16); i < n; ++i) {
            std::wstring c = S.history[i];
            items.push_back({wToUtf8(c), "", [this, c] {
                                 cmd = W32(c);
                                 ccur = (int)cmd.size();
                             }});
        }
        popup = {"History", items};
        menuOpen = 99;
        menuItem = (int)items.size() - 1;
        popupX = 4;
    }
    void userMenu() {
        std::vector<PItem> items = {
            {"&Notepad on this file", "", [this] {
                 std::wstring p = curPath();
                 if (!p.empty()) ShellExecuteW((HWND)A.hwnd, L"open", L"notepad.exe", (L"\"" + p + L"\"").c_str(), P().dir.c_str(), SW_SHOWNORMAL);
             }},
            {"&Explorer here", "", [this] { ShellExecuteW((HWND)A.hwnd, L"open", P().dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }},
            {"&Command prompt here", "", [this] { ShellExecuteW((HWND)A.hwnd, L"open", L"cmd.exe", nullptr, P().dir.c_str(), SW_SHOWNORMAL); }},
            {"Open in &RetroWrite", "", [this] {
                 std::wstring p = curPath(), e;
                 if (p.empty() || isDir(p)) return;
                 if (A.open(p, 0, e)) msg = U("Opened as a document: Ctrl-Shift-L chooses a look to edit it in");
                 else err(W32(e));
             }},
        };
        popup = {"User Menu", items};
        menuOpen = 99;
        menuItem = 0;
        popupX = W / 2 - 15;
    }

    // ---------------------------------------------------------------- find file / tree
    std::vector<std::wstring> found;
    int fSel = 0, fTop = 0;
    void findAsk() {
        ask(U("Find file(s):"), U("*.txt"), [this](const std::u32string& v) {
            std::wstring pat = toW(v);
            if (pat.empty()) return;
            found.clear();
            std::wstring root = P().dir;
            std::function<void(const std::wstring&, int)> walk = [&](const std::wstring& d, int depth) {
                if (found.size() >= 1000 || depth > 12) return;
                for (const DirEntry& e : listDir(d, L"*")) {
                    if (e.name == L"..") continue;
                    std::wstring full = joinPath(d, e.name);
                    if (wildMatch(pat, e.name)) found.push_back(full);
                    if (e.dir) walk(full, depth + 1);
                    if (found.size() >= 1000) return;
                }
            };
            walk(root, 0);
            fSel = fTop = 0;
            mode = M_FIND;
            if (found.empty()) {
                mode = M_PANELS;
                err(U("No files found"));
            }
        });
    }
    void treeAsk() {
        // directories below the current one, as Find file shows them
        found.clear();
        std::function<void(const std::wstring&, int)> walk = [&](const std::wstring& d, int depth) {
            if (found.size() >= 1000 || depth > 6) return;
            for (const DirEntry& e : listDir(d, L"*")) {
                if (e.name == L".." || !e.dir) continue;
                std::wstring full = joinPath(d, e.name);
                found.push_back(full);
                walk(full, depth + 1);
            }
        };
        found.push_back(P().dir);
        walk(P().dir, 0);
        fSel = fTop = 0;
        mode = M_FIND;
    }
    void drawFind(Screen& s) {
        int w = std::min(W - 4, 70), h = std::min(H - 4, 20), x = (W - w) / 2, y = 1;
        s.fill(x, y, w, h, U' ', cDlg);
        s.box(x, y, w, h, cDlg, true);
        s.text(x + 2, y, U(" Found ") + itou((long long)found.size()) + U(" "), cDlgHi);
        int rows = h - 3;
        if (fSel < fTop) fTop = fSel;
        if (fSel >= fTop + rows) fTop = fSel - rows + 1;
        for (int i = 0; i < rows && fTop + i < (int)found.size(); ++i) {
            bool on = fTop + i == fSel;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', on ? cCursor : cDlg);
            std::u32string t = W32(found[fTop + i]);
            if ((int)t.size() > w - 4) t = U("...") + t.substr(t.size() - (w - 7));
            s.text(x + 2, y + 1 + i, t, on ? cCursor : cDlg, w - 4);
        }
        s.text(x + 2, y + h - 1, " Enter: go there   Esc: back ", cDlgHi);
    }
    void findKey(const Key& k) {
        int n = (int)found.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; mode = M_PANELS; return;
            case VK_UP: fSel = std::max(0, fSel - 1); return;
            case VK_DOWN: fSel = std::min(n - 1, fSel + 1); return;
            case VK_PRIOR: fSel = std::max(0, fSel - 15); return;
            case VK_NEXT: fSel = std::min(n - 1, fSel + 15); return;
            case VK_RETURN: {
                eatChar = true;
                mode = M_PANELS;
                if (fSel >= n) return;
                std::wstring f = found[fSel];
                if (isDir(f)) chdirTo(S.act, f);
                else chdirTo(S.act, dirOf(f), fileNameOf(f));
                return;
            }
            default: return;
        }
    }

    // ---------------------------------------------------------------- the viewer (F3)
    std::vector<std::string> vLines;
    std::string vData;
    std::wstring vPath;
    int vTop = 0, vLeft = 0;
    bool vHex = false, vWrap = false;
    std::string vFind;
    void view() {
        std::wstring p = curPath();
        if (p.empty() || isDir(p)) return;
        FILE* f = _wfopen(p.c_str(), L"rb");
        if (!f) {
            err(U("Cannot open the file"));
            return;
        }
        vData.clear();
        char buf[65536];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && vData.size() < 16 * 1024 * 1024) vData.append(buf, n);
        std::fclose(f);
        vPath = p;
        vTop = vLeft = 0;
        int zeros = 0;
        for (size_t i = 0; i < std::min<size_t>(vData.size(), 4096); ++i)
            if (vData[i] == 0) ++zeros;
        vHex = zeros > 4;
        splitView();
        mode = M_VIEW;
    }
    void splitView() {
        vLines.clear();
        if (vHex) {
            for (size_t i = 0; i < vData.size(); i += 16) {
                char b[100];
                int n = std::snprintf(b, sizeof b, "%08X  ", (unsigned)i);
                std::string l(b, n), asc;
                for (size_t k = 0; k < 16; ++k) {
                    if (i + k < vData.size()) {
                        unsigned char c = (unsigned char)vData[i + k];
                        std::snprintf(b, sizeof b, "%02X ", c);
                        l += b;
                        asc += (c < 32 || c > 126) ? '.' : (char)c;
                    } else {
                        l += "   ";
                    }
                    if (k == 7) l += " ";
                }
                vLines.push_back(l + " " + asc);
            }
            return;
        }
        std::string cur;
        int width = std::max(10, W);
        for (char c : vData) {
            if (c == '\n') {
                vLines.push_back(cur);
                cur.clear();
            } else if (c != '\r') {
                if (c == '\t') cur += std::string(8 - cur.size() % 8, ' ');
                else cur += c;
                if (vWrap && (int)cur.size() >= width) {
                    vLines.push_back(cur);
                    cur.clear();
                }
            }
        }
        vLines.push_back(cur);
    }
    void drawViewer(Screen& s) {
        uint8_t txt = S.mono ? AT(LIGHTGRAY, BLACK) : AT(LIGHTCYAN, BLUE), bar = cKeyL;
        s.clear(txt);
        s.fill(0, 0, W, 1, U' ', bar);
        std::u32string head = U("View: ") + W32(vPath);
        s.text(1, 0, head, bar, W - 30);
        std::u32string pos = U("Line ") + itou(vTop + 1) + U("/") + itou((long long)vLines.size()) + U("  ") + itou(vData.size() ? (long long)vTop * 100 / std::max<long long>(1, (long long)vLines.size()) : 0) + U("%");
        s.text(W - (int)pos.size() - 1, 0, pos, bar);
        int rows = H - 2;
        vTop = std::clamp(vTop, 0, std::max(0, (int)vLines.size() - rows));
        for (int i = 0; i < rows && vTop + i < (int)vLines.size(); ++i) {
            const std::string& l = vLines[vTop + i];
            int x = 0;
            for (size_t k = vLeft; k < l.size() && x < W; ++k, ++x) {
                unsigned char c = (unsigned char)l[k];
                s.put(x, 1 + i, c < 32 ? U'.' : (char32_t)c, txt);
            }
        }
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cCmd);
        static const char* labels[] = {"Help", vWrap ? "Unwrap" : "Wrap", "Quit", vHex ? "ASCII" : "Hex", "", "", "Search", "", "", "Quit"};
        int slot = W / 10, x = 0;
        for (int i = 0; i < 10; ++i) {
            std::string n = std::to_string(i + 1);
            s.text(x, y, n.c_str(), cKeyN);
            s.fill(x + (int)n.size(), y, slot - (int)n.size() - (i < 9 ? 1 : 0), 1, U' ', cKeyL);
            s.text(x + (int)n.size(), y, labels[i], cKeyL, slot - (int)n.size() - 1);
            x += slot;
        }
        if (pr.type != Prompt::NONE) drawDialog(s);
    }
    void viewKey(const Key& k) {
        int rows = H - 2;
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(3):
            case FK(10): eatChar = true; mode = M_PANELS; return;
            case VK_UP: vTop = std::max(0, vTop - 1); return;
            case VK_DOWN: ++vTop; return;
            case VK_PRIOR: vTop = std::max(0, vTop - rows); return;
            case VK_NEXT: vTop += rows; return;
            case VK_HOME: vTop = 0; vLeft = 0; return;
            case VK_END: vTop = (int)vLines.size(); return;
            case VK_LEFT: vLeft = std::max(0, vLeft - 8); return;
            case VK_RIGHT: vLeft += 8; return;
            case FK(2):
                vWrap = !vWrap;
                splitView();
                return;
            case FK(4):
                vHex = !vHex;
                vTop = 0;
                splitView();
                return;
            case FK(7):
                ask(U("Search for:"), fromUtf8(vFind), [this](const std::u32string& v) {
                    vFind = toUtf8(v);
                    if (vFind.empty()) return;
                    std::string needle = vFind;
                    for (auto& c : needle) c = (char)std::tolower((unsigned char)c);
                    for (int i = vTop + 1; i < (int)vLines.size(); ++i) {
                        std::string l = vLines[i];
                        for (auto& c : l) c = (char)std::tolower((unsigned char)c);
                        if (l.find(needle) != std::string::npos) {
                            vTop = i;
                            return;
                        }
                    }
                    err(U("String not found"));
                });
                return;
            default: return;
        }
    }

    // ---------------------------------------------------------------- the editor (F4)
    std::unique_ptr<Editor> ed;
    std::wstring edPath;
    bool edOver = false;
    void edit() {
        std::wstring p = curPath();
        if (p.empty() || isDir(p)) return;
        ed = std::make_unique<Editor>(std::make_shared<Document>());
        std::wstring e;
        if (fileExists(p) && !A.openInto(*ed, p, e)) {
            err(W32(e));
            ed.reset();
            return;
        }
        ed->doc->path = p;
        ed->doc->dirty = false;
        edPath = p;
        mode = M_EDIT;
    }
    void drawEditor(Screen& s) {
        uint8_t txt = S.mono ? AT(LIGHTGRAY, BLACK) : AT(LIGHTCYAN, BLUE), bar = cKeyL;
        s.clear(txt);
        s.fill(0, 0, W, 1, U' ', bar);
        s.text(1, 0, U("Edit: ") + W32(edPath) + (ed->doc->dirty ? U(" *") : U("")), bar, W - 24);
        std::u32string pos = U("Line ") + itou(ed->cur.p + 1) + U("  Col ") + itou(ed->curCol() + 1);
        s.text(W - (int)pos.size() - 1, 0, pos, bar);
        setLayout(*ed, false, 1000, 8, 0, false);
        TextStyle st;
        st.text = txt;
        st.bold = txt;
        st.under = txt;
        st.ital = txt;
        st.boldUnder = txt;
        st.sel = cCursor;
        st.realUnder = false;
        drawText(s, *ed, 0, 1, W, H - 2, st, pr.type == Prompt::NONE);
        s.curBlock = edOver;
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cCmd);
        static const char* labels[] = {"Help", "Save", "", "", "", "", "Search", "", "", "Quit"};
        int slot = W / 10, x = 0;
        for (int i = 0; i < 10; ++i) {
            std::string n = std::to_string(i + 1);
            s.text(x, y, n.c_str(), cKeyN);
            s.fill(x + (int)n.size(), y, slot - (int)n.size() - (i < 9 ? 1 : 0), 1, U' ', cKeyL);
            s.text(x + (int)n.size(), y, labels[i], cKeyL, slot - (int)n.size() - 1);
            x += slot;
        }
        if (pr.type != Prompt::NONE) drawDialog(s);
    }
    bool saveEdit() {
        std::wstring e;
        if (!A.save(*ed, edPath, e)) {
            err(W32(e));
            return false;
        }
        ed->doc->dirty = false;
        return true;
    }
    void closeEdit() {
        ed.reset();
        mode = M_PANELS;
        rereadBoth();
    }
    void editKey(const Key& k) {
        Editor& e = *ed;
        int rows = std::max(1, H - 3);
        bool sh = k.shift;
        if (k.vk == FK(2)) {
            saveEdit();
            return;
        }
        if (k.vk == FK(10) || k.vk == VK_ESCAPE) {
            eatChar = true;
            if (!e.doc->dirty) {
                closeEdit();
                return;
            }
            askKey(U("The file has been changed. Save it? (Y/N) "), [this](char32_t c) {
                if (c == U'Y') {
                    if (saveEdit()) closeEdit();
                } else if (c == U'N') {
                    closeEdit();
                }
            });
            return;
        }
        if (k.vk == FK(7)) {
            ask(U("Search for:"), e.find.text, [this](const std::u32string& v) {
                if (v.empty()) return;
                ed->find.text = v;
                ed->find.backward = false;
                if (!ed->findNext()) err(U("String not found"));
            });
            return;
        }
        if (k.ctrl) {
            switch (k.vk) {
                case 'Y': e.delLine(); return;
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: e.docHome(sh); return;
                case VK_END: e.docEnd(sh); return;
                case 'C': A.copy(e); eatChar = true; return;
                case 'X': A.cut(e); eatChar = true; return;
                case 'V': A.paste(e); eatChar = true; return;
                case 'Z': e.undo(); eatChar = true; return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: e.left(sh); break;
            case VK_RIGHT: e.right(sh); break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_PRIOR: e.pageUp(rows, sh); break;
            case VK_NEXT: e.pageDown(rows, sh); break;
            case VK_RETURN: eatChar = true; e.newline(); break;
            case VK_BACK: eatChar = true; e.backspace(); break;
            case VK_DELETE: e.del(); break;
            case VK_INSERT: edOver = !edOver; break;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); break;
            default: break;
        }
    }

    // ---------------------------------------------------------------- help
    void drawHelp(Screen& s) {
        const char* lines[] = {
            fc2 ? "File Commander/2 - keys" : "The Norton Commander - keys",
            "",
            " Tab          the other panel           Enter   directory / open / run",
            " Ins          select a file             + - *   select, unselect, invert a group",
            " F3 View      F4 Edit                   F5 Copy        F6 Rename or move",
            " F7 Mkdir     F8 Delete                 F9 Menus       F10 Quit",
            " F2           user menu (Notepad, Explorer, Command prompt, Open in RetroWrite)",
            " Alt-F1/F2    drive of the left / right panel",
            " Alt-F7       find file                 Alt-F8  command history",
            " Alt-F10      directory tree            Ctrl-L  disk information",
            " Ctrl-O       panels off: the output of the commands run",
            " Ctrl-P       the other panel on/off    Ctrl-U  swap the panels",
            " Ctrl-Q       quick view                Ctrl-R  re-read the directory",
            " Ctrl-F1/F2   left / right panel on/off",
            " Ctrl-F3..F7  sort by name, extension, time, size; unsorted",
            " Ctrl-Enter   the file name to the command line",
            " Ctrl-E / X   the previous / next command   Ctrl-Y  clear the command line",
            " Ctrl-PgUp    the parent directory      Ctrl-\\  the root",
            fc2 ? " Ctrl-A       file attributes (R H S A)  Commands > OS/2 window: a command prompt" : "",
            "",
            " Commands typed at the prompt run with cmd.exe in the panel's directory and",
            " their output shows on the user screen (Ctrl-O); cd and drive letters change",
            " the panel. Programs that need the keyboard should be run in a console",
            " (F2, Command prompt here).",
            "",
            " Press any key to return.",
            nullptr};
        s.clear(cDlg);
        s.box(0, 0, W, H, cDlg, true);
        for (int i = 0; lines[i] && i < H - 2; ++i) s.text(2, 1 + i, lines[i], i == 0 ? cDlgHi : cDlg, W - 4);
    }

    // ---------------------------------------------------------------- the pull-down menus (F9)
    int menuOpen = -1, menuItem = 0, popupX = 0;
    struct PMenu {
        std::string name;
        std::vector<PItem> items;
    } popup;
    std::vector<PMenu> bar;
    std::vector<int> barX;
    std::vector<PMenu> menus() {
        auto panelMenu = [this](int i) {
            PMenu m;
            m.name = i == 0 ? "Left" : "Right";
            m.items = {
                {"&Brief", "", [this, i] { S.p[i].mode = 0; }},
                {"&Full", "", [this, i] { S.p[i].mode = 1; }},
                {"&On/Off", i == 0 ? "Ctrl-F1" : "Ctrl-F2", [this, i] { S.p[i].on = !S.p[i].on; }},
                {"", "", nullptr},
                {"&Name", "Ctrl-F3", [this, i] { S.p[i].sort = 0; reread(i); }},
                {"&Extension", "Ctrl-F4", [this, i] { S.p[i].sort = 1; reread(i); }},
                {"&Time", "Ctrl-F5", [this, i] { S.p[i].sort = 2; reread(i); }},
                {"&Size", "Ctrl-F6", [this, i] { S.p[i].sort = 3; reread(i); }},
                {"&Unsorted", "Ctrl-F7", [this, i] { S.p[i].sort = 4; reread(i); }},
                {"", "", nullptr},
                {"&Re-read", "Ctrl-R", [this, i] { reread(i); }},
                {"Fi&lter...", "", [this, i] {
                     ask(U("Show files matching:"), W32(S.p[i].mask), [this, i](const std::u32string& v) {
                         S.p[i].mask = v.empty() ? L"*" : toW(v);
                         reread(i);
                     });
                 }},
                {"&Drive...", i == 0 ? "Alt-F1" : "Alt-F2", [this, i] { driveMenu(i); }},
            };
            return m;
        };
        std::vector<PMenu> v;
        v.push_back(panelMenu(0));
        v.push_back({"Files", {
            {"&Help", "F1", [this] { mode = M_HELP; }},
            {"&User menu", "F2", [this] { userMenu(); }},
            {"&View", "F3", [this] { view(); }},
            {"&Edit", "F4", [this] { edit(); }},
            {"&Copy", "F5", [this] { copyMove(false); }},
            {"&Rename or move", "F6", [this] { copyMove(true); }},
            {"&Make directory", "F7", [this] { mkdirAsk(); }},
            {"&Delete", "F8", [this] { deleteAsk(); }},
            {"", "", nullptr},
            {"&Select group", "Gray +", [this] { groupSelect(U'+'); }},
            {"U&nselect group", "Gray -", [this] { groupSelect(U'-'); }},
            {"&Invert selection", "Gray *", [this] { groupSelect(U'*'); }},
            {"", "", nullptr},
            {"&Quit", "F10", [this] { quitAsk(); }},
        }});
        v.push_back({"Commands", {
            {"&Find file", "Alt-F7", [this] { findAsk(); }},
            {"&History", "Alt-F8", [this] { historyMenu(); }},
            {"&Directory tree", "Alt-F10", [this] { treeAsk(); }},
            {"Disk &information", "Ctrl-L", [this] { infoBox(); }},
            {"", "", nullptr},
            {"&Swap panels", "Ctrl-U", [this] { std::swap(S.p[0], S.p[1]); S.act = 1 - S.act; }},
            {"&Panels on/off", "Ctrl-O", [this] { S.panelsOff = true; mode = M_USER; }},
            {"&Quick view", "Ctrl-Q", [this] { quickView = !quickView; }},
            {"&Compare directories", "", [this] { compareDirs(); }},
        }});
        if (fc2) {
            auto& c = v.back().items;
            c.push_back({"", "", nullptr});
            c.push_back({"File &attributes...", "Ctrl-A", [this] { attribAsk(); }});
            c.push_back({"&OS/2 window", "", [this] { ShellExecuteW((HWND)A.hwnd, L"open", L"cmd.exe", nullptr, P().dir.c_str(), SW_SHOWNORMAL); }});
        }
        v.push_back({"Options", {
            {"&Colour", "", [this] { S.mono = false; A.setOpt(fc2 ? "fc2.mono" : "nc.mono", 0); }},
            {"&Black & white", "", [this] { S.mono = true; A.setOpt(fc2 ? "fc2.mono" : "nc.mono", 1); }},
        }});
        v.push_back(panelMenu(1));
        return v;
    }
    void openMenu(int i) {
        bar = menus();
        menuOpen = std::clamp(i, 0, (int)bar.size() - 1);
        menuItem = 0;
    }
    std::vector<PItem>& curItems() { return menuOpen == 99 ? popup.items : bar[menuOpen].items; }
    void drawMenu(Screen& s) {
        if (menuOpen != 99) {
            s.fill(0, 0, W, 1, U' ', cMenu);
            barX.clear();
            int x = 2;
            for (int i = 0; i < (int)bar.size(); ++i) {
                bool on = i == menuOpen;
                std::string n = "  " + bar[i].name + "  ";
                barX.push_back(x);
                s.text(x, 0, n.c_str(), on ? cMenuSel : cMenu);
                x += (int)n.size();
            }
        }
        auto& items = curItems();
        int w = 0;
        for (auto& it : items) w = std::max(w, (int)plain(it.name).size() + (int)it.key.size() + 4);
        w += 2;
        int x = menuOpen == 99 ? popupX : std::min(barX[menuOpen], W - w - 1), y = menuOpen == 99 ? 2 : 1;
        int h = (int)items.size() + 2;
        s.fill(x, y, w, h, U' ', cMenu);
        s.box(x, y, w, h, cMenu, true);
        if (menuOpen == 99) s.text(x + 2, y, U(" ") + fromUtf8(popup.name) + U(" "), cMenu);
        if (!S.mono) s.shadow(x, y, w, h);
        for (int i = 0; i < (int)items.size(); ++i) {
            const PItem& it = items[i];
            int yy = y + 1 + i;
            if (it.name.empty()) {
                for (int k = 1; k < w - 1; ++k) s.put(x + k, yy, 0x2500, cMenu);
                s.put(x, yy, 0x255F, cMenu);
                s.put(x + w - 1, yy, 0x2562, cMenu);
                continue;
            }
            bool on = i == menuItem;
            uint8_t at = on ? cMenuSel : cMenu;
            s.fill(x + 1, yy, w - 2, 1, U' ', at);
            s.text(x + 2, yy, fromUtf8(plain(it.name)), at, w - 4);
            size_t a = it.name.find('&');
            if (a != std::string::npos) s.put(x + 2 + (int)a, yy, (char32_t)it.name[a + 1], on ? AT(YELLOW, BLACK) : AT(YELLOW, S.mono ? LIGHTGRAY : CYAN));
            if (!it.key.empty()) s.text(x + w - 2 - (int)it.key.size(), yy, it.key.c_str(), at);
        }
    }
    static std::string plain(const std::string& n) {
        std::string o;
        for (char c : n)
            if (c != '&') o += c;
        return o;
    }
    void choose() {
        auto f = curItems()[menuItem].act;
        menuOpen = -1;
        if (f) f();
    }
    void menuKey(const Key& k) {
        auto& items = curItems();
        int n = (int)items.size();
        auto step = [&](int d) {
            for (int g = 0; g < n; ++g) {
                menuItem = (menuItem + d + n) % n;
                if (!items[menuItem].name.empty()) break;
            }
        };
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(9):
            case FK(10): eatChar = true; menuOpen = -1; return;
            case VK_UP: step(-1); return;
            case VK_DOWN: step(1); return;
            case VK_LEFT:
                if (menuOpen != 99) openMenu((menuOpen + (int)bar.size() - 1) % (int)bar.size());
                return;
            case VK_RIGHT:
                if (menuOpen != 99) openMenu((menuOpen + 1) % (int)bar.size());
                return;
            case VK_RETURN: eatChar = true; choose(); return;
            default: return;
        }
    }
    void menuChar(char32_t c) {
        auto& items = curItems();
        for (int i = 0; i < (int)items.size(); ++i) {
            size_t a = items[i].name.find('&');
            if (a != std::string::npos && upc((char32_t)(unsigned char)items[i].name[a + 1]) == upc(c)) {
                menuItem = i;
                choose();
                return;
            }
        }
    }
    void menuMouse(int x, int y) {
        if (menuOpen != 99 && y == 0) {
            for (int i = (int)barX.size() - 1; i >= 0; --i)
                if (x >= barX[i]) {
                    openMenu(i);
                    return;
                }
            return;
        }
        auto& items = curItems();
        int w = 0;
        for (auto& it : items) w = std::max(w, (int)plain(it.name).size() + (int)it.key.size() + 4);
        w += 2;
        int mx = menuOpen == 99 ? popupX : std::min(barX[menuOpen], W - w - 1), my = menuOpen == 99 ? 2 : 1;
        int i = y - my - 1;
        if (x >= mx && x < mx + w && i >= 0 && i < (int)items.size() && !items[i].name.empty()) {
            menuItem = i;
            choose();
            return;
        }
        menuOpen = -1;
    }

    void compareDirs() {
        Panel& a = S.p[0];
        Panel& b = S.p[1];
        std::map<std::wstring, const DirEntry*> mb;
        for (auto& e : b.items) mb[lowerW2(e.name)] = &e;
        std::map<std::wstring, const DirEntry*> ma;
        for (auto& e : a.items) ma[lowerW2(e.name)] = &e;
        a.sel.clear();
        b.sel.clear();
        // files missing on the other side, or newer, are selected
        for (auto& e : a.items) {
            if (e.dir) continue;
            auto it = mb.find(lowerW2(e.name));
            if (it == mb.end() || it->second->mtime < e.mtime) a.sel.insert(e.name);
        }
        for (auto& e : b.items) {
            if (e.dir) continue;
            auto it = ma.find(lowerW2(e.name));
            if (it == ma.end() || it->second->mtime < e.mtime) b.sel.insert(e.name);
        }
        if (a.sel.empty() && b.sel.empty()) msg = U("The directories are the same");
    }

    // FC/2's attributes: Read-only, Hidden, System, Archive of the selected files
    void attribAsk() {
        std::vector<std::wstring> t = targets();
        if (t.empty()) return;
        DWORD a0 = GetFileAttributesW(joinPath(P().dir, t[0]).c_str());
        std::u32string cur;
        if (a0 != INVALID_FILE_ATTRIBUTES) {
            if (a0 & FILE_ATTRIBUTE_READONLY) cur += U'R';
            if (a0 & FILE_ATTRIBUTE_HIDDEN) cur += U'H';
            if (a0 & FILE_ATTRIBUTE_SYSTEM) cur += U'S';
            if (a0 & FILE_ATTRIBUTE_ARCHIVE) cur += U'A';
        }
        std::u32string what = t.size() == 1 ? W32(t[0]) : itou((long long)t.size()) + U(" files");
        ask(U("Attributes of ") + what + U(" (R H S A):"), cur, [this, t](const std::u32string& v) {
            std::u32string u = upper(v);
            int bad = 0;
            for (const std::wstring& n : t) {
                std::wstring p = joinPath(P().dir, n);
                DWORD a = GetFileAttributesW(p.c_str());
                if (a == INVALID_FILE_ATTRIBUTES) {
                    ++bad;
                    continue;
                }
                a &= ~(DWORD)(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE);
                if (u.find(U'R') != std::u32string::npos) a |= FILE_ATTRIBUTE_READONLY;
                if (u.find(U'H') != std::u32string::npos) a |= FILE_ATTRIBUTE_HIDDEN;
                if (u.find(U'S') != std::u32string::npos) a |= FILE_ATTRIBUTE_SYSTEM;
                if (u.find(U'A') != std::u32string::npos) a |= FILE_ATTRIBUTE_ARCHIVE;
                if (!SetFileAttributesW(p.c_str(), a ? a : FILE_ATTRIBUTE_NORMAL)) ++bad;
            }
            if (bad) err(U("The attributes of ") + itou(bad) + U(" file(s) could not be changed"));
            reread(S.act);
        });
    }
    void quitAsk() {
        askYN(fc2 ? U("Do you want to quit File Commander/2? (Y/N) ") : U("Do you want to quit the Norton Commander? (Y/N) "), [this](bool y) {
            if (y) exitCheck();
        });
    }
};

}  // namespace

Theme* makeNortonTheme(App& a) { return new NortonTheme(a); }
Theme* makeFC2Theme(App& a) { return new NortonTheme(a, true); }
