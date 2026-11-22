// qe.cpp - QEdit Advanced 2.1 look (SemWare, late 1980s)
//
// The famously fast, minimal editor: no frames, one status line at the top of each window
// ("L 1  C 1  Insert Indent ... filename"), the text below it, "<*** End of File ***>" after
// the last line, prompts on the status line, and a pull-down menu bar on Esc (File Block
// Search Print Macro Window Misc Quit).  Keys follow the QEdit defaults: Alt-letter commands,
// WordStar cursor diamond and Ctrl-K / Ctrl-Q / Ctrl-O prefixes, grey keypad scrap keys,
// Alt-A / Alt-L / Alt-K (column) block marking, Ctrl-M keyboard macros assigned to a key, split
// windows (each with its own cursor, even on the same file), search options BGINWX (X = regular
// expression, as in TSE) and, from the Misc menu, syntax colouring and line numbers.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cctype>
#include <cwctype>
#include <map>
#include <set>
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

namespace {
using namespace look;

// ------------------------------------------------------------------ colours (QEdit defaults)
const uint8_t qText = AT(WHITE, BLUE);
const uint8_t qBlock = AT(BLUE, LIGHTGRAY);
const uint8_t qFound = AT(BLACK, GREEN);
const uint8_t qStatus = AT(BLACK, CYAN);
const uint8_t qStatusOff = AT(BLUE, CYAN);
const uint8_t qMsg = AT(BLACK, LIGHTGRAY);
const uint8_t qErr = AT(WHITE, RED);
const uint8_t qPrompt = AT(BLACK, CYAN);
const uint8_t qInput = AT(WHITE, BLACK);
const uint8_t qEof = AT(LIGHTGRAY, BLUE);
const uint8_t qMenu = AT(BLACK, CYAN);
const uint8_t qMenuHot = AT(RED, CYAN);
const uint8_t qMenuSel = AT(WHITE, BLACK);
const uint8_t qMenuSelHot = AT(LIGHTRED, BLACK);
const uint8_t qMenuKey = AT(BLUE, CYAN);
const uint8_t qHelp = AT(BLACK, LIGHTGRAY);
const uint8_t qHelpHead = AT(BLUE, LIGHTGRAY);
const uint8_t qHelpFrame = AT(BLACK, LIGHTGRAY);
const uint8_t qGutter = AT(LIGHTCYAN, BLUE);
const uint8_t qBrace = AT(WHITE, MAGENTA);

enum BlkType { BK_NONE = 0, BK_CHAR, BK_LINE, BK_COL };
enum Modal { MD_NONE = 0, MD_MENU, MD_LIST, MD_HELP, MD_ERRS, MD_MACROS };

enum Cmd {
    C_NONE = 0,
    // file
    C_NEXT, C_PREV, C_LIST, C_EDIT, C_NEWFILE, C_INSFILE, C_RENAME, C_SAVE, C_SAVEAS, C_SAVEQUIT, C_QUITFILE,
    C_WRITEBLK, C_RELOAD, C_FOLLOW, C_DOS,
    // block
    C_MARKCHAR, C_MARKLINE, C_MARKCOL, C_UNMARK, C_COPYBLK, C_MOVEBLK, C_DELBLK, C_SHIFTL, C_SHIFTR, C_SCRAPCOPY,
    C_SCRAPCUT, C_SCRAPPASTE, C_UPPER, C_LOWER,
    // search
    C_FIND, C_REPLACE, C_AGAIN, C_GOTO, C_MARKER, C_GOMARKER, C_MATCH,
    // print
    C_PRINT, C_PRINTBLK, C_PDF, C_PRINTSETUP,
    // macro
    C_RECORD, C_PLAYLAST, C_PLAYMAC, C_CLEARMAC,
    // window
    C_SPLIT, C_NEXTWIN, C_PREVWIN, C_ONEWIN, C_CLOSEWIN, C_ZOOM,
    // misc
    C_INSERT, C_INDENT, C_REALTABS, C_TABWIDTH, C_UNDO, C_REDO, C_VERSION, C_HELP, C_ADDLINE, C_INSLINE,
    C_DUPLINE, C_JOIN, C_SPLITLINE, C_SYNTAX, C_LINENUMS,
    // run (RetroWrite extra: compiler support as in TSE)
    C_COMPILE, C_RUNPROG, C_BUILDRUN, C_NEXTERR, C_PREVERR, C_ERRLIST, C_OUTPUT, C_STOPRUN,
    // extra (RetroWrite 1.7 document features)
    C_TRACK, C_NEXTCHG, C_ACCEPT, C_REJECT, C_COMMENT, C_REVISIONS, C_OUTLINE, C_PAGESETUP, C_MERGE,
    C_WORDCOUNT, C_GLOSSARY, C_BACKUP, C_KEEPBAK,
    // quit
    C_EXIT, C_SAVEALLEXIT
};

struct MItem {
    const char* text;  // nullptr = separator
    const char* key;
    int cmd;
};
struct MMenu {
    const char* title;
    std::vector<MItem> items;
};

const std::vector<MMenu>& menus() {
    static const std::vector<MMenu> m = {
        {"File", {{"Next file", "Alt-N", C_NEXT}, {"Previous file", "Alt-P", C_PREV}, {"List files", "Alt-0", C_LIST},
                  {nullptr, nullptr, 0}, {"Edit file", "Alt-E", C_EDIT}, {"New file", "", C_NEWFILE},
                  {"Insert file", "Alt-R", C_INSFILE}, {"Change filename", "Alt-O", C_RENAME}, {nullptr, nullptr, 0},
                  {"Save file", "^K S", C_SAVE}, {"Save as", "", C_SAVEAS}, {"Save & quit file", "^K X", C_SAVEQUIT},
                  {"Quit file", "^K Q", C_QUITFILE}, {nullptr, nullptr, 0}, {"Reload from disk", "", C_RELOAD},
                  {"Follow file (tail)", "", C_FOLLOW}, {"Dos command", "F9", C_DOS}}},
        {"Block", {{"Mark character", "Alt-A", C_MARKCHAR}, {"Mark line", "Alt-L", C_MARKLINE},
                   {"Mark column", "Alt-K", C_MARKCOL}, {"Unmark", "Alt-U", C_UNMARK}, {nullptr, nullptr, 0},
                   {"Copy block", "Alt-C", C_COPYBLK}, {"Move block", "Alt-M", C_MOVEBLK}, {"Delete block", "Alt-G", C_DELBLK},
                   {"Write block", "Alt-W", C_WRITEBLK}, {nullptr, nullptr, 0}, {"Shift left", "Shift-F7", C_SHIFTL},
                   {"Shift right", "Shift-F8", C_SHIFTR}, {"Upper case", "", C_UPPER}, {"Lower case", "", C_LOWER},
                   {nullptr, nullptr, 0}, {"Copy to scrap", "Grey+", C_SCRAPCOPY}, {"Cut to scrap", "Grey-", C_SCRAPCUT},
                   {"Paste scrap", "Grey*", C_SCRAPPASTE}}},
        {"Search", {{"Find", "^Q F", C_FIND}, {"Find & replace", "^Q A", C_REPLACE}, {"Repeat find", "^L", C_AGAIN},
                    {nullptr, nullptr, 0}, {"Go to line", "^J", C_GOTO}, {"Place marker", "^K 0-9", C_MARKER},
                    {"Go to marker", "^Q 0-9", C_GOMARKER}, {"Match ( ) [ ] { }", "^Q [", C_MATCH}}},
        {"Print", {{"Print all", "", C_PRINT}, {"Print block", "", C_PRINTBLK}, {"Print to PDF", "", C_PDF},
                   {"Printer setup", "", C_PRINTSETUP}}},
        {"Macro", {{"Record / stop", "^M", C_RECORD}, {"Play last macro", "", C_PLAYLAST},
                   {"List / play macros", "", C_PLAYMAC}, {"Clear key macros", "", C_CLEARMAC}}},
        {"Window", {{"Split window", "^O H", C_SPLIT}, {"Next window", "^O N", C_NEXTWIN},
                    {"Previous window", "^O P", C_PREVWIN}, {"Zoom window", "^O Z", C_ZOOM},
                    {"Close window", "^O C", C_CLOSEWIN}, {"One window", "^O O", C_ONEWIN}}},
        {"Misc", {{"Insert on/off", "Ins", C_INSERT}, {"Indent on/off", "^Q I", C_INDENT},
                  {"Physical tabs on/off", "", C_REALTABS}, {"Tab width", "", C_TABWIDTH},
                  {"Colors (syntax) on/off", "", C_SYNTAX}, {"Line numbers on/off", "", C_LINENUMS}, {nullptr, nullptr, 0},
                  {"Undo", "^U", C_UNDO}, {"Redo", "Shift-^U", C_REDO}, {nullptr, nullptr, 0},
                  {"Add line", "F2", C_ADDLINE}, {"Insert line", "Alt-F2", C_INSLINE}, {"Dup line", "F4", C_DUPLINE},
                  {"Join line", "Alt-J", C_JOIN}, {"Split line", "Alt-S", C_SPLITLINE}, {nullptr, nullptr, 0},
                  {"Help", "F1", C_HELP}, {"Version", "", C_VERSION}}},
        {"Run", {{"Compile", "^F9", C_COMPILE}, {"Run program", "Alt-F9", C_RUNPROG},
                 {"Build & run", "", C_BUILDRUN}, {nullptr, nullptr, 0}, {"Next error", "^F8", C_NEXTERR},
                 {"Previous error", "^F7", C_PREVERR}, {"Error list", "^F10", C_ERRLIST}, {nullptr, nullptr, 0},
                 {"Output window", "^Shift-B", C_OUTPUT}, {"Stop program", "", C_STOPRUN}}},
        {"Extra", {{"Track changes on/off", "", C_TRACK}, {"Next change", "", C_NEXTCHG},
                   {"Accept change", "", C_ACCEPT}, {"Reject change", "", C_REJECT}, {"Comment...", "", C_COMMENT},
                   {"Document revisions...", "^Shift-D", C_REVISIONS}, {nullptr, nullptr, 0},
                   {"Outline...", "^Shift-J", C_OUTLINE}, {"Page setup...", "^Shift-H", C_PAGESETUP},
                   {"Mail merge...", "^Shift-M", C_MERGE}, {"Word count...", "^Shift-W", C_WORDCOUNT},
                   {"Glossary", "", C_GLOSSARY}, {nullptr, nullptr, 0}, {"Backup every...", "", C_BACKUP},
                   {"Keep .BAK on/off", "", C_KEEPBAK}}},
        {"Quit", {{"Exit", "Alt-X", C_EXIT}, {"Save all & exit", "", C_SAVEALLEXIT},
                  {"Save & quit file", "^K X", C_SAVEQUIT}, {"Quit file", "^K Q", C_QUITFILE}}},
    };
    return m;
}

const char* const kHelp[] = {
    "QEdit Advanced 2.10  Help                   + = RetroWrite extra",
    "",
    "MOVEMENT                               DELETING",
    " Arrows ^E^X^S^D    Char / line         Del  ^G        Char",
    " ^Left ^Right ^A ^F Word                BkSp           Char left",
    " PgUp PgDn ^R ^C    Page                ^T  ^BkSp      Word right / left",
    " Home End ^QS ^QD   Line start / end    ^Y             Line",
    " Home/End twice     Window top/bottom   ^QY  F6        To end of line",
    " ^Home ^End ^QE ^QX Window top/bottom   ^U  Shift-^U   Undo / redo",
    " ^PgUp ^PgDn        File top / end",
    " ^QR ^QC            File top / end     EDITING",
    " ^W ^Z              Scroll up / down    Ins  ^V        Insert/overwrite",
    " ^J                 Go to line          ^Q I           Indent on / off",
    " ^K 0-9  ^Q 0-9     Set / go to marker  F2  ^Enter     Add line below",
    " ^Q [  ^Q ]         Match bracket       Alt-F2         Insert line above",
    " ^QB ^QK            Block begin / end   F4             Duplicate line",
    "                                        Alt-J          Join line",
    "BLOCKS                                  Alt-S  ^N      Split line",
    " Alt-A  ^KB ^KK     Mark char block",
    " Alt-L              Mark line block    FILES",
    " Alt-K              Mark column block   Alt-E          Edit file",
    " Alt-U  ^KH         Unmark              Alt-N  Alt-P   Next / prev file",
    " Alt-C  ^KC         Copy block here     Alt-0          List files",
    " Alt-M  ^KV         Move block here     Alt-R  ^KR     Insert file",
    " Alt-G  ^KY         Delete block        Alt-W  ^KW     Write block",
    " Shift-F7 Shift-F8  Shift left/right    Alt-O          Change filename",
    " Grey+  ^Ins        Copy to scrap       ^KS            Save file",
    " Grey-  Shift-Del   Cut to scrap        ^KX  ^KQ       Save&quit / quit",
    " Grey*  Shift-Ins   Paste scrap         Alt-X          Exit",
    " scrap =            Windows clipboard   F9             Dos command",
    "                                        + File menu    Reload, Follow",
    "SEARCH",
    " ^Q F               Find               WINDOWS AND MACROS",
    " ^Q A               Find & replace      ^OH ^ON ^OP    Split/next/prev",
    " ^L                 Repeat find         ^OZ ^OC ^OO    Zoom/close/one",
    " Options:           B backward          ^M             Record: press a",
    "                    G global                           key, type, ^M",
    "                    I ignore case       (that key)     Plays the macro",
    "                    W whole words       Macros are saved (QE_<key>)",
    "                    N no prompting      and survive a restart.",
    "                    X regular expression ( . * + ? [a-z] ^ $ \\b, $1 )",
    "",
    "COMPILE AND RUN     + RetroWrite extra (as later in TSE): Run menu",
    " ^F9  Alt-F9        Compile / run the file (saves it first; commands:",
    "                    Ctrl-Shift-B or RetroWrite.ini [Run])",
    " ^F8  ^F7           Next / previous error (shown on the status line)",
    " ^F10               Error list: <Enter> goes to the error",
    "",
    "EXTRA MENU          + Track changes, Next/Accept/Reject change, Comment,",
    "                    Revisions, Outline, Page setup, Mail merge, Word",
    "                    count, Glossary (block marked: define), Backup",
    "",
    " + Misc menu:       Colors (syntax) on/off, Line numbers on/off",
    " + Ctrl-Shift-O     RetroWrite settings (colours, line numbers, brackets)",
    " Esc F10            Menu: File Block Search Print Macro Window Misc",
    "                    Run Extra Quit",
    " F1                 Help   + Ctrl-Shift-T next look  + Ctrl-Shift-L",
};

struct Win {
    Editor* ed = nullptr;  // the file's own editor, or a view (A.newView) when another window has it
    int y0 = 0, h = 0;     // status line row and total rows (from layout)
};

// a key macro's name: "QE_" + the key ("QE_ALT+1", "QE_CTRL+F5"); kept by the App (A.macroRecord)
std::u32string macroNameFor(const Key& k) {
    std::string s = "QE_";
    if (k.ctrl) s += "CTRL+";
    if (k.alt) s += "ALT+";
    if (k.shift) s += "SHIFT+";
    char b[16];
    int vk = k.vk;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) b[0] = (char)vk, b[1] = 0;
    else if (vk >= VK_F1 && vk <= VK_F1 + 23) snprintf(b, sizeof b, "F%d", vk - VK_F1 + 1);
    else snprintf(b, sizeof b, "#%02X", vk & 0xFF);
    return U((s + b).c_str());
}
// "Alt+1" for "QE_ALT+1" (list display); other macros keep their name
std::u32string macroLabel(const std::u32string& n) {
    if (n.size() > 3 && upper(n.substr(0, 3)) == U"QE_") return U("key ") + n.substr(3);
    return n;
}

class QETheme : public LookBase {
public:
    explicit QETheme(App& a) : LookBase(a) {
        tabs = std::clamp(A.opt("qe.tabs", 8), 1, 32);
        autoInd = A.opt("qe.indent", 1) != 0;
        realTabs = A.opt("qe.realtabs", 0) != 0;
        msg = U("QEdit Advanced v2.10  (c) SemWare 1985-89   Esc: menu   F1: help");
        loadKeyMacros();
    }
    const wchar_t* name() const override { return L"QEdit Advanced"; }

    bool requestClose() override {
        pr = Prompt{};
        modal = MD_NONE;
        exitCheck();
        return false;
    }

    // ================================================================== drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        checkBuild();
        if (recording && !A.macroRecording()) {  // ended elsewhere (Ctrl-Shift-R)
            recording = false;
            loadKeyMacros();
        }
        if (!A.macroRecording() && recSeen) loadKeyMacros();  // a macro was saved: maybe a key macro
        recSeen = A.macroRecording();
        takeNotice();
        s.clear(qText);
        s.curOn = false;
        layoutWins();
        if (marking && blkEd != &E()) fixBlock();
        syncBlock();
        for (int i = 0; i < (int)wins.size(); ++i) {
            if (zoomed && i != cw) continue;
            drawWin(s, wins[i], i == cw);
        }
        if (modal == MD_MENU) drawMenu(s);
        if (modal == MD_LIST) drawList(s);
        if (modal == MD_HELP) drawHelp(s);
        if (modal == MD_ERRS) drawErrs(s);
        if (modal == MD_MACROS) drawMacros(s);
    }

    // ================================================================== keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        // assigning a key to a new macro
        if (assigning) {
            assigning = false;
            eatChar = true;
            if (k.vk == VK_ESCAPE) {
                msg.clear();
                return;
            }
            bool special = k.ctrl || k.alt || (k.vk >= FK(1) && k.vk <= FK(12));
            if (!special || (k.ctrl && !k.alt && k.vk == 'M')) {
                errorMsg("Invalid macro key: use a Ctrl, Alt or function key.");
                return;
            }
            if (A.macroRecording()) {
                errorMsg("A macro is already being recorded (Ctrl-Shift-R ends it).");
                return;
            }
            recName = macroNameFor(k);
            A.macroRecord(recName);  // this key itself is not part of the macro
            recording = true;
            say(U("Recording macro.  Press ^M to end."));
            return;
        }
        // stop recording
        if (recording && k.ctrl && !k.alt && k.vk == 'M' && pr.type == Prompt::NONE && modal == MD_NONE) {
            stopRecording();
            eatChar = true;
            return;
        }
        // play an assigned macro
        if (pr.type == Prompt::NONE && modal == MD_NONE && prefix == 0 && (k.ctrl || k.alt || (k.vk >= FK(1) && k.vk <= FK(12)))) {
            std::u32string n = macroNameFor(k);
            if (keyMacros.count(n) && !(recording && n == upper(recName))) {
                eatChar = true;
                lastMacro = n;
                if (!A.macroPlay(n)) loadKeyMacros();
                eatChar = false;
                return;
            }
        }
        if (modal != MD_NONE) {
            modalKey(k);
            return;
        }
        if (promptKey(k)) return;
        eatChar = false;
        msg.clear();
        msgErr = false;
        Editor& e = E();
        if (foundHit) {  // the highlighted match goes away on the next key
            foundHit = false;
            e.selOn = false;
        }
        int vk = k.vk;
        repeat = (vk == prevVk && !k.ctrl && !k.alt && !k.shift) ? repeat + 1 : 1;
        prevVk = (k.ctrl || k.alt || k.shift) ? 0 : vk;
        if (prefix) {
            prefixKey(k);
            return;
        }
        if (k.alt && !k.ctrl) altKey(k);
        else if (k.ctrl && !k.alt) ctrlKey(k);
        else if (!k.ctrl && !k.alt) plainKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (modal == MD_MENU) {
            menuChar(c);
            return;
        }
        if (modal != MD_NONE) return;
        if (promptChar(c)) return;
        if (prefix) {  // ^K s etc. typed without Ctrl on the second key
            Key k;
            k.vk = (int)upc(c);
            if (c >= U'0' && c <= U'9') k.vk = (int)c;
            else if (c == U'[' || c == U']' || c == U'{' || c == U'}' || c == U'(' || c == U')') k.vk = (int)c;
            prefixKey(k);
            return;
        }
        if (c < 32) return;
        prevVk = 0;
        E().typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (modal != MD_NONE || pr.type != Prompt::NONE) return;
        if (ev == ME_DOWN) {
            for (int i = 0; i < (int)wins.size(); ++i) {
                if (zoomed && i != cw) continue;
                const Win& w = wins[i];
                if (y > w.y0 && y < w.y0 + w.h) {
                    if (i != cw) switchWin(i);
                    Editor& e = E();
                    TextStyle st = textStyle(e, true);
                    e.moveTo(posAt(e, 0, w.y0 + 1, x, y, &st), false);
                    noScroll = true;
                    dragging = true;
                    return;
                }
            }
        } else if (ev == ME_MOVE && dragging) {
            const Win& w = wins[cw];
            Editor& e = E();
            int cy = std::clamp(y, w.y0 + 1, w.y0 + w.h - 1);
            if (blk == BK_NONE || !marking) startBlock(BK_CHAR);
            TextStyle st = textStyle(e, true);
            e.moveTo(posAt(e, 0, w.y0 + 1, std::max(0, x), cy, &st), false);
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
    bool busy() const override { return modal != MD_NONE || assigning; }
    std::u32string saveQuestion(Editor& e) override {
        return docName(e) + U(" has been changed.  Save changes (Y/N)? ");
    }

private:
    // options
    int tabs = 8;
    bool autoInd = true, realTabs = false;
    // the look's own switch; until it is used, the RetroWrite setting decides
    bool colourOn() const { int o = A.opt("qe.syntax", -1); return o < 0 ? A.set.syntax : o != 0; }
    bool lineNumsOn() const { int o = A.opt("qe.lines", -1); return o < 0 ? A.set.lineNumbers : o != 0; }
    std::vector<RowCell> cellBuf;
    // windows
    std::vector<Win> wins;
    int cw = 0;
    bool zoomed = false;
    // block
    BlkType blk = BK_NONE;
    bool marking = false;
    Editor* blkEd = nullptr;
    // modal screens
    Modal modal = MD_NONE;
    int menuSel = 0, itemSel = 0, listSel = 0, listTop = 0, helpTop = 0;
    // keys
    int prefix = 0;  // 'K', 'Q', 'O'
    int prevVk = 0, repeat = 0;
    bool msgErr = false, foundHit = false, dragging = false;
    // macros: recorded and kept by the App under "QE_<key>" (survive a restart)
    bool assigning = false, recording = false;
    std::u32string recName, lastMacro;
    std::set<std::u32string> keyMacros;
    bool recSeen = false;  // upper-cased names of the QE_ macros on disk
    std::vector<std::u32string> macList;
    int macSel = 0, macTop = 0;
    // compiling
    bool buildWatch = false;
    int buildWhat = 0, errSel = 0, errTop = 0;
    // search
    std::u32string lastFind, lastRepl, lastOpts = U"I";

    // ================================================================== windows
    void layoutWins() {
        if (wins.empty()) {
            Win w;
            w.ed = &A.ed();
            wins.push_back(w);
            cw = 0;
        }
        syncWins();
        // too many windows for the screen: drop the extra ones
        while ((int)wins.size() > 1 && H / (int)wins.size() < 3) {
            int drop = cw == (int)wins.size() - 1 ? 0 : (int)wins.size() - 1;
            dropWin(drop);
        }
        if (zoomed || wins.size() == 1) {
            for (Win& w : wins) {
                w.y0 = 0;
                w.h = H;
            }
            return;
        }
        int n = (int)wins.size(), y = 0;
        for (int i = 0; i < n; ++i) {
            int h = H / n + (i < H % n ? 1 : 0);
            wins[i].y0 = y;
            wins[i].h = h;
            y += h;
        }
    }

    // ---- which editor each window shows.  The current window always shows the current file
    // (A.ed()); a window gets the file's own editor if no other window has it, else a view of
    // it (own cursor, scroll position and block marking, same text).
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
    // the current window's editor (shadows LookBase::E, which is always the file's own)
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
        if (blkEd == e) {
            blk = BK_NONE;
            marking = false;
            blkEd = nullptr;
        }
        A.closeView(e);
    }
    void dropWin(int i) {
        Editor* gone = wins[i].ed;
        wins.erase(wins.begin() + i);
        if (cw > i) --cw;
        cw = std::clamp(cw, 0, (int)wins.size() - 1);
        releaseEd(gone);
    }

    TextStyle textStyle(const Editor& e, bool current) const {
        TextStyle st;
        st.text = st.bold = st.under = st.ital = st.boldUnder = qText;
        st.sel = (foundHit && current && e.hasSel()) ? qFound : qBlock;
        st.realUnder = false;
        st.syntax = colourOn();
        st.synStyle = 1;
        st.lineNumbers = lineNumsOn();
        st.gutter = qGutter;
        st.brackets = true;
        st.bracket = qBrace;
        st.note = AT(YELLOW, BLUE);
        return st;
    }

    void drawWin(Screen& s, Win& w, bool current) {
        Editor& e = *w.ed;
        setLayout(e, false, 0, tabs, 0, false);
        e.autoIndent = autoInd;
        TextStyle st = textStyle(e, current);
        int ty = w.y0 + 1, th = w.h - 1;
        bool eofShown = false;
        int lineEnd0 = -1, lineEnd1 = -1;
        if (blk == BK_LINE && blkEd == &e && e.blockValid()) {
            lineEnd0 = e.bb.p;
            lineEnd1 = e.bk.p;
            if (e.bk.o == 0 && lineEnd1 > lineEnd0) --lineEnd1;
        }
        // a column block: the rectangle between its corners, both columns included
        int cp0 = -1, cp1 = -1, cc0 = 0, cc1 = 0;
        if (blk == BK_COL && blkEd == &e && haveBlock()) colBounds(e, cp0, cp1, cc0, cc1);
        int gw = gutterWidth(e, st);
        auto perRow = [&](int row, int li) {
            if (li < 0) {
                if (!eofShown) {
                    eofShown = true;
                    s.text(gw, ty + row, "<*** End of File ***>", qEof);
                }
                return;
            }
            if (lineEnd0 >= 0 && li < (int)e.lay.lines.size()) {
                int p = e.lay.lines[li].p;
                if (p >= lineEnd0 && p <= lineEnd1)
                    for (int x = gw; x < W; ++x) s.attr(x, ty + row, qBlock);
            }
            if (cp0 >= 0 && li < (int)e.lay.lines.size()) {
                int p = e.lay.lines[li].p;
                if (p < cp0 || p > cp1) return;
                e.lay.rowCells(*e.doc, li, cellBuf);
                for (int c = cc0; c < cc1 && c < (int)cellBuf.size(); ++c) {
                    if (cellBuf[c].kind != RC_TEXT && cellBuf[c].kind != RC_TAB) continue;
                    int x = gw + c - e.leftCol;
                    if (x >= gw && x < W) s.attr(x, ty + row, qBlock);
                }
            }
        };
        if (th > 0) {
            if (current) {
                bool showCur = pr.type == Prompt::NONE && modal == MD_NONE && !assigning;
                drawText(s, e, 0, ty, W, th, st, showCur, perRow);
                if (showCur) s.curBlock = e.overwrite;
            } else {
                bool ns = noScroll;
                noScroll = true;  // every window keeps its own scroll position
                drawText(s, e, 0, ty, W, th, st, false, perRow);
                noScroll = ns;
            }
        }
        drawStatus(s, w, current);
    }

    void drawStatus(Screen& s, Win& w, bool current) {
        Editor& e = *w.ed;
        int y = w.y0;
        s.fill(0, y, W, 1, U' ', current ? qStatus : qStatusOff);
        if (current && pr.type != Prompt::NONE) {
            drawPrompt(s, 1, y, qPrompt, qInput, W - 2);
            return;
        }
        if (current && assigning) {
            s.text(1, y, "Press the key to assign this macro to (Esc cancels): ", qPrompt);
            return;
        }
        if (current && !msg.empty()) {
            uint8_t a = msgErr ? qErr : qMsg;
            s.fill(0, y, W, 1, U' ', a);
            s.text(1, y, fitMsg(msg, W - 2), a, W - 2);
            return;
        }
        uint8_t a = current ? qStatus : qStatusOff;
        char buf[64];
        snprintf(buf, sizeof buf, " L %-6d C %-5d", e.cur.p + 1, e.curCol() + 1);
        std::u32string left = U(buf);
        left += e.overwrite ? U("       ") : U("Insert ");
        left += autoInd ? U("Indent ") : U("       ");
        if (realTabs) left += U("Tabs ");
        if (current && recording) left += U("Macro ");
        if (current && A.run.running) left += buildWhat == App::RUN_RUN ? U("Run ") : U("Compile ");
        if (e.tracking()) left += U("Rev ");
        if (current && prefix) left += U("^") + std::u32string(1, (char32_t)prefix) + U(" ");
        if (e.doc->follow) left += U("Tail ");
        s.text(0, y, left, a);
        std::u32string star = e.doc->dirty ? U("*") : U(" ");
        int room = W - (int)left.size() - 1;
        std::u32string enc = A.encLabel(e) + U("  ");
        std::u32string right = enc + star + docName(e, true) + U(" ");
        if ((int)right.size() > room) right = enc + star + docName(e, false) + U(" ");
        if ((int)right.size() > room) right = star + docName(e, false) + U(" ");
        if ((int)right.size() > room && room > 4) right = right.substr(right.size() - room);
        if (room > 4) s.text(W - (int)right.size(), y, right, a);
    }

    void switchWin(int i) {
        if (i < 0 || i >= (int)wins.size() || i == cw) return;
        cw = i;
        selectFileOf(wins[cw].ed);
        noScroll = true;  // the window's own cursor and scroll position are kept
    }
    void selectFileOf(Editor* e) {
        Editor* prim = A.primaryOf(e);
        for (int j = 0; j < (int)A.eds.size(); ++j)
            if (A.eds[j].get() == prim) A.selectDoc(j);
    }
    int textRows() const {
        if (wins.empty()) return H - 1;
        return std::max(1, wins[cw].h - 1);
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

    // ================================================================== blocks
    void startBlock(BlkType t) {
        unmark();
        Editor& e = E();
        blk = t;
        blkEd = &e;
        marking = true;
        e.selOn = false;
        e.anchor = e.cur;
    }
    void unmark() {
        if (blkEd && alive(blkEd)) {
            blkEd->bbSet = blkEd->bkSet = false;
            blkEd->blockHidden = false;
            blkEd->colSel = false;
        }
        blk = BK_NONE;
        marking = false;
        blkEd = nullptr;
    }
    // range of a block being marked (anchor .. cursor)
    void markRange(Editor& e, Pos& a, Pos& b) {
        a = e.anchor;
        b = e.cur;
        if (b < a) std::swap(a, b);
        int np = (int)e.doc->paras.size();
        if (blk == BK_COL) {  // the two corners (columns are worked out from them)
            a = e.anchor;
            b = e.cur;
        } else if (blk == BK_LINE) {
            a.o = 0;
            b = b.p + 1 < np ? Pos{b.p + 1, 0} : e.doc->end();
        } else {
            int len = (int)e.doc->paras[b.p].t.size();
            if (b.o < len) ++b.o;
            else if (b.p + 1 < np) b = Pos{b.p + 1, 0};
        }
    }
    void syncBlock() {
        if (blk == BK_NONE || !blkEd) return;
        if (!alive(blkEd)) {
            blk = BK_NONE;
            marking = false;
            blkEd = nullptr;
            return;
        }
        if (!marking) return;  // fixed blocks live in bb / bk (they follow edits)
        Editor& e = *blkEd;
        Pos a, b;
        markRange(e, a, b);
        e.bb = a;
        e.bk = b;
        e.bbSet = e.bkSet = true;
        e.blockHidden = blk == BK_COL;  // a column block's corners: not a stream block for drawText
    }
    void fixBlock() {
        if (!marking) return;
        syncBlock();
        marking = false;
    }
    // Alt-A / Alt-L / Alt-K: start, or finish the block being marked
    void markKey(BlkType t) {
        if (marking && blkEd == &E()) {
            fixBlock();
            return;
        }
        startBlock(t);
    }
    bool haveBlock() {
        syncBlock();
        if (blk == BK_COL) return blkEd && blkEd->bbSet && blkEd->bkSet;
        return blk != BK_NONE && blkEd && blkEd->blockValid();
    }
    // ---- column blocks: corners in bb / bk (anchor / cursor while marking); both corner
    // columns belong to the block.  c1 is exclusive.
    void colBounds(Editor& e, int& p0, int& p1, int& c0, int& c1) {
        e.ensureLayout();
        Pos a = e.bb, b = e.bk;
        int ca = e.lay.colOf(*e.doc, a), cb = e.lay.colOf(*e.doc, b);
        p0 = std::min(a.p, b.p);
        p1 = std::max(a.p, b.p);
        c0 = std::min(ca, cb);
        Pos r = ca >= cb ? a : b;
        c1 = r.o < (int)e.doc->paras[r.p].t.size() ? e.lay.colOf(*e.doc, Pos{r.p, r.o + 1}) : std::max(ca, cb) + 1;
        if (c1 <= c0) c1 = c0 + 1;
    }
    // run f on the column block's editor with the block as its column selection (what colText,
    // colDelete, A.copy and A.cut use).  f returns true if it changed the text.
    void withColumn(const std::function<bool(Editor&)>& f) {
        if (blk != BK_COL || !haveBlock()) return;
        Editor& e = *blkEd;
        e.ensureLayout();
        Pos keepA = e.anchor, keepC = e.cur;
        Pos a = e.bb, b = e.bk;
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
        if (!changed || &e != &E()) e.cur = e.doc->clamp(keepC);
        e.anchor = e.doc->clamp(keepA);
        e.goalCol = -1;
    }
    std::u32string columnText() {
        std::u32string t;
        withColumn([&t](Editor& e) {
            t = e.colText();
            return false;
        });
        return t;
    }
    bool needBlock() {
        if (haveBlock()) return true;
        errorMsg("No block marked.");
        return false;
    }
    // erase [a,b) of a block in its own editor (line blocks take their line break)
    void eraseBlockIn(Editor& e) {
        Pos a = e.bb, b = e.bk;
        if (blk == BK_LINE && b == e.doc->end() && a.p > 0) a = Pos{a.p - 1, (int)e.doc->paras[a.p - 1].t.size()};
        e.beginEdit(0, a.p, b.p);
        e.doc->erase(a, b);
        e.selOn = false;
        e.goalCol = -1;
    }
    // insert a copy of the block at the cursor (line blocks go below the current line)
    void insertBlockCopy(Editor& dst, const Frag& f, bool lines) {
        if (!lines) {
            dst.insertFrag(f, false);
            return;
        }
        std::u32string t = Document::fragText(f, U"\n");
        if (t.empty() || t.back() != U'\n') t += U'\n';
        int np = (int)dst.doc->paras.size();
        dst.beginEdit(0, dst.cur.p, std::min(np - 1, dst.cur.p + 1));
        Pos keep = dst.cur;
        if (dst.cur.p + 1 < np) {
            dst.doc->insert(Pos{dst.cur.p + 1, 0}, Document::fragFromText(t), false);
        } else {
            t.pop_back();
            dst.doc->insert(dst.doc->end(), Document::fragFromText(U"\n" + t), false);
        }
        dst.cur = dst.doc->clamp(keep);
        dst.goalCol = -1;
    }
    void copyBlock(bool move) {
        if (!needBlock()) return;
        fixBlock();
        if (blk == BK_COL) {
            copyColumn(move);
            return;
        }
        Editor& src = *blkEd;
        Editor& dst = E();
        bool lines = blk == BK_LINE;
        if (move && src.doc == dst.doc) {
            Pos at = lines ? Pos{dst.cur.p, 0} : dst.cur;
            if (at > src.bb && at < src.bk) {
                errorMsg("Cannot move a block into itself.");
                return;
            }
        }
        Frag f = src.doc->extract(src.bb, src.bk);
        if (move && src.doc == dst.doc) {  // also between two windows on the same file
            // one undo step for the whole move
            dst.beginEdit(0, 0, -1);
            Pos keep = dst.cur;
            int np = (int)dst.doc->paras.size();
            if (lines) {
                std::u32string t = Document::fragText(f, U"\n");
                if (t.empty() || t.back() != U'\n') t += U'\n';
                if (dst.cur.p + 1 < np) dst.doc->insert(Pos{dst.cur.p + 1, 0}, Document::fragFromText(t), false);
                else {
                    t.pop_back();
                    dst.doc->insert(dst.doc->end(), Document::fragFromText(U"\n" + t), false);
                }
            } else {
                dst.doc->insert(dst.cur, f, false);
            }
            Pos a = src.bb, b = src.bk;
            if (lines && b == dst.doc->end() && a.p > 0) a = Pos{a.p - 1, (int)dst.doc->paras[a.p - 1].t.size()};
            dst.doc->erase(a, b);
            dst.cur = dst.doc->clamp(keep);
            dst.goalCol = -1;
            unmark();
            return;
        }
        insertBlockCopy(dst, f, lines);
        if (move) {
            eraseBlockIn(src);
            unmark();
        }
    }
    // Alt-C / Alt-M with a column block: the column goes in at the cursor column
    void copyColumn(bool move) {
        Editor& src = *blkEd;
        Editor& dst = E();
        std::u32string t = columnText();
        int p0, p1, c0, c1;
        colBounds(src, p0, p1, c0, c1);
        dst.ensureLayout();
        int line = dst.cur.p, col = dst.lay.colOf(*dst.doc, dst.cur);
        bool same = src.doc == dst.doc;
        if (move) {
            if (same && line >= p0 && line <= p1 && col > c0 && col < c1) {
                errorMsg("Cannot move a block into itself.");
                return;
            }
            withColumn([](Editor& e) {
                e.colDelete();
                return true;
            });
            // the cursor's column moves left if the block was before it on its line
            if (same && line >= p0 && line <= p1 && col >= c1) col -= c1 - c0;
            dst.ensureLayout();
            dst.cur = dst.doc->clamp(Pos{line, dst.offsetForCol(line, col)});
        }
        Pos keep = dst.cur;
        dst.colPaste(t);
        dst.cur = dst.doc->clamp(keep);
        dst.selOn = false;
        dst.goalCol = -1;
        if (move) unmark();  // a copied block stays marked, as with the other block types
    }
    void deleteBlock() {
        if (!needBlock()) return;
        fixBlock();
        if (blk == BK_COL) {
            withColumn([](Editor& e) {
                e.colDelete();
                return true;
            });
            unmark();
            return;
        }
        eraseBlockIn(*blkEd);
        unmark();
    }
    // Shift-F7 / Shift-F8: shift the block's lines (or the current line)
    void shiftBlock(bool right) {
        Editor& e = E();
        if (blk == BK_COL && haveBlock() && blkEd == &e) {  // the text from the block's left edge
            int p0, p1, c0, c1;
            colBounds(e, p0, p1, c0, c1);
            e.beginEdit(0, p0, p1);
            for (int p = p0; p <= p1; ++p) {
                e.ensureLayout();
                auto& t = e.doc->paras[p].t;
                int o = e.offsetForCol(p, c0);
                if (o >= (int)t.size()) continue;
                if (right) {
                    std::u32string ins = realTabs ? U"\t" : std::u32string(tabs, U' ');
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
        int p0 = e.cur.p, p1 = e.cur.p;
        if (haveBlock() && blkEd == &e) {
            p0 = e.bb.p;
            p1 = e.bk.p;
            if (e.bk.o == 0 && p1 > p0) --p1;
        }
        e.beginEdit(0, p0, p1);
        for (int p = p0; p <= p1; ++p) {
            auto& t = e.doc->paras[p].t;
            if (right) {
                if (t.empty()) continue;
                std::u32string ins = realTabs ? U"\t" : std::u32string(tabs, U' ');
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
    void caseBlock(bool up) {
        if (!needBlock()) return;
        fixBlock();
        Editor& e = *blkEd;
        if (blk == BK_COL) {  // each line's part inside the rectangle
            int p0, p1, c0, c1;
            colBounds(e, p0, p1, c0, c1);
            e.beginEdit(0, p0, p1);
            for (int p = p0; p <= p1; ++p) {
                auto& t = e.doc->paras[p].t;
                int a = e.offsetForCol(p, c0), b = e.offsetForCol(p, c1);
                for (int i = a; i < b && i < (int)t.size(); ++i) {
                    char32_t c = t[i].c;
                    if (c < 0x10000) t[i].c = up ? (char32_t)towupper((wint_t)c) : (char32_t)towlower((wint_t)c);
                }
            }
            e.doc->touchParas(p0, p1);
            return;
        }
        e.beginEdit(0, e.bb.p, e.bk.p);
        for (int p = e.bb.p; p <= e.bk.p && p < (int)e.doc->paras.size(); ++p) {
            auto& t = e.doc->paras[p].t;
            int s0 = p == e.bb.p ? e.bb.o : 0, s1 = p == e.bk.p ? e.bk.o : (int)t.size();
            for (int i = s0; i < s1 && i < (int)t.size(); ++i) {
                char32_t c = t[i].c;
                if (c < 0x10000) t[i].c = up ? (char32_t)towupper((wint_t)c) : (char32_t)towlower((wint_t)c);
            }
        }
        e.doc->touchParas(e.bb.p, std::min(e.bk.p, (int)e.doc->paras.size() - 1));
    }
    // grey + / grey -: the block (or the current line) to the scrap
    void scrap(bool cut) {
        Editor& e = E();
        if (haveBlock() && blkEd == &e && blk == BK_COL) {
            fixBlock();
            withColumn([this, cut](Editor& e) {
                if (cut) A.cut(e);
                else A.copy(e);
                return cut;
            });
            unmark();
            say(cut ? U("Column block cut to scrap.") : U("Column block copied to scrap."));
            return;
        }
        if (haveBlock() && blkEd == &e) {
            fixBlock();
            A.copy(e);
            if (cut) eraseBlockIn(e);
            unmark();
            say(cut ? U("Block cut to scrap.") : U("Block copied to scrap."));
            return;
        }
        int np = (int)e.doc->paras.size();
        bool hadBlk = e.bbSet;
        Pos ob = e.bb, ok = e.bk;
        e.bb = Pos{e.cur.p, 0};
        e.bk = e.cur.p + 1 < np ? Pos{e.cur.p + 1, 0} : e.doc->end();
        e.bbSet = e.bkSet = true;
        e.selOn = false;
        if (e.blockValid()) {
            A.copy(e);
            if (cut) e.delLine();
            say(cut ? U("Line cut to scrap.") : U("Line copied to scrap."));
        }
        e.bb = ob;
        e.bk = ok;
        e.bbSet = e.bkSet = hadBlk;
    }
    void paste() {
        Editor& e = E();
        if (e.bbSet && blkEd != &e) e.bbSet = e.bkSet = false;
        A.paste(e);
    }

    // ================================================================== movement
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
    void windowEdge(bool bottom) {
        Editor& e = E();
        e.ensureLayout();
        int rows = textRows(), n = (int)e.lay.lines.size();
        int li = bottom ? std::min(n - 1, e.top + rows - 1) : e.top;
        e.moveTo(e.lay.posAt(*e.doc, li, e.curCol()), false, true);
        noScroll = true;
    }
    void gotoLine(int n) {
        Editor& e = E();
        n = std::clamp(n, 1, (int)e.doc->paras.size());
        e.moveTo(Pos{n - 1, 0}, false);
    }
    // ^Q[ / ^Q]: to the partner of the bracket at (or just before) the cursor
    void matchBracket() {
        Editor& e = E();
        Pos br, m;
        if (!::matchBracket(*e.doc, e.cur, br, m)) {
            errorMsg("Match not found.");
            return;
        }
        e.moveTo(m, false);
    }

    // ================================================================== search
    struct FindOptsQ {
        bool back = false, global = false, ignore = false, words = false, noPrompt = false, regex = false;
    };
    FindOptsQ parseOpts(const std::u32string& o) {
        FindOptsQ f;
        f.regex = A.set.regexSearch;  // the RetroWrite setting turns X on by default
        for (char32_t c : upper(o)) {
            if (c == U'B') f.back = true;
            if (c == U'G') f.global = true;
            if (c == U'I') f.ignore = true;
            if (c == U'W') f.words = true;
            if (c == U'N') f.noPrompt = true;
            if (c == U'X') f.regex = true;
        }
        return f;
    }
    void findPrompt() {
        ask(U("Search for: "), lastFind, [this](const std::u32string& v) {
            if (v.empty()) return;
            lastFind = v;
            ask(U("Options [BGIWX]: "), lastOpts, [this](const std::u32string& o) {
                lastOpts = o;
                FindOptsQ f = parseOpts(o);
                Editor& e = E();
                if (f.global) e.moveTo(f.back ? e.doc->end() : Pos{0, 0}, false);
                doFind(false);
            });
        });
    }
    void setFind(Editor& e, const FindOptsQ& f) {
        e.find.text = lastFind;
        e.find.repl = lastRepl;
        e.find.matchCase = !f.ignore;
        e.find.wholeWord = f.words;
        e.find.backward = f.back;
        e.find.regex = f.regex;
    }
    bool doFind(bool again) {
        Editor& e = E();
        if (lastFind.empty()) {
            errorMsg("No previous search.");
            return false;
        }
        FindOptsQ f = parseOpts(lastOpts);
        setFind(e, f);
        Pos start = e.cur;
        e.selOn = false;
        if (again && !f.back) {
            int len = (int)e.doc->paras[e.cur.p].t.size();
            if (e.cur.o < len) ++e.cur.o;
            else if (e.cur.p + 1 < (int)e.doc->paras.size()) e.cur = Pos{e.cur.p + 1, 0};
        }
        if (!e.findNext()) {
            e.selOn = false;
            e.cur = start;
            if (!e.find.error.empty()) errorMsg(e.find.error + U(": ") + lastFind);
            else errorMsg(U("'") + lastFind + U("' not found."));
            return false;
        }
        // cursor on the start of the match, match highlighted until the next key
        Pos a, b;
        e.selRange(a, b);
        e.anchor = b;
        e.cur = a;
        e.selOn = true;
        e.selSticky = false;
        e.goalCol = -1;
        foundHit = true;
        return true;
    }
    void replacePrompt() {
        ask(U("Search for: "), lastFind, [this](const std::u32string& v) {
            if (v.empty()) return;
            lastFind = v;
            ask(U("Replace with: "), lastRepl, [this](const std::u32string& r) {
                lastRepl = r;
                ask(U("Options [BGINWX]: "), lastOpts, [this](const std::u32string& o) {
                    lastOpts = o;
                    doReplace();
                });
            });
        });
    }
    void doReplace() {
        Editor& e = E();
        FindOptsQ f = parseOpts(lastOpts);
        setFind(e, f);
        e.selOn = false;
        if (f.global) e.moveTo(f.back ? e.doc->end() : Pos{0, 0}, false);
        auto count = std::make_shared<int>(0);
        auto finish = [this, count]() {
            E().selOn = false;
            foundHit = false;
            if (*count == 0 && !E().find.error.empty()) errorMsg(E().find.error + U(": ") + lastFind);
            else if (*count == 0) errorMsg(U("'") + lastFind + U("' not found."));
            else say(itou(*count) + U(" change(s) made."));
        };
        if (f.noPrompt) {
            while (e.findNext()) {
                e.replaceCurrent();
                ++*count;
            }
            finish();
            return;
        }
        auto step = std::make_shared<std::function<void()>>();
        *step = [this, count, step, finish]() {
            Editor& e = E();
            if (!e.findNext()) {
                finish();
                return;
            }
            foundHit = true;
            askKey(U("Replace (Yes/No/Only/Rest/Quit): "), [this, count, step, finish](char32_t c) {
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
                } else if (c == U'O') {
                    e.replaceCurrent();
                    ++*count;
                    finish();
                } else if (c == U'R') {
                    e.replaceCurrent();
                    ++*count;
                    while (e.findNext()) {
                        e.replaceCurrent();
                        ++*count;
                    }
                    finish();
                } else if (c == U'Q') {
                    finish();
                } else {
                    (*step)();
                }
            });
            pr.onCancel = finish;
        };
        (*step)();
    }

    // ================================================================== files
    void editFile() {
        askFile(U("File(s) to edit: "), [this](const std::wstring& p) {
            if (marking) fixBlock();
            if (!openPath(p)) return;
            if (!fileExists(E().doc->path)) say(U("New file: ") + docName(E(), true));
        });
        auto inner = pr.onText;
        pr.onText = [this, inner](const std::u32string& v) {
            if (v.empty()) {
                newFile();
                return;
            }
            if (inner) inner(v);
        };
    }
    void newFile() {
        if (marking) fixBlock();
        A.newDoc();
        say(U("New file: NONAME"));
    }
    void nextFile(int d) {
        int n = (int)A.eds.size();
        if (n < 2) {
            say(U("Only one file loaded."));
            return;
        }
        if (marking) fixBlock();
        A.selectDoc((A.curEd + d + n) % n);
    }
    void saveFile(std::function<void()> then = nullptr) {
        Editor& e = E();
        if (e.doc->path.empty()) {
            askFile(U("Save file as: "), [this, then](const std::wstring& p) {
                if (saveTo(p)) {
                    say(U("Saved ") + docName(E(), true));
                    if (then) then();
                }
            });
            return;
        }
        if (saveTo(L"")) {
            say(U("Saved ") + docName(e, true));
            if (then) then();
        }
    }
    void saveAs() {
        Editor& e = E();
        askFile(U("Save file as: "), [this](const std::wstring& p) {
            if (saveTo(p)) say(U("Saved ") + docName(E(), true));
        }, e.doc->path.empty() ? U"" : fromW(e.doc->path));
    }
    void quitFile() {
        if (A.eds.size() == 1) {
            exitCheck();
            return;
        }
        Editor* gone = &A.ed();
        if (blkEd && A.primaryOf(blkEd) == gone) unmark();
        closeCurrent([this]() {
            syncWins();  // closing the file also closed its views
        });
    }
    void saveQuit() {
        saveFile([this]() {
            if (A.eds.size() == 1) {
                A.quit();
                return;
            }
            quitFile();
        });
    }
    void saveAllExit() {
        for (int i = 0; i < (int)A.eds.size(); ++i) {
            if (!A.eds[i]->doc->dirty) continue;
            A.selectDoc(i);
            saveFile([this]() { saveAllExit(); });
            return;
        }
        A.quit();
    }
    void insertFile() {
        askFile(U("File to insert: "), [this](const std::wstring& p) {
            std::wstring err;
            if (!A.insertFile(E(), p, err)) errorMsg(fromW(err));
        });
    }
    void renameFile() {
        Editor& e = E();
        askFile(U("New filename: "), [this](const std::wstring& p) {
            Editor& e = E();
            e.doc->path = p;
            e.doc->fmt = FMT_TXT;
            e.doc->dirty = true;
        }, e.doc->path.empty() ? U"" : fromW(e.doc->path));
    }
    void writeBlock() {
        if (!needBlock()) return;
        fixBlock();
        askFile(U("Write block to file: "), [this](const std::wstring& p) {
            if (!haveBlock()) return;
            Editor& e = *blkEd;
            Editor tmp(std::make_unique<Document>());
            if (blk == BK_COL) tmp.doc->paras = Document::fragFromText(columnText() + U"\n");
            else tmp.doc->paras = e.doc->extract(e.bb, e.bk);
            tmp.doc->textEnc = e.doc->textEnc;
            tmp.doc->bom = e.doc->bom;
            tmp.doc->eol = e.doc->eol;
            tmp.doc->finalNewline = false;
            std::wstring err;
            if (!A.save(tmp, p, err, FMT_TXT, ENC_AUTO, true)) errorMsg(fromW(err));
            else say(U("Block written to ") + fromW(fileNameOf(p)));
        });
    }
    void reloadFile() {
        Editor& e = E();
        if (e.doc->path.empty()) {
            errorMsg("File has no name.");
            return;
        }
        auto go = [this]() {
            std::wstring err;
            unmark();
            if (!A.reload(E(), ENC_AUTO, err)) errorMsg(fromW(err));
            else say(U("File reloaded from disk."));
        };
        if (!e.doc->dirty) {
            go();
            return;
        }
        askKey(U("Discard changes and reload (Y/N)? "), [go](char32_t c) {
            if (c == U'Y') go();
        });
    }
    void toggleFollow() {
        Editor& e = E();
        if (e.doc->path.empty()) {
            errorMsg("File has no name.");
            return;
        }
        bool on = !e.doc->follow;
        if (on && e.doc->dirty) {
            errorMsg("Save the file before following it.");
            return;
        }
        A.setFollow(e, on);
        say(on ? U("Following the file (it reloads as it grows).") : U("Follow off."));
    }
    void printBlock() {
        if (!needBlock()) return;
        fixBlock();
        Editor& e = *blkEd;
        Editor tmp(std::make_unique<Document>());
        if (blk == BK_COL) tmp.doc->paras = Document::fragFromText(columnText());
        else tmp.doc->paras = e.doc->extract(e.bb, e.bk);
        std::wstring err;
        if (!A.print(tmp, 0, 0, true, err) && !err.empty()) errorMsg(fromW(err));
    }

    // ================================================================== macros
    void loadKeyMacros() {
        keyMacros.clear();
        for (const auto& n : A.macroNames())
            if (n.size() > 3 && upper(n.substr(0, 3)) == U"QE_") keyMacros.insert(upper(n));
    }
    void stopRecording() {
        recording = false;
        A.macroStop();
        lastMacro = upper(recName);
        loadKeyMacros();
        say(U("Macro recorded and saved."));
    }
    void recordKey() {  // ^M
        if (recording) {
            stopRecording();
            return;
        }
        assigning = true;
    }
    void openMacros() {
        macList = A.macroNames();
        if (macList.empty()) {
            errorMsg("No macros recorded.  ^M records one.");
            return;
        }
        modal = MD_MACROS;
        macSel = std::clamp(macSel, 0, (int)macList.size() - 1);
    }
    void drawMacros(Screen& s) {
        int n = (int)macList.size();
        int w = std::min(W - 4, 60), rows = std::clamp(n, 1, std::max(1, H - 6));
        int h = rows + 2;
        int x = (W - w) / 2, y = 2;
        s.fill(x, y, w, h, U' ', qMenu);
        s.box(x, y, w, h, qMenu, false);
        s.text(x + 2, y, " Macros: <Enter> play, <Del> delete, <Esc> cancel ", qMenu, w - 4);
        macSel = std::clamp(macSel, 0, std::max(0, n - 1));
        if (macSel < macTop) macTop = macSel;
        if (macSel >= macTop + rows) macTop = macSel - rows + 1;
        for (int r = 0; r < rows && macTop + r < n; ++r) {
            int i = macTop + r;
            std::u32string line = U" " + macroLabel(macList[i]);
            if ((int)line.size() > w - 4) line.resize(w - 4);
            line.resize(w - 4, U' ');
            s.text(x + 2, y + 1 + r, line, i == macSel ? qMenuSel : qMenu);
        }
        shadow(s, x, y, w, h);
    }
    void shadow(Screen& s, int x, int y, int w, int h) {
        for (int j = y + 1; j <= y + h; ++j)
            if (x + w < W && j < H) s.attr(x + w, j, AT(DARKGRAY, BLACK));
        for (int i = x + 1; i <= x + w && i < W; ++i)
            if (y + h < H) s.attr(i, y + h, AT(DARKGRAY, BLACK));
    }

    // ================================================================== compiling (Run menu)
    void compile(int what) {
        if (marking) fixBlock();
        buildWhat = what;
        if (!A.runBuild(A.ed(), what)) {  // A.notice says why
            msgErr = true;
            A.beep();
            return;
        }
        buildWatch = true;
        say(what == App::RUN_RUN ? U("Running ") + docName(E(), false) + U("...") : U("Compiling ") + docName(E(), false) + U("..."));
    }
    std::vector<int> errList() const {  // what ^F8 steps through (as A.runNext)
        const auto& M = A.run.msgs;
        bool important = false;
        for (const auto& m : M)
            if (!m.file.empty() && m.kind >= 1) important = true;
        std::vector<int> v;
        for (int i = 0; i < (int)M.size(); ++i)
            if (!M[i].file.empty() && (!important || M[i].kind >= 1)) v.push_back(i);
        return v;
    }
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
        std::u32string where = U(" (L ") + itou(m.line) + U("): ");
        if (pos < (int)L.size()) msg = kind + itou(pos + 1) + U(" of ") + itou((long long)L.size()) + where + errText(m.text);
        else msg = errText(m.text);
        msgErr = m.kind == 2;
    }
    void checkBuild() {
        if (!buildWatch || A.run.running) return;
        buildWatch = false;
        std::u32string note = A.notice;
        A.notice.clear();
        if (!errList().empty() && buildWhat != App::RUN_RUN) {
            int i = A.runNext(1);
            A.notice.clear();
            if (i >= 0) {
                if (marking) fixBlock();
                showError(i);
                A.beep();
                return;
            }
        }
        if (A.run.exitCode == 0) {
            msg = buildWhat == App::RUN_COMPILE ? U("Compile successful.") : note.empty() ? U("Done.") : note + U(".");
            msgErr = false;
        } else {
            msg = note.empty() ? U("Compile failed.") : note;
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
        if (i < 0) errorMsg(dir > 0 ? "No more errors." : "No previous error.");
        else {
            if (marking) fixBlock();
            showError(i);
        }
    }
    void openErrs() {
        if (A.run.msgs.empty()) {
            errorMsg(A.run.output.empty() ? "No errors." : "No error messages (Run, Output window shows the output).");
            return;
        }
        modal = MD_ERRS;
        errSel = std::max(0, A.run.cur);
    }
    void drawErrs(Screen& s) {
        const auto& M = A.run.msgs;
        int n = (int)M.size();
        if (!n) {
            modal = MD_NONE;
            return;
        }
        int w = std::min(W - 4, 76), rows = std::clamp(n, 1, std::max(1, H - 6));
        int h = rows + 2;
        int x = (W - w) / 2, y = 2;
        s.fill(x, y, w, h, U' ', qMenu);
        s.box(x, y, w, h, qMenu, false);
        s.text(x + 2, y, " Errors: <Enter> go to, <Esc> cancel ", qMenu, w - 4);
        errSel = std::clamp(errSel, 0, n - 1);
        if (errSel < errTop) errTop = errSel;
        if (errSel >= errTop + rows) errTop = errSel - rows + 1;
        for (int r = 0; r < rows && errTop + r < n; ++r) {
            int i = errTop + r;
            const App::RunMsg& m = M[i];
            std::u32string line = m.file.empty() ? U(" ") : U(" ") + fromW(fileNameOf(m.file)) + U(" ") + itou(m.line) + U(": ");
            line += errText(m.text);
            if ((int)line.size() > w - 4) line.resize(w - 4);
            line.resize(w - 4, U' ');
            s.text(x + 2, y + 1 + r, line, i == errSel ? qMenuSel : m.kind == 2 ? qMenuHot : qMenu);
        }
        shadow(s, x, y, w, h);
    }

    // ================================================================== Extra menu
    void trackChanges() {
        Editor& e = E();
        bool on = !e.tracking();
        e.setTracking(on);
        say(on ? U("Track changes on.") : U("Track changes off."));
    }
    void nextChange() {
        if (marking) fixBlock();
        unmark();
        if (!E().nextRevision(1)) errorMsg(E().revisionCount() ? "No more changes." : "No changes in this file.");
        else say(U("Change found: Esc, Extra, Accept / Reject."));
    }
    void acceptChange(bool reject) {
        Editor& e = E();
        unmark();
        int n = reject ? e.rejectRevisions(false) : e.acceptRevisions(false);
        e.selOn = false;
        if (!n) errorMsg("No change at the cursor.");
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
    // Glossary: a marked block becomes an entry; else the word before the cursor expands, else
    // a name is asked for (Up/Down walk the entries)
    void glossary() {
        Editor& e = E();
        if (haveBlock() && blk != BK_COL) {
            fixBlock();
            ask(U("Glossary name for the block: "), U(""), [this](const std::u32string& v) {
                if (v.empty() || !haveBlock()) return;
                A.glossaryDefine(v, blkEd->doc->extract(blkEd->bb, blkEd->bk));
                unmark();
                say(U("Glossary entry ") + v + U(" defined."));
            });
            return;
        }
        if (A.glossaryExpand(e)) return;
        auto names = std::make_shared<std::vector<std::u32string>>(A.glossaryNames());
        if (names->empty()) {
            errorMsg("No glossary entries: mark a block and choose Glossary to make one.");
            return;
        }
        ask(U("Glossary entry: "), (*names)[0], [this](const std::u32string& v) {
            if (!v.empty() && !A.glossaryInsert(E(), v)) errorMsg(U("'") + v + U("' not found."));
        });
        auto idx = std::make_shared<int>(0);
        pr.onArrow = [this, names, idx](int d) {
            int n = (int)names->size();
            *idx = (*idx + (d < 0 ? n - 1 : 1)) % n;
            pr.input = (*names)[*idx];
            pr.icur = (int)pr.input.size();
            pr.fresh = false;
        };
    }

    // ================================================================== commands
    void run(int cmd) {
        Editor& e = E();
        switch (cmd) {
            case C_NEXT: nextFile(1); break;
            case C_PREV: nextFile(-1); break;
            case C_LIST: openList(); break;
            case C_EDIT: editFile(); break;
            case C_NEWFILE: newFile(); break;
            case C_INSFILE: insertFile(); break;
            case C_RENAME: renameFile(); break;
            case C_SAVE: saveFile(); break;
            case C_SAVEAS: saveAs(); break;
            case C_SAVEQUIT: saveQuit(); break;
            case C_QUITFILE: quitFile(); break;
            case C_WRITEBLK: writeBlock(); break;
            case C_RELOAD: reloadFile(); break;
            case C_FOLLOW: toggleFollow(); break;
            case C_DOS:
                ask(U("Execute DOS command: "), U(""), [this](const std::u32string& v) {
                    A.runCommand(v.empty() ? L"echo Type EXIT to close this window." : toW(v));
                });
                break;
            case C_MARKCHAR: markKey(BK_CHAR); break;
            case C_MARKLINE: markKey(BK_LINE); break;
            case C_MARKCOL: markKey(BK_COL); break;
            case C_UNMARK: unmark(); break;
            case C_COPYBLK: copyBlock(false); break;
            case C_MOVEBLK: copyBlock(true); break;
            case C_DELBLK: deleteBlock(); break;
            case C_SHIFTL: shiftBlock(false); break;
            case C_SHIFTR: shiftBlock(true); break;
            case C_UPPER: caseBlock(true); break;
            case C_LOWER: caseBlock(false); break;
            case C_SCRAPCOPY: scrap(false); break;
            case C_SCRAPCUT: scrap(true); break;
            case C_SCRAPPASTE: paste(); break;
            case C_FIND: findPrompt(); break;
            case C_REPLACE: replacePrompt(); break;
            case C_AGAIN: doFind(true); break;
            case C_GOTO:
                ask(U("Go to line: "), U(""), [this](const std::u32string& v) {
                    int n = std::atoi(toUtf8(v).c_str());
                    if (n > 0) gotoLine(n);
                });
                break;
            case C_MARKER:
                askKey(U("Place marker (0-9): "), [this](char32_t c) {
                    if (c >= U'0' && c <= U'9') placeMarker((int)(c - U'0'));
                });
                break;
            case C_GOMARKER:
                askKey(U("Go to marker (0-9): "), [this](char32_t c) {
                    if (c >= U'0' && c <= U'9') gotoMarker((int)(c - U'0'));
                });
                break;
            case C_MATCH: matchBracket(); break;
            case C_PRINT: printDoc(true); break;
            case C_PRINTBLK: printBlock(); break;
            case C_PDF:
                askFile(U("PDF file: "), [this](const std::wstring& p) {
                    if (pdfTo(p)) say(U("PDF written."));
                });
                break;
            case C_PRINTSETUP: A.printerSetup(); break;
            case C_RECORD: recordKey(); break;
            case C_PLAYLAST:
                if (recording) errorMsg("Can't play a macro while recording.");
                else if (lastMacro.empty() || !A.macroPlay(lastMacro)) errorMsg("No macro recorded.");
                break;
            case C_PLAYMAC: openMacros(); break;
            case C_CLEARMAC:
                if (keyMacros.empty()) {
                    errorMsg("No key macros.");
                    break;
                }
                askKey(U("Delete all ") + itou((long long)keyMacros.size()) + U(" key macros (Y/N)? "), [this](char32_t c) {
                    if (c != U'Y') return;
                    for (const auto& n : A.macroNames())
                        if (n.size() > 3 && upper(n.substr(0, 3)) == U"QE_") A.macroDelete(n);
                    loadKeyMacros();
                    lastMacro.clear();
                    say(U("Key macros cleared."));
                });
                break;
            case C_COMPILE: compile(App::RUN_COMPILE); break;
            case C_RUNPROG: compile(App::RUN_RUN); break;
            case C_BUILDRUN: compile(App::RUN_BUILDRUN); break;
            case C_NEXTERR: nextError(1); break;
            case C_PREVERR: nextError(-1); break;
            case C_ERRLIST: openErrs(); break;
            case C_OUTPUT: A.openRunOutput(); break;
            case C_STOPRUN:
                if (!A.run.running) errorMsg("Nothing is running.");
                else A.runStop();
                break;
            case C_TRACK: trackChanges(); break;
            case C_NEXTCHG: nextChange(); break;
            case C_ACCEPT: acceptChange(false); break;
            case C_REJECT: acceptChange(true); break;
            case C_COMMENT: comment(); break;
            case C_REVISIONS: A.openRevisions(A.ed()); break;
            case C_OUTLINE: A.openOutline(A.ed()); break;
            case C_PAGESETUP: A.openPageSetup(A.ed()); break;
            case C_MERGE: A.openMerge(A.ed()); break;
            case C_WORDCOUNT: A.openWordCount(); break;
            case C_GLOSSARY: glossary(); break;
            case C_BACKUP:
                ask(U("Backup every how many minutes (0 = off): "), itou(A.set.backupMinutes), [this](const std::u32string& v) {
                    int n = std::clamp(std::atoi(toUtf8(v).c_str()), 0, 999);
                    A.set.backupMinutes = n;
                    A.saveSettings();
                    say(n ? U("Timed backup every ") + itou(n) + U(" minutes.") : U("Timed backup off."));
                });
                break;
            case C_KEEPBAK:
                A.set.keepBak = !A.set.keepBak;
                A.saveSettings();
                say(A.set.keepBak ? U("Keep .BAK on: saving keeps the previous version.") : U("Keep .BAK off."));
                break;
            case C_SPLIT: {
                if (H / ((int)wins.size() + 1) < 3) {
                    errorMsg("Not enough room for another window.");
                    break;
                }
                zoomed = false;
                Win w;
                w.ed = A.newView(e);  // same file, its own cursor
                w.ed->leftCol = e.leftCol;
                wins.insert(wins.begin() + cw + 1, w);
                ++cw;
                break;
            }
            case C_NEXTWIN: switchWin((cw + 1) % (int)wins.size()); break;
            case C_PREVWIN: switchWin((cw + (int)wins.size() - 1) % (int)wins.size()); break;
            case C_ONEWIN: {
                while (wins.size() > 1) dropWin(cw == 0 ? 1 : 0);
                zoomed = false;
                break;
            }
            case C_CLOSEWIN:
                if (wins.size() < 2) {
                    errorMsg("Only one window.");
                    break;
                }
                {
                    int i = cw;
                    cw = std::min(cw, (int)wins.size() - 2);
                    dropWin(i);
                }
                selectFileOf(wins[cw].ed);
                zoomed = false;
                break;
            case C_ZOOM:
                if (wins.size() < 2) say(U("Only one window."));
                else zoomed = !zoomed;
                break;
            case C_INSERT: e.overwrite = !e.overwrite; break;
            case C_INDENT:
                autoInd = !autoInd;
                A.setOpt("qe.indent", autoInd);
                break;
            case C_REALTABS:
                realTabs = !realTabs;
                A.setOpt("qe.realtabs", realTabs);
                say(realTabs ? U("Physical tabs on: Tab inserts a tab character.") : U("Physical tabs off: Tab inserts spaces."));
                break;
            case C_TABWIDTH:
                ask(U("Tab width: "), itou(tabs), [this](const std::u32string& v) {
                    int n = std::atoi(toUtf8(v).c_str());
                    if (n < 1 || n > 32) errorMsg("Tab width must be 1 to 32.");
                    else {
                        tabs = n;
                        A.setOpt("qe.tabs", n);
                    }
                });
                break;
            case C_UNDO:
                unmark();
                e.undo();
                break;
            case C_REDO:
                unmark();
                e.redo();
                break;
            case C_SYNTAX: {  // the look's own switch (overrides the RetroWrite setting)
                bool on = !colourOn();
                A.setOpt("qe.syntax", on);
                say(on ? U("Syntax colors on.") : U("Syntax colors off."));
                break;
            }
            case C_LINENUMS: {
                bool on = !lineNumsOn();
                A.setOpt("qe.lines", on);
                say(on ? U("Line numbers on.") : U("Line numbers off."));
                break;
            }
            case C_VERSION: say(U("QEdit Advanced v2.10 (RetroWrite look).  SemWare, Marietta GA.")); break;
            case C_HELP:
                modal = MD_HELP;
                helpTop = 0;
                break;
            case C_ADDLINE: {  // F2: new line below
                e.lineEnd(false);
                bool ai = e.autoIndent;
                e.autoIndent = false;
                e.newline();
                e.autoIndent = ai;
                break;
            }
            case C_INSLINE: {  // Alt-F2: new line above
                Pos home{e.cur.p, 0};
                e.moveTo(home, false);
                bool ai = e.autoIndent;
                e.autoIndent = false;
                e.newline();
                e.autoIndent = ai;
                e.moveTo(home, false);
                break;
            }
            case C_DUPLINE: {
                std::u32string t = e.doc->text(Pos{e.cur.p, 0}, Pos{e.cur.p, (int)e.doc->paras[e.cur.p].t.size()});
                e.beginEdit(0, e.cur.p, e.cur.p);
                Pos keep = e.cur;
                e.doc->insert(Pos{e.cur.p, (int)e.doc->paras[e.cur.p].t.size()}, Document::fragFromText(U"\n" + t), false);
                e.cur = Pos{keep.p + 1, keep.o};
                e.goalCol = -1;
                break;
            }
            case C_JOIN: {
                if (e.cur.p + 1 >= (int)e.doc->paras.size()) break;
                Pos keep = e.cur;
                e.moveTo(Pos{e.cur.p, (int)e.doc->paras[e.cur.p].t.size()}, false);
                e.del();
                e.moveTo(keep, false);
                break;
            }
            case C_SPLITLINE: {
                Pos keep = e.cur;
                bool ai = e.autoIndent;
                e.autoIndent = false;
                e.newline();
                e.autoIndent = ai;
                e.moveTo(keep, false);
                break;
            }
            case C_EXIT: exitCheck(); break;
            case C_SAVEALLEXIT: saveAllExit(); break;
            default: break;
        }
    }
    void placeMarker(int i) {
        Editor& e = E();
        e.marks[i] = e.cur;
        e.markSet[i] = true;
        say(U("Marker ") + itou(i) + U(" placed."));
    }
    void gotoMarker(int i) {
        Editor& e = E();
        if (!e.markSet[i]) {
            errorMsg(U("Marker ") + itou(i) + U(" not set."));
            return;
        }
        e.moveTo(e.marks[i], false);
    }

    // ================================================================== key groups
    void plainKey(const Key& k) {
        Editor& e = E();
        int rows = textRows();
        switch (k.vk) {
            case VK_LEFT: e.left(false); return;
            case VK_RIGHT: e.right(false); return;
            case VK_UP: e.up(false); return;
            case VK_DOWN: e.down(false); return;
            case VK_PRIOR: e.pageUp(rows, false); return;
            case VK_NEXT: e.pageDown(rows, false); return;
            case VK_HOME:
                if (repeat >= 2) windowEdge(false);
                else e.lineHome(false);
                return;
            case VK_END:
                if (repeat >= 2) {
                    windowEdge(true);
                    e.lineEnd(false);
                } else e.lineEnd(false);
                return;
            case VK_RETURN:
                eatChar = true;
                if (e.overwrite && e.cur.p + 1 < (int)e.doc->paras.size()) {
                    e.moveTo(Pos{e.cur.p + 1, 0}, false);
                    return;
                }
                e.newline();
                return;
            case VK_BACK: e.backspace(); eatChar = true; return;
            case VK_DELETE:
                if (k.shift) scrap(true);
                else e.del();
                return;
            case VK_INSERT:
                if (k.shift) paste();
                else e.overwrite = !e.overwrite;
                return;
            case VK_TAB: {
                eatChar = true;
                int col = e.curCol();
                if (k.shift) {
                    int target = std::max(0, ((col - 1) / tabs) * tabs);
                    e.ensureLayout();
                    e.moveTo(e.lay.posAt(*e.doc, e.lay.lineOf(e.cur), target), false);
                    return;
                }
                if (realTabs) e.typeChar(U'\t');
                else
                    for (int n = tabs - col % tabs; n > 0; --n) e.typeChar(U' ');
                return;
            }
            case VK_ADD: eatChar = true; scrap(false); return;
            case VK_SUBTRACT: eatChar = true; scrap(true); return;
            case VK_MULTIPLY: eatChar = true; paste(); return;
            case VK_ESCAPE: eatChar = true; openMenu(0); return;
            default: break;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int f = k.vk - FK(1) + 1;
            if (k.shift) {
                if (f == 7) run(C_SHIFTL);
                if (f == 8) run(C_SHIFTR);
                return;
            }
            switch (f) {
                case 1: run(C_HELP); break;
                case 2: run(C_ADDLINE); break;
                case 4: run(C_DUPLINE); break;
                case 6: e.delToLineEnd(); break;
                case 9: run(C_DOS); break;
                case 10: openMenu(0); break;
                default: break;
            }
        }
    }

    void ctrlKey(const Key& k) {
        Editor& e = E();
        int rows = textRows();
        if (!k.shift && k.vk >= FK(7) && k.vk <= FK(10)) {
            int f = k.vk - FK(1) + 1;
            run(f == 7 ? C_PREVERR : f == 8 ? C_NEXTERR : f == 9 ? C_COMPILE : C_ERRLIST);
            return;
        }
        if (k.shift && k.vk == 'U') {
            run(C_REDO);
            return;
        }
        switch (k.vk) {
            case VK_LEFT: e.wordLeft(false); return;
            case VK_RIGHT: e.wordRight(false); return;
            case VK_HOME: windowEdge(false); return;
            case VK_END: windowEdge(true); return;
            case VK_PRIOR: e.docHome(false); return;
            case VK_NEXT: e.docEnd(false); return;
            case VK_UP: scrollBy(-1); return;
            case VK_DOWN: scrollBy(1); return;
            case VK_INSERT: scrap(false); return;
            case VK_BACK: {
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
            case VK_RETURN: eatChar = true; run(C_ADDLINE); return;
            default: break;
        }
        switch (k.vk) {
            case 'E': e.up(false); break;
            case 'X': e.down(false); break;
            case 'S': e.left(false); break;
            case 'D': e.right(false); break;
            case 'A': e.wordLeft(false); break;
            case 'F': e.wordRight(false); break;
            case 'R': e.pageUp(rows, false); break;
            case 'C': e.pageDown(rows, false); break;
            case 'W': scrollBy(-1); break;
            case 'Z': scrollBy(1); break;
            case 'G': e.del(); break;
            case 'T': e.delWordRight(); break;
            case 'Y': e.delLine(); break;
            case 'V': e.overwrite = !e.overwrite; break;
            case 'N': run(C_SPLITLINE); break;
            case 'U': run(C_UNDO); break;
            case 'L': run(C_AGAIN); break;
            case 'J': run(C_GOTO); break;
            case 'M': run(C_RECORD); break;
            case 'K': case 'Q': case 'O': prefix = k.vk; break;
            default: break;
        }
    }

    void prefixKey(const Key& k) {
        int p = prefix;
        prefix = 0;
        eatChar = true;
        int c = k.vk;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (k.vk == VK_ESCAPE) return;
        if (p == 'K') {
            if (c >= '0' && c <= '9') {
                placeMarker(c - '0');
                return;
            }
            switch (c) {
                case 'B': startBlock(BK_CHAR); break;
                case 'K': fixBlock(); break;
                case 'L': markKey(BK_LINE); break;
                case 'C': run(C_COPYBLK); break;
                case 'V': run(C_MOVEBLK); break;
                case 'Y': run(C_DELBLK); break;
                case 'H': run(C_UNMARK); break;
                case 'R': run(C_INSFILE); break;
                case 'W': run(C_WRITEBLK); break;
                case 'S': run(C_SAVE); break;
                case 'X': case 'D': run(C_SAVEQUIT); break;
                case 'Q': run(C_QUITFILE); break;
                case 'E': run(C_EDIT); break;
                case 'N': run(C_NEXT); break;
                default: A.beep(); break;
            }
        } else if (p == 'Q') {
            if (c >= '0' && c <= '9') {
                gotoMarker(c - '0');
                return;
            }
            Editor& e = E();
            switch (c) {
                case 'S': e.lineHome(false); break;
                case 'D': e.lineEnd(false); break;
                case 'R': e.docHome(false); break;
                case 'C': e.docEnd(false); break;
                case 'E': windowEdge(false); break;
                case 'X': windowEdge(true); break;
                case 'Y': e.delToLineEnd(); break;
                case 'F': run(C_FIND); break;
                case 'A': run(C_REPLACE); break;
                case 'I': run(C_INDENT); break;
                case 'B':
                    if (haveBlock() && blkEd == &e) e.moveTo(e.bb, false);
                    break;
                case 'K':
                    if (haveBlock() && blkEd == &e) e.moveTo(e.bk, false);
                    break;
                case '[': case ']': case '{': case '}': case '(': case ')': case 0xDB: case 0xDD: run(C_MATCH); break;
                default: A.beep(); break;
            }
        } else if (p == 'O') {
            switch (c) {
                case 'H': run(C_SPLIT); break;
                case 'N': run(C_NEXTWIN); break;
                case 'P': run(C_PREVWIN); break;
                case 'O': run(C_ONEWIN); break;
                case 'C': run(C_CLOSEWIN); break;
                case 'Z': run(C_ZOOM); break;
                default: A.beep(); break;
            }
        }
    }

    void altKey(const Key& k) {
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int f = k.vk - FK(1) + 1;
            if (f == 2) run(C_INSLINE);
            if (f == 9) run(C_RUNPROG);
            return;
        }
        switch (k.vk) {
            case '0': run(C_LIST); break;
            case 'A': run(C_MARKCHAR); break;
            case 'C': run(C_COPYBLK); break;
            case 'E': run(C_EDIT); break;
            case 'G': run(C_DELBLK); break;
            case 'J': run(C_JOIN); break;
            case 'K': run(C_MARKCOL); break;
            case 'L': run(C_MARKLINE); break;
            case 'M': run(C_MOVEBLK); break;
            case 'N': run(C_NEXT); break;
            case 'O': run(C_RENAME); break;
            case 'P': run(C_PREV); break;
            case 'R': run(C_INSFILE); break;
            case 'S': run(C_SPLITLINE); break;
            case 'U': run(C_UNMARK); break;
            case 'W': run(C_WRITEBLK); break;
            case 'X': run(C_EXIT); break;
            default: break;
        }
    }

    // ================================================================== menu
    void openMenu(int m) {
        modal = MD_MENU;
        menuSel = m;
        itemSel = firstItem(m);
    }
    int firstItem(int m) const {
        const auto& it = menus()[m].items;
        for (int i = 0; i < (int)it.size(); ++i)
            if (it[i].text) return i;
        return 0;
    }
    int menuX(int m) const {
        int x = 2;
        for (int i = 0; i < m; ++i) x += (int)strlen(menus()[i].title) + 3;
        return x;
    }
    void drawMenu(Screen& s) {
        const auto& ms = menus();
        s.fill(0, 0, W, 1, U' ', qMenu);
        for (int i = 0; i < (int)ms.size(); ++i) {
            int x = menuX(i);
            bool sel = i == menuSel;
            s.put(x - 1, 0, U' ', sel ? qMenuSel : qMenu);
            s.text(x, 0, ms[i].title, sel ? qMenuSel : qMenu);
            s.put(x, 0, (char32_t)ms[i].title[0], sel ? qMenuSelHot : qMenuHot);
            s.put(x + (int)strlen(ms[i].title), 0, U' ', sel ? qMenuSel : qMenu);
        }
        const auto& items = ms[menuSel].items;
        int w = 0;
        for (const auto& it : items)
            if (it.text) w = std::max(w, (int)strlen(it.text) + (int)strlen(it.key) + 4);
        w += 2;
        int h = (int)items.size() + 2;
        int x = std::min(menuX(menuSel) - 2, W - w);
        x = std::max(0, x);
        s.fill(x, 1, w, h, U' ', qMenu);
        s.box(x, 1, w, h, qMenu, false);
        for (int i = 0; i < (int)items.size(); ++i) {
            int y = 2 + i;
            if (!items[i].text) {
                s.put(x, y, 0x251C, qMenu);
                for (int j = 1; j < w - 1; ++j) s.put(x + j, y, 0x2500, qMenu);
                s.put(x + w - 1, y, 0x2524, qMenu);
                continue;
            }
            bool sel = i == itemSel;
            uint8_t a = sel ? qMenuSel : qMenu;
            s.fill(x + 1, y, w - 2, 1, U' ', a);
            s.text(x + 2, y, items[i].text, a);
            s.put(x + 2, y, (char32_t)items[i].text[0], sel ? qMenuSelHot : qMenuHot);
            int kl = (int)strlen(items[i].key);
            s.text(x + w - 2 - kl, y, items[i].key, sel ? qMenuSel : qMenuKey);
        }
        // shadow
        for (int j = 2; j <= h; ++j)
            if (x + w < W) s.attr(x + w, j, AT(DARKGRAY, BLACK));
        for (int i = x + 1; i <= x + w && i < W; ++i) s.attr(i, 1 + h, AT(DARKGRAY, BLACK));
    }
    void menuKey(const Key& k) {
        const auto& ms = menus();
        const auto& items = ms[menuSel].items;
        int n = (int)items.size();
        auto step = [&](int d) {
            for (int t = 0; t < n; ++t) {
                itemSel = (itemSel + d + n) % n;
                if (items[itemSel].text) break;
            }
        };
        switch (k.vk) {
            case VK_ESCAPE: case VK_F1 + 9:
                modal = MD_NONE;
                return;
            case VK_LEFT:
                menuSel = (menuSel + (int)ms.size() - 1) % (int)ms.size();
                itemSel = firstItem(menuSel);
                return;
            case VK_RIGHT:
                menuSel = (menuSel + 1) % (int)ms.size();
                itemSel = firstItem(menuSel);
                return;
            case VK_UP: step(-1); return;
            case VK_DOWN: step(1); return;
            case VK_HOME: itemSel = firstItem(menuSel); return;
            case VK_END:
                itemSel = n - 1;
                if (!items[itemSel].text) step(-1);
                return;
            case VK_RETURN: {
                int cmd = items[itemSel].cmd;
                modal = MD_NONE;
                run(cmd);
                return;
            }
            default:
                eatChar = false;  // letters arrive through onChar
                return;
        }
    }
    void menuChar(char32_t c) {
        char32_t u = upc(c);
        const auto& ms = menus();
        const auto& items = ms[menuSel].items;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].text && (char32_t)toupper((unsigned char)items[i].text[0]) == u) {
                modal = MD_NONE;
                run(items[i].cmd);
                return;
            }
        for (int i = 0; i < (int)ms.size(); ++i)
            if ((char32_t)ms[i].title[0] == u) {
                menuSel = i;
                itemSel = firstItem(i);
                return;
            }
    }

    // ================================================================== file list / help
    void openList() {
        modal = MD_LIST;
        listSel = A.curEd;
        listTop = 0;
    }
    void drawList(Screen& s) {
        int n = (int)A.eds.size();
        int w = std::min(W - 4, 72), rows = std::clamp(n, 1, std::max(1, H - 6));
        int h = rows + 2;
        int x = (W - w) / 2, y = 2;
        s.fill(x, y, w, h, U' ', qMenu);
        s.box(x, y, w, h, qMenu, false);
        s.text(x + 2, y, " Files loaded: <Enter> edit, <Esc> cancel ", qMenu);
        listSel = std::clamp(listSel, 0, n - 1);
        if (listSel < listTop) listTop = listSel;
        if (listSel >= listTop + rows) listTop = listSel - rows + 1;
        for (int r = 0; r < rows && listTop + r < n; ++r) {
            int i = listTop + r;
            Editor& e = *A.eds[i];
            std::u32string line = std::u32string(1, e.doc->dirty ? U'*' : U' ') + docName(e, true);
            if ((int)line.size() > w - 4) line = U"..." + line.substr(line.size() - (w - 7));
            line.resize(w - 4, U' ');
            s.text(x + 2, y + 1 + r, line, i == listSel ? qMenuSel : qMenu);
        }
    }
    int helpN() const { return (int)(sizeof kHelp / sizeof kHelp[0]); }
    int helpRows() const { return std::max(1, std::min(H, helpN() + 2) - 2); }
    int helpMax() const { return std::max(0, helpN() - helpRows()); }
    void drawHelp(Screen& s) {
        int h = std::min(H, helpN() + 2);
        s.fill(0, 0, W, H, U' ', qHelp);
        int w = std::min(W, 80), x = (W - w) / 2, y = (H - h) / 2;
        s.box(x, y, w, h, qHelpFrame, true);
        int rows = h - 2;
        helpTop = std::clamp(helpTop, 0, helpMax());
        for (int r = 0; r < rows && helpTop + r < helpN(); ++r) {
            const char* line = kHelp[helpTop + r];
            s.text(x + 2, y + 1 + r, line, qHelp, w - 4);
            // section titles (capitals at the start of a column) stand out
            int len = (int)strlen(line);
            for (int c0 : {0, 39}) {
                if (c0 >= len || line[c0] < 'A' || line[c0] > 'Z' || (c0 && line[c0 - 1] != ' ')) continue;
                int c1 = c0;
                while (c1 < len && ((line[c1] >= 'A' && line[c1] <= 'Z') || line[c1] == ' ') &&
                       !(line[c1] == ' ' && (c1 + 1 >= len || line[c1 + 1] == ' ')))
                    ++c1;
                if (c1 - c0 >= 5) s.text(x + 2 + c0, y + 1 + r, std::u32string(line + c0, line + c1), qHelpHead);
            }
            if (helpTop + r == 0) s.text(x + 2, y + 1, line, qHelpHead);
        }
        std::u32string t = U" Press Esc to exit help ";
        s.text(x + (w - (int)t.size()) / 2, y + h - 1, t, qHelpFrame);
        if (helpTop > 0) s.put(x + w - 1, y + 1, 0x18, qHelpFrame);
        if (helpTop + rows < helpN()) s.put(x + w - 1, y + h - 2, 0x19, qHelpFrame);
    }
    void modalKey(const Key& k) {
        eatChar = true;
        if (modal == MD_MENU) {
            menuKey(k);
            return;
        }
        if (modal == MD_ERRS || modal == MD_MACROS) {
            bool errs = modal == MD_ERRS;
            int& sel = errs ? errSel : macSel;
            int n = errs ? (int)A.run.msgs.size() : (int)macList.size();
            int rows = std::max(1, H - 6);
            switch (k.vk) {
                case VK_UP: --sel; break;
                case VK_DOWN: ++sel; break;
                case VK_PRIOR: sel -= rows; break;
                case VK_NEXT: sel += rows; break;
                case VK_HOME: sel = 0; break;
                case VK_END: sel = n - 1; break;
                case VK_ESCAPE: modal = MD_NONE; break;
                case VK_DELETE:
                    if (!errs && sel >= 0 && sel < n) {
                        A.macroDelete(macList[sel]);
                        loadKeyMacros();
                        macList = A.macroNames();
                        if (macList.empty()) modal = MD_NONE;
                    }
                    break;
                case VK_RETURN: {
                    modal = MD_NONE;
                    int i = std::clamp(sel, 0, std::max(0, n - 1));
                    if (i >= n) break;
                    if (errs) {
                        if (marking) fixBlock();
                        if (A.runGoto(i)) {
                            A.notice.clear();
                            showError(i);
                        }
                    } else if (recording) {
                        errorMsg("Can't play a macro while recording.");
                    } else {
                        lastMacro = macList[i];
                        if (!A.macroPlay(macList[i])) errorMsg("Macro not found.");
                    }
                    break;
                }
                default: break;
            }
            sel = std::clamp(sel, 0, std::max(0, n - 1));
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
                default: modal = MD_NONE; break;  // any other key leaves help
            }
            helpTop = std::clamp(helpTop, 0, helpMax());
            return;
        }
        if (modal == MD_LIST) {
            int n = (int)A.eds.size();
            switch (k.vk) {
                case VK_UP: listSel = (listSel + n - 1) % n; break;
                case VK_DOWN: listSel = (listSel + 1) % n; break;
                case VK_HOME: listSel = 0; break;
                case VK_END: listSel = n - 1; break;
                case VK_ESCAPE: modal = MD_NONE; break;
                case VK_RETURN:
                    modal = MD_NONE;
                    if (marking) fixBlock();
                    A.selectDoc(listSel);
                    break;
                default: break;
            }
        }
    }
};

}  // namespace

Theme* makeQETheme(App& a) { return new QETheme(a); }
