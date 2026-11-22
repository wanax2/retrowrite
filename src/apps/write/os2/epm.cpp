// epm.cpp - EPM, the OS/2 Enhanced Editor (IBM, OS/2 2.0 - Warp 4): a Presentation Manager
// window over a ring of files, a status line and a message line at the bottom, and the E family's
// marks - character (Alt+Z), line (Alt+L) and block (Alt+B) marks that stay where they are while
// the cursor moves, so Alt+C copies, Alt+M moves, Alt+O overlays, Alt+D deletes and Alt+U unmarks,
// even from one file of the ring into another. The command dialog (Ctrl+I or Esc) takes E
// commands: a line number, TOP, BOT, /find/, C /old/new/*, E file, SAVE, FILE, QUIT, NAME,
// SORT, UPPERCASE, LOWERCASE, MARGINS, TABS, DIR, OS2 command, ADD, PRINT, VER.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "layout.h"
#include "pmui.h"
#include "util.h"

namespace {

enum Cmd {
    C_NEW = 1, C_OPENUNT, C_OPEN, C_IMPORT, C_RENAME, C_SAVE, C_SAVEAS, C_FILE, C_QUIT, C_PRINT,
    C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_PASTELINES, C_PASTEBLOCK, C_COPYMARK, C_MOVEMARK, C_OVERLAY,
    C_DELMARK, C_UNMARK, C_FILLMARK, C_UPPER, C_LOWER, C_REFLOW, C_SELALL,
    C_SEARCH, C_FINDNEXT, C_CHANGENEXT, C_GOTOLINE,
    C_PREFS, C_STATUS, C_MSGLINE, C_SCROLL, C_ROTATE, C_SAVEOPTS, C_LOOK, C_SETTINGS,
    C_COMMAND, C_SHELLCMD, C_DIR,
    C_NEXTFILE, C_PREVFILE, C_LISTRING,
    C_HELPINDEX, C_KEYSHELP, C_COMMANDSHELP, C_ABOUT,
};

std::u32string paraText(const Document& d, int p) {
    std::u32string s;
    if (p < 0 || p >= (int)d.paras.size()) return s;
    for (const Ch& c : d.paras[p].t)
        if (!isSpecialChar(c.c)) s += (char32_t)c.c;
    return s;
}
std::u32string trimU(const std::u32string& s) {
    size_t a = s.find_first_not_of(U" \t");
    if (a == std::u32string::npos) return U"";
    size_t b = s.find_last_not_of(U" \t");
    return s.substr(a, b - a + 1);
}
std::u32string upperU(std::u32string s) {
    for (auto& c : s)
        if (c >= U'a' && c <= U'z') c -= 32;
    return s;
}

// a command's output: cmd.exe /c with its standard output and error in a pipe (OEM code page)
bool runCapture(const std::wstring& cmd, const std::wstring& dir, std::u32string& out) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    std::wstring line = L"cmd.exe /c " + cmd;
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                             dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    CloseHandle(wr);
    if (!ok) {
        CloseHandle(rd);
        return false;
    }
    std::string bytes;
    char chunk[4096];
    DWORD n = 0;
    DWORD start = GetTickCount();
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr)) break;
        if (avail) {
            if (!ReadFile(rd, chunk, std::min<DWORD>(avail, sizeof chunk), &n, nullptr) || !n) break;
            bytes.append(chunk, n);
            continue;
        }
        if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0) {
            while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail &&
                   ReadFile(rd, chunk, std::min<DWORD>(avail, sizeof chunk), &n, nullptr) && n)
                bytes.append(chunk, n);
            break;
        }
        if (GetTickCount() - start > 20000) {  // a program waiting for input
            TerminateProcess(pi.hProcess, 1);
            bytes += "\r\n[stopped after 20 seconds: run programs that need the keyboard in a window]\r\n";
            break;
        }
    }
    CloseHandle(rd);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    int wn = MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
    std::wstring w(wn, L'\0');
    MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), (int)bytes.size(), &w[0], wn);
    out.clear();
    for (wchar_t c : w)
        if (c != L'\r') out += (char32_t)c;
    return true;
}

// the mark: one for the whole ring, as in E
struct Mark {
    int type = 0;            // 0 none, 1 character, 2 line, 3 block
    Document* doc = nullptr; // the file it is in
    Pos a, b;                // where it started and where it ends now (for a character mark both inclusive)
    bool exclusive = false;  // a character mark made with Shift+arrows ends before b
};

class EPM : public Theme {
public:
    explicit EPM(App& a) : A(a) {
        fontPts = A.opt("epm.font", 10);
        tabs = A.opt("epm.tabs", 8);
        marginL = A.opt("epm.marginl", 1);
        marginR = A.opt("epm.marginr", 72);
        showStatus = A.opt("epm.status", 1) != 0;
        showMsg = A.opt("epm.msgline", 1) != 0;
        showScroll = A.opt("epm.scroll", 1) != 0;
        showRotate = A.opt("epm.rotate", 1) != 0;
        mb.menus = {
            {U"~File",
             {{U"~New", C_NEW}, {U"Open .~Untitled", C_OPENUNT}, {U"~Open...", C_OPEN, U"F8"}, {U"~Import text file...", C_IMPORT},
              {U"~Rename...", C_RENAME, U"F7"}, {U"", 0, U"", true}, {U"~Save", C_SAVE, U"F2"}, {U"Save ~as...", C_SAVEAS},
              {U"Save and ~close", C_FILE, U"F4"}, {U"~Quit", C_QUIT, U"F3"}, {U"", 0, U"", true}, {U"~Print file...", C_PRINT}}},
            {U"~Edit",
             {{U"~Undo", C_UNDO, U"Ctrl+U"}, {U"~Redo", C_REDO}, {U"", 0, U"", true},
              {U"~Copy", C_COPY, U"Ctrl+Insert"}, {U"Cu~t", C_CUT, U"Shift+Delete"}, {U"~Paste", C_PASTE, U"Shift+Insert"},
              {U"Paste ~lines", C_PASTELINES}, {U"Paste ~block", C_PASTEBLOCK}, {U"", 0, U"", true},
              {U"Copy ~mark", C_COPYMARK, U"Alt+C"}, {U"~Move mark", C_MOVEMARK, U"Alt+M"}, {U"~Overlay mark", C_OVERLAY, U"Alt+O"},
              {U"~Delete mark", C_DELMARK, U"Alt+D"}, {U"U~nmark", C_UNMARK, U"Alt+U"}, {U"~Fill mark...", C_FILLMARK, U"Alt+F"},
              {U"Uppercase mar~k", C_UPPER, U"Ctrl+F1"}, {U"Lo~wercase mark", C_LOWER, U"Ctrl+F2"}, {U"", 0, U"", true},
              {U"R~eflow paragraph", C_REFLOW, U"Alt+P"}, {U"Mark ~all", C_SELALL, U"Ctrl+/"}}},
            {U"~Search",
             {{U"~Search...", C_SEARCH, U"Ctrl+S"}, {U"~Find next", C_FINDNEXT, U"Ctrl+F"}, {U"~Change next", C_CHANGENEXT, U"Ctrl+C"},
              {U"", 0, U"", true}, {U"~Go to line...", C_GOTOLINE}}},
            {U"~Options",
             {{U"~Preferences...", C_PREFS}, {U"", 0, U"", true}, {U"~Status line", C_STATUS}, {U"~Message line", C_MSGLINE},
              {U"Scroll ~bars", C_SCROLL}, {U"~Rotate buttons", C_ROTATE}, {U"", 0, U"", true}, {U"Save ~options", C_SAVEOPTS},
              {U"", 0, U"", true}, {U"RetroWrite ~looks...", C_LOOK, U"Ctrl+Shift+L"}, {U"RetroWrite s~ettings...", C_SETTINGS, U"Ctrl+Shift+O"}}},
            {U"~Command",
             {{U"~Command dialog...", C_COMMAND, U"Ctrl+I"}, {U"~OS/2 command...", C_SHELLCMD}, {U"~Directory list...", C_DIR}}},
            {U"~Ring",
             {{U"~Next file", C_NEXTFILE, U"F12"}, {U"~Previous file", C_PREVFILE, U"F11"}, {U"~List ring...", C_LISTRING}}},
            {U"~Help",
             {{U"Help ~index", C_HELPINDEX, U"F1"}, {U"~Keys help", C_KEYSHELP}, {U"~Commands help", C_COMMANDSHELP},
              {U"", 0, U"", true}, {U"~Product information", C_ABOUT}}},
        };
        mb.onOpen = [this](int m) {
            if (m == 3) {
                mb.menus[3].items[2].checked = showStatus;
                mb.menus[3].items[3].checked = showMsg;
                mb.menus[3].items[4].checked = showScroll;
                mb.menus[3].items[5].checked = showRotate;
            }
            if (m == 1) {
                bool mk = markValid();
                for (int i : {9, 10, 11, 12, 13, 14, 15, 16}) mb.menus[1].items[i].disabled = !mk;
                mb.menus[1].items[11].disabled = !mk || mark.type != 3;
            }
            if (m == 5)
                for (int i : {0, 1}) mb.menus[5].items[i].disabled = A.eds.size() < 2;
        };
        say(U"EPM: Ctrl+I or Esc for the command dialog, F1 for help.");
    }

    const wchar_t* name() const override { return L"EPM"; }
    void onActivate() override {
        mb.close();
        dlg.reset();
    }
    bool idle() const override { return !dlg && !mb.isActive(); }

    // ---------------------------------------------------------------- drawing
    void paint(Canvas& c) override {
        Editor& e = A.ed();
        mono = fontPts == 10 ? (int)PMF_MONO : c.createFont(L"Courier New", fontPts, true, false, false);
        if (!A.notice.empty()) {
            say(A.notice);
            A.notice.clear();
        }
        c.fill(0, 0, c.w, c.h, PM_DESKTOP);
        frame = pmDrawFrame(c, {0, 0, c.w, c.h}, U"EPM - " + fileTitle(e));
        PmRect cl = frame.client;
        int mh = mb.height(c);
        menuBar = {cl.x, cl.y, cl.w, mh};
        int sb = showScroll ? c.S(16) : 0;
        int lh = c.fontHeight(PMF_SYSTEM) + c.S(6);
        int bottom = (showStatus ? lh : 0) + (showMsg ? lh : 0);
        text = {cl.x, cl.y + mh, cl.w - sb, cl.h - mh - sb - bottom};
        vs.vertical = true;
        vs.r = {cl.x + cl.w - sb, text.y, sb, text.h};
        hs.vertical = false;
        hs.r = {cl.x, text.y + text.h, cl.w - sb, sb};
        if (showScroll) c.fill(vs.r.x, hs.r.y, sb, sb, PM_PALEGRAY);

        charW = std::max(1, c.textWidth(U"M", mono));
        lineH = std::max(1, c.fontHeight(mono));
        pad = c.S(4);
        rows = std::max(1, (text.h - pad) / lineH);
        cols = std::max(10, (text.w - 2 * pad) / charW);
        e.lp.wrap = e.forceWrap;  // EPM shows long lines; e-mail is wrapped on the screen
        e.lp.width = e.forceWrap ? std::max(10, cols - 1) : 4000;
        e.lp.linesPerPage = 0;
        e.lp.tab = tabs;
        e.ensureLayout();
        if (follow) e.scrollToCursor(rows, cols - 1);
        follow = true;

        c.fill(text.x, text.y, text.w, text.h, PM_WINDOW);
        c.clip(text.x, text.y, text.w, text.h);
        bool markHere = markValid() && mark.doc == e.doc.get();
        Pos ma, mbp;
        int mp0 = 0, mp1 = -1, mc0 = 0, mc1 = -1;
        if (markHere) markBounds(e, ma, mbp, mp0, mp1, mc0, mc1);
        std::vector<RowCell> cells;
        const Layout& L = e.lay;
        for (int r = 0; r < rows + 1; ++r) {
            int li = e.top + r;
            if (li >= (int)L.lines.size()) break;
            const VLine& v = L.lines[li];
            int y = text.y + pad / 2 + r * lineH;
            if (v.kind != LK_TEXT && v.kind != LK_BORDER) continue;
            L.rowCells(*e.doc, li, cells);
            // a line mark covers the whole width of the window
            if (markHere && mark.type == 2 && v.p >= mp0 && v.p <= mp1) c.fill(text.x, y, text.w, lineH, markBg);
            int x0 = -1;
            std::u32string run;
            bool runMk = false;
            auto flush = [&](int endCol) {
                if (x0 < 0) return;
                int px = text.x + pad + (x0 - e.leftCol) * charW, pw = (endCol - x0) * charW;
                if (runMk && mark.type != 2) c.fill(px, y, pw, lineH, markBg);
                c.text(px, y, run, mono, runMk ? markFg : PM_WINDOWTEXT);
                run.clear();
                x0 = -1;
            };
            int last = std::min((int)cells.size(), e.leftCol + cols + 1);
            for (int x = e.leftCol; x < last; ++x) {
                const RowCell& rc = cells[x];
                char32_t ch = rc.kind == RC_EMPTY || rc.kind == RC_TAB ? U' ' : rc.ch;
                bool mk = false;
                if (markHere) {
                    if (mark.type == 2) mk = v.p >= mp0 && v.p <= mp1;
                    else if (mark.type == 3) mk = v.p >= mp0 && v.p <= mp1 && x >= mc0 && x <= mc1;
                    else if (rc.p >= 0) mk = !(Pos{rc.p, rc.o} < ma) && Pos{rc.p, rc.o} < mbp;
                }
                if (x0 >= 0 && mk != runMk) flush(x);
                if (x0 < 0) {
                    x0 = x;
                    runMk = mk;
                }
                run += ch;
            }
            flush(last);
            // a block mark past the end of short lines
            if (markHere && mark.type == 3 && v.p >= mp0 && v.p <= mp1 && mc1 >= last) {
                int from = std::max(last, mc0);
                int px = text.x + pad + (from - e.leftCol) * charW;
                c.fill(px, y, (mc1 - from + 1) * charW, lineH, markBg);
            }
        }
        if (c.caretOn && !dlg && !mb.isActive()) {
            int cy = text.y + pad / 2 + (e.curLine() - e.top) * lineH, cx = text.x + pad + (e.curCol() - e.leftCol) * charW;
            if (cy >= text.y && cy < text.y + text.h) {
                if (e.overwrite) c.fill(cx, cy, charW, lineH, PM_BLACK);   // EPM's replace cursor: a box
                else c.fill(cx, cy, std::max(2, c.S(2)), lineH, PM_BLACK);
                if (e.overwrite) {
                    std::u32string under = U" ";
                    const auto& t = e.doc->paras[e.cur.p].t;
                    if (e.cur.o < (int)t.size()) under[0] = t[e.cur.o].c;
                    c.text(cx, cy, under, mono, PM_WHITE);
                }
            }
        }
        c.unclip();

        if (showScroll) {
            vs.range = std::max(1, (int)L.lines.size());
            vs.page = rows;
            vs.pos = e.top;
            int widest = cols;
            for (int r = 0; r < rows && e.top + r < (int)L.lines.size(); ++r) {
                const VLine& v = L.lines[e.top + r];
                widest = std::max(widest, v.e - v.s + 1);
            }
            hs.range = std::max(widest, e.leftCol + cols);
            hs.page = cols;
            hs.pos = e.leftCol;
            pmDrawScroll(c, vs);
            pmDrawScroll(c, hs);
        }

        // the status line and the message line
        int y = hs.r.y + sb;
        if (showStatus) {
            c.fill(cl.x, y, cl.w, lh, PM_PALEGRAY);
            c.bevel(cl.x, y, cl.w, lh, true);
            int n = (int)e.doc->paras.size();
            std::u32string st = U"Line " + itou(e.cur.p + 1) + U" of " + itou(n) + U"     Column " + itou(e.curCol() + 1) +
                                U"     " + itou((int)A.eds.size()) + (A.eds.size() == 1 ? U" file" : U" files") + U"     " +
                                (e.overwrite ? U"Replace" : U"Insert") + (e.doc->dirty ? U"     Modified" : U"");
            if (markValid())
                st += mark.type == 1 ? U"     Char mark" : mark.type == 2 ? U"     Line mark" : U"     Block mark";
            c.text(cl.x + c.S(6), y + c.S(3), st, PMF_SYSTEM, PM_BLACK, cl.w - c.S(60));
            // the rotate buttons: around the ring
            rotPrev = rotNext = PmRect{};
            if (showRotate && A.eds.size() > 1) {
                int bw = c.S(22), bh = lh - c.S(4);
                rotPrev = {cl.x + cl.w - 2 * bw - c.S(6), y + c.S(2), bw, bh};
                rotNext = {cl.x + cl.w - bw - c.S(4), y + c.S(2), bw, bh};
                for (PmRect* r : {&rotPrev, &rotNext}) {
                    c.fill(r->x, r->y, r->w, r->h, PM_BUTTON);
                    c.bevel(r->x, r->y, r->w, r->h, true, 2);
                }
                // the arrows, drawn: a triangle pointing left and one pointing right
                int th = std::max(5, (bh / 2) | 1);
                for (int i = 0; i < th; ++i) {
                    int half = i <= th / 2 ? i : th - 1 - i;
                    int cy = rotPrev.y + (bh - th) / 2 + i;
                    c.fill(rotPrev.x + bw / 2 + th / 4 - half, cy, half + 1, 1, PM_BLACK);
                    c.fill(rotNext.x + bw / 2 - th / 4, cy, half + 1, 1, PM_BLACK);
                }
            }
            y += lh;
        }
        if (showMsg) {
            c.fill(cl.x, y, cl.w, lh, PM_PALEGRAY);
            c.bevel(cl.x, y, cl.w, lh, false);
            c.text(cl.x + c.S(6), y + c.S(3), msg, PMF_SYSTEM, 0x000080, cl.w - c.S(12));
        }

        mb.draw(c, menuBar);
        if (dlg) dlg->draw(c);
        canvas = &c;
    }

    // ---------------------------------------------------------------- keyboard
    void onKey(const Key& k) override {
        if (dlg) {
            dlg->key(k);
            if (dlg && dlg->done) dlg.reset();
            return;
        }
        if (int r = mb.key(k)) {
            if (r > 0) command(r);
            return;
        }
        Editor& e = A.ed();
        bool sh = k.shift;
        // the E marks
        if (k.alt && !k.ctrl) {
            switch (k.vk) {
                case 'Z': markAt(1); return;
                case 'L': markAt(2); return;
                case 'B': markAt(3); return;
                case 'U': unmark(); return;
                case 'C': copyMark(false); return;
                case 'M': copyMark(true); return;
                case 'O': overlayMark(); return;
                case 'D': deleteMark(); return;
                case 'F': fillDialog(); return;
                case 'W': markWord(); return;
                case 'J': joinLines(); return;
                case 'S': splitLine(); return;
                case 'P': reflow(); return;
                case 'Y': if (markValid()) beginOfMark(); return;
                case 'E': if (markValid()) endOfMark(); return;
                case '1': editLineFile(); return;
                case VK_BACK: command(C_UNDO); return;
            }
            if (k.vk >= 'A' && k.vk <= 'Z' && mb.altLetter(k.vk)) return;
            return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_LEFT: moveKeep([&] { e.wordLeft(false); }, sh); return;
                case VK_RIGHT: moveKeep([&] { e.wordRight(false); }, sh); return;
                case VK_HOME: moveKeep([&] { e.docHome(false); }, sh); return;
                case VK_END: moveKeep([&] { e.docEnd(false); }, sh); return;
                case VK_PRIOR: moveKeep([&] { e.moveTo(Pos{e.top, 0}, false); }, sh); return;
                case VK_NEXT: moveKeep([&] { e.moveTo(Pos{std::min((int)e.doc->paras.size() - 1, e.top + rows - 1), 0}, false); }, sh); return;
                case VK_INSERT: command(C_COPY); return;
                case VK_BACK: e.delLine(); return;
                case VK_DELETE:
                case 'E': e.delToLineEnd(); return;
                case 'K': duplicateLine(); return;
                case 'I': command(C_COMMAND); return;
                case 'S': command(C_SEARCH); return;
                case 'F': command(C_FINDNEXT); return;
                case 'C': command(C_CHANGENEXT); return;
                case 'U': command(C_UNDO); return;
                case 'G': command(C_GOTOLINE); return;
                case VK_OEM_2: command(C_SELALL); return;
                case VK_F1: caseMark(true); return;
                case VK_F2: caseMark(false); return;
                case VK_F7: shiftMark(-1); return;
                case VK_F8: shiftMark(1); return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: moveKeep([&] { e.left(false); }, sh); break;
            case VK_RIGHT: moveKeep([&] { e.right(false); }, sh); break;
            case VK_UP: moveKeep([&] { e.up(false); }, sh); break;
            case VK_DOWN: moveKeep([&] { e.down(false); }, sh); break;
            case VK_HOME: moveKeep([&] { e.lineHome(false); }, sh); break;
            case VK_END: moveKeep([&] { e.lineEnd(false); }, sh); break;
            case VK_PRIOR: moveKeep([&] { e.pageUp(rows, false); }, sh); break;
            case VK_NEXT: moveKeep([&] { e.pageDown(rows, false); }, sh); break;
            case VK_RETURN: e.selOn = false; e.newline(); break;
            case VK_TAB: e.selOn = false; e.typeChar(U'\t'); break;
            case VK_BACK: e.selOn = false; e.backspace(); break;
            case VK_DELETE:
                if (sh) command(C_CUT);
                else if (mark.type == 1 && mark.exclusive && markValid() && mark.doc == e.doc.get()) deleteMark();
                else {
                    e.selOn = false;
                    e.del();
                }
                break;
            case VK_INSERT:
                if (sh) command(C_PASTE);
                else e.overwrite = !e.overwrite;
                break;
            case VK_ESCAPE: command(C_COMMAND); break;
            case VK_F1: command(C_HELPINDEX); break;
            case VK_F2: command(C_SAVE); break;
            case VK_F3: command(C_QUIT); break;
            case VK_F4: command(C_FILE); break;
            case VK_F5: command(C_OPENUNT); break;
            case VK_F7: command(C_RENAME); break;
            case VK_F8: command(C_OPEN); break;
            case VK_F9: command(C_UNDO); break;
            case VK_F11: command(C_PREVFILE); break;
            case VK_F12: command(C_NEXTFILE); break;
            default: return;
        }
    }

    void onChar(char32_t ch) override {
        if (dlg) {
            dlg->ch(ch);
            return;
        }
        if (mb.isActive() || ch < 32) return;
        Editor& e = A.ed();
        e.selOn = false;
        // typing over a Shift+arrow mark replaces it, as CUA editors do
        if (mark.type == 1 && mark.exclusive && markValid() && mark.doc == e.doc.get()) deleteMark();
        e.typeChar(ch);
    }

    // ---------------------------------------------------------------- mouse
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
        if (ev == ME_UP) dragging = false;
        if (!canvas) return;
        Editor& e = A.ed();
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (rotPrev.in(x, y)) {
                command(C_PREVFILE);
                return;
            }
            if (rotNext.in(x, y)) {
                command(C_NEXTFILE);
                return;
            }
            if (showScroll)
                for (PmScroll* s : {&vs, &hs}) {
                    int h = pmScrollHit(*canvas, *s, x, y);
                    if (!h) continue;
                    if (s->vertical) scrollLines(h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -rows : h == 1 ? rows : 0);
                    else {
                        e.leftCol = std::max(0, e.leftCol + (h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -cols : h == 1 ? cols : 0));
                        follow = false;
                    }
                    return;
                }
            if (frame.maxBtn.in(x, y) || frame.minBtn.in(x, y)) {
                if (frame.minBtn.in(x, y)) A.minimize();
                else A.toggleFullscreen();
                return;
            }
            if (frame.sysMenu.in(x, y) && ev == ME_DBL) {
                command(C_QUIT);
                return;
            }
        }
        if (!text.in(x, y) && !(dragging && ev == ME_MOVE)) return;
        int line = e.top + std::max(0, (y - text.y - pad / 2) / std::max(1, lineH));
        int col = e.leftCol + std::max(0, (x - text.x - pad + charW / 2) / std::max(1, charW));
        line = std::clamp(line, 0, std::max(0, (int)e.lay.lines.size() - 1));
        Pos p = e.lay.posAt(*e.doc, line, col);
        if (ev == ME_DOWN) {
            e.moveTo(p, false);
            unmark();
            dragging = true;
            dragFrom = p;
        } else if (ev == ME_MOVE && dragging) {
            e.moveTo(p, false);
            if (p != dragFrom) {
                mark = Mark{};
                mark.type = 1;
                mark.exclusive = true;
                mark.doc = e.doc.get();
                mark.a = dragFrom;
                mark.b = p;
            }
        } else if (ev == ME_DBL) {
            e.moveTo(p, false);
            markWord();
        }
    }
    void onWheel(int lines) override { scrollLines(lines); }
    bool requestClose() override {
        quitAll();
        return false;
    }

private:
    App& A;
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg;
    PmFrame frame;
    PmRect menuBar, text, rotPrev, rotNext;
    PmScroll vs, hs;
    Canvas* canvas = nullptr;
    bool follow = true, dragging = false;
    Pos dragFrom;
    int fontPts = 10, mono = PMF_MONO, tabs = 8, marginL = 1, marginR = 72;
    bool showStatus = true, showMsg = true, showScroll = true, showRotate = true;
    int charW = 8, lineH = 16, pad = 4, rows = 20, cols = 80;
    uint32_t markBg = 0x0000AA, markFg = PM_WHITE;
    std::u32string msg;
    Mark mark;
    std::vector<std::u32string> history;           // the command dialog's earlier commands
    std::map<const Document*, std::u32string> special;   // names of the output files (".DOS dir")
    std::map<const Document*, std::wstring> dirOf_;      // the folder a DIR listing shows
    std::wstring dir;

    void say(const std::u32string& m) { msg = m; }
    std::u32string fileTitle(Editor& e) {
        auto it = special.find(e.doc.get());
        if (it != special.end()) return it->second;
        return e.doc->path.empty() ? U".Untitled" : fromW(e.doc->path);
    }
    void scrollLines(int d) {
        Editor& e = A.ed();
        int maxTop = std::max(0, (int)e.lay.lines.size() - rows);
        e.top = std::clamp(e.top + d, 0, maxTop);
        follow = false;
    }
    void message(const std::u32string& title, const std::u32string& t) { dlg = pmMessageBox(title, t, {U"OK"}, nullptr); }

    // ---------------------------------------------------------------- marks
    bool markValid() {
        if (!mark.type || !mark.doc) return false;
        for (auto& e : A.eds)
            if (e->doc.get() == mark.doc) {
                int n = (int)mark.doc->paras.size();
                auto fix = [&](Pos& p) {
                    p.p = std::clamp(p.p, 0, n - 1);
                    p.o = std::clamp(p.o, 0, (int)mark.doc->paras[p.p].t.size());
                };
                fix(mark.a);
                fix(mark.b);
                return true;
            }
        mark = Mark{};
        return false;
    }
    Editor* markEditor() {
        for (auto& e : A.eds)
            if (e->doc.get() == mark.doc) return e.get();
        return nullptr;
    }
    static Pos nextPos(const Document& d, Pos p) {
        if (p.o < (int)d.paras[p.p].t.size()) return {p.p, p.o + 1};
        if (p.p + 1 < (int)d.paras.size()) return {p.p + 1, 0};
        return p;
    }
    // character mark [a, b); line mark lines p0..p1; block mark columns c0..c1 (inclusive) of lines p0..p1
    void markBounds(Editor& me, Pos& a, Pos& b, int& p0, int& p1, int& c0, int& c1) {
        a = mark.a < mark.b ? mark.a : mark.b;
        b = mark.a < mark.b ? mark.b : mark.a;
        if (mark.type == 1 && !mark.exclusive) b = nextPos(*mark.doc, b);
        p0 = std::min(mark.a.p, mark.b.p);
        p1 = std::max(mark.a.p, mark.b.p);
        me.ensureLayout();
        int ca = me.lay.colOf(*mark.doc, mark.a), cb = me.lay.colOf(*mark.doc, mark.b);
        c0 = std::min(ca, cb);
        c1 = std::max(ca, cb);
    }
    void markAt(int type) {
        Editor& e = A.ed();
        e.selOn = false;
        if (markValid() && mark.type == type && mark.doc == e.doc.get() && !mark.exclusive) mark.b = e.cur;
        else {
            mark = Mark{};
            mark.type = type;
            mark.doc = e.doc.get();
            mark.a = mark.b = e.cur;
        }
    }
    void unmark() { mark = Mark{}; }
    // a movement; with Shift it grows a character mark from where it started
    void moveKeep(const std::function<void()>& f, bool shift) {
        Editor& e = A.ed();
        e.selOn = false;
        Pos from = e.cur;
        f();
        if (!shift) {
            if (mark.exclusive) unmark();
            return;
        }
        if (!(markValid() && mark.type == 1 && mark.exclusive && mark.doc == e.doc.get())) {
            mark = Mark{};
            mark.type = 1;
            mark.exclusive = true;
            mark.doc = e.doc.get();
            mark.a = from;
        }
        mark.b = e.cur;
    }
    void markWord() {
        Editor& e = A.ed();
        Pos a, b;
        if (!e.wordAt(a, b)) return;
        mark = Mark{};
        mark.type = 1;
        mark.exclusive = true;
        mark.doc = e.doc.get();
        mark.a = a;
        mark.b = b;
    }
    void beginOfMark() {
        Editor* me = markEditor();
        if (!me) return;
        selectEditor(me);
        me->moveTo(mark.a < mark.b ? mark.a : mark.b, false);
    }
    void endOfMark() {
        Editor* me = markEditor();
        if (!me) return;
        selectEditor(me);
        me->moveTo(mark.a < mark.b ? mark.b : mark.a, false);
    }
    void selectEditor(Editor* me) {
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i].get() == me) A.selectDoc(i);
    }
    // the marked text: lines end with \n for a line mark; a block's lines are joined with \n
    std::u32string markText() {
        Editor* me = markEditor();
        if (!me) return U"";
        Pos a, b;
        int p0, p1, c0, c1;
        markBounds(*me, a, b, p0, p1, c0, c1);
        const Document& d = *mark.doc;
        std::u32string out;
        if (mark.type == 2) {
            for (int p = p0; p <= p1; ++p) out += paraText(d, p) + U"\n";
        } else if (mark.type == 3) {
            for (int p = p0; p <= p1; ++p) {
                int o0 = me->offsetForCol(p, c0), o1 = me->offsetForCol(p, c1 + 1);
                std::u32string t = paraText(d, p);
                std::u32string seg = o0 < (int)t.size() ? t.substr(o0, std::max(0, o1 - o0)) : U"";
                while ((int)seg.size() < c1 - c0 + 1) seg += U' ';
                out += seg + (p < p1 ? U"\n" : U"");
            }
        } else {
            for (int p = a.p; p <= b.p; ++p) {
                std::u32string t = paraText(d, p);
                int s = p == a.p ? a.o : 0, en = p == b.p ? b.o : (int)t.size();
                out += t.substr(std::min((size_t)s, t.size()), std::max(0, en - s));
                if (p < b.p) out += U"\n";
            }
        }
        return out;
    }
    // remove the marked text from its file
    void eraseMark() {
        Editor* me = markEditor();
        if (!me) return;
        Pos a, b;
        int p0, p1, c0, c1;
        markBounds(*me, a, b, p0, p1, c0, c1);
        Pos keep = me->cur;
        me->selOn = false;
        if (mark.type == 3) {
            for (int p = p0; p <= p1; ++p) {
                int len = (int)me->doc->paras[p].t.size();
                int o0 = std::min(me->offsetForCol(p, c0), len), o1 = std::min(me->offsetForCol(p, c1 + 1), len);
                if (o1 <= o0) continue;
                selectRange(*me, {p, o0}, {p, o1});
                me->deleteSel();
            }
            me->moveTo(clampPos(*me->doc, keep), false);
            return;
        }
        if (mark.type == 2) {
            int n = (int)me->doc->paras.size();
            if (p1 + 1 < n) selectRange(*me, {p0, 0}, {p1 + 1, 0});
            else if (p0 > 0) selectRange(*me, {p0 - 1, (int)me->doc->paras[p0 - 1].t.size()}, {p1, (int)me->doc->paras[p1].t.size()});
            else selectRange(*me, {p0, 0}, {p1, (int)me->doc->paras[p1].t.size()});
            me->deleteSel();
            if (keep.p > p1) keep.p -= p1 - p0 + 1;
            else if (keep.p >= p0) keep = {std::min(p0, (int)me->doc->paras.size() - 1), 0};
            me->moveTo(clampPos(*me->doc, keep), false);
            return;
        }
        selectRange(*me, a, b);
        me->deleteSel();
        if (b < keep || b == keep) {
            if (keep.p == b.p) keep = {a.p, a.o + (keep.o - b.o)};
            else keep.p -= b.p - a.p;
        } else if (a < keep)
            keep = a;
        me->moveTo(clampPos(*me->doc, keep), false);
    }
    static Pos clampPos(const Document& d, Pos p) {
        p.p = std::clamp(p.p, 0, (int)d.paras.size() - 1);
        p.o = std::clamp(p.o, 0, (int)d.paras[p.p].t.size());
        return p;
    }
    static void selectRange(Editor& e, Pos a, Pos b) {
        e.colSel = false;
        e.moveTo(a, false);
        e.startSel(false);
        e.moveTo(b, true);
    }
    // put text at the cursor of e the way a mark of this type goes in; returns the new mark's range
    void insertMarkText(Editor& e, int type, const std::u32string& t, Pos& na, Pos& nb) {
        e.selOn = false;
        Pos at = e.cur;
        if (type == 2) {
            // lines go in after the cursor's line
            std::u32string body = t;
            if (!body.empty() && body.back() == U'\n') body.pop_back();
            e.moveTo({at.p, (int)e.doc->paras[at.p].t.size()}, false);
            e.insertText(U"\n" + body);
            int nl = (int)std::count(body.begin(), body.end(), U'\n');
            na = {at.p + 1, 0};
            nb = {at.p + 1 + nl, 0};
            e.moveTo(at, false);
            return;
        }
        if (type == 3) {
            // each line of the block at the cursor column of successive lines
            int col = e.curCol();
            std::vector<std::u32string> lines;
            size_t s = 0;
            for (;;) {
                size_t nl = t.find(U'\n', s);
                lines.push_back(t.substr(s, nl == std::u32string::npos ? std::u32string::npos : nl - s));
                if (nl == std::u32string::npos) break;
                s = nl + 1;
            }
            for (int i = 0; i < (int)lines.size(); ++i) {
                int p = at.p + i;
                if (p >= (int)e.doc->paras.size()) {
                    e.moveTo({(int)e.doc->paras.size() - 1, (int)e.doc->paras.back().t.size()}, false);
                    e.insertText(U"\n");
                }
                std::u32string line = paraText(*e.doc, p);
                int o = e.offsetForCol(p, col);
                std::u32string padS;
                e.ensureLayout();
                int lineCols = e.lay.colOf(*e.doc, {p, (int)e.doc->paras[p].t.size()});
                if (lineCols < col) padS.assign(col - lineCols, U' ');
                e.moveTo({p, std::min(o, (int)e.doc->paras[p].t.size())}, false);
                e.insertText(padS + lines[i]);
            }
            na = {at.p, e.offsetForCol(at.p, col)};
            int w = lines.empty() ? 1 : (int)lines[0].size();
            int lp = at.p + (int)lines.size() - 1;
            nb = {lp, e.offsetForCol(lp, col + std::max(1, w) - 1)};
            e.moveTo(clampPos(*e.doc, at), false);
            return;
        }
        e.insertText(t);
        na = at;
        nb = e.cur;
        e.moveTo(at, false);
    }
    void copyMark(bool move) {
        if (!markValid()) {
            say(U"No marked area.");
            A.beep();
            return;
        }
        Editor& e = A.ed();
        std::u32string t = markText();
        int type = mark.type;
        if (move) {
            bool same = mark.doc == e.doc.get();
            Pos a, b;
            int p0, p1, c0, c1;
            markBounds(e, a, b, p0, p1, c0, c1);
            if (same && ((type == 2 && e.cur.p >= p0 && e.cur.p <= p1) || (type == 1 && !(e.cur < a) && e.cur < b))) {
                say(U"Source and destination conflict.");
                A.beep();
                return;
            }
            eraseMark();
        }
        Pos na, nb;
        insertMarkText(e, type, t, na, nb);
        // the copy becomes the mark, as in E
        mark = Mark{};
        mark.type = type;
        mark.doc = e.doc.get();
        mark.a = na;
        mark.b = type == 1 ? nb : nb;
        mark.exclusive = type == 1;
        if (type == 2 && nb.p > na.p) mark.b = {nb.p - 1, 0};
        say(move ? U"Mark moved." : U"Mark copied.");
    }
    void deleteMark() {
        if (!markValid()) {
            say(U"No marked area.");
            A.beep();
            return;
        }
        eraseMark();
        unmark();
    }
    void overlayMark() {
        if (!markValid() || mark.type != 3) {
            say(U"Overlay needs a block mark (Alt+B).");
            A.beep();
            return;
        }
        Editor& e = A.ed();
        std::u32string t = markText();
        Pos at = e.cur;
        int col = e.curCol();
        size_t s = 0;
        int i = 0;
        for (;;) {
            size_t nl = t.find(U'\n', s);
            std::u32string seg = t.substr(s, nl == std::u32string::npos ? std::u32string::npos : nl - s);
            int p = at.p + i;
            if (p >= (int)e.doc->paras.size()) {
                e.moveTo({(int)e.doc->paras.size() - 1, (int)e.doc->paras.back().t.size()}, false);
                e.insertText(U"\n");
            }
            e.ensureLayout();
            int lineCols = e.lay.colOf(*e.doc, {p, (int)e.doc->paras[p].t.size()});
            int len = (int)e.doc->paras[p].t.size();
            if (lineCols < col) {
                e.moveTo({p, len}, false);
                e.insertText(std::u32string(col - lineCols, U' ') + seg);
            } else {
                int o0 = e.offsetForCol(p, col), o1 = std::min(e.offsetForCol(p, col + (int)seg.size()), len);
                selectRange(e, {p, o0}, {p, std::max(o0, o1)});
                if (e.hasSel()) e.deleteSel();
                e.selOn = false;
                e.moveTo({p, o0}, false);
                e.insertText(seg);
            }
            ++i;
            if (nl == std::u32string::npos) break;
            s = nl + 1;
        }
        e.moveTo(clampPos(*e.doc, at), false);
        say(U"Block overlaid.");
    }
    // replace the marked text line by line with f(text of that piece)
    void transformMark(const std::function<std::u32string(const std::u32string&)>& f) {
        Editor* me = markEditor();
        if (!me) {
            say(U"No marked area.");
            A.beep();
            return;
        }
        Pos a, b;
        int p0, p1, c0, c1;
        markBounds(*me, a, b, p0, p1, c0, c1);
        Pos keep = me->cur;
        for (int p = p0; p <= p1; ++p) {
            int len = (int)me->doc->paras[p].t.size(), o0 = 0, o1 = len;
            if (mark.type == 3) {
                o0 = std::min(me->offsetForCol(p, c0), len);
                o1 = std::min(me->offsetForCol(p, c1 + 1), len);
            } else if (mark.type == 1) {
                if (p == a.p) o0 = a.o;
                if (p == b.p) o1 = b.o;
            }
            if (o1 <= o0) continue;
            std::u32string seg = paraText(*me->doc, p).substr(o0, o1 - o0);
            std::u32string rep = f(seg);
            if (rep == seg) continue;
            selectRange(*me, {p, o0}, {p, o1});
            me->deleteSel();
            me->selOn = false;
            me->moveTo({p, o0}, false);
            me->insertText(rep);
        }
        me->selOn = false;
        me->moveTo(clampPos(*me->doc, keep), false);
    }
    void caseMark(bool up) {
        if (!markValid()) {
            // the word at the cursor
            markWord();
            if (!markValid()) return;
            transformMark([up](const std::u32string& s) { return up ? upperU(s) : fromW(lowerW(toW(s))); });
            unmark();
            return;
        }
        transformMark([up](const std::u32string& s) { return up ? upperU(s) : fromW(lowerW(toW(s))); });
    }
    void shiftMark(int d) {
        if (!markValid() || mark.type == 1) {
            say(U"Shift needs a line or block mark.");
            A.beep();
            return;
        }
        Editor* me = markEditor();
        Pos a, b;
        int p0, p1, c0, c1;
        markBounds(*me, a, b, p0, p1, c0, c1);
        Pos keep = me->cur;
        for (int p = p0; p <= p1; ++p) {
            int col = mark.type == 3 ? c0 : 0;
            int len = (int)me->doc->paras[p].t.size();
            int o = std::min(me->offsetForCol(p, col), len);
            if (d > 0) {
                me->selOn = false;
                me->moveTo({p, o}, false);
                me->insertText(U" ");
            } else if (o < len && me->doc->paras[p].t[o].c == U' ') {
                selectRange(*me, {p, o}, {p, o + 1});
                me->deleteSel();
            }
        }
        me->selOn = false;
        me->moveTo(clampPos(*me->doc, keep), false);
    }
    void fillDialog() {
        if (!markValid()) {
            say(U"No marked area.");
            A.beep();
            return;
        }
        inputDialog(U"Fill mark", U"Fill the marked area with the character:", U"", [this](const std::u32string& v) {
            if (v.empty()) return;
            char32_t ch = v[0];
            transformMark([ch](const std::u32string& s) { return std::u32string(s.size(), ch); });
        });
    }
    void joinLines() {
        Editor& e = A.ed();
        int p = e.cur.p;
        if (p + 1 >= (int)e.doc->paras.size()) return;
        Pos keep = e.cur;
        std::u32string next = paraText(*e.doc, p + 1);
        size_t lead = next.find_first_not_of(U" \t");
        e.selOn = false;
        e.moveTo({p + 1, 0}, false);
        if (lead != std::u32string::npos && lead > 0) {
            selectRange(e, {p + 1, 0}, {p + 1, (int)lead});
            e.deleteSel();
        }
        e.selOn = false;
        std::u32string here = paraText(*e.doc, p);
        e.moveTo({p, (int)e.doc->paras[p].t.size()}, false);
        e.del();
        if (!here.empty() && here.back() != U' ' && lead != std::u32string::npos) e.insertText(U" ");
        e.moveTo(keep, false);
    }
    void splitLine() {
        Editor& e = A.ed();
        Pos keep = e.cur;
        e.selOn = false;
        e.newline();
        e.moveTo(keep, false);
    }
    void duplicateLine() {
        Editor& e = A.ed();
        Pos keep = e.cur;
        std::u32string t = paraText(*e.doc, e.cur.p);
        e.selOn = false;
        e.moveTo({keep.p, (int)e.doc->paras[keep.p].t.size()}, false);
        e.insertText(U"\n" + t);
        e.moveTo({keep.p + 1, keep.o}, false);
    }
    // the paragraph at the cursor (to the next blank line) filled to the margins
    void reflow() {
        Editor& e = A.ed();
        int n = (int)e.doc->paras.size(), p0 = e.cur.p;
        if (trimU(paraText(*e.doc, p0)).empty()) return;
        while (p0 > 0 && !trimU(paraText(*e.doc, p0 - 1)).empty()) --p0;
        int p1 = e.cur.p;
        while (p1 + 1 < n && !trimU(paraText(*e.doc, p1 + 1)).empty()) ++p1;
        std::vector<std::u32string> words;
        for (int p = p0; p <= p1; ++p) {
            std::u32string t = paraText(*e.doc, p);
            size_t i = 0;
            while (i < t.size()) {
                while (i < t.size() && (t[i] == U' ' || t[i] == U'\t')) ++i;
                size_t j = i;
                while (j < t.size() && t[j] != U' ' && t[j] != U'\t') ++j;
                if (j > i) words.push_back(t.substr(i, j - i));
                i = j;
            }
        }
        int width = std::max(10, marginR - marginL + 1);
        std::u32string ind((size_t)std::max(0, marginL - 1), U' '), out, line;
        for (auto& w : words) {
            if (!line.empty() && (int)(line.size() + 1 + w.size()) > width) {
                out += ind + line + U"\n";
                line.clear();
            }
            line += (line.empty() ? U"" : U" ") + w;
        }
        out += ind + line;
        selectRange(e, {p0, 0}, {p1, (int)e.doc->paras[p1].t.size()});
        e.deleteSel();
        e.selOn = false;
        e.insertText(out);
        int lines = (int)std::count(out.begin(), out.end(), U'\n');
        e.moveTo({std::min(p0 + lines + 1, (int)e.doc->paras.size() - 1), 0}, false);
        say(U"Paragraph reflowed to margins " + itou(marginL) + U" " + itou(marginR) + U".");
    }

    // ---------------------------------------------------------------- the ring
    void ringStep(int d) {
        int n = (int)A.eds.size();
        if (n < 2) {
            say(U"Only one file in the ring.");
            return;
        }
        A.selectDoc((A.curEd + d + n) % n);
        follow = true;
    }
    // close the current file (after asking about changes); the last one closes EPM
    void quitFile(std::function<void()> after = nullptr) {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        Editor& e = A.ed();
        auto close = [this, after]() {
            if (A.eds.size() <= 1) {
                A.quit();
                return;
            }
            special.erase(A.ed().doc.get());
            A.closeDoc(A.curEd);
            if (after) after();
        };
        if (!e.doc->dirty || special.count(e.doc.get())) {
            close();
            return;
        }
        dlg = pmMessageBox(U"EPM", U"Throw away changes to " + fileTitle(e) + U"?", {U"~Yes", U"~No", U"Cancel"}, [this, close](int b) {
            if (b == 0) close();
            else if (b == 1) {
                Editor& ee = A.ed();
                if (ee.doc->path.empty()) saveAsDialog([close] { close(); });
                else if (saveTo(ee.doc->path)) close();
            }
        });
    }
    void quitAll() {
        for (auto& e : A.eds)
            if (e->doc->dirty && !special.count(e->doc.get())) {
                quitFile([this] { quitAll(); });
                return;
            }
        A.quit();
    }
    Editor* newRingFile(const std::u32string& name, const std::u32string& body) {
        Editor* e = A.newDoc();
        e->insertText(body);
        e->docHome(false);
        e->doc->dirty = false;
        special[e->doc.get()] = name;
        follow = true;
        return e;
    }
    void editLineFile() {
        Editor& e = A.ed();
        std::u32string t = trimU(paraText(*e.doc, e.cur.p));
        if (t.empty()) return;
        std::wstring base = dirOf_.count(e.doc.get()) ? dirOf_[e.doc.get()] : A.cwd();
        // a DIR line: date, time (AM/PM), size or <DIR>, then the name
        std::u32string name = t;
        std::vector<std::pair<size_t, size_t>> tok;   // start, end of each word
        for (size_t i = 0; i < t.size();) {
            while (i < t.size() && t[i] == U' ') ++i;
            size_t j = i;
            while (j < t.size() && t[j] != U' ') ++j;
            if (j > i) tok.push_back({i, j});
            i = j;
        }
        auto word = [&](size_t k) { return t.substr(tok[k].first, tok[k].second - tok[k].first); };
        if (tok.size() >= 4 && t[0] >= U'0' && t[0] <= U'9' && word(0).find_first_of(U"/-.") != std::u32string::npos) {
            size_t k = 2;
            std::u32string ap = upperU(word(2));
            if (ap == U"AM" || ap == U"PM") k = 3;
            if (k + 1 < tok.size()) {
                bool isDir = word(k) == U"<DIR>";
                name = t.substr(tok[k + 1].first);
                if (isDir) {
                    if (name == U".") return;
                    dirList(name == U".." ? dirOf(base) : base + L"\\" + toW(name));
                    return;
                }
            }
        }
        std::wstring p = toW(name);
        if (!(p.size() > 1 && (p[1] == L':' || p[0] == L'\\'))) p = base + L"\\" + p;
        std::wstring err;
        if (!A.open(p, 0, err)) say(U"Cannot edit " + fromW(p) + U": " + fromW(err));
        else follow = true;
    }
    void dirList(const std::wstring& spec) {
        std::wstring d = spec.empty() ? A.cwd() : spec;
        std::u32string out;
        if (!runCapture(L"dir \"" + d + L"\"", A.cwd(), out)) {
            say(U"DIR failed.");
            return;
        }
        Editor* e = newRingFile(U".DOS dir " + fromW(d), out);
        DWORD at = GetFileAttributesW(d.c_str());
        dirOf_[e->doc.get()] = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY) ? d : dirOf(d);
        say(U"Alt+1 on a line edits that file.");
    }
    void shellCommand(const std::u32string& cmd) {
        std::u32string out;
        if (!runCapture(toW(cmd), A.cwd(), out)) {
            say(U"The command could not be run.");
            return;
        }
        newRingFile(U".OS/2 command " + cmd, out);
    }

    // ---------------------------------------------------------------- files
    bool saveTo(const std::wstring& path) {
        std::wstring err;
        if (!A.save(A.ed(), path, err)) {
            message(U"EPM", U"The file could not be saved.\n" + fromW(err));
            return false;
        }
        special.erase(A.ed().doc.get());
        say(U"Saved " + fromW(path) + U".");
        return true;
    }
    void fileDialog(bool saving, std::function<void(const std::wstring&)> done) {
        if (dir.empty()) dir = A.ed().doc->path.empty() ? A.cwd() : dirOf(A.ed().doc->path);
        auto d = std::make_unique<PmDialog>();
        d->title = saving ? U"Save as" : U"Open";
        d->w = 460;
        d->h = 300;
        auto st = [&](int x, int y, int w, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {x, y, w, 16};
            d->add(c);
        };
        st(12, 10, 300, saving ? U"Save as filename:" : U"Open filename:");
        PmCtl en;
        en.kind = PmCtl::ENTRY;
        en.id = 1;
        en.r = {12, 28, 436, 22};
        en.text = saving && !A.ed().doc->path.empty() ? fromW(fileNameOf(A.ed().doc->path)) : U"";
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
                (de.dir ? ds : fs)->items.push_back(fromW(de.name));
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
    void saveAsDialog(std::function<void()> then = nullptr) {
        fileDialog(true, [this, then](const std::wstring& p) {
            dlg.reset();
            if (saveTo(p) && then) then();
        });
    }
    // a one-line question
    void inputDialog(const std::u32string& title, const std::u32string& label, const std::u32string& def,
                     std::function<void(const std::u32string&)> done, const std::vector<std::u32string>* hist = nullptr) {
        auto d = std::make_unique<PmDialog>();
        d->title = title;
        d->w = 420;
        d->h = hist ? 230 : 120;
        PmCtl l;
        l.kind = PmCtl::STATIC;
        l.text = label;
        l.r = {12, 10, 396, 16};
        d->add(l);
        PmCtl en;
        en.kind = PmCtl::ENTRY;
        en.id = 1;
        en.r = {12, 30, 396, 22};
        en.text = def;
        en.cur = (int)def.size();
        d->add(en);
        if (hist) {
            PmCtl ls;
            ls.kind = PmCtl::LIST;
            ls.id = 2;
            ls.r = {12, 62, 396, 110};
            for (auto it = hist->rbegin(); it != hist->rend(); ++it) ls.items.push_back(*it);
            d->add(ls);
        }
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = hist ? U"Execute" : U"OK";
        ok.isDefault = true;
        ok.r = {12, d->h - 40, 90, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {112, d->h - 40, 90, 28};
        d->add(ca);
        d->onChange = [](PmDialog& dd, int id) {
            if (id == 2 && dd.byId(2) && !dd.byId(2)->items.empty()) {
                PmCtl* e = dd.byId(1);
                e->text = dd.byId(2)->items[dd.byId(2)->sel];
                e->cur = (int)e->text.size();
            }
        };
        d->onCommand = [done](PmDialog& dd, int id) {
            if (id == 2) {
                PmCtl* ls = dd.byId(2);
                if (!ls->items.empty()) dd.byId(1)->text = ls->items[ls->sel];
                id = 10;
            }
            dd.done = true;
            if (id == 10) done(dd.byId(1)->text);
        };
        d->focusFirst();
        dlg = std::move(d);
    }

    // ---------------------------------------------------------------- search
    void searchDialog() {
        Editor& e = A.ed();
        auto d = std::make_unique<PmDialog>();
        d->title = U"Search";
        d->w = 440;
        d->h = 200;
        auto st = [&](int y, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {12, y, 90, 16};
            d->add(c);
        };
        st(14, U"~Search:");
        PmCtl en;
        en.kind = PmCtl::ENTRY;
        en.id = 1;
        en.r = {100, 10, 328, 22};
        en.text = e.find.text;
        en.cur = (int)en.text.size();
        d->add(en);
        st(44, U"~Replace:");
        PmCtl rp = en;
        rp.id = 2;
        rp.r = {100, 40, 328, 22};
        rp.text = e.find.repl;
        rp.cur = (int)rp.text.size();
        d->add(rp);
        PmCtl ic;
        ic.kind = PmCtl::CHECK;
        ic.id = 3;
        ic.text = U"~Ignore case";
        ic.checked = !e.find.matchCase;
        ic.r = {100, 72, 150, 20};
        d->add(ic);
        PmCtl rv = ic;
        rv.id = 4;
        rv.text = U"Re~verse search";
        rv.checked = e.find.backward;
        rv.r = {260, 72, 160, 20};
        d->add(rv);
        PmCtl ww = ic;
        ww.id = 5;
        ww.text = U"~Word";
        ww.checked = e.find.wholeWord;
        ww.r = {100, 96, 150, 20};
        d->add(ww);
        const char32_t* labels[] = {U"~Find", U"~Change", U"Change, then f~ind", U"Change ~all", U"Cancel"};
        int xs[] = {12, 92, 172, 312, 12};
        int wsz[] = {72, 72, 132, 104, 72};
        for (int i = 0; i < 5; ++i) {
            PmCtl b;
            b.kind = PmCtl::BUTTON;
            b.id = 10 + i;
            b.text = labels[i];
            b.isDefault = i == 0;
            b.isCancel = i == 4;
            b.r = {xs[i], i == 4 ? 162 : 128, wsz[i], 28};
            d->add(b);
        }
        d->onCommand = [this](PmDialog& dd, int id) {
            Editor& ee = A.ed();
            ee.find.text = dd.byId(1)->text;
            ee.find.repl = dd.byId(2)->text;
            ee.find.matchCase = !dd.byId(3)->checked;
            ee.find.backward = dd.byId(4)->checked;
            ee.find.wholeWord = dd.byId(5)->checked;
            dd.done = true;
            if (id == 14 || ee.find.text.empty()) return;
            if (id == 10) findNext();
            else if (id == 11 || id == 12) {
                changeNext();
                if (id == 12) findNext();
            } else if (id == 13) {
                ee.docHome(false);
                int n = ee.replaceAll();
                ee.selOn = false;
                say(itou(n) + U" changes.");
            }
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    bool findNext() {
        Editor& e = A.ed();
        if (e.find.text.empty()) {
            searchDialog();
            return false;
        }
        bool ok = e.findNext();
        if (ok) {
            // the found text becomes a character mark
            Pos a, b;
            e.selRange(a, b);
            e.selOn = false;
            mark = Mark{};
            mark.type = 1;
            mark.exclusive = true;
            mark.doc = e.doc.get();
            mark.a = a;
            mark.b = b;
            e.moveTo(a, false);
            say(U"");
        } else {
            say(U"String not found: \"" + e.find.text + U"\"");
            A.beep();
        }
        return ok;
    }
    void changeNext() {
        Editor& e = A.ed();
        // the mark from the last find is replaced; otherwise find first
        if (!(markValid() && mark.type == 1 && mark.doc == e.doc.get() && mark.exclusive)) {
            if (!findNext()) return;
        }
        Pos a = mark.a < mark.b ? mark.a : mark.b, b = mark.a < mark.b ? mark.b : mark.a;
        selectRange(e, a, b);
        e.deleteSel();
        e.selOn = false;
        e.insertText(e.find.repl);
        unmark();
    }

    // ---------------------------------------------------------------- the command dialog
    void commandDialog() {
        inputDialog(U"Command", U"Enter an EPM command (HELP lists them):", U"", [this](const std::u32string& v) {
            std::u32string c = trimU(v);
            if (c.empty()) return;
            history.erase(std::remove(history.begin(), history.end(), c), history.end());
            history.push_back(c);
            if (history.size() > 30) history.erase(history.begin());
            runCommand(c);
        }, &history);
    }
    void runCommand(const std::u32string& line) {
        Editor& e = A.ed();
        std::u32string verb, arg;
        size_t sp = line.find(U' ');
        // /string/ and similar have no space after the verb
        if (line[0] == U'/' || line[0] == U'\\') {
            verb = U"L";
            arg = line;
        } else {
            verb = upperU(sp == std::u32string::npos ? line : line.substr(0, sp));
            arg = sp == std::u32string::npos ? U"" : trimU(line.substr(sp + 1));
        }
        bool allDigits = !verb.empty() && std::all_of(verb.begin(), verb.end(), [](char32_t c) { return c >= U'0' && c <= U'9'; });
        if (allDigits) {
            int n = std::atoi(toUtf8(verb).c_str());
            e.moveTo(clampPos(*e.doc, {n - 1, 0}), false);
            return;
        }
        auto delimited = [](const std::u32string& a, std::vector<std::u32string>& parts, std::u32string& opts) {
            parts.clear();
            opts.clear();
            if (a.empty()) return false;
            char32_t d = a[0];
            size_t i = 1;
            std::u32string cur;
            for (; i < a.size(); ++i) {
                if (a[i] == d) {
                    parts.push_back(cur);
                    cur.clear();
                    continue;
                }
                cur += a[i];
            }
            if (!cur.empty()) {
                if (parts.empty()) parts.push_back(cur);
                else opts = upperU(trimU(cur));
            }
            return !parts.empty();
        };
        std::vector<std::u32string> parts;
        std::u32string opts;
        if (verb == U"TOP") e.docHome(false);
        else if (verb == U"BOT" || verb == U"BOTTOM") e.docEnd(false);
        else if (verb == U"L" || verb == U"LOCATE") {
            if (!delimited(arg, parts, opts)) return;
            e.find.text = parts[0];
            e.find.matchCase = opts.find(U'E') != std::u32string::npos;
            e.find.backward = opts.find(U'-') != std::u32string::npos;
            findNext();
        } else if (verb == U"C" || verb == U"CHANGE") {
            if (!delimited(arg, parts, opts) || parts.size() < 2) {
                say(U"Use C /old/new/ (add * to change all).");
                return;
            }
            e.find.text = parts[0];
            e.find.repl = parts[1];
            e.find.matchCase = opts.find(U'E') != std::u32string::npos;
            e.find.backward = false;
            if (opts.find(U'*') != std::u32string::npos) {
                Pos keep = e.cur;
                e.docHome(false);
                int n = e.replaceAll();
                e.selOn = false;
                e.moveTo(clampPos(*e.doc, keep), false);
                say(itou(n) + U" occurrences changed.");
            } else
                changeNext();
        } else if (verb == U"E" || verb == U"EDIT" || verb == U"OPEN") {
            if (arg.empty()) newRingFile(U".Untitled", U""), special.erase(A.ed().doc.get());
            else {
                std::wstring err, p = toW(arg);
                if (p.size() > 1 && p.front() == L'"' && p.back() == L'"') p = p.substr(1, p.size() - 2);
                if (!A.open(p, 0, err)) {
                    // a new file of that name
                    Editor* ne = A.newDoc();
                    ne->doc->path = A.fullPath(p);
                    say(U"New file.");
                }
            }
            follow = true;
        } else if (verb == U"SAVE" || verb == U"S") {
            if (!arg.empty()) saveTo(A.fullPath(toW(arg)));
            else command(C_SAVE);
        } else if (verb == U"FILE" || verb == U"F") {
            if (!arg.empty()) {
                if (saveTo(A.fullPath(toW(arg)))) quitFile();
            } else
                command(C_FILE);
        } else if (verb == U"QUIT" || verb == U"Q") command(C_QUIT);
        else if (verb == U"NAME") {
            if (arg.empty()) command(C_RENAME);
            else {
                e.doc->path = A.fullPath(toW(arg));
                e.doc->dirty = true;
                special.erase(e.doc.get());
            }
        } else if (verb == U"SORT") sortLines(upperU(arg).find(U'R') != std::u32string::npos);
        else if (verb == U"UPPERCASE") caseMark(true);
        else if (verb == U"LOWERCASE") caseMark(false);
        else if (verb == U"MARGINS" || verb == U"MA") {
            int l = 0, r = 0;
            if (std::sscanf(toUtf8(arg).c_str(), "%d %d", &l, &r) == 2 && l >= 1 && r > l) {
                marginL = l;
                marginR = r;
                say(U"Margins " + itou(l) + U" " + itou(r) + U".");
            } else
                say(U"Margins are " + itou(marginL) + U" " + itou(marginR) + U".");
        } else if (verb == U"TABS") {
            int t = std::atoi(toUtf8(arg).c_str());
            if (t >= 1 && t <= 32) tabs = t;
            say(U"Tabs every " + itou(tabs) + U".");
        } else if (verb == U"DIR") dirList(toW(arg));
        else if (verb == U"OS2" || verb == U"DOS" || verb == U"SHELL" || verb == U"CMD") {
            if (arg.empty()) A.runCommand(L"");
            else shellCommand(arg);
        } else if (verb == U"ADD") addMark();
        else if (verb == U"PRINT") command(C_PRINT);
        else if (verb == U"VER") say(U"EPM 6.03b for RetroWrite.");
        else if (verb == U"HELP") command(C_COMMANDSHELP);
        else if (verb == U"MARK") markAt(1);
        else if (verb == U"UNMARK") unmark();
        else if (verb == U"NEXTFILE" || verb == U"N") ringStep(1);
        else if (verb == U"PREVFILE") ringStep(-1);
        else {
            say(U"Unknown command: " + verb);
            A.beep();
        }
    }
    void sortLines(bool reverse) {
        Editor& e = A.ed();
        int p0 = 0, p1 = (int)e.doc->paras.size() - 1;
        int c0 = 0, c1 = 1 << 20;
        if (markValid() && mark.doc == e.doc.get()) {
            Pos a, b;
            int mc0, mc1;
            markBounds(e, a, b, p0, p1, mc0, mc1);
            if (mark.type == 3) c0 = mc0, c1 = mc1;   // a block mark: the sort key is its columns
        }
        std::vector<std::u32string> lines;
        for (int p = p0; p <= p1; ++p) lines.push_back(paraText(*e.doc, p));
        auto key = [&](const std::u32string& s) {
            std::u32string k = (int)s.size() > c0 ? s.substr(c0, std::max(0, std::min((int)s.size(), c1 + 1) - c0)) : U"";
            return upperU(k);
        };
        std::stable_sort(lines.begin(), lines.end(), [&](const std::u32string& a, const std::u32string& b) {
            return reverse ? key(b) < key(a) : key(a) < key(b);
        });
        std::u32string out;
        for (size_t i = 0; i < lines.size(); ++i) out += lines[i] + (i + 1 < lines.size() ? U"\n" : U"");
        Pos keep = e.cur;
        selectRange(e, {p0, 0}, {p1, (int)e.doc->paras[p1].t.size()});
        e.deleteSel();
        e.selOn = false;
        e.insertText(out);
        e.moveTo(clampPos(*e.doc, keep), false);
        say(itou(p1 - p0 + 1) + U" lines sorted.");
    }
    void addMark() {
        if (!markValid()) {
            say(U"Mark the numbers to add first.");
            return;
        }
        std::u32string t = markText();
        double sum = 0;
        int n = 0;
        std::string s = toUtf8(t);
        for (size_t i = 0; i < s.size();) {
            if (std::isdigit((unsigned char)s[i]) || ((s[i] == '-' || s[i] == '.') && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1]))) {
                char* end = nullptr;
                std::string num;
                size_t j = i;
                while (j < s.size() && (std::isdigit((unsigned char)s[j]) || s[j] == '.' || s[j] == ',' || (j == i && s[j] == '-'))) {
                    if (s[j] != ',') num += s[j];
                    ++j;
                }
                sum += std::strtod(num.c_str(), &end);
                ++n;
                i = j;
            } else
                ++i;
        }
        char b[64];
        std::snprintf(b, sizeof b, "%.10g", sum);
        say(U"Sum of " + itou(n) + U" numbers: " + fromUtf8(b));
    }

    // ---------------------------------------------------------------- preferences
    void prefsDialog() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"Preferences";
        d->w = 320;
        d->h = 250;
        auto st = [&](int y, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {12, y, 120, 16};
            d->add(c);
        };
        auto en = [&](int id, int y, const std::u32string& v) {
            PmCtl c;
            c.kind = PmCtl::ENTRY;
            c.id = id;
            c.r = {140, y - 4, 160, 22};
            c.text = v;
            c.cur = (int)v.size();
            d->add(c);
        };
        st(14, U"~Tabs:");
        en(1, 14, itou(tabs));
        st(44, U"~Margins:");
        en(2, 44, itou(marginL) + U" " + itou(marginR));
        st(74, U"Font ~size:");
        PmCtl ls;
        ls.kind = PmCtl::LIST;
        ls.id = 3;
        ls.r = {140, 70, 160, 90};
        static const int sizes[] = {8, 9, 10, 12, 14, 16, 18};
        for (int i = 0; i < 7; ++i) {
            ls.items.push_back(itou(sizes[i]) + U" point");
            if (sizes[i] == fontPts) ls.sel = i;
        }
        d->add(ls);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"OK";
        ok.isDefault = true;
        ok.r = {12, 210, 80, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {102, 210, 80, 28};
        d->add(ca);
        d->onCommand = [this](PmDialog& dd, int id) {
            if (id == 3) return;
            dd.done = true;
            if (id != 10) return;
            int t = std::atoi(toUtf8(dd.byId(1)->text).c_str());
            if (t >= 1 && t <= 32) tabs = t;
            int l = 0, r = 0;
            if (std::sscanf(toUtf8(dd.byId(2)->text).c_str(), "%d %d", &l, &r) == 2 && l >= 1 && r > l) marginL = l, marginR = r;
            fontPts = sizes[std::clamp(dd.byId(3)->sel, 0, 6)];
            saveOptions();
        };
        d->focusFirst();
        dlg = std::move(d);
    }
    void saveOptions() {
        A.setOpt("epm.font", fontPts);
        A.setOpt("epm.tabs", tabs);
        A.setOpt("epm.marginl", marginL);
        A.setOpt("epm.marginr", marginR);
        A.setOpt("epm.status", showStatus);
        A.setOpt("epm.msgline", showMsg);
        A.setOpt("epm.scroll", showScroll);
        A.setOpt("epm.rotate", showRotate);
    }
    void listRing() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"List ring";
        d->w = 440;
        d->h = 240;
        PmCtl ls;
        ls.kind = PmCtl::LIST;
        ls.id = 1;
        ls.r = {12, 12, 416, 170};
        for (auto& e : A.eds) ls.items.push_back(fileTitle(*e) + (e->doc->dirty && !special.count(e->doc.get()) ? U"  (modified)" : U""));
        ls.sel = A.curEd;
        d->add(ls);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"~Switch to";
        ok.isDefault = true;
        ok.r = {12, 198, 100, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {122, 198, 80, 28};
        d->add(ca);
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id == 11) return;
            A.selectDoc(dd.byId(1)->sel);
            follow = true;
        };
        d->focusFirst();
        dlg = std::move(d);
    }

    // ---------------------------------------------------------------- menu commands
    void command(int id) {
        Editor& e = A.ed();
        mb.close();
        std::wstring err;
        switch (id) {
            case C_NEW:
            case C_OPENUNT: A.newDoc(); follow = true; break;
            case C_OPEN:
                fileDialog(false, [this](const std::wstring& p) {
                    std::wstring er;
                    dlg.reset();
                    if (!A.open(p, 0, er)) message(U"Open", U"The file could not be opened.\n" + fromW(er));
                    follow = true;
                });
                break;
            case C_IMPORT:
                fileDialog(false, [this](const std::wstring& p) {
                    std::wstring er;
                    dlg.reset();
                    if (!A.insertFile(A.ed(), p, er)) message(U"Import", U"The file could not be read.\n" + fromW(er));
                });
                break;
            case C_RENAME:
                inputDialog(U"Rename", U"New name for this file:", e.doc->path.empty() ? U"" : fromW(e.doc->path), [this](const std::u32string& v) {
                    if (v.empty()) return;
                    A.ed().doc->path = A.fullPath(toW(v));
                    A.ed().doc->dirty = true;
                    special.erase(A.ed().doc.get());
                });
                break;
            case C_SAVE:
                if (e.doc->path.empty()) saveAsDialog();
                else saveTo(e.doc->path);
                break;
            case C_SAVEAS: saveAsDialog(); break;
            case C_FILE:
                if (e.doc->path.empty()) saveAsDialog([this] { quitFile(); });
                else if (saveTo(e.doc->path)) quitFile();
                break;
            case C_QUIT: quitFile(); break;
            case C_PRINT:
                if (!A.print(e, 0, 0, true, err) && !err.empty()) message(U"Print", fromW(err));
                break;
            case C_UNDO: e.undo(); break;
            case C_REDO: e.redo(); break;
            case C_COPY:
            case C_CUT: {
                if (!markValid()) {
                    say(U"No marked area.");
                    return;
                }
                Editor* me = markEditor();
                Pos a, b;
                int p0, p1, c0, c1;
                markBounds(*me, a, b, p0, p1, c0, c1);
                Pos keep = me->cur;
                if (mark.type == 3) {
                    me->colSel = true;
                    me->anchor = {p0, me->offsetForCol(p0, c0)};
                    me->cur = {p1, me->offsetForCol(p1, c1 + 1)};
                    me->goalCol = c1 + 1;
                    me->selOn = true;
                } else if (mark.type == 2) {
                    int n = (int)me->doc->paras.size();
                    selectRange(*me, {p0, 0}, p1 + 1 < n ? Pos{p1 + 1, 0} : Pos{p1, (int)me->doc->paras[p1].t.size()});
                } else
                    selectRange(*me, a, b);
                if (id == C_COPY) A.copy(*me);
                else {
                    A.cut(*me);
                    unmark();
                }
                me->selOn = false;
                me->colSel = false;
                me->goalCol = -1;
                if (id == C_COPY) me->moveTo(clampPos(*me->doc, keep), false);
                say(id == C_COPY ? U"Copied to the clipboard." : U"Cut to the clipboard.");
                break;
            }
            case C_PASTE: e.selOn = false; A.paste(e); break;
            case C_PASTELINES: {
                std::u32string t = A.clipboardText();
                Pos na, nb;
                insertMarkText(e, 2, t, na, nb);
                break;
            }
            case C_PASTEBLOCK: {
                std::u32string t = A.clipboardText();
                std::u32string clean;
                for (char32_t ch : t)
                    if (ch != U'\r') clean += ch;
                Pos na, nb;
                insertMarkText(e, 3, clean, na, nb);
                break;
            }
            case C_COPYMARK: copyMark(false); break;
            case C_MOVEMARK: copyMark(true); break;
            case C_OVERLAY: overlayMark(); break;
            case C_DELMARK: deleteMark(); break;
            case C_UNMARK: unmark(); break;
            case C_FILLMARK: fillDialog(); break;
            case C_UPPER: caseMark(true); break;
            case C_LOWER: caseMark(false); break;
            case C_REFLOW: reflow(); break;
            case C_SELALL:
                mark = Mark{};
                mark.type = 2;
                mark.doc = e.doc.get();
                mark.a = {0, 0};
                mark.b = {(int)e.doc->paras.size() - 1, 0};
                break;
            case C_SEARCH: searchDialog(); break;
            case C_FINDNEXT: findNext(); break;
            case C_CHANGENEXT: changeNext(); break;
            case C_GOTOLINE:
                inputDialog(U"Go to line", U"Line number:", U"", [this](const std::u32string& v) {
                    int n = std::atoi(toUtf8(v).c_str());
                    if (n > 0) A.ed().moveTo(clampPos(*A.ed().doc, {n - 1, 0}), false);
                });
                break;
            case C_PREFS: prefsDialog(); break;
            case C_STATUS: showStatus = !showStatus; break;
            case C_MSGLINE: showMsg = !showMsg; break;
            case C_SCROLL: showScroll = !showScroll; break;
            case C_ROTATE: showRotate = !showRotate; break;
            case C_SAVEOPTS: saveOptions(); say(U"Options saved."); break;
            case C_LOOK: A.openLookPicker(); break;
            case C_SETTINGS: A.openSettings(); break;
            case C_COMMAND: commandDialog(); break;
            case C_SHELLCMD:
                inputDialog(U"OS/2 command", U"Command (its output goes into a new file of the ring):", U"", [this](const std::u32string& v) {
                    if (!trimU(v).empty()) shellCommand(trimU(v));
                });
                break;
            case C_DIR:
                inputDialog(U"Directory list", U"Directory or file specification:", fromW(A.cwd()), [this](const std::u32string& v) { dirList(toW(trimU(v))); });
                break;
            case C_NEXTFILE: ringStep(1); break;
            case C_PREVFILE: ringStep(-1); break;
            case C_LISTRING: listRing(); break;
            case C_HELPINDEX:
            case C_KEYSHELP:
                message(U"EPM - Keys help",
                        U"Alt+Z  character mark     Alt+L  line mark      Alt+B  block mark\n"
                        U"Alt+C  copy mark          Alt+M  move mark      Alt+O  overlay block\n"
                        U"Alt+D  delete mark        Alt+U  unmark         Alt+F  fill mark\n"
                        U"Alt+W  mark word          Alt+J  join lines     Alt+S  split line\n"
                        U"Alt+P  reflow paragraph   Alt+Y / Alt+E  to start / end of mark\n"
                        U"Alt+1  edit the file named on the line (in a DIR listing)\n"
                        U"Shift+arrows  mark        Ctrl+Ins / Shift+Del / Shift+Ins  clipboard\n"
                        U"Ctrl+F1 / Ctrl+F2  upper / lower case    Ctrl+F7 / Ctrl+F8  shift mark\n"
                        U"Ctrl+Backspace  delete line   Ctrl+E  erase to end   Ctrl+K  duplicate line\n"
                        U"Ctrl+S  search   Ctrl+F  find next   Ctrl+C  change next   Ctrl+U  undo\n"
                        U"F2 save  F3 quit  F4 file  F5 new  F7 rename  F8 edit  F11/F12 ring\n"
                        U"Ctrl+I or Esc  command dialog   F10 or Alt+letter  menus");
                break;
            case C_COMMANDSHELP:
                message(U"EPM - Commands",
                        U"number           go to that line        TOP / BOT     first / last line\n"
                        U"/text/  L /text/ [E -]  locate (E: exact case, -: backward)\n"
                        U"C /old/new/ [*]  change next (* all)    E file        edit into the ring\n"
                        U"SAVE [file]  FILE [file]  QUIT  NAME file    PRINT\n"
                        U"SORT [R]  sort the marked lines (a block mark: by its columns)\n"
                        U"UPPERCASE  LOWERCASE  the mark          ADD  sum the marked numbers\n"
                        U"MARGINS l r  for Alt+P reflow           TABS n\n"
                        U"DIR [spec]  a directory listing (Alt+1 edits the file on a line)\n"
                        U"OS2 command  its output in a new file   VER   HELP");
                break;
            case C_ABOUT:
                message(U"Product information",
                        U"EPM look for RetroWrite\nModelled on the OS/2 Enhanced Editor (EPM 6).\nRetroWrite 1.22");
                break;
            default: break;
        }
    }
};

}  // namespace

Theme* makeEPMTheme(App& a) { return new EPM(a); }
