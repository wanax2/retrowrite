// brief.cpp - BRIEF 3.1 look (UnderWare / Solution Systems, 1985-91)
//
// A programmer's editor: tiled windows with double-line borders and the buffer name in the
// top border, a status line at the bottom (messages on the left, "Line: n  Col: n" and the
// time on the right), one-line prompts ("File: ", "Search for: ", "Translate: " ...), the
// BRIEF keyboard (Alt-letter commands, the grey keypad scrap keys, Home-Home-Home), marked
// blocks (Alt-M / Alt-L / Alt-A / Alt-C column marks), bookmarks, keystroke macros (F7 / F8),
// the F1-F4 window commands (every window has its own cursor, even on the same buffer),
// regular expressions (Ctrl-F6), brace matching (Ctrl-]) and, as in BRIEF for Windows,
// optional syntax colouring and line numbers (F10 colour / display_line_numbers).
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ctime>
#include "look.h"

#ifndef VK_ADD
#define VK_ADD 0x6B
#endif
#ifndef VK_SUBTRACT
#define VK_SUBTRACT 0x6D
#endif
#ifndef VK_MULTIPLY
#define VK_MULTIPLY 0x6A
#endif
#ifndef VK_OEM_MINUS
#define VK_OEM_MINUS 0xBD
#endif
#ifndef VK_OEM_6
#define VK_OEM_6 0xDD
#endif

namespace {
using namespace look;

// ------------------------------------------------------------------ colours (BRIEF colour defaults)
const uint8_t bText = AT(LIGHTGRAY, BLUE);
const uint8_t bFrame = AT(LIGHTGRAY, BLUE);
const uint8_t bFrameCur = AT(WHITE, BLUE);
const uint8_t bTitle = AT(LIGHTGRAY, BLUE);
const uint8_t bTitleCur = AT(YELLOW, BLUE);
const uint8_t bMark = AT(BLACK, CYAN);
const uint8_t bStatus = AT(LIGHTCYAN, BLUE);
const uint8_t bMsg = AT(WHITE, BLUE);
const uint8_t bErr = AT(LIGHTRED, BLUE);
const uint8_t bPrompt = AT(WHITE, BLUE);
const uint8_t bPopText = AT(BLACK, CYAN);
const uint8_t bPopFrame = AT(WHITE, CYAN);
const uint8_t bPopBar = AT(WHITE, BLACK);
const uint8_t bPopTitle = AT(YELLOW, CYAN);
const uint8_t bGutter = AT(CYAN, BLUE);
const uint8_t bBrace = AT(WHITE, MAGENTA);

enum MarkType { MK_NONE = 0, MK_INCL, MK_COL, MK_LINE, MK_EXCL };
enum Modal { MD_NONE = 0, MD_BUFLIST, MD_HELP, MD_ERRORS };
enum WinOp { WO_NONE = 0, WO_CREATE, WO_DELETE, WO_CHANGE, WO_RESIZE, WO_RESIZING };

struct Win {
    Editor* ed = nullptr;                  // the buffer's own editor, or a view (A.newView) when
                                           // another window already shows that buffer
    int x0 = 0, y0 = 0, x1 = 79, y1 = 23;  // frame (inclusive), shared with neighbours
};

const char* const kHelp[] = {
    "BRIEF KEYBOARD                      (+ marks RetroWrite extras)",
    "",
    "FILES AND BUFFERS",
    "  Alt-E      Edit file (Up/Down: recent files; empty: new buffer)",
    "  Alt-W      Write buffer (or the marked block)",
    "  Alt-O      Change output file name    Alt-R    Read file in",
    "  Alt-N      Next buffer                Alt-Minus  Previous buffer",
    "  Alt-B      Buffer list                Ctrl-Minus Delete buffer",
    "  Alt-F      Display file name          Alt-P    Print block/buffer",
    "  Alt-X      Exit                       Ctrl-X   Write all and exit",
    "  Alt-Z      Command prompt (suspend)",
    "",
    "CURSOR MOVEMENT",
    "  Home       Start of line; twice: top of window; 3 times: buffer",
    "  End        End of line; twice: end of window; 3 times: buffer",
    "  Ctrl-Home  Top of window              Ctrl-End   End of window",
    "  Ctrl-PgUp  Beginning of buffer        Ctrl-PgDn  End of buffer",
    "  Ctrl-Left  Word left                  Ctrl-Right Word right",
    "  Alt-G      Go to line                 Alt-J    Jump to bookmark",
    "  Alt-1..0   Drop bookmark 1-10",
    "  Ctrl-D     Scroll down                Ctrl-E   Scroll up",
    "  Ctrl-T/C/B Line to top/center/bottom of window",
    "",
    "EDITING",
    "  Alt-I      Insert/overstrike mode     Alt-Q    Quote next key",
    "  Alt-D      Delete line                Alt-K    Delete to end of line",
    "  Ctrl-Bksp  Delete previous word       Alt-Bksp Delete next word",
    "  Del        Delete character or the marked block",
    "  Tab        Tab; indents a marked block      Shift-Tab  Outdent",
    "  Alt-U      Undo (also keypad *)       Ctrl-U   Redo",
    "  Ctrl-Enter Open a new line below",
    "",
    "BLOCKS AND SCRAP",
    "  Alt-M      Mark                       Alt-A    Non-inclusive mark",
    "  Alt-L      Line mark                  Alt-C    Column mark",
    "  Keypad +   Copy to scrap (no block: the current line)",
    "  Keypad -   Cut to scrap  (no block: the current line)",
    "  Ins        Paste scrap                + Shift-arrows mark",
    "  Del        Delete the block    Tab/Shift-Tab  Indent/outdent it",
    "  Alt-W      Write the block to a file  (column blocks too)",
    "  The scrap is the Windows clipboard.",
    "",
    "SEARCH AND TRANSLATE",
    "  F5, Alt-S  Search forward             Alt-F5   Search backward",
    "  Shift-F5   Search again               Ctrl-F5  Case sensitivity",
    "  F6, Alt-T  Translate forward          Alt-F6   Translate back",
    "  Shift-F6   Translate again            Ctrl-F6  Regular expressions",
    "  Regular expressions: . * + ? [a-z] ^ $ \\b (...) and $1 in the",
    "  replacement (RetroWrite uses ECMAScript syntax).",
    "  Ctrl-]     Match brace: jump to the partner of ( ) [ ] { } < >",
    "",
    "WINDOWS",
    "  F1         Change window (then an arrow key)",
    "  F2         Resize: arrow picks the edge, arrows move it, Enter",
    "  (Windows on the same buffer keep their own cursor and position.)",
    "  F3         Create window: arrow picks the side to split",
    "  F4         Delete window: arrow picks the edge to remove",
    "  Alt-F2     Zoom window",
    "",
    "MACROS AND COMMANDS",
    "  F7         Remember keystrokes (F7 again ends)  Shift-F7  Pause",
    "  F8         Play back the keystroke macro",
    "  Alt-F7     Load keystroke macro (Up/Down: the saved macros)",
    "  Alt-F8     Save keystroke macro",
    "             Keystroke macros are kept on disk (BRIEF by default) and",
    "             survive a restart; Ctrl-Shift-P plays them in any look.",
    "  F10        Execute command: goto_line n, edit_file name,",
    "             write_buffer, exit, version, tabs n, +autoindent,",
    "             +spaces, +reload, +tail, +pdf name, +print,",
    "             colour (syntax colouring on/off), display_line_numbers,",
    "             regexp (regular expressions on/off)",
    "             + play name, macros, delete_macro name",
    "  Alt-H      Help                       Alt-V    Version",
    "",
    "COMPILING",
    "  Alt-F10    Compile buffer (writes it first; the commands are set",
    "             with Ctrl-Shift-B or in RetroWrite.ini [Run])",
    "  Ctrl-N     Next error: the cursor goes to it, the message line",
    "             shows \"Error 1 of 3: ...\"",
    "  Ctrl-P     Pop up the error window (Enter goes to the error)",
    "  F10        compile, + run, + build (or make: compile and run),",
    "             next_error, + prev_error, + errors, + output, + stop",
    "",
    "DOCUMENT EXTRAS (F10 commands)",
    "  + track_changes   revision marking on/off   + next_change / prev_change",
    "  + accept / reject the change at the cursor  (accept_all / reject_all)",
    "  + comment         add or edit the comment at the cursor",
    "  + revisions       compare / revisions window  + outline",
    "  + page_setup      headers, footers, page numbers",
    "  + merge           mail merge          + word_count",
    "  + glossary [name] expand the word before the cursor, or insert name",
    "  + define_glossary name   the marked block becomes a glossary entry",
    "  + backup n        timed backup every n minutes (0 = off)",
    "  Ctrl-W     Backup (.BAK) files on/off  (also F10 bak)",
    "",
    "RETROWRITE EXTRAS",
    "  Shift-F9   + Reread the file from disk",
    "  Ctrl-F9    + Tail mode: follow the file as it grows",
    "  Ctrl-Shift-T  + Next look         Ctrl-Shift-L  + Look picker",
    "  Alt-Enter  + Full screen",
    "",
    "  Ctrl-Shift-O  + RetroWrite settings (syntax colours, line numbers,",
    "                bracket matching, regular expressions everywhere)",
    "",
    "Not in this BRIEF: the macro language (macro files, F9).",
};

class BriefTheme : public LookBase {
public:
    explicit BriefTheme(App& a) : LookBase(a) {
        tabs = std::clamp(A.opt("brief.tabs", 8), 1, 32);
        autoInd = A.opt("brief.indent", 1) != 0;
        spaces = A.opt("brief.spaces", 0) != 0;
        caseSens = A.opt("brief.case", 0) != 0;
        regex = A.opt("brief.regex", 0) != 0;
        msg = U("BRIEF version 3.1.  Press Alt-H for help.");
    }
    const wchar_t* name() const override { return L"Brief 3"; }

    bool requestClose() override {
        pr = Prompt{};
        modal = MD_NONE;
        winOp = WO_NONE;
        exitBrief();
        return false;
    }

    // ================================================================== drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        checkBuild();
        if (recording && !recPaused && !A.macroRecording()) recording = false;  // stopped elsewhere
        takeNotice();
        s.clear(bText);
        s.curOn = false;
        layoutWindows();
        Editor& ce = E();
        if (markEd && markEd != &ce) clearMark();
        syncMark();

        // windows
        border.assign((size_t)W * H, 0);
        if (zoomed) {
            Win z = wins[cw];
            z.x0 = 0;
            z.y0 = 0;
            z.x1 = W - 1;
            z.y1 = H - 2;
            drawWin(s, z, true);
            curRect = z;
        } else {
            for (int i = 0; i < (int)wins.size(); ++i)
                if (i != cw) drawWin(s, wins[i], false);
            drawWin(s, wins[cw], true);
            curRect = wins[cw];
        }
        joinBorders(s);
        // titles over the borders
        if (zoomed) drawTitle(s, curRect, true);
        else
            for (int i = 0; i < (int)wins.size(); ++i) drawTitle(s, wins[i], i == cw);

        if (modal == MD_BUFLIST) drawBufList(s);
        if (modal == MD_HELP) drawHelp(s);
        if (modal == MD_ERRORS) drawErrors(s);
        drawStatus(s);
    }

    // ================================================================== keys
    void onKey(const Key& k) override {
        if (modal != MD_NONE) {
            modalKey(k);
            return;
        }
        if (promptKey(k)) return;
        if (winOp != WO_NONE) {
            winOpKey(k);
            return;
        }
        if (quoteNext) {
            quoteNext = false;
            char32_t c = 0;
            if (k.vk == VK_TAB) c = U'\t';
            else if (k.vk == VK_ESCAPE) c = 0x1B;
            else if (k.vk == VK_RETURN) c = 0x0D;
            else if (k.vk == VK_BACK) c = 0x08;
            else if (k.ctrl && !k.alt && k.vk >= 'A' && k.vk <= 'Z') c = (char32_t)(k.vk - 'A' + 1);
            if (c) {
                E().typeChar(c);
                eatChar = true;
                return;
            }
            quoteNext = true;  // a printable key: onChar inserts it
            return;
        }
        eatChar = false;
        msg.clear();
        msgErr = false;
        int vk = k.vk;
        repeat = (vk == prevVk && !k.ctrl && !k.alt && !k.shift) ? repeat + 1 : 1;
        prevVk = (k.ctrl || k.alt || k.shift) ? 0 : vk;
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) return;
        if (k.alt && !k.ctrl) altKey(k);
        else if (k.ctrl && !k.alt) ctrlKey(k);
        else if (!k.ctrl && !k.alt) plainKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (modal != MD_NONE) {
            modalChar(c);
            return;
        }
        if (promptChar(c)) return;
        if (winOp != WO_NONE) return;
        quoteNext = false;
        if (c < 32) return;
        prevVk = 0;
        E().typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (modal != MD_NONE || pr.type != Prompt::NONE || winOp != WO_NONE) return;
        if (ev == ME_DOWN) {
            int hit = -1;
            if (zoomed) hit = cw;
            else
                for (int i = 0; i < (int)wins.size(); ++i)
                    if (x > wins[i].x0 && x < wins[i].x1 && y > wins[i].y0 && y < wins[i].y1) hit = i;
            if (hit < 0) return;
            if (hit != cw) switchWin(hit);
            const Win& w = zoomed ? curRect : wins[cw];
            if (x <= w.x0 || x >= w.x1 || y <= w.y0 || y >= w.y1) return;
            Editor& e = E();
            TextStyle st = textStyle(e);
            e.moveTo(posAt(e, w.x0 + 1, w.y0 + 1, x, y, &st), false);
            noScroll = true;
            dragging = true;
        } else if (ev == ME_MOVE && dragging) {
            const Win& w = curRect;
            Editor& e = E();
            int cx = std::clamp(x, w.x0 + 1, w.x1 - 1), cy = std::clamp(y, w.y0 + 1, w.y1 - 1);
            if (markType == MK_NONE) startMark(MK_EXCL);
            TextStyle st = textStyle(e);
            e.moveTo(posAt(e, w.x0 + 1, w.y0 + 1, cx, cy, &st), false);
        } else if (ev == ME_UP) {
            dragging = false;
        }
    }

    void onWheel(int lines) override {
        if (modal == MD_HELP) {
            helpTop = std::clamp(helpTop + lines, 0, helpMax());
            return;
        }
        if (modal != MD_NONE) return;
        scrollBy(lines);
    }

protected:
    bool busy() const override { return modal != MD_NONE || winOp != WO_NONE; }

private:
    // options
    int tabs = 8;
    bool autoInd = true, spaces = false, caseSens = false;
    bool regex = false;     // Ctrl-F6: regular expressions in search / translate
    // the look's own switch; until it is used, the RetroWrite setting decides
    bool colourOn() const { int o = A.opt("brief.syntax", -1); return o < 0 ? A.set.syntax : o != 0; }
    bool lineNumsOn() const { int o = A.opt("brief.lines", -1); return o < 0 ? A.set.lineNumbers : o != 0; }
    // state
    std::vector<Win> wins;
    int cw = 0;
    bool zoomed = false;
    int baseW = 0, baseH = 0;
    Win curRect;
    std::vector<uint8_t> border;
    std::vector<RowCell> cellBuf;
    Modal modal = MD_NONE;
    int listSel = 0, listTop = 0, helpTop = 0;
    WinOp winOp = WO_NONE;
    int resizeDir = 0, resizeNb = -1;
    MarkType markType = MK_NONE;
    Editor* markEd = nullptr;
    bool scrapLine = false;
    unsigned long scrapSeq = 0;
    // keystroke macro: recorded by the App (A.macroRecord) under curMac, so it is kept on disk;
    // Shift-F7 pauses by ending a segment, resuming records "<curMac> 2", "<curMac> 3" ...
    bool recording = false, recPaused = false;
    int recSeg = 1;
    std::u32string curMac = U"BRIEF";
    // compiling: watching a build started here
    bool buildWatch = false;
    int buildWhat = 0;
    int errSel = 0, errTop = 0;
    bool quoteNext = false;
    bool msgErr = false;
    int prevVk = 0, repeat = 0;
    bool dragging = false;
    std::u32string lastSearch, lastPat, lastRepl;
    bool lastBack = false, lastTransBack = false;

    // ================================================================== windows
    void layoutWindows() {
        int ah = H - 1;  // rows for windows (status line below)
        if (wins.empty()) {
            Win w;
            w.ed = &A.ed();
            w.x0 = 0;
            w.y0 = 0;
            w.x1 = W - 1;
            w.y1 = ah - 1;
            wins.push_back(w);
            cw = 0;
            baseW = W;
            baseH = ah;
        }
        if (W != baseW || ah != baseH) {
            auto sx = [&](int x) { return (int)((long long)x * (W - 1) * 2 / std::max(1, baseW - 1) + 1) / 2; };
            auto sy = [&](int y) { return (int)((long long)y * (ah - 1) * 2 / std::max(1, baseH - 1) + 1) / 2; };
            bool ok = true;
            std::vector<Win> nw = wins;
            for (Win& w : nw) {
                w.x0 = sx(w.x0);
                w.x1 = sx(w.x1);
                w.y0 = sy(w.y0);
                w.y1 = sy(w.y1);
                if (w.x1 - w.x0 < 3 || w.y1 - w.y0 < 2) ok = false;
            }
            if (ok) wins = nw;
            else {  // too small to keep the tiling: one window
                Win w = wins[cw];
                w.x0 = 0;
                w.y0 = 0;
                w.x1 = W - 1;
                w.y1 = ah - 1;
                wins.assign(1, w);
                cw = 0;
            }
            baseW = W;
            baseH = ah;
        }
        syncWins();
    }

    // ---- which editor each window shows.  The current window always shows the current
    // buffer (A.ed()); a window gets the buffer's own editor if no other window has it, else a
    // view of it (own cursor, scroll position and marks, same text).
    bool alive(const Editor* e) const {
        if (!e) return false;
        for (auto& p : A.eds)
            if (p.get() == e) return true;
        for (auto& p : A.views)
            if (p.get() == e) return true;
        return false;
    }
    bool isView(const Editor* e) const {
        for (auto& p : A.views)
            if (p.get() == e) return true;
        return false;
    }
    // the current window's editor (shadows LookBase::E, which is always the buffer's own)
    Editor& E() {
        if (wins.empty()) return A.ed();
        if (cw < 0 || cw >= (int)wins.size() || !alive(wins[cw].ed) || A.primaryOf(wins[cw].ed) != &A.ed()) syncWins();
        return *wins[cw].ed;
    }
    void syncWins() {
        if (wins.empty()) return;
        cw = std::clamp(cw, 0, (int)wins.size() - 1);
        for (Win& w : wins)
            if (!alive(w.ed)) w.ed = nullptr;
        Win& c = wins[cw];
        if (!c.ed || A.primaryOf(c.ed) != &A.ed()) showIn(cw, &A.ed());
        for (int i = 0; i < (int)wins.size(); ++i)
            if (!wins[i].ed) showIn(i, &A.ed());
    }
    // window i shows the buffer whose own editor is prim
    void showIn(int i, Editor* prim) {
        Editor* old = wins[i].ed;
        if (old && A.primaryOf(old) == prim) return;
        wins[i].ed = nullptr;
        releaseEd(old);
        bool used = false;
        for (int j = 0; j < (int)wins.size(); ++j)
            if (j != i && wins[j].ed == prim) used = true;
        wins[i].ed = used ? A.newView(*prim) : prim;
    }
    // a window let go of e: close it if it was a view no other window shows
    void releaseEd(Editor* e) {
        if (!e || !isView(e)) return;
        for (const Win& w : wins)
            if (w.ed == e) return;
        if (markEd == e) clearMark();
        A.closeView(e);
    }
    int windowsOn(const Editor& prim) const {
        int n = 0;
        for (const Win& w : wins)
            if (w.ed && w.ed->doc == prim.doc) ++n;
        return n;
    }

    TextStyle textStyle(const Editor& e) const {
        TextStyle st;
        st.text = st.bold = st.under = st.ital = st.boldUnder = bText;
        st.sel = bMark;
        st.realUnder = false;
        st.blockCursor = e.overwrite;
        st.syntax = colourOn();
        st.synStyle = 1;
        st.lineNumbers = lineNumsOn();
        st.gutter = bGutter;
        st.brackets = true;
        st.bracket = bBrace;
        st.border = bFrame;
        st.note = AT(YELLOW, BLUE);
        return st;
    }

    void drawWin(Screen& s, Win& w, bool current) {
        Editor& e = *w.ed;
        setLayout(e, false, 0, tabs, 0, false);
        e.autoIndent = autoInd;
        // frame cells (characters chosen later by joinBorders)
        for (int x = w.x0; x <= w.x1; ++x) {
            markBorder(x, w.y0);
            markBorder(x, w.y1);
        }
        for (int y = w.y0; y <= w.y1; ++y) {
            markBorder(w.x0, y);
            markBorder(w.x1, y);
        }
        TextStyle st = textStyle(e);
        int tx = w.x0 + 1, ty = w.y0 + 1, tw = w.x1 - w.x0 - 1, th = w.y1 - w.y0 - 1;
        if (tw < 1 || th < 1) return;
        std::function<void(int, int)> perRow;
        if (markType == MK_LINE && markEd == &e && e.blockValid()) {
            // a line mark covers the whole width of the window
            int p0 = e.bb.p, p1 = e.bk.p;
            if (e.bk.o == 0 && p1 > p0) --p1;
            perRow = [&s, &e, tx, ty, tw, p0, p1](int row, int li) {
                if (li < 0 || li >= (int)e.lay.lines.size()) return;
                int p = e.lay.lines[li].p;
                if (p < p0 || p > p1) return;
                for (int x = tx; x < tx + tw; ++x) s.attr(x, ty + row, bMark);
            };
        } else if (markType == MK_COL && markEd == &e) {
            // a column mark: the rectangle between the mark and the cursor, both columns included
            int p0, p1, c0, c1;
            colBounds(e, p0, p1, c0, c1);
            int gx = tx + gutterWidth(e, st);
            perRow = [this, &s, &e, gx, tx, ty, tw, p0, p1, c0, c1](int row, int li) {
                if (li < 0 || li >= (int)e.lay.lines.size()) return;
                int p = e.lay.lines[li].p;
                if (p < p0 || p > p1) return;
                e.lay.rowCells(*e.doc, li, cellBuf);
                for (int c = c0; c < c1 && c < (int)cellBuf.size(); ++c) {
                    const RowCell& rc = cellBuf[c];
                    if (rc.kind != RC_TEXT && rc.kind != RC_TAB) continue;
                    int x = gx + c - e.leftCol;
                    if (x >= gx && x < tx + tw) s.attr(x, ty + row, bMark);
                }
            };
        }
        if (current) {
            bool showCur = pr.type == Prompt::NONE && modal == MD_NONE && winOp == WO_NONE;
            drawText(s, e, tx, ty, tw, th, st, showCur, perRow);
            if (showCur) s.curBlock = e.overwrite;
        } else {
            bool ns = noScroll;
            noScroll = true;  // every window keeps its own scroll position
            drawText(s, e, tx, ty, tw, th, st, false, perRow);
            noScroll = ns;
        }
        // frame colour: the current window is brighter
        for (int x = w.x0; x <= w.x1; ++x) {
            s.put(x, w.y0, U' ', current ? bFrameCur : bFrame);
            s.put(x, w.y1, U' ', current ? bFrameCur : bFrame);
        }
        for (int y = w.y0; y <= w.y1; ++y) {
            s.put(w.x0, y, U' ', current ? bFrameCur : bFrame);
            s.put(w.x1, y, U' ', current ? bFrameCur : bFrame);
        }
    }
    void markBorder(int x, int y) {
        if (x >= 0 && y >= 0 && x < W && y < H) border[(size_t)y * W + x] = 1;
    }
    bool isBorder(int x, int y) const {
        return x >= 0 && y >= 0 && x < W && y < H && border[(size_t)y * W + x];
    }
    // pick the double-line box character for every frame cell from its neighbours
    void joinBorders(Screen& s) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                if (!isBorder(x, y)) continue;
                // windows share their edges and always keep a text cell between parallel
                // edges, so any frame neighbour is a line joining this one
                bool l = isBorder(x - 1, y), r = isBorder(x + 1, y);
                bool u = isBorder(x, y - 1), d = isBorder(x, y + 1);
                char32_t c;
                int m = (l ? 1 : 0) | (r ? 2 : 0) | (u ? 4 : 0) | (d ? 8 : 0);
                switch (m) {
                    case 3: c = 0x2550; break;   // ═
                    case 1: case 2: c = 0x2550; break;
                    case 12: case 4: case 8: c = 0x2551; break;  // ║
                    case 10: c = 0x2554; break;  // ╔
                    case 9: c = 0x2557; break;   // ╗
                    case 6: c = 0x255A; break;   // ╚
                    case 5: c = 0x255D; break;   // ╝
                    case 11: c = 0x2566; break;  // ╦
                    case 7: c = 0x2569; break;   // ╩
                    case 14: c = 0x2560; break;  // ╠
                    case 13: c = 0x2563; break;  // ╣
                    case 15: c = 0x256C; break;  // ╬
                    default: c = 0x2550; break;
                }
                if (Cell* p = s.at(x, y)) p->ch = c;
            }
    }
    void drawTitle(Screen& s, const Win& w, bool current) {
        Editor& e = *w.ed;
        std::u32string t = docName(e, true);
        int room = w.x1 - w.x0 - 3;
        if (room < 4) return;
        if ((int)t.size() > room - 2) t = docName(e, false);
        if ((int)t.size() > room - 2) t = t.substr(t.size() - (room - 2));
        t = U" " + t + U" ";
        int x = w.x0 + 1 + (w.x1 - w.x0 - 1 - (int)t.size()) / 2;
        s.text(x, w.y0, t, current ? bTitleCur : bTitle);
    }

    void switchWin(int i) {
        if (i < 0 || i >= (int)wins.size() || i == cw) return;
        cw = i;
        Editor* prim = A.primaryOf(wins[cw].ed);
        for (int j = 0; j < (int)A.eds.size(); ++j)
            if (A.eds[j].get() == prim) A.selectDoc(j);
        noScroll = true;  // the window's own cursor and scroll position are kept
    }

    int textRows() const { return std::max(1, curRect.y1 - curRect.y0 - 1); }

    void winOpKey(const Key& k) {
        int dir = k.vk == VK_UP ? 0 : k.vk == VK_DOWN ? 1 : k.vk == VK_LEFT ? 2 : k.vk == VK_RIGHT ? 3 : -1;
        if (k.vk == VK_ESCAPE) {
            winOp = WO_NONE;
            eatChar = true;
            msg.clear();
            return;
        }
        if (winOp == WO_RESIZING) {
            if (k.vk == VK_RETURN) {
                winOp = WO_NONE;
                eatChar = true;
                msg.clear();
                return;
            }
            if (dir < 0) return;
            moveEdge(dir);
            return;
        }
        if (dir < 0) {
            A.beep();
            return;
        }
        WinOp op = winOp;
        winOp = WO_NONE;
        msg.clear();
        if (zoomed) zoomed = false;
        Win& w = wins[cw];
        if (op == WO_CREATE) {
            bool horiz = dir < 2;
            int mid = horiz ? (w.y0 + w.y1) / 2 : (w.x0 + w.x1) / 2;
            if ((horiz && (mid - w.y0 < 3 || w.y1 - mid < 3)) || (!horiz && (mid - w.x0 < 12 || w.x1 - mid < 12))) {
                errorMsg("Window would be too small.");
                return;
            }
            Win nw = w;
            Editor& e = E();
            Editor* v = A.newView(e);  // same buffer, its own cursor
            v->leftCol = e.leftCol;
            nw.ed = v;
            if (dir == 0) { nw.y1 = mid; w.y0 = mid; }
            if (dir == 1) { nw.y0 = mid; w.y1 = mid; }
            if (dir == 2) { nw.x1 = mid; w.x0 = mid; }
            if (dir == 3) { nw.x0 = mid; w.x1 = mid; }
            wins.push_back(nw);
            cw = (int)wins.size() - 1;
            return;
        }
        int nb = neighbour(dir, true);
        if (op == WO_CHANGE) {
            int t = neighbour(dir, false);
            if (t < 0) errorMsg("No window in that direction.");
            else switchWin(t);
            return;
        }
        if (op == WO_DELETE) {
            if (nb < 0) {
                errorMsg("Can't delete that edge.");
                return;
            }
            Win o = wins[nb];
            Win& c = wins[cw];
            if (dir == 0) c.y0 = o.y0;
            if (dir == 1) c.y1 = o.y1;
            if (dir == 2) c.x0 = o.x0;
            if (dir == 3) c.x1 = o.x1;
            Win keep = c;
            Editor* gone = wins[nb].ed;
            wins.erase(wins.begin() + nb);
            releaseEd(gone);
            for (int i = 0; i < (int)wins.size(); ++i)
                if (wins[i].x0 == keep.x0 && wins[i].y0 == keep.y0 && wins[i].x1 == keep.x1 && wins[i].y1 == keep.y1) cw = i;
            say(U("Window deleted."));
            return;
        }
        if (op == WO_RESIZE) {
            if (nb < 0) {
                errorMsg("Can't move that edge.");
                return;
            }
            resizeDir = dir;
            resizeNb = nb;
            winOp = WO_RESIZING;
            say(U("Move to new edge position and press Enter."));
        }
    }
    // the window sharing the whole edge on side dir (exact = same span), or any window
    // touching the edge at the cursor's row/column
    int neighbour(int dir, bool exact) {
        const Win& c = wins[cw];
        int px = std::clamp(lastCurX, c.x0 + 1, c.x1 - 1), py = std::clamp(lastCurY, c.y0 + 1, c.y1 - 1);
        for (int i = 0; i < (int)wins.size(); ++i) {
            if (i == cw) continue;
            const Win& o = wins[i];
            if (exact) {
                if (dir == 0 && o.y1 == c.y0 && o.x0 == c.x0 && o.x1 == c.x1) return i;
                if (dir == 1 && o.y0 == c.y1 && o.x0 == c.x0 && o.x1 == c.x1) return i;
                if (dir == 2 && o.x1 == c.x0 && o.y0 == c.y0 && o.y1 == c.y1) return i;
                if (dir == 3 && o.x0 == c.x1 && o.y0 == c.y0 && o.y1 == c.y1) return i;
            } else {
                if (dir == 0 && o.y1 == c.y0 && px > o.x0 && px < o.x1) return i;
                if (dir == 1 && o.y0 == c.y1 && px > o.x0 && px < o.x1) return i;
                if (dir == 2 && o.x1 == c.x0 && py > o.y0 && py < o.y1) return i;
                if (dir == 3 && o.x0 == c.x1 && py > o.y0 && py < o.y1) return i;
            }
        }
        return -1;
    }
    void moveEdge(int arrow) {
        if (resizeNb < 0 || resizeNb >= (int)wins.size()) return;
        Win& c = wins[cw];
        Win& o = wins[resizeNb];
        bool vert = resizeDir >= 2;  // a vertical edge moves left/right
        if (vert != (arrow >= 2)) return;
        int d = (arrow == 0 || arrow == 2) ? -1 : 1;
        if (resizeDir == 0) { int ny = c.y0 + d; if (ny - o.y0 >= 2 && c.y1 - ny >= 2) { c.y0 = ny; o.y1 = ny; } }
        if (resizeDir == 1) { int ny = c.y1 + d; if (ny - c.y0 >= 2 && o.y1 - ny >= 2) { c.y1 = ny; o.y0 = ny; } }
        if (resizeDir == 2) { int nx = c.x0 + d; if (nx - o.x0 >= 4 && c.x1 - nx >= 4) { c.x0 = nx; o.x1 = nx; } }
        if (resizeDir == 3) { int nx = c.x1 + d; if (nx - c.x0 >= 4 && o.x1 - nx >= 4) { c.x1 = nx; o.x0 = nx; } }
    }

    // ================================================================== status line
    int lastCurX = 0, lastCurY = 0;
    void drawStatus(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', bStatus);
        if (s.curOn) {
            lastCurX = s.curX;
            lastCurY = s.curY;
        }
        Editor& e = E();
        SYSTEMTIME t;
        GetLocalTime(&t);
        int hr = t.wHour % 12;
        if (hr == 0) hr = 12;
        char tm[16];
        snprintf(tm, sizeof tm, "%2d:%02d %s", hr, t.wMinute, t.wHour < 12 ? "am" : "pm");
        char lc[48];
        snprintf(lc, sizeof lc, "Line: %-5d Col: %-4d ", e.cur.p + 1, e.curCol() + 1);
        std::u32string right = U(lc) + U(tm);
        std::u32string extra;
        if (recording) extra = recPaused ? U("Paused  ") : U("Remember  ");
        if (A.run.running) extra += buildWhat == App::RUN_RUN ? U("Running  ") : U("Compiling  ");
        if (e.tracking()) extra += U("Rev  ");
        extra += A.encLabel(e) + (e.doc->dirty ? U(" *") : U("  ")) + U("  ");
        bool prompting = pr.type != Prompt::NONE;
        int rx = W - (int)right.size() - 1;
        int ex = rx - (int)extra.size();
        if (!prompting && ex > W / 4 && (int)msg.size() < ex - 1) {
            s.text(ex, y, extra, bStatus);
        } else {
            ex = rx;
        }
        s.text(rx, y, right, bStatus);
        if (prompting) {
            drawPrompt(s, 0, y, bPrompt, bPrompt, std::max(10, rx - 1));
        } else {
            s.text(0, y, fitMsg(msg, std::max(0, ex - 1)), msgErr ? bErr : bMsg, std::max(0, ex - 1));
        }
    }

    // ================================================================== messages
    void errorMsg(const char* m) {
        msg = U(m);
        msgErr = true;
        A.beep();
    }
    void errorMsg(const std::u32string& m) {
        msg = m;
        msgErr = true;
        A.beep();
    }

    // ================================================================== marking
    void startMark(MarkType t) {
        Editor& e = E();
        clearMark();
        markType = t;
        markEd = &e;
        e.selOn = false;
        e.anchor = e.cur;
    }
    void clearMark() {
        if (markEd && alive(markEd)) {
            markEd->bbSet = markEd->bkSet = false;
            markEd->colSel = false;
        }
        markType = MK_NONE;
        markEd = nullptr;
    }
    void toggleMark(MarkType t) {
        if (markType != MK_NONE) {
            clearMark();
            return;
        }
        startMark(t);
    }
    // ---- column marks: the rectangle between the mark and the cursor, both corner columns
    // included (BRIEF style); c1 is exclusive
    void colBounds(Editor& e, int& p0, int& p1, int& c0, int& c1) {
        e.ensureLayout();
        Pos a = e.anchor, b = e.cur;
        int ca = e.lay.colOf(*e.doc, a), cb = e.lay.colOf(*e.doc, b);
        p0 = std::min(a.p, b.p);
        p1 = std::max(a.p, b.p);
        c0 = std::min(ca, cb);
        Pos r = ca >= cb ? a : b;
        c1 = r.o < (int)e.doc->paras[r.p].t.size() ? e.lay.colOf(*e.doc, Pos{r.p, r.o + 1}) : std::max(ca, cb) + 1;
        if (c1 <= c0) c1 = c0 + 1;
    }
    // run f with the column mark as the editor's column selection (what colText, colDelete,
    // A.copy and A.cut work on).  The corner on the right moves one character on so that its
    // column is part of the block.  f returns true if it changed the text (keep the cursor).
    bool withColumn(const std::function<bool(Editor&)>& f) {
        Editor& e = E();
        if (markType != MK_COL || markEd != &e) return false;
        e.ensureLayout();
        Pos keepA = e.anchor, keepC = e.cur;
        Pos a = e.anchor, b = e.cur;
        int ca = e.lay.colOf(*e.doc, a), cb = e.lay.colOf(*e.doc, b);
        Pos& r = ca >= cb ? a : b;
        if (r.o < (int)e.doc->paras[r.p].t.size()) ++r.o;
        e.anchor = a;
        e.cur = b;
        e.colSel = true;
        e.selOn = true;
        bool changed = f(e);
        e.colSel = false;
        e.selOn = false;
        if (!changed) {
            e.anchor = keepA;
            e.cur = keepC;
        }
        e.goalCol = -1;
        return true;
    }
    std::u32string columnText() {
        std::u32string t;
        withColumn([&t](Editor& e) {
            t = e.colText();
            return false;
        });
        return t;
    }
    // the marked range into e.bb / e.bk (what drawText and A.copy use)
    void syncMark() {
        Editor& e = E();
        if (markType == MK_NONE || markEd != &e) {
            if (markType == MK_NONE) e.bbSet = e.bkSet = false;
            return;
        }
        if (markType == MK_COL) {  // drawn by drawWin, worked on by withColumn
            e.bbSet = e.bkSet = false;
            return;
        }
        Pos a = e.anchor, b = e.cur;
        if (b < a) std::swap(a, b);
        int np = (int)e.doc->paras.size();
        if (markType == MK_LINE) {
            a.o = 0;
            b = b.p + 1 < np ? Pos{b.p + 1, 0} : e.doc->end();
        } else if (markType == MK_INCL) {
            int len = (int)e.doc->paras[b.p].t.size();
            if (b.o < len) ++b.o;
            else if (b.p + 1 < np) b = Pos{b.p + 1, 0};
        }
        e.bb = a;
        e.bk = b;
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
    }
    bool marked() {
        syncMark();
        if (markType == MK_COL) return markEd == &E();
        return markType != MK_NONE && E().blockValid();
    }
    // erase the marked block (line marks take their line break with them)
    void eraseBlock() {
        Editor& e = E();
        if (markType == MK_COL) {
            withColumn([](Editor& e) {
                e.colDelete();
                return true;
            });
            clearMark();
            return;
        }
        syncMark();
        Pos a = e.bb, b = e.bk;
        if (markType == MK_LINE && b == e.doc->end() && a.p > 0) a = Pos{a.p - 1, (int)e.doc->paras[a.p - 1].t.size()};
        e.beginEdit(0, a.p, b.p);
        e.doc->erase(a, b);
        e.cur = e.doc->clamp(markType == MK_LINE ? Pos{std::min(e.bb.p, (int)e.doc->paras.size() - 1), 0} : a);
        e.selOn = false;
        e.goalCol = -1;
        clearMark();
    }
    void scrap(bool cut) {
        Editor& e = E();
        if (marked() && markType == MK_COL) {
            withColumn([this, cut](Editor& e) {
                if (cut) A.cut(e);
                else A.copy(e);
                return cut;
            });
            scrapLine = false;
            scrapSeq = A.clipSeq;
            clearMark();
            say(cut ? U("Column block deleted to scrap.") : U("Column block copied to scrap."));
            return;
        }
        if (marked()) {
            bool line = markType == MK_LINE;
            A.copy(e);
            scrapLine = line;
            scrapSeq = A.clipSeq;
            if (cut) eraseBlock();
            else clearMark();
            say(cut ? U("Block deleted to scrap.") : U("Block copied to scrap."));
            return;
        }
        // nothing marked: the current line
        int np = (int)e.doc->paras.size();
        e.bb = Pos{e.cur.p, 0};
        e.bk = e.cur.p + 1 < np ? Pos{e.cur.p + 1, 0} : e.doc->end();
        e.bbSet = e.bkSet = true;
        e.selOn = false;
        if (!e.blockValid() && e.cur.p + 1 >= np) {
            // empty last line: scrap is one empty line
            e.bbSet = e.bkSet = false;
            say(U("No marked block."));
            return;
        }
        A.copy(e);
        scrapLine = true;
        scrapSeq = A.clipSeq;
        if (cut) e.delLine();
        e.bbSet = e.bkSet = false;
        say(cut ? U("Line deleted to scrap.") : U("Line copied to scrap."));
    }
    void pasteScrap() {
        Editor& e = E();
        clearMark();
        bool line = scrapLine && GetClipboardSequenceNumber() == scrapSeq;
        if (line) {
            Pos home{e.cur.p, 0};
            e.moveTo(home, false);
            A.paste(e);
            if (!A.clipFrag.empty() && !A.clipFrag.back().t.empty()) {
                bool ai = e.autoIndent;
                e.autoIndent = false;
                e.newline();
                e.autoIndent = ai;
            }
            e.moveTo(home, false);
        } else {
            A.paste(e);
        }
        say(U("Scrap inserted."));
    }
    // Tab / Shift-Tab on a marked block
    void shiftBlock(bool right) {
        Editor& e = E();
        if (markType == MK_COL) {  // a column block: the text from its left edge moves
            int p0, p1, c0, c1;
            colBounds(e, p0, p1, c0, c1);
            e.beginEdit(0, p0, p1);
            for (int p = p0; p <= p1; ++p) {
                e.ensureLayout();
                auto& t = e.doc->paras[p].t;
                int o = e.offsetForCol(p, c0);
                if (o >= (int)t.size()) continue;  // the line ends before the block
                if (right) {
                    std::u32string ins = spaces ? std::u32string(tabs, U' ') : U"\t";
                    e.doc->insert(Pos{p, o}, Document::fragFromText(ins), false);
                } else {
                    int n = 0;
                    if (t[o].c == U'\t') n = 1;
                    else
                        while (o + n < (int)t.size() && n < tabs && t[o + n].c == U' ') ++n;
                    if (n) e.doc->erase(Pos{p, o}, Pos{p, o + n});
                }
            }
            e.goalCol = -1;
            return;
        }
        syncMark();
        int p0 = e.bb.p, p1 = e.bk.p;
        if (e.bk.o == 0 && p1 > p0) --p1;
        e.beginEdit(0, p0, p1);
        for (int p = p0; p <= p1; ++p) {
            auto& t = e.doc->paras[p].t;
            if (right) {
                if (t.empty()) continue;
                std::u32string ins = spaces ? std::u32string(tabs, U' ') : U"\t";
                e.doc->insert(Pos{p, 0}, Document::fragFromText(ins), false);
            } else {
                int n = 0;
                if (!t.empty() && t[0].c == U'\t') n = 1;
                else
                    while (n < (int)t.size() && n < tabs && t[n].c == U' ') ++n;
                if (n) e.doc->erase(Pos{p, 0}, Pos{p, n});
            }
        }
        e.goalCol = -1;
    }

    // ================================================================== movement helpers
    void scrollBy(int n) {
        Editor& e = E();
        e.ensureLayout();
        int rows = textRows();
        e.top = std::clamp(e.top + n, 0, std::max(0, (int)e.lay.lines.size() - 1));
        int li = e.lay.lineOf(e.cur);
        if (li < e.top) e.moveTo(e.lay.posAt(*e.doc, e.top, e.curCol()), false, true);
        else if (li >= e.top + rows) e.moveTo(e.lay.posAt(*e.doc, e.top + rows - 1, e.curCol()), false, true);
        noScroll = true;
    }
    void lineTo(int where) {  // 0 top, 1 centre, 2 bottom of window
        Editor& e = E();
        e.ensureLayout();
        int li = e.lay.lineOf(e.cur), rows = textRows();
        e.top = std::max(0, where == 0 ? li : where == 1 ? li - rows / 2 : li - rows + 1);
        noScroll = true;
    }
    void windowEdge(bool bottom, bool lineEndToo) {
        Editor& e = E();
        e.ensureLayout();
        int rows = textRows();
        int n = (int)e.lay.lines.size();
        int li = bottom ? std::min(n - 1, e.top + rows - 1) : e.top;
        e.moveTo(e.lay.posAt(*e.doc, li, bottom && lineEndToo ? 1000000 : 0), false);
        if (bottom && lineEndToo) e.lineEnd(false);
        noScroll = true;
    }
    void gotoLine(int n) {
        Editor& e = E();
        n = std::clamp(n, 1, (int)e.doc->paras.size());
        e.moveTo(Pos{n - 1, 0}, false);
    }
    void dropBookmark(int i) {
        Editor& e = E();
        e.marks[i] = e.cur;
        e.markSet[i] = true;
        say(U("Bookmark dropped."));
    }
    void jumpBookmark(int i) {
        Editor& e = E();
        if (!e.markSet[i]) {
            errorMsg("That bookmark does not exist.");
            return;
        }
        e.moveTo(e.marks[i], false);
    }

    // ================================================================== search / translate
    void searchPrompt(bool back) {
        clearSearchSel();
        ask(back ? U("Search back for: ") : U("Search for: "), lastSearch, [this, back](const std::u32string& v) {
            if (v.empty()) return;
            lastSearch = v;
            lastBack = back;
            doSearch(back, false);
        });
    }
    void clearSearchSel() { E().selOn = false; }
    void doSearch(bool back, bool again) {
        Editor& e = E();
        if (lastSearch.empty()) {
            errorMsg("No previous search pattern.");
            return;
        }
        Pos keepAnchor = e.anchor, start = e.cur;
        e.selOn = false;
        e.find.text = lastSearch;
        e.find.matchCase = caseSens;
        e.find.wholeWord = false;
        e.find.backward = back;
        e.find.regex = regex;
        if (!back && again) {
            int len = (int)e.doc->paras[e.cur.p].t.size();
            if (e.cur.o < len) ++e.cur.o;
            else if (e.cur.p + 1 < (int)e.doc->paras.size()) e.cur = Pos{e.cur.p + 1, 0};
        }
        bool ok = e.findNext();
        if (ok) {
            Pos a, b;
            e.selRange(a, b);
            e.selOn = false;
            e.cur = a;
            e.goalCol = -1;
            say(U("Search completed."));
        } else {
            e.selOn = false;
            e.cur = start;
            if (!e.find.error.empty()) errorMsg(e.find.error + U("."));
            else errorMsg("Pattern not found.");
        }
        e.anchor = keepAnchor;
    }
    void translatePrompt(bool back) {
        clearMark();
        ask(U("Translate: "), lastPat, [this, back](const std::u32string& pat) {
            if (pat.empty()) return;
            lastPat = pat;
            ask(U("Replacement: "), lastRepl, [this, back](const std::u32string& rep) {
                lastRepl = rep;
                lastTransBack = back;
                doTranslate(back);
            });
        });
    }
    void doTranslate(bool back) {
        Editor& e = E();
        if (lastPat.empty()) {
            errorMsg("No previous translate pattern.");
            return;
        }
        clearMark();
        e.find.text = lastPat;
        e.find.repl = lastRepl;
        e.find.matchCase = caseSens;
        e.find.wholeWord = false;
        e.find.backward = back;
        e.find.regex = regex;
        e.selOn = false;
        auto count = std::make_shared<int>(0);
        auto finish = [this, count]() {
            E().selOn = false;
            if (*count == 0 && !E().find.error.empty()) errorMsg(E().find.error + U("."));
            else if (*count == 0) errorMsg("Pattern not found.");
            else say(U("Translation complete; ") + itou(*count) + (*count == 1 ? U(" occurrence changed.") : U(" occurrences changed.")));
        };
        auto step = std::make_shared<std::function<void()>>();
        *step = [this, count, step, finish]() {
            Editor& e = E();
            if (!e.findNext()) {
                finish();
                return;
            }
            askKey(U("Change [Yes|No|Global|One]? "), [this, count, step, finish](char32_t c) {
                Editor& e = E();
                if (c == U'Y') {
                    e.replaceCurrent();
                    ++*count;
                    (*step)();
                } else if (c == U'N') {
                    Pos a, b;
                    e.selRange(a, b);
                    e.selOn = false;
                    e.cur = e.find.backward ? a : b;
                    (*step)();
                } else if (c == U'G') {
                    e.replaceCurrent();
                    ++*count;
                    while (e.findNext()) {
                        e.replaceCurrent();
                        ++*count;
                    }
                    finish();
                } else if (c == U'O') {
                    e.replaceCurrent();
                    ++*count;
                    finish();
                } else {
                    (*step)();  // not an answer: ask again
                }
            });
            pr.onCancel = [this, count]() {
                E().selOn = false;
                say(U("Translation complete; ") + itou(*count) + (*count == 1 ? U(" occurrence changed.") : U(" occurrences changed.")));
            };
        };
        (*step)();
    }

    // ================================================================== files and buffers
    void editFile() {
        askFile(U("File: "), [this](const std::wstring& p) {
            clearMark();
            if (!openPath(p)) return;
            Editor& e = A.ed();
            if (!fileExists(e.doc->path)) say(U("New file (unable to open ") + docName(e) + U(")."));
        });
        // an empty answer makes a new, unnamed buffer
        auto inner = pr.onText;
        pr.onText = [this, inner](const std::u32string& v) {
            if (v.empty()) {
                clearMark();
                A.newDoc();
                say(U("New file."));
                return;
            }
            if (inner) inner(v);
        };
    }
    void writeBuffer() {
        Editor& e = E();
        if (marked()) {
            askFile(U("Write marked area as: "), [this](const std::wstring& p) {
                Editor& e = E();
                syncMark();
                Editor tmp(std::make_unique<Document>());
                if (markType == MK_COL) tmp.doc->paras = Document::fragFromText(columnText() + U"\n");
                else tmp.doc->paras = e.doc->extract(e.bb, e.bk);
                tmp.doc->textEnc = e.doc->textEnc;
                tmp.doc->bom = e.doc->bom;
                tmp.doc->eol = e.doc->eol;
                tmp.doc->finalNewline = false;
                std::wstring err;
                if (!A.save(tmp, p, err, FMT_TXT, ENC_AUTO, true)) errorMsg(fromW(err));
                else {
                    clearMark();
                    say(U("Write successful."));
                }
            });
            return;
        }
        if (e.doc->path.empty()) {
            askFile(U("Enter new output file name: "), [this](const std::wstring& p) {
                if (saveTo(p)) say(U("Write successful."));
            });
            return;
        }
        if (saveTo(L"")) say(U("Write successful."));
    }
    void outputName() {
        Editor& e = E();
        askFile(U("Enter new output file name: "), [this](const std::wstring& p) {
            Editor& e = E();
            e.doc->path = p;
            e.doc->fmt = FMT_TXT;
            e.doc->dirty = true;
            say(U("Output file name changed."));
        }, e.doc->path.empty() ? U"" : fromW(e.doc->path));
    }
    void readFile() {
        askFile(U("File to read: "), [this](const std::wstring& p) {
            std::wstring err;
            clearMark();
            if (!A.insertFile(E(), p, err)) errorMsg(fromW(err));
            else say(U("File read."));
        });
    }
    void nextBuffer(int d) {
        int n = (int)A.eds.size();
        if (n < 2) {
            say(U("No other buffers."));
            return;
        }
        clearMark();
        A.selectDoc((A.curEd + d + n) % n);
    }
    // Ctrl-Minus: delete the current buffer
    void deleteBuffer() {
        clearMark();
        Editor& e = E();
        auto go = [this]() {
            Editor* gone = &A.ed();
            if (markEd && A.primaryOf(markEd) == gone) clearMark();
            A.closeDoc(A.curEd);  // also closes the views of it; syncWins re-fills the windows
            syncWins();
            say(U("Buffer deleted."));
        };
        if (!e.doc->dirty) {
            go();
            return;
        }
        askKey(U("This buffer has not been saved.  Delete [ynw]? "), [this, go](char32_t c) {
            if (c == U'Y') {
                E().doc->dirty = false;
                go();
            } else if (c == U'W') {
                saveCurrent(go, "Enter new output file name: ");
            }
        });
    }
    void fileInfo() {
        Editor& e = E();
        say(docName(e, true) + (e.doc->dirty ? U("*") : U("")) + U("  ") + A.encLabel(e) + U("  ") +
            itou((long long)e.doc->paras.size()) + U(" lines"));
    }
    // Alt-X
    void exitBrief() {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        int n = 0;
        for (auto& p : A.eds)
            if (p->doc->dirty) ++n;
        if (!n) {
            A.quit();
            return;
        }
        std::u32string q = n == 1 ? U("1 buffer has not been saved.  Exit [ynw]? ")
                                  : itou(n) + U(" buffers have not been saved.  Exit [ynw]? ");
        askKey(q, [this](char32_t c) {
            if (c == U'Y') A.quit();
            else if (c == U'W') writeAllThen([this]() { A.quit(); });
        });
    }
    void writeAllThen(std::function<void()> then) {
        for (int i = 0; i < (int)A.eds.size(); ++i) {
            if (!A.eds[i]->doc->dirty) continue;
            A.selectDoc(i);
            saveCurrent([this, then]() { writeAllThen(then); }, "Enter new output file name: ");
            return;
        }
        if (then) then();
    }
    void reloadFile() {
        Editor& e = E();
        if (e.doc->path.empty()) {
            errorMsg("This buffer has no file.");
            return;
        }
        auto go = [this]() {
            std::wstring err;
            clearMark();
            if (!A.reload(E(), ENC_AUTO, err)) errorMsg(fromW(err));
            else say(U("File reread from disk."));
        };
        if (!e.doc->dirty) {
            go();
            return;
        }
        askKey(U("Discard changes and reread the file [yn]? "), [go](char32_t c) {
            if (c == U'Y') go();
        });
    }
    void toggleTail() {
        Editor& e = E();
        if (e.doc->path.empty()) {
            errorMsg("This buffer has no file.");
            return;
        }
        bool on = !e.doc->follow;
        if (on && e.doc->dirty) {
            errorMsg("Write the buffer before following the file.");
            return;
        }
        A.setFollow(e, on);
        say(on ? U("Tail mode on: following the file as it grows.") : U("Tail mode off."));
    }
    void printBuffer() {
        Editor& e = E();
        if (marked()) {
            Editor tmp(std::make_unique<Document>());
            if (markType == MK_COL) tmp.doc->paras = Document::fragFromText(columnText());
            else tmp.doc->paras = e.doc->extract(e.bb, e.bk);
            std::wstring err;
            if (!A.print(tmp, 0, 0, true, err) && !err.empty()) errorMsg(fromW(err));
            else clearMark();
            return;
        }
        printDoc(true);
    }

    // ================================================================== F10 execute command
    void executeCommand() {
        ask(U("Command: "), U(""), [this](const std::u32string& v) {
            std::u32string cmd = v, arg;
            while (!cmd.empty() && cmd[0] == U' ') cmd.erase(0, 1);
            size_t sp = cmd.find(U' ');
            if (sp != std::u32string::npos) {
                arg = cmd.substr(sp + 1);
                cmd.resize(sp);
                while (!arg.empty() && arg[0] == U' ') arg.erase(0, 1);
            }
            for (auto& c : cmd)
                if (c >= U'A' && c <= U'Z') c += 32;
            int n = 0;
            for (char32_t c : arg)
                if (c >= U'0' && c <= U'9') n = n * 10 + (int)(c - U'0');
            if (cmd == U"goto_line") {
                if (arg.empty()) ask(U("Go to line: "), U(""), [this](const std::u32string& v) { gotoLine(std::atoi(toUtf8(v).c_str())); });
                else gotoLine(n);
            } else if (cmd == U"edit_file") {
                if (arg.empty()) editFile();
                else if (openPath(A.fullPath(toW(arg))) && !fileExists(E().doc->path)) say(U("New file."));
            } else if (cmd == U"write_buffer") writeBuffer();
            else if (cmd == U"exit") exitBrief();
            else if (cmd == U"tabs") {
                if (n < 1 || n > 32) errorMsg("Tab width must be 1 to 32.");
                else {
                    tabs = n;
                    A.setOpt("brief.tabs", n);
                    say(U("Tabs every ") + itou(n) + U(" columns."));
                }
            } else if (cmd == U"autoindent") {
                autoInd = !autoInd;
                A.setOpt("brief.indent", autoInd);
                say(autoInd ? U("Autoindent on.") : U("Autoindent off."));
            } else if (cmd == U"spaces") {
                spaces = !spaces;
                A.setOpt("brief.spaces", spaces);
                say(spaces ? U("Tab key inserts spaces.") : U("Tab key inserts tab characters."));
            } else if (cmd == U"reload") reloadFile();
            else if (cmd == U"tail") toggleTail();
            else if (cmd == U"pdf") {
                if (arg.empty()) askFile(U("PDF file: "), [this](const std::wstring& p) { if (pdfTo(p)) say(U("PDF written.")); });
                else if (pdfTo(A.fullPath(toW(arg)))) say(U("PDF written."));
            } else if (cmd == U"print") printDoc(true);
            else if (cmd == U"version") version();
            else if (cmd == U"colour" || cmd == U"color" || cmd == U"syntax" || cmd == U"toggle_colour") toggleColour();
            else if (cmd == U"display_line_numbers" || cmd == U"line_numbers") toggleLineNumbers();
            else if (cmd == U"regexp" || cmd == U"toggle_re") toggleRegex();
            else if (cmd == U"match_brace" || cmd == U"brace") matchBrace();
            else if (cmd == U"help") openHelp();
            // compiling
            else if (cmd == U"compile" || cmd == U"compile_it") compile(App::RUN_COMPILE);
            else if (cmd == U"run" || cmd == U"execute") compile(App::RUN_RUN);
            else if (cmd == U"build" || cmd == U"make" || cmd == U"build_it") compile(App::RUN_BUILDRUN);
            else if (cmd == U"next_error") nextError(1);
            else if (cmd == U"prev_error" || cmd == U"previous_error") nextError(-1);
            else if (cmd == U"errors" || cmd == U"error_window") openErrors();
            else if (cmd == U"output") A.openRunOutput();
            else if (cmd == U"stop") {
                if (!A.run.running) errorMsg("Nothing is running.");
                else A.runStop();
            }
            // keystroke macros
            else if (cmd == U"play" || cmd == U"playback") {
                if (arg.empty()) playMacro();
                else if (!A.macroPlay(arg)) errorMsg(U("Keystroke macro not found: ") + arg);
            } else if (cmd == U"macros") listMacros();
            else if (cmd == U"delete_macro") {
                if (arg.empty()) errorMsg("delete_macro needs a name.");
                else if (A.macroDelete(arg)) say(U("Keystroke macro ") + arg + U(" deleted."));
                else errorMsg(U("Keystroke macro not found: ") + arg);
            } else if (cmd == U"load_keystroke_macro") loadMacro();
            // document extras
            else if (cmd == U"track_changes" || cmd == U"revision_marking") trackChanges();
            else if (cmd == U"next_change") nextChange(1);
            else if (cmd == U"prev_change" || cmd == U"previous_change") nextChange(-1);
            else if (cmd == U"accept") acceptChange(false, arg == U"all");
            else if (cmd == U"reject") acceptChange(true, arg == U"all");
            else if (cmd == U"accept_all") acceptChange(false, true);
            else if (cmd == U"reject_all") acceptChange(true, true);
            else if (cmd == U"comment") comment();
            else if (cmd == U"revisions" || cmd == U"compare") A.openRevisions(A.ed());
            else if (cmd == U"outline") A.openOutline(A.ed());
            else if (cmd == U"page_setup" || cmd == U"header" || cmd == U"footer") A.openPageSetup(A.ed());
            else if (cmd == U"merge" || cmd == U"mail_merge") A.openMerge(A.ed());
            else if (cmd == U"word_count" || cmd == U"wc") A.openWordCount();
            else if (cmd == U"glossary") glossary(arg);
            else if (cmd == U"define_glossary") defineGlossary(arg);
            else if (cmd == U"backup" || cmd == U"autosave") {
                if (arg.empty()) {
                    say(A.set.backupMinutes ? U("Timed backup every ") + itou(A.set.backupMinutes) + U(" minutes.")
                                            : U("Timed backup is off."));
                } else {
                    A.set.backupMinutes = std::clamp(n, 0, 999);
                    A.saveSettings();
                    say(n ? U("Timed backup every ") + itou(A.set.backupMinutes) + U(" minutes.") : U("Timed backup off."));
                }
            } else if (cmd == U"bak" || cmd == U"toggle_backup") toggleBak();
            else if (!cmd.empty()) errorMsg(U("Macro not found: ") + cmd);
        });
    }

    // ================================================================== compiling
    // Alt-F10 / F10 compile: write the buffer, run the command for it; checkBuild reports
    void compile(int what) {
        clearMark();
        buildWhat = what;
        if (!A.runBuild(A.ed(), what)) {  // A.notice says why
            msgErr = true;
            A.beep();
            return;
        }
        buildWatch = true;
        say(what == App::RUN_RUN ? U("Running...") : U("Compiling..."));
    }
    // the messages Ctrl-N steps through (as A.runNext: errors and warnings if there are any)
    std::vector<int> errList() const {
        const auto& M = A.run.msgs;
        bool important = false;
        for (const auto& m : M)
            if (!m.file.empty() && m.kind >= 1) important = true;
        std::vector<int> v;
        for (int i = 0; i < (int)M.size(); ++i)
            if (!M[i].file.empty() && (!important || M[i].kind >= 1)) v.push_back(i);
        return v;
    }
    // "error: expected ';'" from "x.c:5:3: error: expected ';'"
    static std::u32string errText(const std::u32string& t) {
        for (const char* w : {": fatal error", ": error", ": warning", ": note", ": Error", ": Warning"}) {
            size_t p = t.find(U(w));
            if (p == std::u32string::npos) continue;
            size_t q = t.find(U':', p + 2);
            std::u32string r = q == std::u32string::npos ? t.substr(p + 2) : t.substr(q + 1);
            while (!r.empty() && r[0] == U' ') r.erase(0, 1);
            if (!r.empty()) return r;
        }
        return t;
    }
    void showError(int i) {
        if (i < 0 || i >= (int)A.run.msgs.size()) return;
        const App::RunMsg& m = A.run.msgs[i];
        std::vector<int> L = errList();
        int pos = (int)(std::find(L.begin(), L.end(), i) - L.begin());
        std::u32string kind = m.kind == 2 ? U("Error ") : m.kind == 1 ? U("Warning ") : U("Message ");
        if (pos < (int)L.size()) msg = kind + itou(pos + 1) + U(" of ") + itou((long long)L.size()) + U(": ") + errText(m.text);
        else msg = errText(m.text);
        msgErr = m.kind == 2;
    }
    void checkBuild() {
        if (!buildWatch || A.run.running) return;
        buildWatch = false;
        std::u32string note = A.notice;
        A.notice.clear();
        if (!errList().empty() && buildWhat != App::RUN_RUN) {
            int i = A.runNext(1);  // BRIEF goes to the first error
            A.notice.clear();
            if (i >= 0) {
                showError(i);
                A.beep();
                return;
            }
        }
        if (A.run.exitCode == 0) {
            msg = buildWhat == App::RUN_COMPILE ? U("Compilation successful.") : note.empty() ? U("Done.") : note + U(".");
            msgErr = false;
        } else {
            msg = (buildWhat == App::RUN_RUN ? U("") : U("Errors in compilation.  ")) + note;
            msgErr = true;
            A.beep();
        }
    }
    void nextError(int dir) {
        if (A.run.msgs.empty()) {
            A.notice.clear();
            errorMsg("No errors.");
            return;
        }
        int i = A.runNext(dir);
        A.notice.clear();
        if (i < 0) errorMsg(dir > 0 ? "No more errors." : "No previous errors.");
        else {
            clearMark();
            showError(i);
        }
    }
    // Ctrl-P: the error window
    void openErrors() {
        if (A.run.msgs.empty()) {
            errorMsg(A.run.output.empty() ? "No errors." : "No error messages (F10 output shows the output).");
            return;
        }
        modal = MD_ERRORS;
        errSel = std::max(0, A.run.cur);
        errTop = 0;
        msg = U("<Enter> go to error, <Esc> exit.");
        msgErr = false;
    }
    void drawErrors(Screen& s) {
        const auto& M = A.run.msgs;
        int n = (int)M.size();
        if (!n) {
            modal = MD_NONE;
            return;
        }
        int w = std::min(W - 4, 76), rows = std::clamp(n, 1, std::max(1, H - 7));
        int h = rows + 2;
        int x = (W - w) / 2, y = std::max(0, (H - 1 - h) / 2);
        popBox(s, x, y, w, h, U("Errors"));
        errSel = std::clamp(errSel, 0, n - 1);
        if (errSel < errTop) errTop = errSel;
        if (errSel >= errTop + rows) errTop = errSel - rows + 1;
        for (int r = 0; r < rows && errTop + r < n; ++r) {
            int i = errTop + r;
            const App::RunMsg& m = M[i];
            std::u32string line = m.file.empty() ? U("") : fromW(fileNameOf(m.file)) + U("(") + itou(m.line) + U("): ");
            line += errText(m.text);
            if ((int)line.size() > w - 4) line.resize(w - 4);
            line.resize(w - 4, U' ');
            s.text(x + 2, y + 1 + r, line, i == errSel ? bPopBar : m.kind == 2 ? AT(RED, CYAN) : bPopText);
        }
    }

    // ================================================================== keystroke macros
    void macroKey() {  // F7
        if (recording) {
            if (!recPaused) A.macroStop();
            recording = recPaused = false;
            say(U("Keystroke macro defined."));
            return;
        }
        if (A.macroRecording()) {
            errorMsg("A macro is already being recorded (Ctrl-Shift-R ends it).");
            return;
        }
        for (int i = 2; i < 100 && A.macroDelete(curMac + U" " + itou(i)); ++i) {}  // old pause segments
        recSeg = 1;
        A.macroRecord(curMac);
        recording = true;
        recPaused = false;
        say(U("Defining keystroke macro."));
    }
    void pauseMacro() {  // Shift-F7
        if (!recording) {
            errorMsg("Not remembering a keystroke macro.");
            return;
        }
        if (!recPaused) {
            A.macroStop();
            recPaused = true;
            say(U("Keystroke macro paused."));
        } else {
            A.macroRecord(curMac + U" " + itou(++recSeg));
            recPaused = false;
            say(U("Keystroke macro resumed."));
        }
    }
    void playMacro() {  // F8
        if (recording) {
            errorMsg("Can't play back while remembering.");
            return;
        }
        if (!A.macroPlay(curMac)) {
            if (A.notice.empty()) errorMsg("No keystroke macro defined.");
            return;
        }
        for (int i = 2; i < 100 && A.macroPlay(curMac + U" " + itou(i)); ++i) {}
        eatChar = false;
    }
    // a name prompt whose Up/Down walk the saved keystroke macros
    void askMacroName(const std::u32string& label, std::function<void(const std::u32string&)> done) {
        ask(label, curMac, std::move(done));
        auto names = std::make_shared<std::vector<std::u32string>>(A.macroNames());
        auto idx = std::make_shared<int>(-1);
        for (int i = 0; i < (int)names->size(); ++i)
            if (upper((*names)[i]) == upper(curMac)) *idx = i;
        pr.onArrow = [this, names, idx](int d) {
            int n = (int)names->size();
            if (!n) return;
            *idx = ((*idx < 0 ? 0 : *idx) + (d < 0 ? n - 1 : 1)) % n;
            pr.input = (*names)[*idx];
            pr.icur = (int)pr.input.size();
            pr.fresh = false;
        };
    }
    bool macroExists(const std::u32string& n) {
        for (const auto& m : A.macroNames())
            if (upper(m) == upper(n)) return true;
        return false;
    }
    void loadMacro() {  // Alt-F7
        if (recording) {
            errorMsg("Can't load while remembering.");
            return;
        }
        askMacroName(U("Keystroke macro file: "), [this](const std::u32string& v) {
            if (v.empty()) return;
            curMac = v;
            if (macroExists(v)) say(U("Keystroke macro ") + v + U(" loaded."));
            else say(U("New keystroke macro ") + v + U(": F7 remembers it."));
        });
    }
    void saveMacro() {  // Alt-F8: already on disk as curMac
        if (recording) {
            errorMsg("Can't save while remembering.");
            return;
        }
        if (!macroExists(curMac)) {
            errorMsg("No keystroke macro defined.");
            return;
        }
        say(U("Keystroke macro saved as ") + curMac + U(" (Alt-F7 picks the name for the next one)."));
    }
    void listMacros() {
        std::vector<std::u32string> v = A.macroNames();
        if (v.empty()) {
            say(U("No keystroke macros saved."));
            return;
        }
        std::u32string t = U("Macros: ");
        for (size_t i = 0; i < v.size(); ++i) t += (i ? U(", ") : U("")) + v[i];
        say(t);
    }

    // ================================================================== document extras (F10)
    void trackChanges() {
        Editor& e = E();
        bool on = !e.tracking();
        e.setTracking(on);
        say(on ? U("Revision marking on.") : U("Revision marking off."));
    }
    void nextChange(int dir) {
        clearMark();
        if (!E().nextRevision(dir)) errorMsg(E().revisionCount() ? "No more changes." : "No changes in this buffer.");
        else say(U("Change found: F10 accept or reject."));
    }
    void acceptChange(bool reject, bool all) {
        Editor& e = E();
        clearMark();
        int n = reject ? e.rejectRevisions(all) : e.acceptRevisions(all);
        e.selOn = false;
        if (!n) errorMsg(all ? "No changes in this buffer." : "No change at the cursor.");
        else say(itou(n) + (n == 1 ? U(" change ") : U(" changes ")) + (reject ? U("rejected.") : U("accepted.")));
    }
    void comment() {
        Editor& e = E();
        int id = e.commentAt();
        std::u32string def;
        if (id > 0 && e.doc->comments.count(id)) def = Document::fragText(e.doc->comments[id].text, U" ");
        ask(id > 0 ? U("Edit comment (empty deletes): ") : U("Comment: "), def, [this, id](const std::u32string& v) {
            Editor& e = E();
            if (id > 0) {
                if (v.empty()) {
                    e.deleteComment(id);
                    say(U("Comment deleted."));
                } else {
                    e.setCommentText(id, Document::fragFromText(v));
                    say(U("Comment changed."));
                }
            } else if (!v.empty()) {
                e.insertComment(Document::fragFromText(v), fromW(A.set.userName));
                say(U("Comment added."));
            }
        });
    }
    void glossary(const std::u32string& name) {
        Editor& e = E();
        clearMark();
        if (!name.empty()) {
            if (!A.glossaryInsert(e, name)) errorMsg(U("Glossary entry not found: ") + name);
            return;
        }
        if (A.glossaryExpand(e)) return;
        std::vector<std::u32string> v = A.glossaryNames();
        if (v.empty()) {
            errorMsg("No glossary entries (F10 define_glossary name makes one).");
            return;
        }
        std::u32string t = U("No entry for that word.  Glossary: ");
        for (size_t i = 0; i < v.size(); ++i) t += (i ? U(", ") : U("")) + v[i];
        errorMsg(t);
    }
    void defineGlossary(const std::u32string& name) {
        if (name.empty()) {
            errorMsg("define_glossary needs a name.");
            return;
        }
        if (!marked()) {
            errorMsg("No marked block.");
            return;
        }
        Editor& e = E();
        Frag f = markType == MK_COL ? Document::fragFromText(columnText()) : e.doc->extract(e.bb, e.bk);
        A.glossaryDefine(name, f);
        clearMark();
        say(U("Glossary entry ") + name + U(" defined."));
    }
    void toggleBak() {  // Ctrl-W
        A.set.keepBak = !A.set.keepBak;
        A.saveSettings();
        say(A.set.keepBak ? U("Backup files will be created.") : U("Backup files will not be created."));
    }
    void toggleRegex() {
        regex = !regex;
        A.setOpt("brief.regex", regex);
        say(regex ? U("Regular expressions on.") : U("Regular expressions off."));
    }
    // F10 colour / display_line_numbers: the look's own switch (overrides the RetroWrite setting)
    void toggleColour() {
        bool on = !colourOn();
        A.setOpt("brief.syntax", on);
        say(on ? U("Syntax colouring on.") : U("Syntax colouring off."));
    }
    void toggleLineNumbers() {
        bool on = !lineNumsOn();
        A.setOpt("brief.lines", on);
        say(on ? U("Line numbers on.") : U("Line numbers off."));
    }
    // Ctrl-]: to the partner of the brace at (or just before) the cursor
    void matchBrace() {
        Editor& e = E();
        Pos br, m;
        if (!::matchBracket(*e.doc, e.cur, br, m)) {
            errorMsg("No matching brace.");
            return;
        }
        e.moveTo(m, false);
    }
    void version() { say(U("BRIEF version 3.1 (RetroWrite look).  (c) 1985-91 UnderWare, Inc.")); }

    // ================================================================== modal screens
    void openHelp() {
        modal = MD_HELP;
        helpTop = 0;
        msg = U("Arrows/PgUp/PgDn scroll, <Esc> exits.");
    }
    int helpRows() const { return std::max(1, std::min(H - 1, (int)(sizeof kHelp / sizeof kHelp[0]) + 2) - 2); }
    int helpMax() const { return std::max(0, (int)(sizeof kHelp / sizeof kHelp[0]) - helpRows()); }
    void drawHelp(Screen& s) {
        int w = std::min(W - 2, 76), h = std::min(H - 1, (int)(sizeof kHelp / sizeof kHelp[0]) + 2);
        if (w < 20) return;
        int x = (W - w) / 2, y = (H - 1 - h) / 2;
        popBox(s, x, y, w, h, U("Help"));
        int rows = h - 2;
        int n = (int)(sizeof kHelp / sizeof kHelp[0]);
        helpTop = std::clamp(helpTop, 0, std::max(0, n - rows));
        for (int r = 0; r < rows && helpTop + r < n; ++r) {
            const char* line = kHelp[helpTop + r];
            bool head = line[0] && line[0] != ' ';
            s.text(x + 2, y + 1 + r, line, head ? bPopTitle : bPopText, w - 3);
        }
        if (helpTop > 0) s.put(x + w - 1, y + 1, 0x18, bPopFrame);
        if (helpTop + rows < n) s.put(x + w - 1, y + h - 2, 0x19, bPopFrame);
    }
    void popBox(Screen& s, int x, int y, int w, int h, const std::u32string& title) {
        s.fill(x, y, w, h, U' ', bPopText);
        s.box(x, y, w, h, bPopFrame, true);
        std::u32string t = U" " + title + U" ";
        s.text(x + (w - (int)t.size()) / 2, y, t, bPopTitle);
    }
    void openBufList() {
        modal = MD_BUFLIST;
        listSel = A.curEd;
        listTop = 0;
        msg = U("<Enter> edit, <d> delete, <w> write, <Esc> exit.");
        msgErr = false;
    }
    void drawBufList(Screen& s) {
        int n = (int)A.eds.size();
        int w = std::min(W - 4, 70), rows = std::clamp(n, 1, std::max(1, H - 7));
        int h = rows + 2;
        int x = (W - w) / 2, y = std::max(0, (H - 1 - h) / 2);
        popBox(s, x, y, w, h, U("Buffer List"));
        listSel = std::clamp(listSel, 0, n - 1);
        if (listSel < listTop) listTop = listSel;
        if (listSel >= listTop + rows) listTop = listSel - rows + 1;
        for (int r = 0; r < rows && listTop + r < n; ++r) {
            int i = listTop + r;
            Editor& e = *A.eds[i];
            std::u32string name = docName(e, false);
            std::u32string line = std::u32string(1, e.doc->dirty ? U'*' : U' ') + U" " + name;
            if ((int)line.size() < 18) line.resize(18, U' ');
            int nw = windowsOn(e);  // windows showing it (views of a buffer are not buffers)
            line += nw > 1 ? U" [" + itou(nw) + U" windows]" : nw == 1 ? U" [window]   " : U"            ";
            line += U"  " + (e.doc->path.empty() ? U("(no file)") : fromW(dirOf(e.doc->path)));
            if ((int)line.size() > w - 4) line.resize(w - 4);
            line.resize(w - 4, U' ');
            s.text(x + 2, y + 1 + r, line, i == listSel ? bPopBar : bPopText);
        }
    }
    void modalKey(const Key& k) {
        eatChar = true;
        if (modal == MD_ERRORS) {
            int n = (int)A.run.msgs.size();
            int rows = std::max(1, H - 7);
            switch (k.vk) {
                case VK_UP: --errSel; break;
                case VK_DOWN: ++errSel; break;
                case VK_PRIOR: errSel -= rows; break;
                case VK_NEXT: errSel += rows; break;
                case VK_HOME: errSel = 0; break;
                case VK_END: errSel = n - 1; break;
                case VK_ESCAPE:
                    modal = MD_NONE;
                    msg.clear();
                    break;
                case VK_RETURN: {
                    modal = MD_NONE;
                    msg.clear();
                    int i = std::clamp(errSel, 0, std::max(0, n - 1));
                    clearMark();
                    if (i < n && A.runGoto(i)) {
                        A.notice.clear();
                        showError(i);
                    }
                    break;
                }
                default:
                    if (k.ctrl && k.vk == 'P') {
                        modal = MD_NONE;
                        msg.clear();
                    }
                    break;
            }
            errSel = std::clamp(errSel, 0, std::max(0, n - 1));
            return;
        }
        if (modal == MD_HELP) {
            int rows = helpRows();
            switch (k.vk) {
                case VK_UP: --helpTop; break;
                case VK_DOWN: ++helpTop; break;
                case VK_PRIOR: helpTop -= rows; break;
                case VK_NEXT: helpTop += rows; break;
                case VK_HOME: helpTop = 0; break;
                case VK_END: helpTop = helpMax(); break;
                case VK_ESCAPE: case VK_RETURN:
                    modal = MD_NONE;
                    msg.clear();
                    break;
                default:
                    if (k.alt && k.vk == 'H') {
                        modal = MD_NONE;
                        msg.clear();
                    }
                    break;
            }
            helpTop = std::clamp(helpTop, 0, helpMax());
            return;
        }
        if (modal == MD_BUFLIST) {
            int n = (int)A.eds.size();
            switch (k.vk) {
                case VK_UP: listSel = (listSel + n - 1) % n; break;
                case VK_DOWN: listSel = (listSel + 1) % n; break;
                case VK_HOME: listSel = 0; break;
                case VK_END: listSel = n - 1; break;
                case VK_ESCAPE:
                    modal = MD_NONE;
                    msg.clear();
                    break;
                case VK_RETURN:
                    modal = MD_NONE;
                    msg.clear();
                    clearMark();
                    A.selectDoc(listSel);
                    break;
                default:
                    eatChar = false;  // d / w arrive as characters
                    break;
            }
        }
    }
    void modalChar(char32_t c) {
        if (modal != MD_BUFLIST) return;
        char32_t u = upc(c);
        if (u == U'D') {
            int i = listSel;
            if (A.eds[i]->doc->dirty) {
                A.beep();
                msg = U("Buffer has been modified; write it first (w).");
                msgErr = true;
                return;
            }
            Editor* gone = A.eds[i].get();
            if (markEd && A.primaryOf(markEd) == gone) clearMark();
            A.closeDoc(i);
            syncWins();
            msg = U("Buffer deleted.");
            msgErr = false;
        } else if (u == U'W') {
            int i = listSel;
            Editor& e = *A.eds[i];
            if (e.doc->path.empty()) {
                A.beep();
                msg = U("Buffer has no file name; edit it and use Alt-W.");
                msgErr = true;
                return;
            }
            std::wstring err;
            if (A.save(e, e.doc->path, err)) {
                msg = U("Write successful.");
                msgErr = false;
            } else {
                msg = fromW(err);
                msgErr = true;
            }
        }
    }

    // ================================================================== key groups
    void moveKey(const Key& k, std::function<void()> f) {
        // Shift + movement marks as it goes (RetroWrite extra)
        if (k.shift && markType == MK_NONE) startMark(MK_EXCL);
        else if (!k.shift && markType == MK_EXCL && shiftMark) clearMark();
        shiftMark = k.shift ? true : (markType == MK_NONE ? false : shiftMark);
        f();
    }
    bool shiftMark = false;

    void plainKey(const Key& k) {
        Editor& e = E();
        int rows = textRows();
        switch (k.vk) {
            case VK_LEFT: moveKey(k, [&] { e.left(false); }); return;
            case VK_RIGHT: moveKey(k, [&] { e.right(false); }); return;
            case VK_UP: moveKey(k, [&] { e.up(false); }); return;
            case VK_DOWN: moveKey(k, [&] { e.down(false); }); return;
            case VK_PRIOR: moveKey(k, [&] { e.pageUp(rows, false); }); return;
            case VK_NEXT: moveKey(k, [&] { e.pageDown(rows, false); }); return;
            case VK_HOME:
                moveKey(k, [&] {
                    if (repeat == 2) windowEdge(false, false);
                    else if (repeat >= 3) e.docHome(false);
                    else e.lineHome(false);
                });
                return;
            case VK_END:
                moveKey(k, [&] {
                    if (repeat == 2) windowEdge(true, true);
                    else if (repeat >= 3) e.docEnd(false);
                    else e.lineEnd(false);
                });
                return;
            case VK_RETURN:
                if (e.overwrite) {
                    // overstrike: Enter moves to the start of the next line
                    if (e.cur.p + 1 < (int)e.doc->paras.size()) e.moveTo(Pos{e.cur.p + 1, 0}, false);
                    else e.newline();
                } else {
                    e.newline();
                }
                eatChar = true;
                return;
            case VK_BACK: e.backspace(); eatChar = true; return;
            case VK_DELETE:
                if (k.shift) {
                    scrap(true);
                    return;
                }
                if (marked()) eraseBlock();
                else e.del();
                return;
            case VK_TAB:
                eatChar = true;
                if (marked()) {
                    shiftBlock(!k.shift);
                    return;
                }
                if (k.shift) {  // back tab
                    int col = e.curCol();
                    int target = std::max(0, ((col - 1) / tabs) * tabs);
                    e.ensureLayout();
                    e.moveTo(e.lay.posAt(*e.doc, e.lay.lineOf(e.cur), target), false);
                    return;
                }
                if (spaces) {
                    int col = e.curCol();
                    int n = tabs - col % tabs;
                    for (int i = 0; i < n; ++i) e.typeChar(U' ');
                } else {
                    e.typeChar(U'\t');
                }
                return;
            case VK_INSERT:
                if (k.shift) pasteScrap();
                else pasteScrap();
                return;
            case VK_ADD: scrap(false); eatChar = true; return;
            case VK_SUBTRACT: scrap(true); eatChar = true; return;
            case VK_MULTIPLY:
                eatChar = true;
                clearMark();
                e.undo();
                return;
            case VK_ESCAPE: eatChar = true; return;
            default: break;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int f = k.vk - FK(1) + 1;
            if (k.shift) {
                switch (f) {
                    case 5: doSearch(lastBack, true); break;
                    case 6:
                        if (lastPat.empty()) errorMsg("No previous translate pattern.");
                        else doTranslate(lastTransBack);
                        break;
                    case 7: pauseMacro(); break;
                    case 9: reloadFile(); break;
                    default: break;
                }
                return;
            }
            switch (f) {
                case 1:
                    winOp = WO_CHANGE;
                    say(U("Point to destination (use cursor keys)."));
                    break;
                case 2:
                    winOp = WO_RESIZE;
                    say(U("Select an edge to move (use cursor keys)."));
                    break;
                case 3:
                    winOp = WO_CREATE;
                    say(U("Select side for new window (use cursor keys)."));
                    break;
                case 4:
                    if (wins.size() < 2) {
                        errorMsg("Only one window.");
                        break;
                    }
                    winOp = WO_DELETE;
                    say(U("Select window edge to delete (use cursor keys)."));
                    break;
                case 5: searchPrompt(false); break;
                case 6: translatePrompt(false); break;
                case 7: macroKey(); break;
                case 8: playMacro(); break;
                case 9: say(U("Macro files are not available in this BRIEF; Alt-F7 loads a keystroke macro.")); break;
                case 10: executeCommand(); break;
                default: break;
            }
        }
    }

    void ctrlKey(const Key& k) {
        Editor& e = E();
        switch (k.vk) {
            case VK_LEFT: moveKey(k, [&] { e.wordLeft(false); }); return;
            case VK_RIGHT: moveKey(k, [&] { e.wordRight(false); }); return;
            case VK_HOME: moveKey(k, [&] { windowEdge(false, false); }); return;
            case VK_END: moveKey(k, [&] { windowEdge(true, true); }); return;
            case VK_PRIOR: moveKey(k, [&] { e.docHome(false); }); return;
            case VK_NEXT: moveKey(k, [&] { e.docEnd(false); }); return;
            case VK_UP: scrollBy(-1); return;
            case VK_DOWN: scrollBy(1); return;
            case VK_BACK: {  // delete previous word
                Pos end = e.cur;
                e.wordLeft(false);
                Pos st = e.cur;
                if (st < end) {
                    e.beginEdit(0, st.p, end.p);
                    e.doc->erase(st, end);
                    e.cur = st;
                }
                eatChar = true;
                return;
            }
            case VK_INSERT: scrap(false); return;
            case VK_RETURN: {  // open a line below
                e.lineEnd(false);
                e.newline();
                eatChar = true;
                return;
            }
            case VK_OEM_MINUS:
            case VK_SUBTRACT: deleteBuffer(); return;
            case VK_OEM_6: matchBrace(); eatChar = true; return;  // Ctrl-]
            default: break;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int f = k.vk - FK(1) + 1;
            if (f == 5) {
                caseSens = !caseSens;
                A.setOpt("brief.case", caseSens);
                say(caseSens ? U("Case sensitive search.") : U("Case insensitive search."));
            } else if (f == 6) {
                toggleRegex();
            } else if (f == 9) {
                toggleTail();
            }
            return;
        }
        switch (k.vk) {
            case 'B': lineTo(2); break;
            case 'C': lineTo(1); break;
            case 'T': lineTo(0); break;
            case 'D': scrollBy(1); break;
            case 'E': scrollBy(-1); break;
            case 'U':
                clearMark();
                e.redo();
                break;
            case 'X': writeAllThen([this]() { A.quit(); }); break;
            case 'W': toggleBak(); break;
            case 'N': nextError(1); break;
            case 'P': openErrors(); break;
            default: break;
        }
    }

    void altKey(const Key& k) {
        Editor& e = E();
        if (k.vk >= '0' && k.vk <= '9') {
            dropBookmark(k.vk == '0' ? 9 : k.vk - '1');
            return;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int f = k.vk - FK(1) + 1;
            switch (f) {
                case 2:
                    if (wins.size() < 2 && !zoomed) say(U("Only one window."));
                    zoomed = !zoomed && wins.size() > 1;
                    break;
                case 5: searchPrompt(true); break;
                case 6: translatePrompt(true); break;
                case 7: loadMacro(); break;
                case 8: saveMacro(); break;
                case 10: compile(App::RUN_COMPILE); break;
                default: break;
            }
            return;
        }
        switch (k.vk) {
            case VK_BACK: e.delWordRight(); return;
            case VK_OEM_MINUS:
            case VK_SUBTRACT: nextBuffer(-1); return;
            case 'A': toggleMark(MK_EXCL); shiftMark = false; break;
            case 'B': openBufList(); break;
            case 'C': toggleMark(MK_COL); shiftMark = false; break;
            case 'D':
                clearMark();
                e.delLine();
                break;
            case 'E': editFile(); break;
            case 'F': fileInfo(); break;
            case 'G':
                ask(U("Go to line: "), U(""), [this](const std::u32string& v) {
                    int n = std::atoi(toUtf8(v).c_str());
                    if (n > 0) gotoLine(n);
                });
                break;
            case 'H': openHelp(); break;
            case 'I':
                e.overwrite = !e.overwrite;
                say(e.overwrite ? U("Overstrike mode.") : U("Insert mode."));
                break;
            case 'J':
                askKey(U("Go to bookmark [1-10]: "), [this](char32_t c) {
                    if (c >= U'1' && c <= U'9') jumpBookmark((int)(c - U'1'));
                    else if (c == U'0') jumpBookmark(9);
                });
                break;
            case 'K': e.delToLineEnd(); break;
            case 'L': toggleMark(MK_LINE); shiftMark = false; break;
            case 'M': toggleMark(MK_INCL); shiftMark = false; break;
            case 'N': nextBuffer(1); break;
            case 'O': outputName(); break;
            case 'P': printBuffer(); break;
            case 'Q':
                quoteNext = true;
                say(U("Quote: press a key."));
                break;
            case 'R': readFile(); break;
            case 'S': searchPrompt(false); break;
            case 'T': translatePrompt(false); break;
            case 'U':
                clearMark();
                e.undo();
                break;
            case 'V': version(); break;
            case 'W': writeBuffer(); break;
            case 'X': exitBrief(); break;
            case 'Z':
                A.runCommand(L"echo Type EXIT to close this window.");
                break;
            default: break;
        }
    }
};

}  // namespace

Theme* makeBriefTheme(App& a) { return new BriefTheme(a); }
