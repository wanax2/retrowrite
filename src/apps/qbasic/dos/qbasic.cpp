// qbasic.cpp - MS-DOS QBasic 1.1 (Microsoft, 1991): the blue editor with its menu bar (File Edit
// View Search Run Debug Options Help), the Immediate window under it and the status bar
// "<Shift+F1=Help> <F6=Window> <F2=Subs> <F5=Run> <F8=Step>", and a working BASIC: Shift+F5 runs
// the program on the output screen (text, or the graphics modes drawn pixel by pixel), F4 shows
// that screen again, Ctrl+Break stops a program and F5 continues it. Syntax errors and run-time
// errors stop with QBasic's message and the cursor on the line. Keywords turn upper case as you
// leave a line, as QBasic did.
//
// The look draws QBasic's 80 x 25 text screen itself (the VGA font on the graphical canvas) so a
// program's SCREEN 12 or SCREEN 13 can be shown as it was. The interpreter is apps/qbasic/core.
// Sample programs come in %APPDATA%\RetroWrite\QBasic.
#include <windows.h>
#include <shlobj.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include "canvas.h"
#include "gem.h"
#include "menulook.h"
#include "qb.h"
#include "vgafont.h"

using namespace menulook;

namespace {

const uint32_t kVga[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                           0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};

std::wstring qbDir() {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) r = p;
    if (p) CoTaskMemFree(p);
    r += L"\\RetroWrite";
    CreateDirectoryW(r.c_str(), nullptr);
    r += L"\\QBasic";
    CreateDirectoryW(r.c_str(), nullptr);
    return r;
}

// CP437 <-> Unicode for the program text
int toCp437(char32_t c) {
    if (c < 0x80) return (int)c;
    for (int i = 128; i < 256; ++i)
        if (cp437_to_uni[i] == c) return i;
    switch (c) {
        case 0x2018: case 0x2019: return '\'';
        case 0x201C: case 0x201D: return '"';
        case 0x2013: case 0x2014: return '-';
        case 0x00A0: return ' ';
    }
    return '?';
}

// ---------------------------------------------------------------- sound: a thread plays the queue
struct SoundQueue {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::pair<double, double>> q;
    bool quit = false;
    std::thread th;
    SoundQueue() {
        th = std::thread([this] {
            for (;;) {
                std::pair<double, double> s;
                {
                    std::unique_lock<std::mutex> l(m);
                    cv.wait(l, [this] { return quit || !q.empty(); });
                    if (quit) return;
                    s = q.front();
                    q.pop_front();
                }
                DWORD ms = (DWORD)std::max(1.0, s.second);
                if (s.first >= 37 && s.first <= 32767) Beep((DWORD)s.first, ms);
                else Sleep(ms);
            }
        });
    }
    ~SoundQueue() {
        {
            std::lock_guard<std::mutex> l(m);
            quit = true;
        }
        cv.notify_all();
        if (th.joinable()) th.join();
    }
    void add(double hz, double ms) {
        std::lock_guard<std::mutex> l(m);
        if (q.size() < 400) q.push_back({hz, ms});
        cv.notify_all();
    }
    void clear() {
        std::lock_guard<std::mutex> l(m);
        q.clear();
    }
};

struct QbHost : qb::Host {
    SoundQueue snd;
    std::wstring dir;  // the program's folder
    void sound(double hz, double ms) override { snd.add(hz, ms); }
    static std::wstring W(const std::string& s) { return utf8ToW(s); }
    std::wstring full(const std::string& p) {
        std::wstring w;
        for (unsigned char c : p) w += (wchar_t)(c < 128 ? c : cp437_to_uni[c]);
        if (w.size() > 1 && (w[1] == L':' || w[0] == L'\\')) return w;
        return dir + L"\\" + w;
    }
    std::string fullPath(const std::string& p) override { return p; }
    bool readFile(const std::string& path, std::string& data) override {
        HANDLE h = CreateFileW(full(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        data.clear();
        char buf[65536];
        DWORD n;
        while (ReadFile(h, buf, sizeof buf, &n, nullptr) && n) data.append(buf, n);
        CloseHandle(h);
        return true;
    }
    bool writeFile(const std::string& path, const std::string& data, bool append) override {
        HANDLE h = CreateFileW(full(path).c_str(), append ? FILE_APPEND_DATA : GENERIC_WRITE, 0, nullptr, append ? OPEN_ALWAYS : CREATE_ALWAYS,
                               0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD n = 0;
        bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &n, nullptr) && n == data.size());
        CloseHandle(h);
        return ok;
    }
    bool exists(const std::string& path) override { return GetFileAttributesW(full(path).c_str()) != INVALID_FILE_ATTRIBUTES; }
    bool removeFile(const std::string& path) override { return DeleteFileW(full(path).c_str()) != 0; }
    bool renameFile(const std::string& a, const std::string& b) override { return MoveFileW(full(a).c_str(), full(b).c_str()) != 0; }
};

// ---------------------------------------------------------------- the editor (the MS-DOS Editor's base)
enum QCmd {
    Q_START = 200, Q_RESTART, Q_CONTINUE, Q_OUTPUT, Q_SUBS, Q_NEWSUB, Q_NEWFN, Q_STEP, Q_BREAK, Q_ABOUT, Q_SYNTAX, Q_HELPRW,
};

const std::vector<MMenu>& qbMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~N~ew", "", C_NEW}, {"~O~pen...", "", C_OPEN}, {"~S~ave", "", C_SAVE}, {"Save ~A~s...", "", C_SAVEAS},
                    {nullptr, nullptr, 0}, {"~P~rint...", "", C_PRINT}, {nullptr, nullptr, 0}, {"E~x~it", "", C_EXIT}}},
        {"~E~dit", {{"Cu~t~", "Shift+Del", C_CUT}, {"~C~opy", "Ctrl+Ins", C_COPY}, {"~P~aste", "Shift+Ins", C_PASTE},
                    {"Cl~e~ar", "Del", C_DELLINE}, {nullptr, nullptr, 0}, {"New ~S~UB...", "", Q_NEWSUB},
                    {"New ~F~UNCTION...", "", Q_NEWFN}}},
        {"~V~iew", {{"~S~UBs...", "F2", Q_SUBS}, {"Output ~S~creen", "F4", Q_OUTPUT}}},
        {"~S~earch", {{"~F~ind...", "", C_FIND}, {"~R~epeat Last Find", "F3", C_AGAIN}, {"~C~hange...", "", C_REPLACE}}},
        {"~R~un", {{"~S~tart", "Shift+F5", Q_START}, {"~R~estart", "", Q_RESTART}, {"Co~n~tinue", "F5", Q_CONTINUE}}},
        {"~D~ebug", {{"~S~tep", "F8", Q_STEP}, {"Set ~N~ext Statement", "", Q_STEP}}},
        {"~O~ptions", {{"~D~isplay...", "", C_COLORS}, {"S~y~ntax Checking", "", Q_SYNTAX}}},
        {"~H~elp", {{"~I~ndex", "", C_HELP}, {"~C~ontents", "", C_HELP}, {"~T~opic", "F1", C_HELP},
                    {"~U~sing Help", "Shift+F1", Q_HELPRW}, {nullptr, nullptr, 0}, {"~A~bout...", "", Q_ABOUT}}},
    };
    return m;
}

const HelpItem kQbHelp[] = {
    {nullptr, "RUNNING", -1, 0},
    {"Shift+F5", "Run the program from the start", Q_START, 0},
    {"F5", "Continue a stopped program", Q_CONTINUE, 0},
    {"Ctrl+Break", "Stop a running program (Ctrl+C too)", C_NONE, 0},
    {"F4", "The output screen", Q_OUTPUT, 0},
    {"F2", "SUBs and FUNCTIONs in the program", Q_SUBS, 0},
    {"F6", "The Immediate window: a line run at once", C_NONE, 0},
    {nullptr, "EDITING", -1, 0},
    {"Shift+keys", "Select text", C_NONE, 0},
    {"Shift+Del", "Cut", C_CUT, 0},
    {"Ctrl+Ins", "Copy", C_COPY, 0},
    {"Shift+Ins", "Paste", C_PASTE, 0},
    {"Ctrl+Y", "Delete line", C_DELLINE, 'Y'},
    {"F3", "Repeat last find", C_AGAIN, 0},
    {"Alt or F10", "The menus", C_MENU, 0},
    {"Shift+F1", "RetroWrite's help on QBasic", Q_HELPRW, 0},
};

const Brand kQbBrand = {K_QBASIC, "qb.", kQbHelp, (int)(sizeof(kQbHelp) / sizeof(kQbHelp[0])),
                        "Keyboard", "QBasic", "<Shift+F1=Help> <F6=Window> <F2=Subs> <F5=Run> <F8=Step>",
                        "MS-DOS QBasic - look", "after MS-DOS QBasic 1.1 (1991)", "About", &qbMenus()};

const char* const kQbKeywords[] = {
    "ABS", "ACCESS", "AND", "APPEND", "AS", "ASC", "ATN", "BASE", "BEEP", "BINARY", "CALL", "CASE", "CDBL", "CHAIN", "CHDIR", "CHR$",
    "CINT", "CIRCLE", "CLEAR", "CLNG", "CLOSE", "CLS", "COLOR", "COMMON", "CONST", "COS", "CSNG", "CSRLIN", "DATA", "DATE$",
    "DECLARE", "DEF", "DEFDBL", "DEFINT", "DEFLNG", "DEFSNG", "DEFSTR", "DIM", "DO", "DOUBLE", "DRAW", "ELSE", "ELSEIF", "END",
    "EOF", "EQV", "ERASE", "ERL", "ERR", "ERROR", "EXIT", "EXP", "FIX", "FOR", "FREEFILE", "FUNCTION", "GET", "GOSUB", "GOTO",
    "HEX$", "IF", "IMP", "INKEY$", "INPUT", "INPUT$", "INSTR", "INT", "INTEGER", "IS", "KEY", "KILL", "LBOUND", "LCASE$", "LEFT$",
    "LEN", "LET", "LINE", "LOCATE", "LOG", "LONG", "LOOP", "LPRINT", "LSET", "LTRIM$", "MID$", "MOD", "NAME", "NEXT", "NOT", "OCT$",
    "ON", "OPEN", "OR", "OUTPUT", "PAINT", "PALETTE", "PEEK", "PLAY", "POINT", "POKE", "POS", "PRESET", "PRINT", "PSET", "PUT",
    "RANDOM", "RANDOMIZE", "READ", "REDIM", "REM", "RESTORE", "RESUME", "RETURN", "RIGHT$", "RND", "RSET", "RTRIM$", "SCREEN",
    "SELECT", "SGN", "SHARED", "SIN", "SINGLE", "SLEEP", "SOUND", "SPACE$", "SPC", "SQR", "STATIC", "STEP", "STOP", "STR$",
    "STRING", "STRING$", "SUB", "SWAP", "SYSTEM", "TAB", "TAN", "THEN", "TIME$", "TIMER", "TO", "TYPE", "UBOUND", "UCASE$",
    "UNTIL", "USING", "VAL", "VIEW", "WEND", "WHILE", "WIDTH", "WINDOW", "WRITE", "XOR",
};

class QbEditor : public MenuLook {
public:
    explicit QbEditor(App& a) : MenuLook(a, kQbBrand) { msg.clear(); }
    const wchar_t* name() const override { return L"QBasic"; }
    std::function<void(int)> onCmd;        // run, output screen ... (the look around)
    std::function<void(const std::string&)> onImmediate;
    bool immFocus = false;
    std::u32string imm;                    // the Immediate window's line
    std::vector<std::u32string> immLines;  // what it showed before
    int errLine = 0;                       // a line to show in reverse (an error)
    std::u32string errBox;                 // an error message box (Enter / Esc closes)
    bool subsBox = false;
    std::vector<std::pair<std::u32string, int>> subs;
    int subsSel = 0;
    int lastPara = -1;
    void note(const std::u32string& m) { say(m); }

    void capitalize(int p) {
        Editor& e = E();
        if (p < 0 || p >= (int)e.doc->paras.size()) return;
        auto& t = e.doc->paras[p].t;
        bool changed = false;
        size_t i = 0;
        while (i < t.size()) {
            char32_t c = t[i].c;
            if (c == U'"') {  // a string
                ++i;
                while (i < t.size() && t[i].c != U'"') ++i;
                ++i;
                continue;
            }
            if (c == U'\'') break;  // a comment
            if ((c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z')) {
                size_t s = i;
                std::string w;
                while (i < t.size() && (iswalnum((wint_t)t[i].c) || t[i].c == U'.' || t[i].c == U'_')) w += (char)toupper((int)(t[i++].c & 0x7F));
                if (i < t.size() && (t[i].c == U'$')) {
                    w += '$';
                    ++i;
                }
                bool kw = false;
                for (const char* k : kQbKeywords)
                    if (w == k) kw = true;
                if (kw) {
                    for (size_t j = s; j < i; ++j) {
                        char32_t u = t[j].c >= U'a' && t[j].c <= U'z' ? t[j].c - 32 : t[j].c;
                        if (u != t[j].c) {
                            t[j].c = u;
                            changed = true;
                        }
                    }
                    if (w == "REM") break;
                }
                continue;
            }
            ++i;
        }
        if (changed) {
            e.doc->touchParas(p, p);
            e.doc->dirty = true;
        }
    }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 1;
        y = 2;
        w = W - 3;
        h = H - 7;  // menu, frame, scroll bar, Immediate title and its 2 lines, status
    }
    bool altLetter(int vk) override { return menuByLetter(vk); }
    bool fkey(int n, const Key& k) override {
        switch (n) {
            case 1:
                if (k.shift) A.openHelp();
                else run(C_HELP);
                return true;
            case 2: run(Q_SUBS); return true;
            case 3: run(C_AGAIN); return true;
            case 4: run(Q_OUTPUT); return true;
            case 5: run(k.shift ? Q_START : Q_CONTINUE); return true;
            case 6: immFocus = !immFocus; return true;
            case 8: run(Q_STEP); return true;
            case 9: return true;
        }
        return false;
    }
    bool lookCmd(int cmd) override {
        if (cmd < 200) return false;
        if (cmd == Q_SUBS) {
            listSubs();
            return true;
        }
        if (cmd == Q_NEWSUB || cmd == Q_NEWFN) {
            bool fn = cmd == Q_NEWFN;
            ask(U(fn ? "Name of the new FUNCTION: " : "Name of the new SUB: "), U"", [this, fn](const std::u32string& nm) {
                if (nm.empty()) return;
                Editor& e = E();
                e.docEnd(false);
                if (!e.doc->paras.back().t.empty()) e.newline();
                e.newline();
                e.insertText(U(fn ? "FUNCTION " : "SUB ") + nm + U"\n\nEND " + U(fn ? "FUNCTION" : "SUB"));
                e.up(false);
            });
            return true;
        }
        if (cmd == Q_ABOUT) {
            errBox = U"MS-DOS QBasic  Version 1.1   Copyright (C) Microsoft Corporation, 1987-1992   (RetroWrite's own BASIC)";
            return true;
        }
        if (cmd == Q_SYNTAX) {
            say(U"Syntax checking is on: keywords turn upper case as you leave a line.");
            return true;
        }
        if (cmd == Q_HELPRW) {
            A.openHelp();
            return true;
        }
        if (onCmd) onCmd(cmd);
        return true;
    }
    void listSubs() {
        subs.clear();
        subs.push_back({U"(the module)", 0});
        Editor& e = E();
        for (int p = 0; p < (int)e.doc->paras.size(); ++p) {
            std::u32string l;
            for (const Ch& c : e.doc->paras[p].t) l += (char32_t)(c.c >= U'a' && c.c <= U'z' ? c.c - 32 : c.c);
            size_t s = l.find_first_not_of(U' ');
            if (s == std::u32string::npos) continue;
            l = l.substr(s);
            if (l.rfind(U"SUB ", 0) == 0 || l.rfind(U"FUNCTION ", 0) == 0) {
                std::u32string nm = l.substr(l.find(U' ') + 1);
                size_t e2 = nm.find_first_of(U" (");
                subs.push_back({nm.substr(0, e2), p});
            }
        }
        subsSel = 0;
        subsBox = true;
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        drawMenuBar(s, modal == MD_MENU);
        s.fill(W - 8, 0, 8, 1, U' ', P.menu);
        Editor& e = E();
        int bottom = H - 4;  // the Immediate window's title row
        s.box(0, 1, W, bottom, P.frame, false);
        std::u32string t = U" " + (e.doc->path.empty() ? std::u32string(U"Untitled") : upper(docName(e))) + U" ";
        uint8_t ta = immFocus ? (uint8_t)((P.text & 0xF0) | WHITE) : P.title;
        s.text(std::max(1, (W - (int)t.size()) / 2), 1, t, ta, W - 4);
        s.put(W - 4, 1, 0x2524, P.frame);
        s.put(W - 3, 1, 0x2191, P.title);
        s.put(W - 2, 1, 0x251C, P.frame);
        // the Immediate window
        s.put(0, bottom, 0x251C, P.frame);
        s.fill(1, bottom, W - 2, 1, 0x2500, P.frame);
        s.put(W - 1, bottom, 0x2524, P.frame);
        std::u32string it = U" Immediate ";
        s.text((W - (int)it.size()) / 2, bottom, it, immFocus ? P.title : (uint8_t)((P.text & 0xF0) | LIGHTGRAY));
        for (int y = bottom + 1; y < H - 1; ++y) {
            s.put(0, y, 0x2502, P.frame);
            s.put(W - 1, y, 0x2502, P.frame);
        }
        std::u32string prev = immLines.empty() ? U"" : immLines.back();
        s.text(1, H - 3, prev, P.text, W - 2);
        s.text(1, H - 2, imm, P.text, W - 2);
        if (immFocus) {
            s.curOn = true;
            s.curX = 1 + std::min((int)imm.size(), W - 3);
            s.curY = H - 2;
            s.curBlock = false;
        }
    }
    void drawFrameExtras(Screen& s) override {
        Editor& e = E();
        int x = W - 1, y0 = ty, h = th;
        if (h >= 3) {
            s.put(x, y0, 0x2191, P.scroll);
            s.put(x, y0 + h - 1, 0x2193, P.scroll);
            for (int y = y0 + 1; y < y0 + h - 1; ++y) s.put(x, y, 0x2591, P.scroll);
            int n = std::max(1, (int)e.lay.lines.size() - 1);
            int pos = y0 + 1 + (int)((long long)e.lay.lineOf(e.cur) * std::max(0, h - 3) / n);
            s.put(x, std::min(pos, y0 + h - 2), U' ', AT(BLACK, BLACK));
        }
        int y = ty + th;
        s.put(1, y, 0x2190, P.scroll);
        for (int i = 2; i < W - 2; ++i) s.put(i, y, 0x2591, P.scroll);
        s.put(W - 2, y, 0x2192, P.scroll);
        int hp = 2 + std::min(W - 5, e.leftCol * (W - 5) / 255);
        s.put(hp, y, U' ', AT(BLACK, BLACK));
        // the line of an error, in reverse
        if (errLine > 0) {
            int vl = -1;
            for (int li = 0; li < (int)e.lay.lines.size(); ++li)
                if (e.lay.lines[li].p == errLine - 1) {
                    vl = li;
                    break;
                }
            int r = vl - e.top;
            if (vl >= 0 && r >= 0 && r < th)
                for (int c = 0; c < tw; ++c) {
                    Cell* cl = s.at(tx + c, ty + r);
                    if (cl) cl->at = (uint8_t)(((cl->at & 0x0F) << 4) | ((cl->at >> 4) & 0x0F));
                }
        }
        if (immFocus) s.curOn = true;
        // boxes over everything
        if (!errBox.empty()) {
            int w = std::min(W - 4, std::max(30, (int)errBox.size() + 6)), bh = 6;
            std::vector<std::u32string> lines;
            std::u32string m = errBox;
            while ((int)m.size() > w - 6) {
                size_t cut = m.rfind(U' ', w - 6);
                if (cut == std::u32string::npos || cut == 0) cut = w - 6;
                lines.push_back(m.substr(0, cut));
                m = m.substr(cut + (m[cut] == U' ' ? 1 : 0));
            }
            lines.push_back(m);
            bh = (int)lines.size() + 5;
            int bx = (W - w) / 2, by = (H - bh) / 2;
            s.fill(bx, by, w, bh, U' ', P.box);
            s.box(bx, by, w, bh, P.box, false);
            for (size_t i = 0; i < lines.size(); ++i) s.text(bx + (w - (int)lines[i].size()) / 2, by + 2 + (int)i, lines[i], P.box);
            s.put(bx, by + bh - 3, 0x251C, P.box);
            s.fill(bx + 1, by + bh - 3, w - 2, 1, 0x2500, P.box);
            s.put(bx + w - 1, by + bh - 3, 0x2524, P.box);
            std::u32string ok = U"<  OK  >";
            s.text(bx + (w - (int)ok.size()) / 2, by + bh - 2, ok, P.boxHi);
            shadowBox(s, bx, by, w, bh);
            s.curOn = false;
        }
        if (subsBox) {
            int w = 40, bh = std::min(H - 4, (int)subs.size() + 5);
            int bx = (W - w) / 2, by = (H - bh) / 2;
            s.fill(bx, by, w, bh, U' ', P.box);
            s.box(bx, by, w, bh, P.box, false);
            s.text(bx + (w - 6) / 2, by, U" SUBs ", P.boxTitle);
            s.text(bx + 2, by + 1, U"Choose a program item to edit:", P.box);
            int rows = bh - 4;
            int top = std::max(0, subsSel - rows + 1);
            for (int i = 0; i < rows && top + i < (int)subs.size(); ++i) {
                bool on = top + i == subsSel;
                s.fill(bx + 2, by + 2 + i, w - 4, 1, U' ', on ? P.boxHi : P.box);
                s.text(bx + 3, by + 2 + i, subs[top + i].first, on ? P.boxHi : P.box, w - 6);
            }
            s.text(bx + 2, by + bh - 2, U"Enter = edit   Esc = cancel", P.boxDim);
            shadowBox(s, bx, by, w, bh);
            s.curOn = false;
        }
    }
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.bar);
        Editor& e = E();
        char pos[24];
        std::snprintf(pos, sizeof pos, "%05d:%03d", e.cur.p + 1, e.curCol() + 1);
        std::u32string right = U(pos);
        s.put(W - (int)right.size() - 3, y, 0x2502, P.bar);
        s.text(W - (int)right.size() - 1, y, right, P.bar);
        std::u32string left = !msg.empty() ? msg
                              : modal == MD_MENU ? std::u32string(U"F1=Help \x2502 Enter=Execute  Esc=Cancel  \x2190\x2192=Next Item")
                                                 : U(B->welcome);
        s.text(1, y, left, P.bar, W - (int)right.size() - 6);
    }

public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (!errBox.empty()) {
            if (k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == VK_SPACE) errBox.clear();
            eatChar = true;
            return;
        }
        if (subsBox) {
            eatChar = true;
            switch (k.vk) {
                case VK_UP: subsSel = std::max(0, subsSel - 1); break;
                case VK_DOWN: subsSel = std::min((int)subs.size() - 1, subsSel + 1); break;
                case VK_ESCAPE: subsBox = false; break;
                case VK_RETURN: {
                    subsBox = false;
                    Editor& e = E();
                    e.moveTo(Pos{subs[subsSel].second, 0}, false);
                    break;
                }
            }
            return;
        }
        errLine = 0;
        if (immFocus && modal == MD_NONE && !(k.vk >= VK_F1 && k.vk <= VK_F12) && !k.alt) {
            eatChar = true;
            switch (k.vk) {
                case VK_RETURN:
                    if (!imm.empty()) {
                        immLines.push_back(imm);
                        std::string line;
                        for (char32_t c : imm) line += (char)toCp437(c);
                        imm.clear();
                        if (onImmediate) onImmediate(line);
                    }
                    return;
                case VK_BACK:
                    if (!imm.empty()) imm.pop_back();
                    return;
                case VK_ESCAPE: imm.clear(); return;
                case VK_UP:
                    if (!immLines.empty()) imm = immLines.back();
                    return;
                default: eatChar = false; return;
            }
        }
        // keywords to upper case on leaving a line
        int p = E().cur.p;
        if (modal == MD_NONE && (k.vk == VK_RETURN || k.vk == VK_UP || k.vk == VK_DOWN || k.vk == VK_PRIOR || k.vk == VK_NEXT))
            capitalize(p);
        MenuLook::onKey(k);
    }
    void onChar(char32_t c) override {
        if (!errBox.empty() || subsBox) return;
        if (immFocus && modal == MD_NONE) {
            if (eatChar) {
                eatChar = false;
                return;
            }
            if (c >= 32) imm += c;
            return;
        }
        MenuLook::onChar(c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (!errBox.empty()) {
            if (ev == ME_DOWN) errBox.clear();
            return;
        }
        if (subsBox) {
            if (ev == ME_DOWN || ev == ME_DBL) subsBox = false;
            return;
        }
        if (ev == ME_DOWN && y >= H - 3 && y < H - 1) {
            immFocus = true;
            return;
        }
        if (ev == ME_DOWN && y >= 1 && y < H - 4) immFocus = false;
        MenuLook::onMouse(x, y, ev);
    }
};

// ---------------------------------------------------------------- sample programs
struct Sample {
    const wchar_t* name;
    const char* text;
};
const Sample kSamples[] = {
    {L"HELLO.BAS",
     "' HELLO.BAS - a first program. Shift+F5 runs it.\r\n"
     "CLS\r\n"
     "COLOR 14, 1\r\n"
     "PRINT \" Hello from QBasic! \"\r\n"
     "COLOR 7, 0\r\n"
     "INPUT \"What is your name\"; n$\r\n"
     "FOR i = 1 TO 5\r\n"
     "    COLOR i + 9\r\n"
     "    PRINT TAB(i * 3); \"Hello, \"; n$; \"!\"\r\n"
     "NEXT i\r\n"
     "COLOR 7\r\n"
     "PRINT : PRINT \"Today is \"; DATE$; \" and it is \"; TIME$\r\n"},
    {L"GUESS.BAS",
     "' GUESS.BAS - guess the number\r\n"
     "RANDOMIZE TIMER\r\n"
     "DO\r\n"
     "    CLS\r\n"
     "    secret = INT(RND * 100) + 1\r\n"
     "    tries = 0\r\n"
     "    PRINT \"I am thinking of a number from 1 to 100.\"\r\n"
     "    DO\r\n"
     "        INPUT \"Your guess\"; g\r\n"
     "        tries = tries + 1\r\n"
     "        SELECT CASE g\r\n"
     "            CASE IS < secret: PRINT \"Higher...\"\r\n"
     "            CASE IS > secret: PRINT \"Lower...\"\r\n"
     "            CASE ELSE: PRINT \"Right! In\"; tries; \"tries.\"\r\n"
     "        END SELECT\r\n"
     "    LOOP UNTIL g = secret\r\n"
     "    INPUT \"Again (Y/N)\"; a$\r\n"
     "LOOP WHILE UCASE$(LEFT$(a$, 1)) = \"Y\"\r\n"},
    {L"BOUNCE.BAS",
     "' BOUNCE.BAS - SCREEN 13 graphics: balls bounce until you press a key\r\n"
     "DEFINT A-Z\r\n"
     "CONST N = 6\r\n"
     "DIM x!(N), y!(N), dx!(N), dy!(N), c(N)\r\n"
     "RANDOMIZE TIMER\r\n"
     "SCREEN 13\r\n"
     "FOR i = 1 TO N\r\n"
     "    x!(i) = RND * 300 + 10: y!(i) = RND * 150 + 20\r\n"
     "    dx!(i) = RND * 4 - 2: dy!(i) = RND * 4 - 2: c(i) = 32 + i * 12\r\n"
     "NEXT\r\n"
     "LINE (0, 0)-(319, 199), 15, B\r\n"
     "LOCATE 1, 12: PRINT \"Press any key\"\r\n"
     "DO\r\n"
     "    FOR i = 1 TO N\r\n"
     "        CIRCLE (x!(i), y!(i)), 6, 0\r\n"
     "        x!(i) = x!(i) + dx!(i): y!(i) = y!(i) + dy!(i)\r\n"
     "        IF x!(i) < 8 OR x!(i) > 311 THEN dx!(i) = -dx!(i)\r\n"
     "        IF y!(i) < 16 OR y!(i) > 191 THEN dy!(i) = -dy!(i)\r\n"
     "        CIRCLE (x!(i), y!(i)), 6, c(i)\r\n"
     "    NEXT\r\n"
     "    t! = TIMER: DO: LOOP WHILE TIMER - t! < .02 AND TIMER >= t!\r\n"
     "LOOP WHILE INKEY$ = \"\"\r\n"
     "SCREEN 0\r\n"},
    {L"SNAKE.BAS",
     "' SNAKE.BAS - eat the stars; the arrow keys steer, Esc stops\r\n"
     "DEFINT A-Z\r\n"
     "DIM sx(500), sy(500)\r\n"
     "RANDOMIZE TIMER\r\n"
     "CLS\r\n"
     "COLOR 14: LOCATE 1, 2: PRINT \"SNAKE\";: COLOR 7\r\n"
     "FOR i = 1 TO 80: LOCATE 2, i: PRINT CHR$(196);: LOCATE 24, i: PRINT CHR$(196);: NEXT\r\n"
     "length = 4: dx = 1: dy = 0\r\n"
     "FOR i = 1 TO length: sx(i) = 40 - i: sy(i) = 12: NEXT\r\n"
     "GOSUB NewStar\r\n"
     "DO\r\n"
     "    k$ = INKEY$\r\n"
     "    IF k$ = CHR$(27) THEN EXIT DO\r\n"
     "    IF LEN(k$) = 2 THEN\r\n"
     "        SELECT CASE ASC(RIGHT$(k$, 1))\r\n"
     "            CASE 72: IF dy = 0 THEN dx = 0: dy = -1\r\n"
     "            CASE 80: IF dy = 0 THEN dx = 0: dy = 1\r\n"
     "            CASE 75: IF dx = 0 THEN dx = -1: dy = 0\r\n"
     "            CASE 77: IF dx = 0 THEN dx = 1: dy = 0\r\n"
     "        END SELECT\r\n"
     "    END IF\r\n"
     "    LOCATE sy(length), sx(length): PRINT \" \";\r\n"
     "    FOR i = length TO 2 STEP -1: sx(i) = sx(i - 1): sy(i) = sy(i - 1): NEXT\r\n"
     "    sx(1) = sx(1) + dx: sy(1) = sy(1) + dy\r\n"
     "    IF sx(1) < 1 OR sx(1) > 80 OR sy(1) < 3 OR sy(1) > 23 THEN EXIT DO\r\n"
     "    FOR i = 2 TO length\r\n"
     "        IF sx(i) = sx(1) AND sy(i) = sy(1) THEN GOTO Done\r\n"
     "    NEXT\r\n"
     "    COLOR 10: LOCATE sy(1), sx(1): PRINT CHR$(219);: COLOR 7\r\n"
     "    IF sx(1) = starX AND sy(1) = starY THEN\r\n"
     "        score = score + 10: length = length + 3\r\n"
     "        FOR i = length - 2 TO length: sx(i) = sx(length - 3): sy(i) = sy(length - 3): NEXT\r\n"
     "        SOUND 880, 1\r\n"
     "        GOSUB NewStar\r\n"
     "    END IF\r\n"
     "    LOCATE 1, 60: PRINT \"Score:\"; score;\r\n"
     "    t! = TIMER: DO: LOOP WHILE TIMER - t! < .1 AND TIMER >= t!\r\n"
     "LOOP\r\n"
     "Done:\r\n"
     "LOCATE 12, 33: COLOR 12: PRINT \"GAME OVER\": COLOR 7\r\n"
     "LOCATE 13, 30: PRINT \"Your score:\"; score\r\n"
     "END\r\n"
     "NewStar:\r\n"
     "    starX = INT(RND * 78) + 2: starY = INT(RND * 20) + 3\r\n"
     "    COLOR 14: LOCATE starY, starX: PRINT \"*\";: COLOR 7\r\n"
     "    RETURN\r\n"},
    {L"MUSIC.BAS",
     "' MUSIC.BAS - PLAY and SOUND\r\n"
     "CLS\r\n"
     "PRINT \"Playing a scale...\"\r\n"
     "PLAY \"T180 O3 L8 C D E F G A B > C\"\r\n"
     "PRINT \"...and a tune.\"\r\n"
     "PLAY \"T120 O3 L4 E D C D E E E2 D D D2 E G G2\"\r\n"
     "FOR f = 200 TO 1000 STEP 100: SOUND f, 1: NEXT\r\n"
     "PRINT \"Done.\"\r\n"},
};

void writeSamples(const std::wstring& dir) {
    for (const Sample& s : kSamples) {
        std::wstring p = dir + L"\\" + s.name;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        DWORD n;
        WriteFile(h, s.text, (DWORD)strlen(s.text), &n, nullptr);
        CloseHandle(h);
    }
}

std::atomic<void*> gRepaintWnd{nullptr};
std::atomic<bool> gRepaint{false};
void repaintLoop() {
    for (;;) {
        Sleep(30);
        if (gRepaint) {
            HWND h = (HWND)gRepaintWnd.load();
            if (h) InvalidateRect(h, nullptr, FALSE);
        }
    }
}

// ---------------------------------------------------------------- the look
class QBasicTheme : public Theme {
public:
    explicit QBasicTheme(App& a) : A(a), ed(a), M(H) {
        H.dir = qbDir();
        writeSamples(H.dir);
        static std::thread t(repaintLoop);
        static bool started = false;
        if (!started) {
            started = true;
            t.detach();
        }
        ed.onCmd = [this](int c) { command(c); };
        ed.onImmediate = [this](const std::string& l) { immediate(l); };
        scr.resize(80, 25);
        last = GetTickCount64();
    }
    ~QBasicTheme() override {
        gRepaint = false;
        M.stop();
    }
    const wchar_t* name() const override { return L"QBasic"; }
    bool idle() const override { return !showOutput && ed.idle(); }
    bool requestClose() override {
        if (M.running()) M.stop();
        showOutput = false;
        return ed.requestClose();
    }
    void onActivate() override {
        gRepaintWnd = A.hwnd;
        ed.onActivate();
    }
    void onDiskChanged(int e) override { ed.onDiskChanged(e); }

    void paint(Canvas& c) override {
        gRepaintWnd = A.hwnd;
        unsigned long long now = GetTickCount64();
        int dt = (int)std::min<unsigned long long>(200, now - last);
        last = now;
        if (M.running()) M.tick(std::max(dt, 10));
        afterTick();
        gRepaint = M.running();
        c.fill(0, 0, c.w, c.h, 0x000000);
        // 80 x 25 cells of 8 x 16, scaled by a whole number to fit
        int p = std::max(1, std::min(c.w / 640, c.h / 400));
        ox = (c.w - 640 * p) / 2;
        oy = (c.h - 400 * p) / 2;
        px = p;
        if (showOutput) {
            paintOutput(c);
            return;
        }
        ed.draw(scr);
        drawCells(c, scr.c.data(), 80, 25, true, scr.curOn, scr.curX, scr.curY, scr.curBlock, kVga);
    }

    void onKey(const Key& k) override {
        if (showOutput) {
            outputKey(k);
            return;
        }
        if (k.ctrl && (k.vk == VK_CANCEL || k.vk == VK_PAUSE)) return;
        ed.onKey(k);
    }
    void onChar(char32_t ch) override {
        if (showOutput) {
            if (M.running()) {
                if (eatChar) {
                    eatChar = false;
                    return;
                }
                int c = toCp437(ch);
                if (c >= 32) M.key(c);
            }
            return;
        }
        ed.onChar(ch);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (showOutput) {
            if (ev == ME_DOWN && !M.running()) backToEditor();
            return;
        }
        int cx = (x - ox) / std::max(1, 8 * px), cy = (y - oy) / std::max(1, 16 * px);
        if (x < ox || y < oy || cx >= 80 || cy >= 25) return;
        ed.onMouse(cx, cy, ev);
    }
    void onWheel(int lines) override {
        if (!showOutput) ed.onWheel(lines);
    }

private:
    App& A;
    QbEditor ed;
    QbHost H;
    qb::Machine M;
    Screen scr;
    bool showOutput = false;    // the program's screen is up
    bool waitKey = false;       // "Press any key to continue"
    bool eatChar = false;
    int ox = 0, oy = 0, px = 1;
    unsigned long long last = 0;
    std::vector<uint32_t> img;
    uint64_t imgVersion = ~0ull;

    std::string programText() {
        std::string out;
        Editor& e = A.ed();
        for (size_t p = 0; p < e.doc->paras.size(); ++p) {
            for (const Ch& c : e.doc->paras[p].t) out += (char)toCp437(c.c == U'\t' ? U' ' : (char32_t)c.c);
            out += "\n";
        }
        return out;
    }
    void folderOfDoc() {
        Editor& e = A.ed();
        if (!e.doc->path.empty()) H.dir = dirOf(e.doc->path);
        else H.dir = qbDir();
    }
    void command(int c) {
        switch (c) {
            case Q_START:
            case Q_RESTART: start(); break;
            case Q_CONTINUE:
                if (M.stopped()) {
                    showOutput = true;
                    waitKey = false;
                    M.cont();
                } else start();
                break;
            case Q_OUTPUT:
                showOutput = true;
                waitKey = false;
                break;
            case Q_STEP: ed.note(U"Step (F8) is not in this QBasic: Shift+F5 runs the program, Ctrl+Break stops it."); break;
        }
    }
    void start() {
        ed.capitalize(A.ed().cur.p);
        folderOfDoc();
        qb::Error err;
        if (!M.load(programText(), err)) {
            showError(err);
            return;
        }
        H.snd.clear();
        showOutput = true;
        waitKey = false;
        M.start();
        afterTick();
    }
    void immediate(const std::string& line) {
        folderOfDoc();
        qb::Error err;
        if (!M.immediate(line, err)) {
            showError(err);
            return;
        }
        showOutput = true;
        waitKey = false;
        afterTick();
    }
    void showError(const qb::Error& err) {
        ed.errBox = fromCodepage(err.msg, 437);
        ed.errLine = err.line;
        if (err.line > 0) {
            Editor& e = A.ed();
            e.moveTo(Pos{std::min(err.line - 1, (int)e.doc->paras.size() - 1), 0}, false);
        }
    }
    void afterTick() {
        if (!showOutput) return;
        if (M.running() || waitKey) return;
        if (M.failed()) {
            showOutput = false;
            showError(M.error);
            return;
        }
        if (M.stopped()) {  // Ctrl+Break or STOP: back to the editor at the line
            showOutput = false;
            if (M.stopLine > 0) {
                Editor& e = A.ed();
                e.moveTo(Pos{std::min(M.stopLine - 1, (int)e.doc->paras.size() - 1), 0}, false);
                ed.errLine = M.stopLine;
            }
            return;
        }
        waitKey = true;  // ended: "Press any key to continue"
    }
    void backToEditor() {
        showOutput = false;
        waitKey = false;
    }
    void outputKey(const Key& k) {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (M.running()) {
            if (k.ctrl && (k.vk == VK_CANCEL || k.vk == VK_PAUSE || k.vk == 'C')) {  // Ctrl+Break
                eatChar = true;
                M.stop();
                afterTick();
                return;
            }
            int scan = 0;
            switch (k.vk) {
                case VK_UP: scan = 72; break;
                case VK_DOWN: scan = 80; break;
                case VK_LEFT: scan = 75; break;
                case VK_RIGHT: scan = 77; break;
                case VK_HOME: scan = 71; break;
                case VK_END: scan = 79; break;
                case VK_PRIOR: scan = 73; break;
                case VK_NEXT: scan = 81; break;
                case VK_INSERT: scan = 82; break;
                case VK_DELETE: scan = 83; break;
                default:
                    if (k.vk >= VK_F1 && k.vk <= VK_F10) scan = 59 + (k.vk - VK_F1);
            }
            if (scan) {
                M.key(0x100 + scan);
                return;
            }
            switch (k.vk) {
                case VK_RETURN: M.key(13); eatChar = true; return;
                case VK_ESCAPE: M.key(27); eatChar = true; return;
                case VK_BACK: M.key(8); eatChar = true; return;
                case VK_TAB: M.key(9); eatChar = true; return;
            }
            if (k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
                M.key(k.vk - 'A' + 1);
                eatChar = true;
            }
            return;
        }
        // the program has ended (or F4): any key goes back
        backToEditor();
    }

    // ---- drawing
    void drawCells(Canvas& c, const Cell* cells, int cols, int rows, bool unicode, bool curOn, int cx, int cy, bool block,
                   const uint32_t* pal) {
        int cw = 8 * px, ch = 16 * px;
        (void)unicode;
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < cols; ++x) {
                const Cell& cl = cells[(size_t)y * cols + x];
                uint32_t bgc = pal[(cl.at >> 4) & 7], fgc = pal[cl.at & 15];
                int X = ox + x * cw, Y = oy + y * ch;
                c.fill(X, Y, cw, ch, bgc);
                if (cl.ch != U' ' && cl.ch != 0) gem::glyph(c, X, Y, cl.ch, fgc, px);
            }
        if (curOn && c.caretOn && cx >= 0 && cy >= 0 && cx < cols && cy < rows) {
            const Cell& cl = cells[(size_t)cy * cols + cx];
            uint32_t fgc = pal[cl.at & 15];
            int X = ox + cx * cw, Y = oy + cy * ch;
            if (block) c.fill(X, Y, cw, ch, fgc);
            else c.fill(X, Y + 13 * px, cw, 2 * px, fgc);
        }
    }
    void paintOutput(Canvas& c) {
        if (M.mode == 0) {
            std::vector<Cell> cells((size_t)M.cols * M.rows);
            for (size_t i = 0; i < cells.size() && i < M.cells.size(); ++i) {
                cells[i].ch = cp437_to_uni[M.cells[i].ch];
                cells[i].at = M.cells[i].at;
            }
            uint32_t pal[16];
            for (int i = 0; i < 16; ++i) pal[i] = M.palette[i];
            bool cur = (M.cursorOn || M.waitingInput()) && M.running();
            if (waitKey) {
                std::u32string t = U"Press any key to continue";
                for (int x = 0; x < M.cols; ++x) cells[(size_t)(M.rows - 1) * M.cols + x] = Cell{U' ', 0x07};
                for (size_t i = 0; i < t.size(); ++i) cells[(size_t)(M.rows - 1) * M.cols + i] = Cell{t[i], 0x07};
            }
            drawCells(c, cells.data(), M.cols, M.rows, true, cur, M.curX, M.curY, false, pal);
            return;
        }
        // graphics: the pixels, scaled to a 4:3 picture
        if (imgVersion != M.screenVersion || img.size() != (size_t)M.pw * M.ph) {
            img.resize((size_t)M.pw * M.ph);
            for (size_t i = 0; i < img.size(); ++i) img[i] = M.palette[M.pix[i]];
            imgVersion = M.screenVersion;
        }
        int dh = std::min(c.h, c.w * 3 / 4), dw = dh * 4 / 3;
        int x0 = (c.w - dw) / 2, y0 = (c.h - dh) / 2;
        c.image(x0, y0, dw, dh, img.data(), M.pw, M.ph);
        if (waitKey) {
            std::u32string t = U"Press any key to continue";
            int p = std::max(1, dh / 400);
            int ty = y0 + dh - 16 * p;
            c.fill(x0, ty, (int)t.size() * 8 * p, 16 * p, 0);
            for (size_t i = 0; i < t.size(); ++i) gem::glyph(c, x0 + (int)i * 8 * p, ty, t[i], 0xAAAAAA, p);
        }
    }
};

}  // namespace

Theme* makeQBasicTheme(App& a) { return new QBasicTheme(a); }
