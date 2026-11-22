// tc.cpp - Turbo C++ IDE (Turbo Vision) style front end
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <functional>
#include "app.h"
#include "grammar.h"
#include "revise.h"
#include "run.h"
#include "syntax.h"
#include "thesaurus.h"
#include "util.h"

#ifndef VK_F1
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_F1 0x70
#endif
#define FK(n) (VK_F1 + (n) - 1)
#ifndef VK_CANCEL
#define VK_CANCEL 0x03
#endif

// the [Run] section of RetroWrite.ini (Options|Compiler commands) without pulling in windows.h
#ifndef RW_LINUX  // (the Linux build declares them in linux/winlin.h)
extern "C" __declspec(dllimport) unsigned long __stdcall GetPrivateProfileStringW(const wchar_t*, const wchar_t*, const wchar_t*,
                                                                                 wchar_t*, unsigned long, const wchar_t*);
extern "C" __declspec(dllimport) int __stdcall WritePrivateProfileStringW(const wchar_t*, const wchar_t*, const wchar_t*,
                                                                         const wchar_t*);
#endif

namespace {

// ------------------------------------------------------------------ colours
const uint8_t cMenu = AT(BLACK, LIGHTGRAY), cMenuHot = AT(RED, LIGHTGRAY);
const uint8_t cMenuSel = AT(BLACK, GREEN), cMenuSelHot = AT(RED, GREEN);
const uint8_t cMenuDis = AT(DARKGRAY, LIGHTGRAY);
const uint8_t cDesk = AT(BLUE, LIGHTGRAY);
const uint8_t cFrame = AT(WHITE, BLUE), cFrameIn = AT(LIGHTGRAY, BLUE), cIcon = AT(LIGHTGREEN, BLUE);
const uint8_t cText = AT(YELLOW, BLUE), cSel = AT(BLUE, LIGHTGRAY);
const uint8_t cBold = AT(WHITE, BLUE), cUnder = AT(LIGHTCYAN, BLUE), cItal = AT(LIGHTGREEN, BLUE), cBoldUnder = AT(LIGHTRED, BLUE);
const uint8_t cScroll = AT(BLUE, CYAN);
const uint8_t cDlg = AT(BLACK, LIGHTGRAY), cDlgFrame = AT(WHITE, LIGHTGRAY), cDlgHot = AT(YELLOW, LIGHTGRAY);
const uint8_t cDlgLabelF = AT(WHITE, LIGHTGRAY), cDlgIcon = AT(LIGHTGREEN, LIGHTGRAY);
const uint8_t cInput = AT(WHITE, BLUE), cInputSel = AT(BLACK, GREEN);
const uint8_t cClus = AT(BLACK, CYAN), cClusHot = AT(YELLOW, CYAN), cClusF = AT(WHITE, CYAN);
const uint8_t cBtn = AT(BLACK, GREEN), cBtnF = AT(WHITE, GREEN), cBtnHot = AT(YELLOW, GREEN), cBtnShadow = AT(BLACK, LIGHTGRAY);
const uint8_t cList = AT(BLACK, CYAN), cListSelF = AT(WHITE, GREEN), cListSel = AT(YELLOW, CYAN);
const uint8_t cHelp = AT(BLACK, CYAN), cHelpFrame = AT(WHITE, CYAN), cHelpHot = AT(YELLOW, CYAN);
const uint8_t cMsgSel = AT(WHITE, GREEN);

// ------------------------------------------------------------------ commands
enum Cmd {
    CM_NONE = 0, CM_ABOUT, CM_WPMODE, CM_NEW, CM_OPEN, CM_SAVE, CM_SAVEAS, CM_SAVEALL, CM_CHDIR, CM_PRINT,
    CM_PDF, CM_DOSSHELL, CM_QUIT, CM_UNDO, CM_REDO, CM_CUT, CM_COPY, CM_PASTE, CM_CLEAR, CM_SELALL, CM_BOLD,
    CM_ITALIC, CM_UNDER, CM_CENTER, CM_RIGHT, CM_LEFT, CM_FIND, CM_REPLACE, CM_AGAIN, CM_GOTO, CM_RUN,
    CM_PRINTSETUP, CM_PREVIEW, CM_COMPILE, CM_MAKE, CM_BUILD, CM_INFO, CM_OPTIONS, CM_FULLSCREEN, CM_ZOOM,
    CM_NEXT, CM_CLOSE, CM_LIST, CM_MSGWIN, CM_HELP, CM_HELPKEYS, CM_PREVMSG, CM_NEXTMSG, CM_INDENT, CM_UNINDENT,
    CM_FONT9, CM_FIXED80, CM_THES, CM_GRAMMAR, CM_GSTATS, CM_RECENT, CM_RELOAD, CM_ENCODING, CM_INTEGRATION, CM_WSMODE, CM_WDMODE,
    CM_TILE, CM_CASCADE, CM_NEWWIN, CM_MATCHPAIR, CM_TABLE, CM_FOOTNOTE, CM_COLMODE, CM_PREVWIN,
    // 1.7
    CM_RESET, CM_USERSCR, CM_LINK, CM_RMMSGS, CM_RUNCMDS, CM_MERGE, CM_TRACK, CM_NEXTREV, CM_ACCEPT, CM_REJECT,
    CM_REVISIONS, CM_COMPARE, CM_COMMENT, CM_STYLE, CM_OUTLINE, CM_PAGESETUP, CM_GLOSSARY, CM_WORDCOUNT, CM_MACROS,
    CM_PREFS
};

struct MenuItem {
    const char* text;  // "~O~pen..."  (nullptr = separator)
    const char* key;
    int cmd;
    const char* hint = nullptr;  // status line while the item is highlighted
};
struct Menu {
    const char* title;
    std::vector<MenuItem> items;
};

// code = the active window holds a program: Compile / Run do the real thing (1.7)
std::vector<Menu> buildMenus(bool code) {
    Menu run, comp;
    if (code) {
        run = {"~R~un", {{"~R~un", "Ctrl-F9", CM_RUN, "Make and run the current program"},
                         {"~P~rogram reset", "Ctrl-F2", CM_RESET, "Stop the running program"},
                         {"~U~ser screen", "Alt-F5", CM_USERSCR, "Switch to the program's output screen"},
                         {nullptr, nullptr, 0},
                         {"Print pre~v~iew (PDF)", "", CM_PREVIEW}, {"Printer ~s~etup...", "", CM_PRINTSETUP}}};
        comp = {"~C~ompile", {{"~C~ompile", "Alt-F9", CM_COMPILE, "Compile the file in the active Edit window"},
                              {"~M~ake", "F9", CM_MAKE, "Bring the target up to date (compile)"},
                              {"~L~ink", "", CM_LINK, "Compile and link the program"},
                              {"~B~uild all", "", CM_BUILD, "Save and rebuild the program"}, {nullptr, nullptr, 0},
                              {"~I~nformation...", "", CM_INFO, "Show the last compile: command, exit code, messages"},
                              {"~R~emove messages", "", CM_RMMSGS, "Clear the Message window"}}};
    } else {
        run = {"~R~un", {{"~R~un (print)", "Ctrl-F9", CM_RUN, "Print the document"},
                         {"Print ~p~review (PDF)", "", CM_PREVIEW}, {"Printer ~s~etup...", "", CM_PRINTSETUP},
                         {nullptr, nullptr, 0}, {"~U~ser screen", "Alt-F5", CM_USERSCR, "Output of the last program run"}}};
        comp = {"~C~ompile", {{"~C~ompile (spelling)", "Alt-F9", CM_COMPILE, "Spell check: misspellings go to the Message window"},
                              {"~M~ake (PDF)", "F9", CM_MAKE, "Export the document as a PDF next to it"},
                              {"~B~uild all (save + PDF)", "", CM_BUILD}, {nullptr, nullptr, 0},
                              {"~G~rammar check (lint)", "Shift-F9", CM_GRAMMAR}, {"~S~tatistics...", "", CM_GSTATS},
                              {"~I~nformation...", "", CM_INFO}, {"~R~emove messages", "", CM_RMMSGS, "Clear the Message window"}}};
    }
    return {
        {"~\xF0~", {{"~A~bout...", "", CM_ABOUT}, {nullptr, nullptr, 0}, {"~W~ordPerfect 4.2 mode", "", CM_WPMODE},
                     {"Word~S~tar 3.3 mode", "", CM_WSMODE}, {"Microsoft Wor~d~ 5 mode", "", CM_WDMODE}}},
        {"~F~ile", {{"~N~ew", "", CM_NEW}, {"~O~pen...", "F3", CM_OPEN}, {"~S~ave", "F2", CM_SAVE},
                    {"Save ~a~s...", "", CM_SAVEAS}, {"Save a~l~l", "", CM_SAVEALL}, {nullptr, nullptr, 0},
                    {"~R~ecent files...", "", CM_RECENT}, {"Re~v~ert (reload)", "", CM_RELOAD},
                    {"~T~ext encoding...", "", CM_ENCODING}, {nullptr, nullptr, 0},
                    {"~C~hange dir...", "", CM_CHDIR}, {"~P~rint", code ? "" : "Ctrl-F9", CM_PRINT},
                    {"~E~xport PDF...", "", CM_PDF}, {"~M~ail merge...", "", CM_MERGE, "Merge a data file (CSV, XLSX ...) into this letter"},
                    {"~D~OS shell", "", CM_DOSSHELL}, {nullptr, nullptr, 0},
                    {"~Q~uit", "Alt-X", CM_QUIT}}},
        {"~E~dit", {{"~U~ndo", "Alt-BkSp", CM_UNDO}, {"~R~edo", "Shift-Alt-BkSp", CM_REDO}, {nullptr, nullptr, 0},
                    {"Cu~t~", "Shift-Del", CM_CUT}, {"~C~opy", "Ctrl-Ins", CM_COPY}, {"~P~aste", "Shift-Ins", CM_PASTE},
                    {"C~l~ear", "Ctrl-Del", CM_CLEAR}, {"Select ~a~ll", "", CM_SELALL}, {nullptr, nullptr, 0},
                    {"~B~old", "Ctrl-B", CM_BOLD}, {"~I~talic", "Ctrl-I", CM_ITALIC}, {"U~n~derline", "Ctrl-U", CM_UNDER},
                    {"C~e~nter line", "Ctrl-E", CM_CENTER}, {"Ali~g~n right", "Ctrl-R", CM_RIGHT},
                    {"Align le~f~t", "", CM_LEFT}, {"T~h~esaurus...", "Shift-F7", CM_THES}, {"In~d~ent block", "Ctrl-K I", CM_INDENT},
                    {"Unindent bloc~k~", "Ctrl-K U", CM_UNINDENT}, {nullptr, nullptr, 0},
                    {"In~s~ert table...", "", CM_TABLE}, {"Insert f~o~otnote...", "", CM_FOOTNOTE}}},
        {"~S~earch", {{"~F~ind...", "Ctrl-Q F", CM_FIND}, {"~R~eplace...", "Ctrl-Q A", CM_REPLACE},
                      {"~S~earch again", "Ctrl-L", CM_AGAIN}, {nullptr, nullptr, 0},
                      {"~G~o to line number...", "", CM_GOTO}, {"~M~atch pair", "Ctrl-Q [", CM_MATCHPAIR},
                      {"~P~revious message", "Alt-F7", CM_PREVMSG, "Go to the previous error or warning"},
                      {"~N~ext message", "Alt-F8", CM_NEXTMSG, "Go to the next error or warning"}}},
        run,
        comp,
        {"~T~ools", {{"~T~rack changes", "Off", CM_TRACK, "Record insertions and deletions as revisions (on/off)"},
                     {"~N~ext change", "", CM_NEXTREV, "Select the next inserted or deleted run"},
                     {"~A~ccept change", "", CM_ACCEPT, "Keep the selected revision"},
                     {"~R~eject change", "", CM_REJECT, "Undo the selected revision"},
                     {"Re~v~isions...", "", CM_REVISIONS, "Compare, accept or reject all, comments"},
                     {"~C~ompare with file...", "", CM_COMPARE, "Mark what changed since an older version"},
                     {"~I~nsert comment...", "", CM_COMMENT, "Annotate the text at the cursor (on a comment: edit it)"},
                     {nullptr, nullptr, 0},
                     {"Paragraph ~s~tyle...", "", CM_STYLE, "Normal, Title, Heading 1-4, Quote"},
                     {"~O~utline...", "", CM_OUTLINE, "Headings: move, promote, demote, number"},
                     {"~P~age setup...", "", CM_PAGESETUP, "Header, footer and page numbers"},
                     {nullptr, nullptr, 0},
                     {"~G~lossary...", "", CM_GLOSSARY, "Insert, define or delete glossary entries"},
                     {"~W~ord count...", "", CM_WORDCOUNT, "Words, characters, pages; word goal"}}},
        {"~O~ptions", {{"~E~nvironment...", "", CM_OPTIONS}, {"P~r~eferences...", "", CM_PREFS, "Auto save, backup files, spelling as you type, your name"},
                       {"~C~ompiler commands...", "", CM_RUNCMDS, "Compile and run commands for this file type"},
                       {"~M~acros...", "Ctrl-F10", CM_MACROS, "Record (Ctrl-F10 stops), play and delete keystroke macros"}, {nullptr, nullptr, 0},
                       {"~F~ull screen", "Alt-Enter", CM_FULLSCREEN},
                       {"~9~-dot / 8-dot font", "", CM_FONT9}, {"~8~0x25 screen", "", CM_FIXED80},
                       {"~W~indows integration...", "", CM_INTEGRATION},
                       {"Word~P~erfect 4.2 mode", "Ctrl-Shift-T", CM_WPMODE},
                       {"Word~S~tar 3.3 mode", "", CM_WSMODE}, {"Microsoft Wor~d~ 5 mode", "", CM_WDMODE}}},
        {"~W~indow", {{"~Z~oom", "F5", CM_ZOOM}, {"~T~ile", "", CM_TILE}, {"C~a~scade", "", CM_CASCADE},
                      {"Ne~w~ window (split)", "", CM_NEWWIN}, {"~N~ext", "F6", CM_NEXT},
                      {"~P~revious", "Shift-F6", CM_PREVWIN}, {"~C~lose", "Alt-F3", CM_CLOSE},
                      {nullptr, nullptr, 0}, {"~M~essage", "", CM_MSGWIN}, {"~U~ser screen", "Alt-F5", CM_USERSCR},
                      {"~L~ist all...", "Alt-0", CM_LIST}}},
        {"~H~elp", {{"~C~ontents", "F1", CM_HELP}, {"~K~eyboard", "", CM_HELPKEYS}, {nullptr, nullptr, 0},
                    {"~A~bout...", "", CM_ABOUT}}},
    };
}

char hotOf(const char* s) {
    const char* t = strchr(s, '~');
    return t ? (char)toupper((unsigned char)t[1]) : 0;
}

// ------------------------------------------------------------------ dialogs
struct Ctl {
    enum Type { LABEL, STATIC, INPUT, CHECK, RADIO, BUTTON, LIST } type;
    int x, y, w, h = 1;
    std::string text;             // label / button caption / check caption
    std::u32string value;         // input value / static text
    std::vector<std::u32string> items;  // list / radio
    int sel = 0, top = 0, icur = 0, iscroll = 0;
    bool checked = false;
    int id = 0;                   // button id
    int link = -1;                // label -> control index
    bool isDefault = false;
    bool fresh = true;
};

struct Dialog {
    std::string title;
    int x = 0, y = 0, w = 40, h = 10;
    std::vector<Ctl> c;
    int focus = 0;
    std::function<bool(Dialog&, int)> onButton;          // return true to close
    std::function<void(Dialog&, int, bool)> onList;       // list changed / activated
    bool help = false;                                    // cyan help style
    int kind = 0;                                         // DK_COMPILE: the live Compiling box
    bool canFocus(int i) const {
        auto t = c[i].type;
        return t == Ctl::INPUT || t == Ctl::CHECK || t == Ctl::RADIO || t == Ctl::BUTTON || t == Ctl::LIST;
    }
    Ctl* byId(int id) {
        for (auto& k : c) if (k.type == Ctl::BUTTON && k.id == id) return &k;
        return nullptr;
    }
};

enum { DK_PLAIN = 0, DK_COMPILE };

struct MsgEntry {
    std::u32string text;
    int p = -1, o = 0, len = 0;
    int run = -1;  // index into App::run.msgs (compiler messages)
};

// help text: ~x~ marks highlighted words
const char* kHelpText[] = {
    "~RetroWrite~ - Turbo C++ IDE mode",
    "",
    "This window works like the Turbo C++ editor, but it is also a",
    "word processor: documents open and save as ~.DOCX~, ~.RTF~",
    "or plain ~.TXT~, and program files (~.C~ ~.CPP~ ~.PY~ ...) really",
    "compile and run.",
    "",
    "~Menus~       F10 or Alt + highlighted letter",
    "~F1~ Help     ~F2~ Save    ~F3~ Open    ~F5~ Zoom   ~F6~ Next",
    "~Alt-X~ Quit  ~Alt-F3~ Close  ~Alt-F7~ / ~Alt-F8~ previous / next message",
    "",
    "~Program files~ (Compile and Run menus)",
    "  ~Alt-F9~ Compile   ~F9~ Make   ~Ctrl-F9~ Run   ~Ctrl-F2~ Program reset",
    "  The Compiling box counts warnings and errors; the messages go to",
    "  the ~Message~ window: ~Enter~ on one (or ~Alt-F8~ / ~Alt-F7~) opens the",
    "  file at that line.  ~Alt-F5~ shows the program's output.",
    "  ~Options|Compiler commands~ sets the commands for each file type",
    "  (gcc, g++, python, javac, fpc, make ...; $(FILE) $(EXE) $(DIR)).",
    "",
    "~Documents~ (the same keys keep their word-processor meaning)",
    "  ~F9~ Make PDF  ~Alt-F9~ Compile = spell check  ~Ctrl-F9~ Run = print",
    "  ~Shift-F7~ Thesaurus   ~Shift-F9~ Grammar check (Message window)",
    "  ~Edit|Insert table~: Tab / Shift-Tab move between cells, Tab in the",
    "  last cell adds a row.  ~Edit|Insert footnote~ (on a note: edits it)",
    "  ~File|Mail merge~ merges a data file (CSV, XLSX, DOCX table) into",
    "  a letter with <<Name>> fields.",
    "",
    "~Tools menu~ (RetroWrite extras)",
    "  ~Track changes~ on/off; insertions show underlined, deletions struck",
    "  out.  ~Next change~, ~Accept change~, ~Reject change~; ~Revisions...~",
    "  accepts / rejects all.  ~Compare with file~ marks what changed since",
    "  an older version (new window).  ~Insert comment~ annotates (\xA4).",
    "  ~Paragraph style~ (Normal, Title, Heading 1-4, Quote), ~Outline~,",
    "  ~Page setup~ (header, footer, page numbers), ~Glossary~, ~Word count~.",
    "",
    "~Options~",
    "  ~Environment~ editor options; ~Preferences~ auto save, backup files,",
    "  spell check as you type, your name (for revisions and comments).",
    "  ~Macros~ (~Ctrl-F10~) records keystrokes: Record, type, ~Ctrl-F10~ stops.",
    "  Play repeats them.  Ctrl-Shift-R / Ctrl-Shift-P work anywhere too.",
    "",
    "~Block commands~ (Ctrl-K, then a letter)",
    "  ~B~ begin block      ~K~ end block      ~H~ hide/show",
    "  ~C~ copy block here  ~V~ move block here ~Y~ delete block",
    "  ~R~ read file in     ~W~ write block     ~P~ print block",
    "  ~I~ / ~U~ indent / unindent              ~0-9~ set marker",
    "  ~N~ column (box) blocks on/off: Shift+arrows then select a",
    "      rectangle; Ctrl-Ins / Shift-Del / Shift-Ins copy, cut, paste",
    "",
    "~Quick commands~ (Ctrl-Q, then a letter)",
    "  ~F~ find   ~A~ replace   ~S~/~D~ line start/end",
    "  ~R~/~C~ top/end of file   ~B~/~K~ block begin/end",
    "  ~Y~ delete to end of line   ~0-9~ go to marker",
    "  ~[~ / ~]~ match pair: jump to the bracket that pairs with this one",
    "",
    "~Windows~",
    "  ~F5~ zoom   ~F6~ / ~Shift-F6~ next / previous   ~Alt-1..9~ window n",
    "  ~Window|Tile~ and ~Cascade~ arrange all windows; ~Window|New window~",
    "  opens a second window on the same file with its own cursor",
    "  ~Alt-F3~ closes a window   ~Alt-0~ lists all windows",
    "",
    "~Code~ (Options|Environment)",
    "  Syntax highlighting (Borland C++ colours), line numbers and",
    "  matching-pair highlighting.  Find/Replace take regular expressions",
    "  ($1 in the new text) and can search the selected text only.",
    "",
    "~Editing~",
    "  ~Ctrl-Y~ delete line   ~Ctrl-N~ insert line   ~Ctrl-T~ delete word",
    "  ~Ctrl-L~ search again  ~Ins~ insert/overwrite",
    "  ~Shift+arrows~ select  ~Shift-Del~ cut  ~Ctrl-Ins~ copy  ~Shift-Ins~ paste",
    "  ~Ctrl-C/X/V/Z/A/S~ Windows keys (unless WordStar keys are on)",
    "  ~Ctrl-B/I/U~ bold, italic, underline   ~Ctrl-E~ center  ~Ctrl-R~ right",
    "",
    "~Options|Environment~ turns on the full WordStar diamond",
    "(Ctrl-E/S/D/X, Ctrl-A/F, Ctrl-R/C, Ctrl-W/Z, Ctrl-G/H).",
    "",
    "~Ctrl-Shift-L~ picks a look, ~Ctrl-Shift-O~ RetroWrite settings,",
    "~Ctrl-Shift-F~ find in files, ~Ctrl-Shift-T~ next look.",
    "Ctrl-Shift and ~B~ compile output, ~D~ revisions, ~M~ mail merge,",
    "~W~ word count, ~G~ glossary, ~J~ outline, ~H~ page setup, ~R~ / ~P~ macros.",
    "~Alt-Enter~ toggles full screen.",
    nullptr};

class TCTheme : public Theme {
public:
    explicit TCTheme(App& a) : A(a), menus(buildMenus(false)) {}
    const wchar_t* name() const override { return L"Turbo C"; }

    bool requestClose() override {
        dialogs.clear();
        closeMenu();
        quitCheck();
        return false;
    }

    bool idle() const override { return dialogs.empty() && menuOpen < 0 && !menuBarActive && !prefix && !helpOpen; }

    void onDiskChanged(int i) override {
        Editor& e = *A.eds[i];
        A.ignoreDiskChange(e);
        std::vector<std::u32string> lines = {U(""), dosName(e) + U(" has been changed by another program.")};
        if (e.doc->dirty) lines.push_back(U("Reloading discards your changes in the editor."));
        lines.push_back(U(""));
        lines.push_back(U("Follow keeps reloading it and shows the end (tail -f)."));
        messageBox("File changed", lines, {"~R~eload", "~F~ollow", "~K~eep"}, [this, i](int id) {
            if (i >= (int)A.eds.size()) return;
            Editor& e = *A.eds[i];
            std::wstring err;
            if (id == 1 && !A.reload(e, ENC_AUTO, err)) error(err);
            if (id == 2) {
                e.doc->dirty = false;
                A.setFollow(e, true);
            }
        });
    }

    void onActivate() override {
        for (auto& e : A.eds) e->autoIndent = A.set.autoIndent;
        menuOpen = -1;
        dialogs.clear();
    }

    // ============================================================ draw
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        refreshMenus();
        pollRun();
        if (!A.notice.empty()) {
            std::u32string n = A.notice;
            A.notice.clear();
            if (n.size() > 24) messageBox("Warning", {U(""), n}, {"O~K~"}, nullptr);
            else statusMsg = n;
        }
        s.curOn = false;
        if (userScr) {
            drawUserScreen(s);
            return;
        }
        s.fill(0, 1, s.w, s.h - 2, 0x2591, cDesk);
        drawWindows(s);
        drawMenuBar(s);
        drawStatus(s);
        if (menuOpen >= 0) drawMenu(s);
        for (auto& d : dialogs) drawDialog(s, d);
    }

    // ============================================================ input
    void onKey(const Key& k) override {
        eatChar = false;
        refreshMenus();
        if (userScr) {  // any key returns from the User screen
            userScr = false;
            eatChar = true;
            return;
        }
        if (!dialogs.empty()) { dialogKey(k); return; }
        if (menuOpen >= 0 || menuBarActive) { menuKey(k); return; }
        if (helpOpen) { helpKey(k); return; }
        if (k.alt && !k.ctrl) {
            if (altKey(k)) return;
        }
        if (k.vk == FK(10) && !k.alt && !k.ctrl && !k.shift) { menuBarActive = true; menuSel = 1; return; }
        if (msgFocus && msgShown) { msgKey(k); return; }
        editKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (!dialogs.empty()) { dialogChar(c); return; }
        if (menuOpen >= 0 || menuBarActive) { menuChar(c); return; }
        if (helpOpen) return;
        if (msgFocus && msgShown) return;
        if (c < 32) return;
        Editor& e = E();
        if (prefix) {
            prefixCmd(prefix, c, false);
            prefix = 0;
            return;
        }
        if (c < 32) return;
        e.typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        refreshMenus();
        if (userScr) {
            if (ev == ME_DOWN) userScr = false;
            return;
        }
        if (!dialogs.empty()) { dialogMouse(x, y, ev); return; }
        if (ev == ME_DOWN && y == 0) {
            int m = menuAtX(x);
            if (m >= 0) { menuOpen = m; menuBarActive = true; itemSel = firstItem(m); }
            return;
        }
        if (menuOpen >= 0) {
            if (ev == ME_DOWN || ev == ME_UP) {
                int ix, iy, iw, ih;
                menuRect(menuOpen, ix, iy, iw, ih);
                if (x > ix && x < ix + iw - 1 && y > iy && y < iy + ih - 1) {
                    int i = y - iy - 1;
                    if (menus[menuOpen].items[i].text) {
                        itemSel = i;
                        if (ev == ME_UP) runItem();
                    }
                } else if (ev == ME_DOWN) closeMenu();
            }
            return;
        }
        if (ev == ME_DOWN && y == H - 1) { statusClick(x); return; }
        if (helpOpen) {
            if (ev == ME_DOWN) helpOpen = false;
            return;
        }
        if (msgShown && ev == ME_DOWN) {
            int mx, my, mw, mh;
            msgRect(mx, my, mw, mh);
            if (y >= my && y < my + mh && x >= mx && x < mx + mw) {
                msgFocus = true;
                int i = msgTop + (y - my - 1);
                if (i >= 0 && i < (int)msgs.size()) {
                    msgSel = i;
                    jumpToMsg();
                    msgFocus = true;
                }
                return;
            }
        }
        int wx, wy, ww, wh;
        winRect(wx, wy, ww, wh);
        bool inActive = x >= wx && x < wx + ww && y >= wy && y < wy + wh;
        if (ev == ME_DOWN && !inActive && !zoomed) {
            // click on another window brings it to the front
            int act = activeWin();
            for (int i = (int)wl.size() - 1; i >= 0; --i) {
                if (i == act) continue;
                int x0, y0, w0, h0;
                winRectOf(i, x0, y0, w0, h0);
                if (x >= x0 && x < x0 + w0 && y >= y0 && y < y0 + h0) {
                    activate(wl[i]);
                    msgFocus = false;
                    winRect(wx, wy, ww, wh);
                    inActive = true;
                    break;
                }
            }
        }
        if (!inActive && ev == ME_DOWN) return;
        Editor& e = E();
        int gw = gutterW(e);
        if (ev == ME_DOWN) {
            msgFocus = false;
            if (y == wy && x >= wx + 2 && x <= wx + 4) { cmd(CM_CLOSE); return; }
            if (y == wy && x >= wx + ww - 5 && x <= wx + ww - 3) { cmd(CM_ZOOM); return; }
            if (x == wx + ww - 1 && y > wy && y < wy + wh - 1) {  // vertical scrollbar
                e.ensureLayout();
                int n = (int)e.lay.lines.size();
                if (y == wy + 1) e.up(false);
                else if (y == wy + wh - 2) e.down(false);
                else {
                    int target = (int)((long long)(y - wy - 2) * std::max(1, n - 1) / std::max(1, wh - 5));
                    e.moveTo(e.lay.posAt(*e.doc, target, 0), false);
                }
                return;
            }
            if (y == wy + wh - 1) {
                if (x == wx + ww - 2) e.leftCol += 4;
                else if (x == wx + 24) e.leftCol = std::max(0, e.leftCol - 4);
                noScroll = true;
                return;
            }
        }
        if (x > wx + gw && x < wx + ww - 1 && y > wy && y < wy + wh - 1) {
            e.ensureLayout();
            Pos p = e.lay.posAt(*e.doc, e.top + (y - wy - 1), x - wx - 1 - gw + e.leftCol);
            p = e.doc->clamp(p);
            if (ev == ME_DOWN) { e.moveTo(p, false); dragging = true; }
            else if (ev == ME_MOVE && dragging) { e.moveTo(p, true); noScroll = true; }
            else if (ev == ME_DBL) {
                // select word
                auto& t = e.doc->paras[p.p].t;
                int s0 = p.o, s1 = p.o;
                while (s0 > 0 && Editor::isWordChar(t[s0 - 1].c)) --s0;
                while (s1 < (int)t.size() && Editor::isWordChar(t[s1].c)) ++s1;
                e.moveTo(Pos{p.p, s0}, false);
                e.moveTo(Pos{p.p, s1}, true);
            }
        }
        if (ev == ME_UP) dragging = false;
    }

    void onWheel(int lines) override {
        if (helpOpen) { helpTop = std::max(0, helpTop + lines); return; }
        if (!dialogs.empty()) {
            Dialog& d = dialogs.back();
            Ctl& c = d.c[d.focus];
            if (c.type == Ctl::LIST) {
                c.sel = std::clamp(c.sel + lines, 0, std::max(0, (int)c.items.size() - 1));
                if (d.onList) d.onList(d, d.focus, false);
            }
            return;
        }
        Editor& e = E();
        e.ensureLayout();
        int maxTop = std::max(0, (int)e.lay.lines.size() - 1);
        e.top = std::clamp(e.top + lines, 0, maxTop);
        noScroll = true;
    }

private:
    App& A;
    std::vector<Menu> menus;
    int W = 80, H = 25;
    int menuOpen = -1, itemSel = 0, menuSel = 0;
    bool menuBarActive = false;
    std::vector<Dialog> dialogs;
    int prefix = 0;  // 'K' or 'Q'
    bool zoomed = true;
    bool dragging = false, noScroll = false;
    bool helpOpen = false;
    bool eatChar = false;  // swallow the WM_CHAR of a key that closed a "press any key" box
    int helpTop = 0;
    // message window
    bool msgShown = false, msgFocus = false;
    std::vector<MsgEntry> msgs;
    int msgSel = 0, msgTop = 0;
    // file dialog state
    std::wstring fdDir, fdPat = L"*.*";
    std::vector<DirEntry> fdEntries;

    Editor& E() { return A.ed(); }

    void setLayout(Editor& e, int textW) {
        // code files never wrap; documents follow the Word wrap option
        std::wstring ext = extOf(e.doc->path);
        static const wchar_t* code[] = {L".c", L".h", L".cpp", L".hpp", L".cc", L".asm", L".bat", L".cmd", L".pas",
                                        L".py", L".js", L".java", L".cs", L".ini", L".mak", L".json", L".xml", nullptr};
        bool isCode = false;
        for (int i = 0; code[i]; ++i)
            if (ext == code[i]) isCode = true;
        bool wrap = (A.set.tcWrap && !isCode) || e.forceWrap;
        e.lp.wrap = wrap;
        e.lp.width = wrap ? std::max(20, std::min(textW, e.doc->set.width())) : 100000;
        e.lp.tab = e.doc->set.tab;
        e.lp.linesPerPage = 0;
        e.lp.showPageLines = false;
        e.autoIndent = A.set.autoIndent;
        e.enterEndsFormat = false;
    }

    // ------------------------------------------------------------ geometry
    // desktop area for edit windows (above the message window when it is shown)
    void deskArea(int& x, int& y, int& w, int& h) {
        int dh = H - 2;
        x = 0;
        y = 1;
        w = W;
        h = dh;
        if (msgShown) h = std::max(4, dh - std::min(8, dh / 3));
    }
    // the active window's rectangle
    void winRect(int& x, int& y, int& w, int& h) {
        syncWins();
        int k = activeWin();
        winRectOf(k < 0 ? 0 : k, x, y, w, h);
    }
    void msgRect(int& x, int& y, int& w, int& h) {
        int dh = H - 2;
        int mh = std::min(8, dh / 3);
        x = 0;
        y = 1 + dh - mh;
        w = W;
        h = mh;
    }

    // ------------------------------------------------------------ window list
    // every editor (documents and extra views) is a framed window; wl keeps their numbers stable.
    // The active window is always A.ed(): a view becomes active by trading places with the
    // document's entry in A.eds, so everything that works on A.ed() works on the active window.
    std::vector<Editor*> wl;
    enum { AR_CASCADE = 0, AR_TILE = 1 };
    int arrange = AR_CASCADE;

    bool alive(const Editor* p) const {
        for (auto& e : A.eds)
            if (e.get() == p) return true;
        for (auto& v : A.views)
            if (v.get() == p) return true;
        return false;
    }
    void syncWins() {
        wl.erase(std::remove_if(wl.begin(), wl.end(), [this](Editor* p) { return !alive(p); }), wl.end());
        for (auto& e : A.eds)
            if (std::find(wl.begin(), wl.end(), e.get()) == wl.end()) wl.push_back(e.get());
        for (auto& v : A.views)
            if (std::find(wl.begin(), wl.end(), v.get()) == wl.end()) wl.push_back(v.get());
    }
    int activeWin() {
        for (int i = 0; i < (int)wl.size(); ++i)
            if (wl[i] == &A.ed()) return i;
        return -1;
    }
    int viewsOf(const Editor* e) {  // windows showing the same document
        int n = 0;
        for (Editor* w : wl)
            if (w->doc == e->doc) ++n;
        return n;
    }
    void activate(Editor* w) {
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i].get() == w) {
                A.selectDoc(i);
                return;
            }
        for (auto& v : A.views)
            if (v.get() == w) {
                for (int i = 0; i < (int)A.eds.size(); ++i)
                    if (A.eds[i]->doc == w->doc) {
                        std::swap(A.eds[i], v);  // the view takes the document's place in A.eds
                        A.selectDoc(i);
                        return;
                    }
            }
    }
    void nextWindow(int dir) {
        syncWins();
        int n = (int)wl.size();
        if (n < 2) return;
        int k = activeWin();
        activate(wl[((k + dir) % n + n) % n]);
    }
    // close one window; the last window on a document closes the document (asking to save)
    void closeWindow(Editor* w) {
        syncWins();
        if (viewsOf(w) > 1) {
            for (auto& v : A.views)
                if (v.get() == w) {
                    A.closeView(w);
                    return;
                }
            // w is the document's entry: hand that place to one of its views, then drop w
            for (int i = 0; i < (int)A.eds.size(); ++i)
                if (A.eds[i].get() == w)
                    for (auto& v : A.views)
                        if (v->doc == w->doc) {
                            std::swap(A.eds[i], v);
                            A.closeView(w);
                            return;
                        }
            return;
        }
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i].get() == w) {
                closeCheck(i);
                return;
            }
    }
    void newWindow() {
        Editor& e = E();
        Editor* v = A.newView(e);
        v->leftCol = e.leftCol;
        syncWins();
        activate(v);
        if (zoomed) {
            zoomed = false;
            arrange = AR_TILE;
        }
    }

    // rectangle of window k of wl
    void winRectOf(int k, int& x, int& y, int& w, int& h) {
        int dx, dy, dw, dh;
        deskArea(dx, dy, dw, dh);
        int n = std::max(1, (int)wl.size());
        k = std::clamp(k, 0, n - 1);
        if (zoomed || n == 0) {
            x = dx, y = dy, w = dw, h = dh;
            return;
        }
        if (arrange == AR_TILE) {
            // Turbo Vision style: columns of windows, the right-hand columns take the odd ones
            int cols = std::max(1, (int)std::floor(std::sqrt((double)n)));
            while (cols > 1 && dh / ((n + cols - 1) / cols) < 4) --cols;
            cols = std::min(cols, std::max(1, dw / 20));
            int base = n / cols, extra = n % cols;
            int c = 0, idx = k, cnt = base;
            for (; c < cols; ++c) {
                cnt = base + (c >= cols - extra ? 1 : 0);
                if (idx < cnt) break;
                idx -= cnt;
            }
            c = std::min(c, cols - 1);
            cnt = std::max(1, cnt);
            x = dx + dw * c / cols;
            w = dx + dw * (c + 1) / cols - x;
            y = dy + dh * idx / cnt;
            h = dy + dh * (idx + 1) / cnt - y;
            h = std::max(h, 3);
            return;
        }
        // cascade: each window one step down and right, all ending at the bottom right corner
        int maxOff = std::max(1, std::min(dw - 24, dh - 6));
        int off = k % (maxOff + 1);
        x = dx + off;
        y = dy + off;
        w = dw - off;
        h = dh - off;
    }

    std::u32string dosName(const Editor& e) {
        if (e.doc->path.empty()) {
            char b[32];
            snprintf(b, sizeof b, "NONAME%02d.TXT", e.doc->number - 1);
            return U(b);
        }
        std::wstring n = fileNameOf(e.doc->path);
        for (auto& c : n) c = (wchar_t)towupper(c);
        return fromW(n);
    }
    // window title: a second window on a file gets ":2" and so on
    std::u32string winTitle(Editor* w) {
        std::u32string t = dosName(*w);
        if (viewsOf(w) < 2) return t;
        int k = 0;
        for (Editor* x : wl) {
            if (x->doc == w->doc) ++k;
            if (x == w) break;
        }
        return t + U(":") + itou(k);
    }

    // ------------------------------------------------------------ windows
    void drawWindows(Screen& s) {
        syncWins();
        int act = activeWin();
        if (!zoomed)
            for (int i = 0; i < (int)wl.size(); ++i) {
                if (i == act) continue;
                int x, y, w, h;
                winRectOf(i, x, y, w, h);
                drawEditWindow(s, x, y, w, h, *wl[i], i + 1, false);
            }
        if (act >= 0) {
            int x, y, w, h;
            winRectOf(act, x, y, w, h);
            drawEditWindow(s, x, y, w, h, *wl[act], act + 1, !msgFocus);
        }
        if (msgShown) drawMsgWindow(s);
        if (helpOpen) drawHelp(s);
    }

    uint8_t attrFor(uint8_t a) {
        if ((a & A_BOLD) && (a & A_UNDER)) return cBoldUnder;
        if (a & A_BOLD) return cBold;
        if (a & A_UNDER) return cUnder;
        if (a & A_ITALIC) return cItal;
        return cText;
    }

    void frame(Screen& s, int x, int y, int w, int h, bool active, const std::u32string& title, int num, uint8_t bg,
               uint8_t fa, uint8_t ia) {
        s.fill(x, y, w, h, U' ', bg);
        s.box(x, y, w, h, active ? fa : ia, active);
        int tw = (int)title.size() + 2;
        int tx = x + (w - tw) / 2;
        if (tw < w - 12) s.text(tx, y, U(" ") + title + U(" "), active ? fa : ia);
        else if (w > 14) s.text(x + 6, y, U(" ") + title.substr(0, std::max(0, w - 16)) + U(" "), active ? fa : ia);
        if (active) {
            s.text(x + 2, y, "[", fa);
            s.put(x + 3, y, 0x25A0, active ? (bg == AT(BLACK, CYAN) ? AT(LIGHTGREEN, CYAN) : cIcon) : fa);
            s.text(x + 4, y, "]", fa);
            s.text(x + w - 5, y, "[", fa);
            s.put(x + w - 4, y, zoomed ? 0x2195 : 0x2191, active ? (bg == AT(BLACK, CYAN) ? AT(LIGHTGREEN, CYAN) : cIcon) : fa);
            s.text(x + w - 3, y, "]", fa);
        }
        if (num > 0 && num < 10) s.put(x + w - 7, y, (char32_t)(U'0' + num), active ? fa : ia);
    }

    // line-number gutter width (0 = off)
    int gutterW(const Editor& e) const {
        if (!A.set.lineNumbers) return 0;
        int n = (int)e.doc->paras.size(), w = 1;
        while (n >= 10) {
            n /= 10;
            ++w;
        }
        return std::max(3, w) + 1;
    }

    void drawEditWindow(Screen& s, int x, int y, int w, int h, Editor& e, int num, bool active) {
        bool isActive = &e == &A.ed();
        frame(s, x, y, w, h, active, winTitle(&e), num, cText, cFrame, cFrameIn);
        e.cur = e.doc->clamp(e.cur);
        int gw = gutterW(e);
        int tx = x + 1 + gw, ty = y + 1, tw = std::max(1, w - 2 - gw), th = std::max(1, h - 2);
        setLayout(e, tw);
        e.ensureLayout();
        if (!(isActive && noScroll)) e.scrollToCursor(th, tw);
        if (isActive) noScroll = false;
        Pos a, b;
        bool blk = !e.colSel && e.getBlock(a, b);
        bool colBlk = e.colSel && e.hasSel();
        int lang = A.set.syntax ? synLangFor(e.doc->path) : SL_NONE;
        Pos bA{-1, -1}, bB{-1, -1};
        bool brk = A.set.bracketMatch && matchBracket(*e.doc, e.cur, bA, bB);
        std::vector<RowCell> cells;
        std::vector<uint8_t> cls;
        int clsPara = -1;
        int spPara = -1;               // live spelling marks of paragraph spPara
        std::vector<SpellErr> spErr;
        for (int r = 0; r < th; ++r) {
            int li = e.top + r;
            if (li >= (int)e.lay.lines.size()) break;
            const VLine& v = e.lay.lines[li];
            int yy = ty + r;
            if (v.kind == LK_SOFTPAGE || v.kind == LK_HARDPAGE) {
                if (v.kind == LK_HARDPAGE)
                    for (int i = 0; i < tw; ++i) s.put(tx + i, yy, 0x2500, AT(CYAN, BLUE));
                continue;
            }
            if (gw && v.kind == LK_TEXT && v.s == 0) {
                std::u32string n = itou(v.p + 1);
                while ((int)n.size() < gw - 1) n = U" " + n;
                s.text(x + 1, yy, n, AT(CYAN, BLUE), gw - 1);
            }
            e.lay.rowCells(*e.doc, li, cells);
            for (int c = 0; c < (int)cells.size(); ++c) {
                int sx = c - e.leftCol;
                if (sx < 0 || sx >= tw) continue;
                const RowCell& rc = cells[c];
                if (rc.kind == RC_EMPTY) continue;
                if (rc.kind == RC_BORDER) {
                    s.put(tx + sx, yy, rc.ch, cFrameIn);
                    continue;
                }
                Pos at{rc.p, rc.o};
                bool in = blk && at >= a && at < b;
                if (colBlk && e.inColRect(rc.p, c)) in = true;
                uint8_t att = attrFor(rc.a);
                if (e.lockFrom >= 0 && rc.p >= e.lockFrom) att = quoteDim(att);  // a reply's quoted thread
                if (rc.kind == RC_NOTE) att = AT(LIGHTGREEN, BLUE);
                else if (lang != SL_NONE && rc.kind == RC_TEXT) {
                    if (clsPara != rc.p) {
                        synLine(*e.doc, lang, rc.p, cls);
                        clsPara = rc.p;
                    }
                    if (rc.o < (int)cls.size() && cls[rc.o] != SY_TEXT) att = synAttr(cls[rc.o], att, 0);
                }
                // 1.7: revision marks, comment anchors, spelling as you type
                uint8_t fx = 0;
                char32_t ch = rc.kind == RC_TAB ? U' ' : rc.ch;
                if (rc.kind == RC_COMMENT) {
                    att = commentAttr(cText);
                    ch = COMMENT_GLYPH;
                } else if (rc.a & (A_INS | A_DEL)) {
                    att = revisionAttr(rc.a, att);
                    fx |= revisionFx(rc.a);
                }
                if (rc.kind == RC_TEXT) {
                    if (spPara != rc.p) {
                        spPara = rc.p;
                        const std::vector<SpellErr>* se = A.spellLive(*e.doc, rc.p);
                        if (se) spErr = *se;
                        else spErr.clear();
                    }
                    for (const SpellErr& er : spErr)
                        if (rc.o >= er.start && rc.o < er.start + er.len) {
                            fx |= FX_WAVY;
                            break;
                        }
                }
                if (brk && (at == bA || at == bB)) att = AT(WHITE, CYAN);
                if (in) att = cSel;
                s.put(tx + sx, yy, ch, att, fx);
            }
        }
        // indicator  *  line:col
        int line = e.cur.p + 1, colN = e.lay.colOf(*e.doc, e.cur) + 1;
        std::u32string ind = U(" ") + itou(line) + U(":") + itou(colN) + U(" ");
        uint8_t fa = active ? cFrame : cFrameIn;
        if (e.doc->dirty) s.put(x + 2, y + h - 1, U'*', fa);
        int ix = x + std::max(3, 9 - (int)ind.size() / 2);
        if (ix + (int)ind.size() < x + w - 1) s.text(ix, y + h - 1, ind, fa);
        if (e.colSel && w > 30) s.text(ix + (int)ind.size(), y + h - 1, U(" Col "), fa);
        else if (e.tracking() && w > 30) s.text(ix + (int)ind.size(), y + h - 1, U(" Rev "), fa);
        if (active) {
            // scroll bars
            int n = std::max(1, (int)e.lay.lines.size());
            s.put(x + w - 1, y + 1, 0x25B2, cScroll);
            s.put(x + w - 1, y + h - 2, 0x25BC, cScroll);
            for (int j = y + 2; j < y + h - 2; ++j) s.put(x + w - 1, j, 0x2592, cScroll);
            int track = h - 4;
            if (track > 0) {
                int pos = (int)((long long)e.lay.lineOf(e.cur) * (track - 1) / std::max(1, n - 1));
                s.put(x + w - 1, y + 2 + pos, 0x25A0, cScroll);
            }
            int hx0 = x + 24, hx1 = x + w - 2;
            if (hx1 - hx0 > 4) {
                s.put(hx0, y + h - 1, 0x25C4, cScroll);
                s.put(hx1, y + h - 1, 0x25BA, cScroll);
                for (int i = hx0 + 1; i < hx1; ++i) s.put(i, y + h - 1, 0x2592, cScroll);
                int span = hx1 - hx0 - 2;
                int pos = std::min(span, e.leftCol * span / 200);
                s.put(hx0 + 1 + pos, y + h - 1, 0x25A0, cScroll);
            }
        }
        if (isActive && active && menuOpen < 0 && dialogs.empty() && !helpOpen) {
            s.curX = tx + e.lay.colOf(*e.doc, e.cur) - e.leftCol;
            s.curY = ty + e.lay.lineOf(e.cur) - e.top;
            s.curOn = s.curX >= tx && s.curX < tx + tw && s.curY >= ty && s.curY < ty + th;
            s.curBlock = e.overwrite;
        }
    }

    void drawMsgWindow(Screen& s) {
        int x, y, w, h;
        msgRect(x, y, w, h);
        frame(s, x, y, w, h, msgFocus, U("Message"), 0, AT(BLACK, CYAN), AT(WHITE, CYAN), AT(LIGHTGRAY, CYAN));
        int rows = h - 2;
        if (msgSel < msgTop) msgTop = msgSel;
        if (msgSel >= msgTop + rows) msgTop = msgSel - rows + 1;
        for (int r = 0; r < rows; ++r) {
            int i = msgTop + r;
            if (i >= (int)msgs.size()) break;
            uint8_t at = (i == msgSel) ? (msgFocus ? cMsgSel : AT(WHITE, CYAN)) : AT(BLACK, CYAN);
            s.fill(x + 1, y + 1 + r, w - 2, 1, U' ', at);
            s.text(x + 2, y + 1 + r, msgs[i].text, at, w - 4);
        }
    }

    void drawHelp(Screen& s) {
        int w = std::min(W - 4, 72), h = std::min(H - 4, 22);
        int x = (W - w) / 2, y = 2;
        frame(s, x, y, w, h, true, U("Help"), 0, cHelp, cHelpFrame, cHelpFrame);
        s.shadow(x, y, w, h);
        int n = 0;
        while (kHelpText[n]) ++n;
        helpTop = std::clamp(helpTop, 0, std::max(0, n - (h - 2)));
        for (int r = 0; r < h - 2 && helpTop + r < n; ++r) s.hot(x + 2, y + 1 + r, kHelpText[helpTop + r], cHelp, cHelpHot);
    }

    // ------------------------------------------------------------ menu bar
    int menuX(int m) {
        int x = 1;
        for (int i = 0; i < m; ++i) x += Screen::hotLen(menus[i].title) + 2;
        return x;
    }
    int menuAtX(int x) {
        for (int i = 0; i < (int)menus.size(); ++i) {
            int mx = menuX(i);
            if (x >= mx && x < mx + Screen::hotLen(menus[i].title) + 2) return i;
        }
        return -1;
    }
    void drawMenuBar(Screen& s) {
        s.fill(0, 0, s.w, 1, U' ', cMenu);
        for (int i = 0; i < (int)menus.size(); ++i) {
            int x = menuX(i);
            bool sel = (menuOpen == i) || (menuBarActive && menuOpen < 0 && menuSel == i);
            int len = Screen::hotLen(menus[i].title);
            s.fill(x, 0, len + 2, 1, U' ', sel ? cMenuSel : cMenu);
            if (i == 0) s.put(x + 1, 0, 0x2261, sel ? cMenuSelHot : cMenu);
            else s.hot(x + 1, 0, menus[i].title, sel ? cMenuSel : cMenu, sel ? cMenuSelHot : cMenuHot);
        }
    }
    void menuRect(int m, int& x, int& y, int& w, int& h) {
        int tw = 0, kw = 0;
        for (auto& it : menus[m].items) {
            if (!it.text) continue;
            tw = std::max(tw, Screen::hotLen(it.text));
            kw = std::max(kw, (int)strlen(it.key));
        }
        w = tw + kw + 7;
        h = (int)menus[m].items.size() + 2;
        x = std::max(0, std::min(menuX(m) - 1, W - w - 2));
        y = 1;
    }
    void drawMenu(Screen& s) {
        int x, y, w, h;
        menuRect(menuOpen, x, y, w, h);
        s.fill(x, y, w, h, U' ', cMenu);
        s.box(x, y, w, h, cMenu, false);
        s.shadow(x, y, w, h);
        auto& items = menus[menuOpen].items;
        for (int i = 0; i < (int)items.size(); ++i) {
            int yy = y + 1 + i;
            if (!items[i].text) {
                s.put(x, yy, 0x251C, cMenu);
                for (int k = x + 1; k < x + w - 1; ++k) s.put(k, yy, 0x2500, cMenu);
                s.put(x + w - 1, yy, 0x2524, cMenu);
                continue;
            }
            bool sel = i == itemSel;
            uint8_t a = sel ? cMenuSel : cMenu, ha = sel ? cMenuSelHot : cMenuHot;
            s.fill(x + 1, yy, w - 2, 1, U' ', a);
            s.hot(x + 2, yy, items[i].text, a, ha);
            const char* key = items[i].key;
            if (items[i].cmd == CM_TRACK && !A.eds.empty()) key = E().tracking() ? "On" : "Off";
            s.text(x + w - 2 - (int)strlen(key), yy, key, a);
        }
    }
    int firstItem(int m) {
        for (int i = 0; i < (int)menus[m].items.size(); ++i)
            if (menus[m].items[i].text) return i;
        return 0;
    }
    void closeMenu() {
        menuOpen = -1;
        menuBarActive = false;
    }
    void runItem() {
        int c = menus[menuOpen].items[itemSel].cmd;
        closeMenu();
        cmd(c);
    }
    void menuKey(const Key& k) {
        int n = (int)menus.size();
        if (k.vk == VK_ESCAPE || k.vk == FK(10)) {
            if (menuOpen >= 0 && k.vk == VK_ESCAPE) { menuSel = menuOpen; menuOpen = -1; return; }
            closeMenu();
            return;
        }
        if (menuOpen < 0) {
            switch (k.vk) {
                case VK_LEFT: menuSel = (menuSel + n - 1) % n; break;
                case VK_RIGHT: menuSel = (menuSel + 1) % n; break;
                case VK_DOWN:
                case VK_RETURN: menuOpen = menuSel; itemSel = firstItem(menuOpen); break;
                default:
                    if (k.alt) {
                        closeMenu();
                        onKey(k);
                    }
                    break;
            }
            return;
        }
        auto& items = menus[menuOpen].items;
        int m = (int)items.size();
        switch (k.vk) {
            case VK_LEFT: menuOpen = (menuOpen + n - 1) % n; itemSel = firstItem(menuOpen); break;
            case VK_RIGHT: menuOpen = (menuOpen + 1) % n; itemSel = firstItem(menuOpen); break;
            case VK_UP: do itemSel = (itemSel + m - 1) % m; while (!items[itemSel].text); break;
            case VK_DOWN: do itemSel = (itemSel + 1) % m; while (!items[itemSel].text); break;
            case VK_HOME: itemSel = firstItem(menuOpen); break;
            case VK_RETURN: runItem(); break;
            default:
                if (k.alt) {
                    closeMenu();
                    onKey(k);
                }
                break;
        }
    }
    void menuChar(char32_t c) {
        char u = (char)toupper((int)c);
        if (menuOpen < 0) {
            for (int i = 1; i < (int)menus.size(); ++i)
                if (hotOf(menus[i].title) == u) { menuOpen = i; itemSel = firstItem(i); return; }
            return;
        }
        auto& items = menus[menuOpen].items;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].text && hotOf(items[i].text) == u) { itemSel = i; runItem(); return; }
    }

    bool altKey(const Key& k) {
        for (int i = 1; i < (int)menus.size(); ++i) {
            if (k.vk == (int)(unsigned char)hotOf(menus[i].title) && k.vk != 0) {
                menuBarActive = true;
                menuOpen = i;
                itemSel = firstItem(i);
                return true;
            }
        }
        switch (k.vk) {
            case VK_SPACE: menuBarActive = true; menuOpen = 0; itemSel = firstItem(0); return true;
            case 'X': cmd(CM_QUIT); return true;
            case '0': cmd(CM_LIST); return true;
            case VK_BACK: cmd(k.shift ? CM_REDO : CM_UNDO); return true;
            default: break;
        }
        if (k.vk >= '1' && k.vk <= '9') {
            int i = k.vk - '1';
            syncWins();
            if (i < (int)wl.size()) {
                activate(wl[i]);
                msgFocus = false;
            }
            return true;
        }
        if (k.vk == FK(3)) { cmd(CM_CLOSE); return true; }
        if (k.vk == FK(5)) { cmd(CM_USERSCR); return true; }
        if (k.vk == FK(7)) { cmd(CM_PREVMSG); return true; }
        if (k.vk == FK(8)) { cmd(CM_NEXTMSG); return true; }
        if (k.vk == FK(9)) { cmd(CM_COMPILE); return true; }
        return false;
    }

    // ------------------------------------------------------------ status line
    void drawStatus(Screen& s) {
        int y = s.h - 1;
        s.fill(0, y, s.w, 1, U' ', cMenu);
        if (prefix) {
            s.text(1, y, prefix == 'K' ? "^K  Block: B K C V Y H R W P I U N 0-9" : "^Q  Quick: F A S D R C B K Y [ ] 0-9", cMenu);
            return;
        }
        if (menuOpen >= 0 || menuBarActive) {
            const char* hint = nullptr;
            if (menuOpen >= 0 && itemSel >= 0 && itemSel < (int)menus[menuOpen].items.size())
                hint = menus[menuOpen].items[itemSel].hint;
            if (hint) {
                s.hot(1, y, "~F1~ Help ", cMenu, cMenuHot);
                s.put(11, y, 0x2502, cMenu);
                s.text(13, y, hint, cMenu);
            } else s.hot(1, y, "~F1~ Help  ~Enter~ Select  ~Esc~ Close", cMenu, cMenuHot);
            return;
        }
        if (!dialogs.empty() && dialogs.back().kind == DK_COMPILE) {
            s.hot(1, y, A.run.running ? "~Esc~ Stop (program reset)" : "Press any key", cMenu, cMenuHot);
            return;
        }
        if (msgFocus && msgShown) {
            s.hot(1, y, "~F1~ Help  ~Enter~ Go to  ~F6~ Edit window  ~Alt-F7~ Prev  ~Alt-F8~ Next  ~F10~ Menu", cMenu, cMenuHot);
            return;
        }
        s.hot(1, y, "~F1~ Help  ~F2~ Save  ~F3~ Open  ~Alt-F9~ Compile  ~F9~ Make  ~F10~ Menu", cMenu, cMenuHot);
        std::u32string right = statusMsg.empty() && !A.eds.empty() ? A.encLabel(E()) : statusMsg;
        if (!right.empty()) {
            int x = std::max(64, s.w - (int)right.size() - 1);
            s.text(x, y, right, cMenu);
        }
    }
    std::u32string statusMsg;
    void statusClick(int x) {
        if (x < 9) cmd(CM_HELP);
        else if (x < 18) cmd(CM_SAVE);
        else if (x < 27) cmd(CM_OPEN);
        else if (x < 41) cmd(CM_COMPILE);
        else if (x < 49) cmd(CM_MAKE);
        else if (x < 58) { menuBarActive = true; menuSel = 1; }
    }

    // ============================================================ edit keys
    void editKey(const Key& k) {
        Editor& e = E();
        statusMsg.clear();
        if (prefix) {
            bool letter = (k.vk >= 'A' && k.vk <= 'Z') || (k.vk >= '0' && k.vk <= '9');
            if (letter && k.ctrl && !k.alt) {
                int p = prefix;
                prefix = 0;
                prefixCmd(p, (char32_t)k.vk, true);
                return;
            }
            if (letter && !k.ctrl && !k.alt) return;  // WM_CHAR delivers it to onChar
            if (k.vk == 0xDB || k.vk == 0xDD) {           // [ ] (Ctrl-Q [ / Ctrl-Q ])
                if (!k.ctrl && !k.alt) return;            // the character follows
                int p = prefix;
                prefix = 0;
                eatChar = true;
                prefixCmd(p, k.vk == 0xDB ? U'[' : U']', true);
                return;
            }
            prefix = 0;
            if (k.vk == VK_ESCAPE) return;
        }
        bool sh = k.shift;
        if (k.ctrl && k.shift && k.vk == 'T') { A.switchTheme(TH_WP); return; }
        if (k.vk >= FK(1) && k.vk <= FK(12) && !k.alt) {
            int n = k.vk - FK(1) + 1;
            if (k.ctrl) {
                if (n == 9) cmd(CM_RUN);
                else if (n == 2) cmd(CM_RESET);
                else if (n == 10) {  // record / stop: this key is never part of the macro
                    if (A.macroRecording()) {
                        A.macroStop();
                        statusMsg = U("Macro saved");
                    } else cmd(CM_MACROS);
                }
                else if (n == 1) cmd(CM_HELPKEYS);
                return;
            }
            if (k.shift) {
                if (n == 6) cmd(CM_PREVWIN);
                if (n == 7) cmd(CM_THES);
                if (n == 9) cmd(CM_GRAMMAR);
                return;
            }
            switch (n) {
                case 1: cmd(CM_HELP); break;
                case 2: cmd(CM_SAVE); break;
                case 3: cmd(CM_OPEN); break;
                case 5: cmd(CM_ZOOM); break;
                case 6: cmd(CM_NEXT); break;
                case 9: cmd(CM_MAKE); break;
                case 11: A.toggleFullscreen(); break;
                default: break;
            }
            return;
        }
        if (k.ctrl && !k.alt) {
            if (A.set.wordstar) {
                switch (k.vk) {
                    case 'E': e.up(false); return;
                    case 'X': e.down(false); return;
                    case 'S': e.left(false); return;
                    case 'D': e.right(false); return;
                    case 'A': e.wordLeft(false); return;
                    case 'F': e.wordRight(false); return;
                    case 'R': e.pageUp(pageRows(), false); return;
                    case 'C': e.pageDown(pageRows(), false); return;
                    case 'W': e.top = std::max(0, e.top - 1); noScroll = true; return;
                    case 'Z': e.top += 1; noScroll = true; return;
                    case 'G': e.del(); return;
                    case 'H': e.backspace(); return;
                    case 'V': e.overwrite = !e.overwrite; return;
                    default: break;
                }
            } else {
                switch (k.vk) {
                    case 'C': A.copy(e); return;
                    case 'X': A.cut(e); return;
                    case 'V': A.paste(e); return;
                    case 'Z': e.undo(); return;
                    case 'A': cmd(CM_SELALL); return;
                    case 'S': cmd(CM_SAVE); return;
                    case 'F': cmd(CM_FIND); return;
                    case 'O': cmd(CM_OPEN); return;
                    case 'P': cmd(CM_PRINT); return;
                    case 'E': cmd(CM_CENTER); return;
                    case 'R': cmd(CM_RIGHT); return;
                    default: break;
                }
            }
            switch (k.vk) {
                case 'K': prefix = 'K'; return;
                case 'Q': prefix = 'Q'; return;
                case 'Y': e.delLine(); return;
                case 'N': {
                    Pos p = e.cur;
                    e.newline();
                    e.moveTo(p, false);
                    return;
                }
                case 'T': e.delWordRight(); return;
                case 'L': cmd(CM_AGAIN); return;
                case 'B': cmd(CM_BOLD); return;
                case 'I': cmd(CM_ITALIC); return;
                case 'U': cmd(CM_UNDER); return;
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: case VK_PRIOR: e.docHome(sh); return;
                case VK_END: case VK_NEXT: e.docEnd(sh); return;
                case VK_INSERT: A.copy(e); return;
                case VK_DELETE: cmd(CM_CLEAR); return;
                case VK_BACK: e.delWordAt(); return;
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
            case VK_PRIOR: e.pageUp(pageRows(), sh); break;
            case VK_NEXT: e.pageDown(pageRows(), sh); break;
            case VK_INSERT:
                if (sh) A.paste(e);
                else e.overwrite = !e.overwrite;
                break;
            case VK_DELETE:
                if (sh) A.cut(e);
                else e.del();
                break;
            case VK_BACK: e.backspace(); break;
            case VK_RETURN: e.newline(); break;
            case VK_TAB:
                if (e.inTable()) e.nextCell(sh ? -1 : 1);
                else if (!sh) e.typeChar(U'\t');
                break;
            case VK_ESCAPE: if (e.selOn) e.endSel(); break;
            default: break;
        }
    }
    int pageRows() {
        int x, y, w, h;
        winRect(x, y, w, h);
        return std::max(1, h - 3);
    }

    void prefixCmd(int p, char32_t c, bool) {
        Editor& e = E();
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        if (u < 32) u += 64;  // Ctrl-letter as second key
        if (p == 'K') {
            switch (u) {
                case U'B': e.bb = e.cur; e.bbSet = true; e.blockHidden = false; e.endSel(); break;
                case U'K': e.bk = e.cur; e.bkSet = true; e.blockHidden = false; e.endSel(); break;
                case U'H': e.blockHidden = !e.blockHidden; break;
                case U'C': blockCopyMove(false); break;
                case U'V': blockCopyMove(true); break;
                case U'N':
                    e.colSel = !e.colSel;
                    statusMsg = e.colSel ? U("Column blocks") : U("Line blocks");
                    break;
                case U'Y':
                    if (e.colSel && e.hasSel()) {
                        e.colDelete();
                        e.endSel();
                    } else if (e.blockValid()) {
                        e.beginEdit(0);
                        e.doc->erase(e.bb, e.bk);
                        e.bbSet = e.bkSet = false;
                    } else if (e.hasSel()) e.deleteSel();
                    break;
                case U'R': readBlockFile(); break;
                case U'W': writeBlockFile(); break;
                case U'P': printBlock(); break;
                case U'S': case U'D': cmd(CM_SAVE); break;
                case U'I': indentBlock(1); break;
                case U'U': indentBlock(-1); break;
                case U'Q': break;
                default:
                    if (u >= U'0' && u <= U'9') {
                        e.marks[u - U'0'] = e.cur;
                        e.markSet[u - U'0'] = true;
                        statusMsg = U("Marker ") + std::u32string(1, u) + U(" set");
                    }
                    break;
            }
        } else if (p == 'Q') {
            switch (u) {
                case U'F': cmd(CM_FIND); break;
                case U'A': cmd(CM_REPLACE); break;
                case U'S': e.moveTo(Pos{e.cur.p, 0}, false); break;
                case U'D': e.moveTo(Pos{e.cur.p, (int)e.doc->paras[e.cur.p].t.size()}, false); break;
                case U'R': e.docHome(false); break;
                case U'C': e.docEnd(false); break;
                case U'B': if (e.bbSet) e.moveTo(e.bb, false); break;
                case U'K': if (e.bkSet) e.moveTo(e.bk, false); break;
                case U'Y': {
                    Pos end{e.cur.p, (int)e.doc->paras[e.cur.p].t.size()};
                    if (e.cur < end) {
                        e.beginEdit(0);
                        e.doc->erase(e.cur, end);
                    }
                    break;
                }
                case U'[': case U']': matchPair(); break;
                case U'E': { e.ensureLayout(); e.moveTo(e.lay.posAt(*e.doc, e.top, e.curCol()), false); break; }
                case U'X': {
                    e.ensureLayout();
                    e.moveTo(e.lay.posAt(*e.doc, e.top + pageRows(), e.curCol()), false);
                    break;
                }
                default:
                    if (u >= U'0' && u <= U'9') {
                        int i = u - U'0';
                        if (e.markSet[i]) e.moveTo(e.marks[i], false);
                    }
                    break;
            }
        }
    }

    void blockCopyMove(bool move) {
        Editor& e = E();
        if (e.hasSel()) {
            Pos a, b;
            e.selRange(a, b);
            e.bb = a;
            e.bk = b;
            e.bbSet = e.bkSet = true;
            e.endSel();
        }
        if (!e.blockValid()) { statusMsg = U("No block marked"); return; }
        if (e.cur > e.bb && e.cur < e.bk) return;
        Frag f = e.doc->extract(e.bb, e.bk);
        e.beginEdit(0);
        Pos at = e.cur;
        Pos end = e.doc->insert(at, f, false);
        Pos ns = at, ne = end;
        e.doc->track(&ns);
        e.doc->track(&ne);
        if (move) e.doc->erase(e.bb, e.bk);
        e.doc->untrack(&ns);
        e.doc->untrack(&ne);
        e.bb = ns;
        e.bk = ne;
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
        e.moveTo(ns, false);
    }

    void indentBlock(int dir) {
        Editor& e = E();
        Pos a, b;
        if (!e.getBlock(a, b)) { a = b = e.cur; }
        e.beginEdit(0);
        for (int p = a.p; p <= b.p; ++p) {
            if (p == b.p && b.o == 0 && b.p > a.p) break;
            auto& t = e.doc->paras[p].t;
            if (dir > 0) {
                Frag f(1);
                f[0].t.push_back(Ch{U' ', 0});
                e.doc->insert(Pos{p, 0}, f, false);
            } else if (!t.empty() && (t[0].c == U' ' || t[0].c == U'\t')) {
                e.doc->erase(Pos{p, 0}, Pos{p, 1});
            }
        }
    }

    // ============================================================ commands
    void cmd(int c) {
        Editor& e = E();
        std::wstring err;
        switch (c) {
            case CM_ABOUT:
                messageBox("About", {U(""), U("RetroWrite"), U(""), U("Version 1.53"), U(""),
                                     U("A word processor with twelve 1980s looks."), U("Ctrl-Shift-L chooses one."), U(""),
                                     U("Thesaurus: WordNet 3.0 (c) 2006 Princeton University"), U("")},
                           {"O~K~"}, nullptr);
                break;
            case CM_WPMODE: A.switchTheme(TH_WP); break;
            case CM_WSMODE: A.switchTheme(TH_WS); break;
            case CM_WDMODE: A.switchTheme(TH_WD); break;
            case CM_NEW: A.newDoc(); msgFocus = false; break;
            case CM_OPEN: fileDialog(false, "Open a File", [this](const std::wstring& p) { openPath(p); }); break;
            case CM_SAVE:
                if (e.doc->path.empty()) cmd(CM_SAVEAS);
                else if (!A.save(e, e.doc->path, err)) error(err);
                else statusMsg = U("Saved");
                break;
            case CM_SAVEAS:
                fileDialog(true, "Save File As", [this](const std::wstring& p) { saveTo(p); });
                break;
            case CM_SAVEALL:
                for (auto& ed : A.eds)
                    if (ed->doc->dirty && !ed->doc->path.empty() && !A.save(*ed, ed->doc->path, err)) error(err);
                break;
            case CM_CHDIR: chdirDialog(); break;
            case CM_RUN:
                if (isCode(e)) {
                    startBuild(App::RUN_BUILDRUN);
                    break;
                }
                [[fallthrough]];  // documents print
            case CM_PRINT:
                if (!A.print(e, 0, 0, true, err) && !err.empty()) error(err);
                break;
            case CM_PDF:
                fileDialog(true, "Export PDF", [this](const std::wstring& p) {
                    std::wstring err, path = p;
                    if (extOf(path) != L".pdf") path += L".pdf";
                    if (!A.pdf(E(), path, err)) error(err);
                    else statusMsg = U("PDF written");
                }, L"*.pdf");
                break;
            case CM_DOSSHELL: A.minimize(); break;
            case CM_QUIT: quitCheck(); break;
            case CM_UNDO: e.undo(); break;
            case CM_REDO: e.redo(); break;
            case CM_CUT: A.cut(e); break;
            case CM_COPY: A.copy(e); break;
            case CM_PASTE: A.paste(e); break;
            case CM_CLEAR: {
                Pos a, b;
                if (e.getBlock(a, b)) {
                    e.beginEdit(0);
                    e.doc->erase(a, b);
                    e.endSel();
                    e.bbSet = e.bkSet = false;
                }
                break;
            }
            case CM_SELALL: e.moveTo(Pos{0, 0}, false); e.startSel(false); e.moveTo(e.doc->end(), true); break;
            case CM_BOLD: e.toggleAttr(A_BOLD); break;
            case CM_ITALIC: e.toggleAttr(A_ITALIC); break;
            case CM_UNDER: e.toggleAttr(A_UNDER); break;
            case CM_CENTER: e.setAlign(AL_CENTER); break;
            case CM_RIGHT: e.setAlign(AL_RIGHT); break;
            case CM_LEFT: e.setAlign(AL_LEFT); break;
            case CM_INDENT: indentBlock(1); break;
            case CM_UNINDENT: indentBlock(-1); break;
            case CM_FIND: findDialog(false); break;
            case CM_REPLACE: findDialog(true); break;
            case CM_AGAIN: searchAgain(); break;
            case CM_GOTO: gotoDialog(); break;
            case CM_PRINTSETUP: A.printerSetup(); break;
            case CM_PREVIEW: {
                wchar_t* t = _wgetenv(L"TEMP");
                std::wstring path = std::wstring(t ? t : L".") + L"\\RetroWrite-preview.pdf";
                if (!A.pdf(e, path, err)) error(err);
                else A.openWithShell(path);
                break;
            }
            case CM_COMPILE:
                if (isCode(e)) startBuild(App::RUN_COMPILE);
                else compile();
                break;
            case CM_MAKE:
                if (isCode(e)) startBuild(App::RUN_COMPILE);
                else make(false);
                break;
            case CM_BUILD:
                if (isCode(e)) startBuild(App::RUN_COMPILE, true);
                else make(true);
                break;
            case CM_LINK: startBuild(App::RUN_COMPILE); break;
            case CM_RESET:
                if (A.run.running) A.runStop();
                else statusMsg = U("Program not running");
                break;
            case CM_USERSCR:
                if (A.run.output.empty() && !isCode(e)) A.minimize();  // nothing ran yet: the old Alt-F5
                else userScr = true;
                break;
            case CM_RMMSGS:
                msgs.clear();
                msgSel = msgTop = 0;
                runMsgs = false;
                msgFocus = false;
                break;
            case CM_RUNCMDS: compilerDialog(); break;
            case CM_MERGE: A.openMerge(e); break;
            case CM_TRACK:
                e.setTracking(!e.tracking());
                statusMsg = e.tracking() ? U("Track changes on") : U("Track changes off");
                break;
            case CM_NEXTREV:
                if (!e.nextRevision(1)) statusMsg = e.revisionCount() ? U("No more changes") : U("No changes");
                break;
            case CM_ACCEPT:
            case CM_REJECT: {
                int n = c == CM_ACCEPT ? e.acceptRevisions(false) : e.rejectRevisions(false);
                if (!n) statusMsg = U("No change at the cursor");
                else {
                    statusMsg = c == CM_ACCEPT ? U("Accepted") : U("Rejected");
                    e.nextRevision(1);  // on to the next one, like Word
                }
                break;
            }
            case CM_REVISIONS: A.openRevisions(e); break;
            case CM_COMPARE: compareDialog(); break;
            case CM_COMMENT: commentDialog(); break;
            case CM_STYLE: styleDialog(); break;
            case CM_OUTLINE: A.openOutline(e); break;
            case CM_PAGESETUP: A.openPageSetup(e); break;
            case CM_GLOSSARY: glossaryDialog(); break;
            case CM_WORDCOUNT: A.openWordCount(); break;
            case CM_MACROS: macroDialog(); break;
            case CM_PREFS: prefsDialog(); break;
            case CM_INFO: info(); break;
            case CM_OPTIONS: optionsDialog(); break;
            case CM_FULLSCREEN: A.toggleFullscreen(); break;
            case CM_FONT9: A.setFont9(!A.set.nineDot); break;
            case CM_FIXED80: A.setFixed80(!A.set.fixed80); break;
            case CM_THES: thesDialog(); break;
            case CM_RECENT: recentDialog(); break;
            case CM_RELOAD: revert(); break;
            case CM_ENCODING: encodingDialog(); break;
            case CM_INTEGRATION: integrationDialog(); break;
            case CM_GRAMMAR: grammarLint(); break;
            case CM_GSTATS: grammarStatsBox(); break;
            case CM_ZOOM: zoomed = !zoomed; break;
            case CM_TILE: zoomed = false; arrange = AR_TILE; break;
            case CM_CASCADE: zoomed = false; arrange = AR_CASCADE; break;
            case CM_NEWWIN: msgFocus = false; newWindow(); break;
            case CM_NEXT:
            case CM_PREVWIN: {
                syncWins();
                int dir = c == CM_NEXT ? 1 : -1, k = activeWin(), n = (int)wl.size();
                if (msgFocus) {
                    msgFocus = false;
                    if (n > 0) activate(wl[dir > 0 ? 0 : n - 1]);
                } else if (msgShown && (dir > 0 ? k == n - 1 : k == 0)) {
                    msgFocus = true;
                } else nextWindow(dir);
                break;
            }
            case CM_CLOSE:
                if (msgFocus && msgShown) { msgShown = msgFocus = false; break; }
                closeWindow(&A.ed());
                break;
            case CM_MATCHPAIR: matchPair(); break;
            case CM_TABLE: tableDialog(); break;
            case CM_FOOTNOTE: footnoteDialog(); break;
            case CM_LIST: windowList(); break;
            case CM_MSGWIN: msgShown = !msgShown; if (!msgShown) msgFocus = false; break;
            case CM_HELP: helpOpen = true; helpTop = 0; break;
            case CM_HELPKEYS: helpOpen = true; helpTop = 7; break;
            case CM_PREVMSG:
            case CM_NEXTMSG:
                if (runMsgs) runNextMsg(c == CM_NEXTMSG ? 1 : -1);
                else if (!msgs.empty()) {
                    msgSel = c == CM_NEXTMSG ? std::min((int)msgs.size() - 1, msgSel + 1) : std::max(0, msgSel - 1);
                    jumpToMsg();
                }
                break;
            default: break;
        }
    }

    // ================================================================ 1.7: compile / run
    bool menusCode = false;
    bool userScr = false;        // Alt-F5 User screen (the program's output)
    bool runMsgs = false;        // the Message window holds compiler messages (A.run.msgs)
    bool runWatch = false;       // a build started here is running: keep the Compiling box live
    int runWhat = 0;
    bool runHasCompile = true;
    unsigned long runSeq = ~0ul;
    std::u32string runName, runExe;
    std::wstring runDir;
    int runLines = 0;

    static std::wstring runIniPath() {
        const wchar_t* a = _wgetenv(L"APPDATA");
        return (a && *a ? std::wstring(a) + L"\\RetroWrite" : std::wstring(L".")) + L"\\RetroWrite.ini";
    }
    static std::wstring iniRun(const std::wstring& key, bool* found = nullptr) {
        std::vector<wchar_t> buf(4096);
        GetPrivateProfileStringW(L"Run", key.c_str(), L"\x01", buf.data(), (unsigned long)buf.size(), runIniPath().c_str());
        bool f = buf[0] != 1;
        if (found) *found = f;
        return f ? std::wstring(buf.data()) : std::wstring();
    }
    static std::wstring a2w(const char* a) {
        std::wstring w;
        while (a && *a) w += (wchar_t)(unsigned char)*a++;
        return w;
    }
    static std::wstring trimW(std::wstring s) {
        while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
        size_t i = 0;
        while (i < s.size() && (s[i] == L' ' || s[i] == L'\t')) ++i;
        return s.substr(i);
    }
    // the (unexpanded) compile and run commands for a file type: [Run] in the INI, else run.h's defaults
    static void runCommands(const std::wstring& key, std::wstring& comp, std::wstring& run, std::wstring* defComp = nullptr,
                            std::wstring* defRun = nullptr) {
        const runp::LangCmds* d = runp::findDefaults(key);
        std::wstring dc = d ? a2w(d->compile) : L"", dr = d ? a2w(d->run) : L"";
        bool f;
        comp = iniRun(key + L".compile", &f);
        if (!f) comp = dc;
        run = iniRun(key + L".run", &f);
        if (!f) run = dr;
        if (defComp) *defComp = dc;
        if (defRun) *defRun = dr;
    }
    // a program (Compile / Run do the real thing) rather than a document
    bool isCode(const Editor& e) const {
        const std::wstring& p = e.doc->path;
        if (p.empty()) return false;
        int l = synLangFor(p);
        if (l != SL_NONE && l != SL_MD) return true;
        std::wstring key = runp::extKey(p);
        if (key == L"none") return false;
        if (runp::findDefaults(key)) return true;
        return !iniRun(key + L".compile").empty() || !iniRun(key + L".run").empty();
    }
    void refreshMenus() {
        bool code = !A.eds.empty() && isCode(A.ed());
        if (code == menusCode) return;
        menusCode = code;
        menus = buildMenus(code);
        if (menuOpen >= (int)menus.size()) menuOpen = -1;
        if (menuOpen >= 0 && itemSel >= (int)menus[menuOpen].items.size()) itemSel = firstItem(menuOpen);
    }

    void startBuild(int what, bool saveAll = false) {
        Editor& e = E();
        if (e.doc->path.empty()) {
            fileDialog(true, "Save File As", [this, what](const std::wstring& p) {
                saveTo(p);
                if (!E().doc->path.empty()) startBuild(what);
            });
            return;
        }
        if (A.run.running) {
            messageBox("Error", {U(""), U("The program is still running."), U("Run|Program reset (Ctrl-F2) stops it.")},
                       {"O~K~"}, nullptr);
            return;
        }
        if (saveAll) cmd(CM_SAVEALL);
        runName = dosName(e);
        std::u32string base = runName;
        size_t dot = base.rfind(U'.');
        if (dot != std::u32string::npos && dot > 0) base.resize(dot);
        runExe = base + U(".EXE");
        runDir = dirOf(e.doc->path);
        runLines = (int)e.doc->paras.size();
        runWhat = what;
        std::wstring comp, run;
        runCommands(runp::extKey(e.doc->path), comp, run);
        runHasCompile = !trimW(comp).empty();
        if (!A.runBuild(e, what)) {
            std::u32string n = A.notice;
            A.notice.clear();
            messageBox("Error", {U(""), n.empty() ? U("Nothing to compile") : n}, {"O~K~"}, nullptr);
            return;
        }
        runWatch = true;
        runSeq = ~0ul;
        runMsgs = true;
        msgs.clear();
        msgSel = msgTop = 0;
        msgShown = true;
        msgFocus = false;
        statusMsg.clear();
        Dialog& d = newDialog("Compiling", 46, 13);
        d.kind = DK_COMPILE;
        for (int i = 0; i < 10; ++i) d.c.push_back(stat(3, 1 + i, 41, U("")));
        pollRun();
    }

    int countKind(int kind) const {
        int n = 0;
        for (const App::RunMsg& m : A.run.msgs)
            if (m.kind == kind) ++n;
        return n;
    }
    // "Error T.C 8: 'x' undeclared ..." from gcc's "t.c:8:5: error: 'x' undeclared ..."
    std::u32string tcMessage(const App::RunMsg& m) {
        std::u32string t = m.text;
        static const char* keys[] = {": fatal error: ", ": error: ", ": warning: ", ": note: ", ": Error: ", ": Warning: ",
                                     ": error ", ": warning "};
        bool cut = false;
        for (const char* k : keys) {
            size_t at = t.find(U(k));
            if (at != std::u32string::npos) {
                t = t.substr(at + strlen(k));
                cut = true;
                break;
            }
        }
        if (!cut && m.line > 0) {  // drop "file:line[:col]:" / "file(line):"
            std::u32string ln = itou(m.line);
            size_t at = t.find(U(":") + ln);
            if (at == std::u32string::npos) at = t.find(U("(") + ln);
            if (at != std::u32string::npos) {
                size_t j = at + 1 + ln.size();
                while (j < t.size() && (t[j] == U':' || t[j] == U')' || t[j] == U',' || (t[j] >= U'0' && t[j] <= U'9'))) ++j;
                while (j < t.size() && t[j] == U' ') ++j;
                if (j < t.size()) t = t.substr(j);
            }
        }
        while (!t.empty() && t[0] == U' ') t.erase(0, 1);
        std::u32string k = m.kind == 2 ? U("Error") : m.kind == 1 ? U("Warning") : U("Note");
        if (m.file.empty()) return k + U(": ") + t;
        std::u32string f = upperName(fileNameOf(m.file));
        return k + U(" ") + f + (m.line > 0 ? U(" ") + itou(m.line) : U("")) + U(": ") + t;
    }
    void rebuildRunMsgs() {
        int keep = msgSel;
        msgs.clear();
        bool runOnly = runWhat == App::RUN_BUILDRUN && !runHasCompile;
        msgs.push_back(MsgEntry{runOnly ? U("Running ") + runName + U(":") : U("Compiling ") + runName + U(":")});
        for (int i = 0; i < (int)A.run.msgs.size(); ++i) {
            MsgEntry m;
            m.text = tcMessage(A.run.msgs[i]);
            m.run = i;
            msgs.push_back(m);
        }
        if (A.run.msgs.empty() && !A.run.running && A.run.exitCode != 0) {  // no locations: show what it said
            int n = 0;
            for (const std::u32string& l : A.run.output) {
                if (l.size() >= 2 && l[0] == U'>' && l[1] == U' ') continue;
                msgs.push_back(MsgEntry{l});
                if (++n >= 500) break;
            }
        }
        for (int i = 0; i < (int)msgs.size(); ++i)
            if (msgs[i].run >= 0 && msgs[i].run == A.run.cur) keep = i;
        msgSel = std::clamp(keep, 0, (int)msgs.size() - 1);
    }
    Dialog* compileBox() {
        for (auto& d : dialogs)
            if (d.kind == DK_COMPILE) return &d;
        return nullptr;
    }
    void updateCompileBox(bool done) {
        Dialog* d = compileBox();
        if (!d || d->c.size() < 10) return;
        int errs = countKind(2), warns = countKind(1);
        int steps = 0;
        for (const std::u32string& l : A.run.output)
            if (l.size() >= 2 && l[0] == U'>' && l[1] == U' ') ++steps;
        bool running = runWhat == App::RUN_BUILDRUN && (!runHasCompile || steps >= 2);
        auto col = [](const std::u32string& a, const std::u32string& b, const std::u32string& c) {
            std::u32string s = a;
            while (s.size() < 15) s += U' ';
            s += b;
            while (s.size() < 25) s += U' ';
            return s + c;
        };
        std::u32string act = done ? U("Done") : running ? U("Running:    ") + runExe : U("Compiling:  ") + runName;
        if (done && A.run.exitCode == -1) act = U("Stopped");
        d->c[0].value = U("Main file:  ") + runName;
        d->c[1].value = act;
        d->c[2].value = U("");
        d->c[3].value = col(U(""), U("Total"), U("File"));
        d->c[4].value = col(U("Lines:"), itou(runLines), itou(runLines));
        d->c[5].value = col(U("Warnings:"), itou(warns), itou(warns));
        d->c[6].value = col(U("Errors:"), itou(errs), itou(errs));
        d->c[7].value = U("");
        d->c[8].value = !done ? U("") : A.run.exitCode == -1 ? U("Program reset") : U("Exit code:  ") + itou(A.run.exitCode);
        d->c[9].value = !done ? U("") : A.run.exitCode == -1 ? U("Stopped  :  Press any key")
                                    : (errs || A.run.exitCode != 0) ? U("Errors   :  Press any key")
                                    : warns ? U("Warnings :  Press any key") : U("Success  :  Press any key");
    }
    void pollRun() {
        if (!runWatch) return;
        bool done = !A.run.running;
        if (A.run.seq != runSeq || done) {
            runSeq = A.run.seq;
            rebuildRunMsgs();
            updateCompileBox(done);
        }
        if (!done) return;
        runWatch = false;
        A.notice.clear();  // the box and the Message window say it
        int errs = countKind(2), warns = countKind(1);
        bool output = false;
        for (const std::u32string& l : A.run.output)
            if (!(l.size() >= 2 && l[0] == U'>' && l[1] == U' ')) output = true;
        if (runWhat == App::RUN_BUILDRUN && errs == 0 && A.run.exitCode != -1 && (!runHasCompile || stepsRun() >= 2)) {
            // it compiled and ran: back to the IDE, the program's output on the User screen
            for (size_t i = 0; i < dialogs.size(); ++i)
                if (dialogs[i].kind == DK_COMPILE) {
                    dialogs.erase(dialogs.begin() + i);
                    break;
                }
            if (output) userScr = true;
            msgFocus = false;
            return;
        }
        if (errs || warns) {
            msgFocus = true;
            for (int i = 0; i < (int)msgs.size(); ++i)
                if (msgs[i].run >= 0 && !A.run.msgs[msgs[i].run].file.empty()) {
                    msgSel = i;
                    break;
                }
        }
    }
    int stepsRun() const {
        int steps = 0;
        for (const std::u32string& l : A.run.output)
            if (l.size() >= 2 && l[0] == U'>' && l[1] == U' ') ++steps;
        return steps;
    }
    void runNextMsg(int dir) {
        int i = A.runNext(dir);
        if (i < 0) return;  // the notice says "No more messages"
        A.notice.clear();
        if (A.run.seq != runSeq) rebuildRunMsgs();
        for (int k = 0; k < (int)msgs.size(); ++k)
            if (msgs[k].run == i) msgSel = k;
        msgShown = true;
        msgFocus = false;
    }
    void drawUserScreen(Screen& s) {
        const uint8_t at = AT(LIGHTGRAY, BLACK);
        s.clear(at);
        std::vector<std::u32string> lines;
        std::u32string prompt = upperName(runDir.empty() ? A.cwd() : runDir) + U(">");
        for (const std::u32string& l : A.run.output) {
            if (l.size() >= 2 && l[0] == U'>' && l[1] == U' ') lines.push_back(prompt + l.substr(2));
            else lines.push_back(l);
        }
        if (A.run.output.empty()) lines.push_back(prompt);
        int n = (int)lines.size(), first = std::max(0, n - s.h);
        for (int y = 0; first + y < n && y < s.h; ++y) s.text(0, y, lines[first + y], at, s.w);
        s.curOn = false;
    }

    // Options|Compiler commands: [Run] <ext>.compile / .run / .console in RetroWrite.ini
    void compilerDialog() {
        Editor& e = E();
        std::wstring key = e.doc->path.empty() ? L"c" : runp::extKey(e.doc->path);
        if (key == L"none") key = L"c";
        std::wstring comp, run, dc, dr;
        runCommands(key, comp, run, &dc, &dr);
        bool f;
        std::wstring g = iniRun(L"console", &f);
        bool globalCon = f && _wtoi(g.c_str()) != 0;
        std::wstring cv = iniRun(key + L".console", &f);
        bool con = f ? _wtoi(cv.c_str()) != 0 : globalCon;
        std::u32string what = key == L"make" ? U("makefiles") : U(".") + upperName(key) + U(" files");
        Dialog& d = newDialog("Compiler Commands", 70, 17);
        d.c.push_back(stat(3, 1, 64, U("Commands for ") + what + U("   ([Run] in RetroWrite.ini)")));
        d.c.push_back(label(3, 3, "~C~ompile (Alt-F9, F9)", 2));
        d.c.push_back(input(3, 4, 64, fromW(comp)));
        d.c.push_back(label(3, 6, "~R~un (Ctrl-F9)", 4));
        d.c.push_back(input(3, 7, 64, fromW(run)));
        d.c.push_back(check(3, 9, 64, "Run in a console ~w~indow (programs that read the keyboard)", con));
        d.c.push_back(stat(3, 11, 64, U("$(FILE) $(DIR) $(NAME) $(EXT) $(EXE) $(MAKE)   empty = none")));
        d.c.push_back(button(3, 13, "O~K~", 1, true));
        d.c.push_back(button(17, 13, "~D~efaults", 2));
        d.c.push_back(button(33, 13, "~O~utput...", 3));
        d.c.push_back(button(51, 13, "Cancel", 0));
        d.focus = 2;
        d.onButton = [this, key, dc, dr, globalCon](Dialog& d, int id) {
            if (id == 0) return true;
            if (id == 2) {
                d.c[2].value = fromW(dc);
                d.c[2].icur = (int)d.c[2].value.size();
                d.c[4].value = fromW(dr);
                d.c[4].icur = (int)d.c[4].value.size();
                d.c[5].checked = globalCon;
                return false;
            }
            if (id == 3) {
                dialogs.pop_back();
                A.openRunOutput();
                return false;
            }
            std::wstring ini = runIniPath();
            auto put = [&](const std::wstring& k, const std::wstring& v, const std::wstring& def) {
                if (v == def) WritePrivateProfileStringW(L"Run", k.c_str(), nullptr, ini.c_str());
                else {
                    // GetPrivateProfileString drops one pair of quotes around a value: protect "prog" "arg"
                    std::wstring w = v.size() >= 2 && v.front() == L'"' && v.back() == L'"' ? L"\"" + v + L"\"" : v;
                    WritePrivateProfileStringW(L"Run", k.c_str(), w.c_str(), ini.c_str());
                }
            };
            put(key + L".compile", trimW(toW(d.c[2].value)), dc);
            put(key + L".run", trimW(toW(d.c[4].value)), dr);
            put(key + L".console", d.c[5].checked ? L"1" : L"0", globalCon ? L"1" : L"0");
            menusCode = !menusCode;  // the file type may have become a program
            refreshMenus();
            statusMsg = U("Commands saved");
            return true;
        };
    }

    // ================================================================ 1.7: documents
    void compareDialog() {
        fileDialog(false, "Compare With File", [this](const std::wstring& p) {
            Document older;
            std::wstring err;
            if (!loadDocument(p, older, err)) {
                error(err);
                return;
            }
            std::shared_ptr<Document> newer = E().doc;
            Document res;
            if (!compareDocuments(older, *newer, res)) {
                messageBox("Information", {U(""), U("No differences: the document matches ") + upperName(fileNameOf(p))}, {"O~K~"},
                           nullptr);
                return;
            }
            Editor* ne = A.newDoc();
            if (!ne) return;
            ne->doc->takeContent(std::move(res));
            ne->doc->dirty = true;
            ne->moveTo(Pos{0, 0}, false);
            messageBox("Information",
                       {U(""), U("Compared with ") + upperName(fileNameOf(p)) + U(":"),
                        itou(ne->revisionCount()) + U(" change(s), shown in this new window."), U(""),
                        U("Tools|Next change, Accept change, Reject change.")},
                       {"O~K~"}, nullptr);
        });
    }
    static std::u32string fragText(const std::vector<Para>& f) {
        std::u32string t;
        for (size_t k = 0; k < f.size(); ++k) {
            if (k) t += U' ';
            for (const Ch& c : f[k].t) t += c.c;
        }
        return t;
    }
    static Frag plainFrag(const std::u32string& v) {
        Frag f(1);
        for (char32_t c : v) f[0].t.push_back(Ch{c, 0});
        return f;
    }
    void commentDialog() {
        Editor& e = E();
        int id = e.commentAt();
        std::u32string text, who;
        if (id > 0) {
            auto it = e.doc->comments.find(id);
            if (it != e.doc->comments.end()) {
                text = fragText(it->second.text);
                who = it->second.author + (it->second.date.size() >= 10 ? U("  ") + it->second.date.substr(0, 10) : U(""));
            }
        }
        Dialog& d = newDialog(id > 0 ? "Edit Comment" : "Insert Comment", 64, 10);
        d.c.push_back(label(3, 2, "Comment ~t~ext", 1));
        d.c.push_back(input(3, 3, 58, text));
        d.c.push_back(stat(3, 4, 58, who.empty() ? U("") : U("By ") + who));
        d.c.push_back(button(6, 7, "O~K~", 1, true));
        if (id > 0) d.c.push_back(button(22, 7, "~D~elete", 2));
        d.c.push_back(button(40, 7, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this, id](Dialog& d, int bid) {
            if (bid == 0) return true;
            Editor& e = E();
            if (bid == 2 && id > 0) {
                e.deleteComment(id);
                statusMsg = U("Comment deleted");
                return true;
            }
            if (id > 0) e.setCommentText(id, plainFrag(d.c[1].value));
            else if (!d.c[1].value.empty()) e.insertComment(plainFrag(d.c[1].value), fromW(A.set.userName));
            return true;
        };
    }
    void styleDialog() {
        Editor& e = E();
        Dialog& d = newDialog("Paragraph Style", 48, 16);
        d.c.push_back(label(3, 2, "~S~tyles", 1));
        Ctl L = list(3, 3, 28, 10);
        for (const StyleDef& st : e.doc->styles) L.items.push_back(st.name);
        L.sel = std::clamp(e.styleAt(), 0, std::max(0, (int)L.items.size() - 1));
        d.c.push_back(L);
        d.c.push_back(button(34, 3, "O~K~", 1, true));
        d.c.push_back(button(34, 6, "Cancel", 0));
        d.c.push_back(check(3, 14, 40, "~T~o the end of the document", false));
        d.focus = 1;
        d.onList = [this](Dialog& d, int, bool act) {
            if (act) pressButton(d, 1);
        };
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            Editor& e = E();
            int sel = d.c[1].sel;
            if (sel >= 0 && sel < (int)e.doc->styles.size()) e.setStyle(sel, d.c[4].checked);
            return true;
        };
    }
    void glossaryDialog() {
        Dialog& d = newDialog("Glossary", 56, 17);
        d.c.push_back(label(3, 2, "~N~ame", 1));
        d.c.push_back(input(3, 3, 30, U("")));
        d.c.push_back(label(3, 5, "~E~ntries", 3));
        Ctl L = list(3, 6, 30, 8);
        L.items = A.glossaryNames();
        d.c.push_back(L);
        d.c.push_back(button(38, 3, "~I~nsert", 1, true));
        d.c.push_back(button(38, 6, "~D~efine", 2));
        d.c.push_back(button(38, 9, "De~l~ete", 3));
        d.c.push_back(button(38, 12, "Cancel", 0));
        d.c.push_back(stat(3, 15, 50, U("Define stores the marked block under the name.")));
        if (!d.c[3].items.empty()) {
            d.c[1].value = d.c[3].items[0];
            d.c[1].icur = (int)d.c[1].value.size();
        }
        d.focus = d.c[3].items.empty() ? 1 : 3;
        d.onList = [this](Dialog& d, int, bool act) {
            int s = d.c[3].sel;
            if (s >= 0 && s < (int)d.c[3].items.size()) {
                d.c[1].value = d.c[3].items[s];
                d.c[1].icur = (int)d.c[1].value.size();
                d.c[1].fresh = true;
            }
            if (act) pressButton(d, 1);
        };
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            std::u32string name = d.c[1].value;
            while (!name.empty() && name.back() == U' ') name.pop_back();
            if (name.empty()) return false;
            Editor& e = E();
            if (id == 1) {
                dialogs.pop_back();
                if (!A.glossaryInsert(e, name)) error(L"No glossary entry " + toW(name));
                return false;
            }
            if (id == 2) {
                Pos a, b;
                if (e.colSel || !e.getBlock(a, b)) {
                    dialogs.pop_back();
                    error(L"Mark a block first: Define stores the block under the name");
                    return false;
                }
                A.glossaryDefine(name, e.doc->extract(a, b));
                statusMsg = U("Entry defined");
            } else if (!A.glossaryDelete(name)) {
                A.beep();
                return false;
            }
            d.c[3].items = A.glossaryNames();
            d.c[3].sel = std::clamp(d.c[3].sel, 0, std::max(0, (int)d.c[3].items.size() - 1));
            return false;
        };
    }
    void macroDialog() {
        bool rec = A.macroRecording();
        Dialog& d = newDialog("Macros", 58, 18);
        d.c.push_back(label(3, 2, "~N~ame", 1));
        d.c.push_back(input(3, 3, 30, U("")));
        d.c.push_back(label(3, 5, "~M~acros", 3));
        Ctl L = list(3, 6, 30, 8);
        L.items = A.macroNames();
        d.c.push_back(L);
        d.c.push_back(button(38, 3, "~R~ecord", 1, true));
        d.c.push_back(button(38, 6, "~P~lay", 2));
        d.c.push_back(button(38, 9, "~D~elete", 3));
        d.c.push_back(button(38, 12, "Cancel", 0));
        d.c.push_back(label(3, 15, "~T~imes", 9));
        d.c.push_back(input(11, 15, 8, U("1")));
        d.c.push_back(stat(21, 15, 34, rec ? U("Recording: Ctrl-F10 stops") : U("Ctrl-F10 stops recording")));
        if (!L.items.empty()) {
            d.c[1].value = L.items[0];
            d.c[1].icur = (int)d.c[1].value.size();
        }
        d.focus = 1;
        d.onList = [this](Dialog& d, int, bool act) {
            int s = d.c[3].sel;
            if (s >= 0 && s < (int)d.c[3].items.size()) {
                d.c[1].value = d.c[3].items[s];
                d.c[1].icur = (int)d.c[1].value.size();
                d.c[1].fresh = true;
            }
            if (act) pressButton(d, 2);
        };
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            std::u32string name = d.c[1].value;
            while (!name.empty() && name.back() == U' ') name.pop_back();
            if (name.empty()) return false;
            if (id == 1) {
                dialogs.pop_back();
                A.macroRecord(name);
                statusMsg = U("Recording");
                return false;
            }
            if (id == 2) {
                int times = (int)strtol(toUtf8(d.c[9].value).c_str(), nullptr, 10);
                dialogs.pop_back();
                if (!A.macroPlay(name, std::max(1, times)) && A.notice.empty()) error(L"No macro " + toW(name));
                return false;
            }
            A.macroDelete(name);
            d.c[3].items = A.macroNames();
            d.c[3].sel = std::clamp(d.c[3].sel, 0, std::max(0, (int)d.c[3].items.size() - 1));
            return false;
        };
    }
    void prefsDialog() {
        Dialog& d = newDialog("Preferences", 58, 15);
        d.c.push_back(label(3, 2, "Auto save", -1));
        d.c.push_back(check(3, 3, 30, "~E~ditor files", A.set.backupMinutes > 0));
        d.c.push_back(label(36, 3, "~M~inutes", 3));
        d.c.push_back(input(46, 3, 7, itou(A.set.backupMinutes > 0 ? A.set.backupMinutes : 10)));
        d.c.push_back(check(3, 5, 50, "~C~reate backup files (.BAK)", A.set.keepBak));
        d.c.push_back(check(3, 6, 50, "~S~pell check as you type", A.set.liveSpell));
        d.c.push_back(label(3, 8, "~Y~our name (revisions and comments)", 7));
        d.c.push_back(input(3, 9, 50, fromW(A.set.userName)));
        d.c.push_back(button(12, 11, "O~K~", 1, true));
        d.c.push_back(button(30, 11, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            int m = (int)strtol(toUtf8(d.c[3].value).c_str(), nullptr, 10);
            A.set.backupMinutes = d.c[1].checked ? std::clamp(m > 0 ? m : 10, 1, 999) : 0;
            A.set.keepBak = d.c[4].checked;
            A.set.liveSpell = d.c[5].checked;
            A.set.userName = toW(d.c[7].value);
            A.saveSettings();
            return true;
        };
    }

    void error(const std::wstring& err) {
        messageBox("Error", {U(""), fromW(err)}, {"O~K~"}, nullptr);
    }

    void matchPair() {
        Editor& e = E();
        Pos a, b;
        if (matchBracket(*e.doc, e.cur, a, b)) e.moveTo(b, false);
        else statusMsg = U("No matching pair");
    }

    // ---------------------------------------------------------------- tables and footnotes
    void tableDialog() {
        Dialog& d = newDialog("Insert Table", 40, 10);
        d.c.push_back(label(3, 2, "~R~ows", 1));
        d.c.push_back(input(3, 3, 10, U("2")));
        d.c.push_back(label(18, 2, "~C~olumns", 3));
        d.c.push_back(input(18, 3, 10, U("3")));
        d.c.push_back(button(5, 6, "O~K~", 1, true));
        d.c.push_back(button(21, 6, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            int r = (int)strtol(toUtf8(d.c[1].value).c_str(), nullptr, 10);
            int c = (int)strtol(toUtf8(d.c[3].value).c_str(), nullptr, 10);
            if (r < 1 || r > 200 || c < 1 || c > 20) {
                dialogs.pop_back();
                messageBox("Error", {U(""), U("Rows must be 1-200 and columns 1-20.")}, {"O~K~"}, nullptr);
                return false;
            }
            E().insertTable(r, c);
            return true;
        };
    }
    void footnoteDialog() {
        Editor& e = E();
        int id = e.footnoteAt();
        std::u32string text;
        if (id > 0) {
            auto it = e.doc->notes.find(id);
            if (it != e.doc->notes.end())
                for (size_t k = 0; k < it->second.size(); ++k) {
                    if (k) text += U' ';
                    for (const Ch& c : it->second[k].t) text += c.c;
                }
        }
        Dialog& d = newDialog(id > 0 ? "Edit Footnote" : "Insert Footnote", 64, 9);
        d.c.push_back(label(3, 2, "Footnote ~t~ext", 1));
        d.c.push_back(input(3, 3, 58, text));
        d.c.push_back(button(14, 6, "O~K~", 1, true));
        d.c.push_back(button(34, 6, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this, id](Dialog& d, int bid) {
            if (bid == 0) return true;
            Frag f(1);
            for (char32_t c : d.c[1].value) f[0].t.push_back(Ch{c, 0});
            if (id > 0) E().setFootnoteText(id, f);
            else if (!d.c[1].value.empty()) E().insertFootnote(f);
            return true;
        };
    }

    void openPath(const std::wstring& p) {
        std::wstring err;
        msgFocus = false;
        // reuse an empty untitled window
        Editor& e = E();
        Editor* target = (e.doc->empty() && !e.doc->dirty && e.doc->path.empty()) ? &e : A.newDoc();
        if (!A.openInto(*target, p, err)) {
            error(err);
            if (target != &e) A.closeDoc(A.curEd);
        }
    }
    void saveTo(const std::wstring& p0) {
        std::wstring p = p0, err;
        if (extOf(p).empty()) p += L".docx";
        auto go = [this, p]() {
            std::wstring err;
            if (extOf(p) == L".pdf") {
                if (!A.pdf(E(), p, err)) error(err);
            } else if (!A.save(E(), p, err)) error(err);
        };
        if (fileExists(p) && lowerW(p) != lowerW(E().doc->path)) {
            messageBox("Confirm", {U(""), upperName(p) + U(" already exists. Overwrite?")}, {"~Y~es", "~N~o"},
                       [go](int id) { if (id == 1) go(); });
        } else go();
    }
    std::u32string upperName(const std::wstring& p) {
        std::wstring n = p;
        for (auto& c : n) c = (wchar_t)towupper(c);
        return fromW(n);
    }

    void quitCheck() {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        for (int i = 0; i < (int)A.eds.size(); ++i) {
            if (A.eds[i]->doc->dirty) {
                A.selectDoc(i);
                Editor& e = E();
                messageBox("Information", {U(""), dosName(e) + U(" has been modified. Save?")}, {"~Y~es", "~N~o", "Cancel"},
                           [this](int id) {
                               Editor& e = E();
                               if (id == 1) {
                                   std::wstring err;
                                   if (e.doc->path.empty()) {
                                       fileDialog(true, "Save File As", [this](const std::wstring& p) {
                                           saveTo(p);
                                           if (!E().doc->dirty) quitCheck();
                                       });
                                       return;
                                   }
                                   if (!A.save(e, e.doc->path, err)) { error(err); return; }
                                   quitCheck();
                               } else if (id == 2) {
                                   e.doc->dirty = false;
                                   quitCheck();
                               }
                           });
                return;
            }
        }
        A.quit();
    }

    void closeCheck(int idx) {
        Editor& e = *A.eds[idx];
        if (!e.doc->dirty) {
            A.closeDoc(idx);
            return;
        }
        messageBox("Information", {U(""), dosName(e) + U(" has been modified. Save?")}, {"~Y~es", "~N~o", "Cancel"},
                   [this, idx](int id) {
                       Editor& e = *A.eds[idx];
                       std::wstring err;
                       if (id == 1) {
                           if (e.doc->path.empty()) {
                               fileDialog(true, "Save File As", [this, idx](const std::wstring& p) {
                                   saveTo(p);
                                   if (!A.eds[idx]->doc->dirty) A.closeDoc(idx);
                               });
                               return;
                           }
                           if (!A.save(e, e.doc->path, err)) { error(err); return; }
                           A.closeDoc(idx);
                       } else if (id == 2) {
                           A.closeDoc(idx);
                       }
                   });
    }

    void searchAgain() {
        Editor& e = E();
        if (e.find.text.empty()) { findDialog(false); return; }
        e.find.error.clear();
        if (!e.findNext()) notFound();
    }

    void make(bool build) {
        Editor& e = E();
        std::wstring err;
        if (e.doc->path.empty()) {
            fileDialog(true, "Save File As", [this, build](const std::wstring& p) {
                saveTo(p);
                if (!E().doc->path.empty()) make(build);
            });
            return;
        }
        if (build && !A.save(e, e.doc->path, err)) { error(err); return; }
        std::wstring pdf = e.doc->path.substr(0, e.doc->path.size() - extOf(e.doc->path).size()) + L".pdf";
        bool ok = A.pdf(e, pdf, err);
        int w, ch, ps;
        e.stats(w, ch, ps);
        std::u32string pdfName = upperName(fileNameOf(pdf));
        std::vector<std::u32string> lines = {
            U("Main file:  ") + dosName(e),
            U("Linking:    ") + pdfName,
            U(""),
            U("            Total     File"),
            U("Lines:      ") + itou(ps),
            U("Warnings:   0"),
            U("Errors:     ") + U(ok ? "0" : "1"),
            U(""),
            ok ? U("Success  :  Press any key") : (U("Error: ") + fromW(err))};
        messageBox("Linking", lines, {}, nullptr);
    }

    void info() {
        Editor& e = E();
        if (isCode(e)) {
            std::wstring comp, run;
            runCommands(runp::extKey(e.doc->path), comp, run);
            auto cut = [](std::u32string t) { return t.size() > 60 ? t.substr(0, 57) + U("...") : t; };
            std::vector<std::u32string> lines = {
                U("Current directory: ") + cut(fromW(A.cwd())), U("Current file:      ") + dosName(e),
                U("Lines:             ") + itou((int)e.doc->paras.size()), U(""),
                U("Compile command:   ") + cut(comp.empty() ? U("(none)") : fromW(comp)),
                U("Run command:       ") + cut(run.empty() ? U("(none)") : fromW(run)), U("")};
            if (A.run.cmd.empty()) lines.push_back(U("Nothing compiled yet."));
            else {
                lines.push_back(U("Last command:      ") + cut(fromW(A.run.cmd)));
                lines.push_back(U("Status:            ") + (A.run.running ? U("running") : U("exit code ") + itou(A.run.exitCode)));
                lines.push_back(U("Errors:            ") + itou(countKind(2)) + U("   Warnings: ") + itou(countKind(1)));
            }
            messageBox("Information", lines, {"O~K~"}, nullptr);
            return;
        }
        int w, ch, ps;
        e.stats(w, ch, ps);
        Layout lay;
        LayoutParams lp;
        lp.width = e.doc->set.width();
        lp.tab = e.doc->set.tab;
        lp.linesPerPage = e.doc->set.linesPerPage;
        lp.showPageLines = false;
        lay.build(*e.doc, lp);
        const char* fmts[] = {"(new)", "Text", "RTF", "DOCX"};
        messageBox("Information",
                   {U("Current directory: ") + fromW(A.cwd()), U("Current file:      ") + dosName(e),
                    U("Format:            ") + U(fmts[e.doc->fmt]) + U("  ") + A.encLabel(e), U(""), U("Lines (paragraphs):") + U(" ") + itou(ps),
                    U("Words:             ") + itou(w), U("Characters:        ") + itou(ch),
                    U("Printed pages:     ") + itou(lay.pages()), U("Margins:           ") + itou(e.doc->set.marginL) +
                    U(" - ") + itou(e.doc->set.marginR), U("Printer:           ") + fromW(A.printerName())},
                   {"O~K~"}, nullptr);
    }

    // ---------------------------------------------------------------- compile = spell check
    void compile() {
        Editor& e = E();
        if (!spellAvailable()) {
            error(L"Windows spell checker is not available");
            return;
        }
        msgs.clear();
        int errors = 0;
        std::u32string fname = dosName(e);
        for (int p = 0; p < (int)e.doc->paras.size(); ++p) {
            std::u32string t;
            for (const Ch& c : e.doc->paras[p].t) t += c.c;
            if (t.empty()) continue;
            for (const SpellErr& r : spellCheck(t)) {
                std::u32string w = t.substr(r.start, r.len);
                MsgEntry m;
                m.p = p;
                m.o = r.start;
                m.len = r.len;
                std::u32string hint;
                if (errors < 300) {
                    auto sg = spellSuggest(w);
                    if (!sg.empty()) hint = U(" (did you mean '") + sg[0] + U("'?)");
                }
                m.text = U("Error ") + fname + U(" ") + itou(p + 1) + U(": Undefined symbol '") + w + U("'") + hint;
                msgs.push_back(m);
                if (++errors >= 2000) break;
            }
        }
        int w, ch, ps;
        e.stats(w, ch, ps);
        msgs.insert(msgs.begin(), MsgEntry{U("Compiling ") + fname + U(":")});
        runMsgs = false;
        if (errors == 0) msgs.push_back(MsgEntry{U("No spelling errors.")});
        msgSel = msgs.size() > 1 ? 1 : 0;
        msgTop = 0;
        msgShown = true;
        msgFocus = errors > 0;
        std::vector<std::u32string> lines = {
            U("Main file:  ") + fname,
            U("Compiling:  ") + fname,
            U(""),
            U("            Total     File"),
            U("Lines:      ") + itou(ps),
            U("Words:      ") + itou(w),
            U("Warnings:   0"),
            U("Errors:     ") + itou(errors),
            U(""),
            errors ? U("Errors  :  Press any key") : U("Success  :  Press any key")};
        messageBox("Compiling", lines, {}, nullptr);
    }
    // ---------------------------------------------------------------- grammar "lint"
    std::vector<std::u32string> paraTexts() {
        std::vector<std::u32string> v;
        for (const Para& P : E().doc->paras) {
            std::u32string s;
            for (const Ch& c : P.t) s += c.c;
            v.push_back(s);
        }
        return v;
    }

    void grammarLint() {
        Editor& e = E();
        GrammarOptions o;
        o.strictness = (GramStrict)std::clamp(A.set.gramLevel, 0, 2);
        GrammarStats st;
        auto issues = grammarCheck(paraTexts(), o, st);
        std::u32string fname = dosName(e);
        msgs.clear();
        runMsgs = false;
        msgs.push_back(MsgEntry{U("Checking ") + fname + U(":")});
        int errs = 0, warns = 0;
        for (const GrammarIssue& g : issues) {
            bool err = g.cat == GC_GRAMMAR || g.cat == GC_PUNCT;
            (err ? errs : warns)++;
            MsgEntry m;
            m.p = g.p;
            m.o = g.start;
            m.len = g.len;
            std::u32string sg;
            if (g.suggestion == U("\x7f")) sg = U(" (delete)");
            else if (!g.suggestion.empty()) sg = U(" -> '") + g.suggestion + U("'");
            m.text = U(err ? "Error " : "Warning ") + fname + U(" ") + itou(g.p + 1) + U(": ") + g.rule + U(": '") +
                     e.doc->text(Pos{g.p, g.start}, Pos{g.p, g.start + g.len}) + U("'") + sg;
            msgs.push_back(m);
        }
        if (issues.empty()) msgs.push_back(MsgEntry{U("No problems found.")});
        msgSel = issues.empty() ? 0 : 1;
        msgTop = 0;
        msgShown = true;
        msgFocus = !issues.empty();
        char fe[32];
        snprintf(fe, sizeof fe, "%.1f", st.fleschEase());
        char gr[32];
        snprintf(gr, sizeof gr, "%.1f", st.fleschKincaid());
        messageBox("Checking", {U("Main file:  ") + fname, U(""), U("Sentences:  ") + itou(st.sentences),
                                U("Words:      ") + itou(st.words), U("Warnings:   ") + itou(warns),
                                U("Errors:     ") + itou(errs), U(""),
                                U("Readability: Flesch ") + U(fe) + U(", grade ") + U(gr), U(""),
                                (errs + warns) ? U("Errors  :  Press any key") : U("Success  :  Press any key")},
                   {}, nullptr);
    }

    void grammarStatsBox() {
        GrammarOptions o;
        o.strictness = (GramStrict)std::clamp(A.set.gramLevel, 0, 2);
        GrammarStats st;
        grammarCheck(paraTexts(), o, st);
        auto num = [](double v, int d) {
            char b[32];
            snprintf(b, sizeof b, "%.*f", d, v);
            return U(b);
        };
        int pct = st.sentences ? st.passive * 100 / st.sentences : 0;
        messageBox("Statistics",
                   {U("Paragraphs ") + itou(st.paragraphs) + U("   Sentences ") + itou(st.sentences) + U("   Words ") +
                        itou(st.words),
                    U(""), U("Words per sentence     ") + num(st.wordsPerSentence(), 1),
                    U("Syllables per word     ") + num(st.syllablesPerWord(), 2),
                    U("Longest sentence       ") + itou(st.longest) + U(" words"), U(""),
                    U("Flesch Reading Ease    ") + num(st.fleschEase(), 1),
                    U("Flesch-Kincaid Grade   ") + num(st.fleschKincaid(), 1),
                    U("Gunning Fog Index      ") + num(st.fog(), 1), U(""),
                    U("Passive sentences      ") + itou(st.passive) + U(" (") + itou(pct) + U("%)"),
                    U("Long sentences         ") + itou(st.longSentences)},
                   {"O~K~"}, nullptr);
    }

    void jumpToMsg() {
        if (msgSel < 0 || msgSel >= (int)msgs.size()) return;
        const MsgEntry& m = msgs[msgSel];
        if (m.run >= 0) {  // a compiler message: open the file at the line
            if (A.runGoto(m.run)) A.notice.clear();
            msgShown = true;
            return;
        }
        if (m.p < 0) return;
        Editor& e = E();
        if (m.p >= (int)e.doc->paras.size()) return;
        e.moveTo(Pos{m.p, m.o}, false);
        e.moveTo(Pos{m.p, std::min(m.o + m.len, (int)e.doc->paras[m.p].t.size())}, true);
        msgShown = true;
    }
    void msgKey(const Key& k) {
        switch (k.vk) {
            case VK_UP: msgSel = std::max(0, msgSel - 1); break;
            case VK_DOWN: msgSel = std::min((int)msgs.size() - 1, msgSel + 1); break;
            case VK_PRIOR: msgSel = std::max(0, msgSel - 5); break;
            case VK_NEXT: msgSel = std::min((int)msgs.size() - 1, msgSel + 5); break;
            case VK_HOME: msgSel = 0; break;
            case VK_END: msgSel = (int)msgs.size() - 1; break;
            case VK_RETURN: jumpToMsg(); msgFocus = false; break;
            case VK_ESCAPE: msgFocus = false; break;
            default:
                if (k.vk == FK(6)) { msgFocus = false; break; }
                if (k.vk == FK(1)) { cmd(CM_HELP); break; }
                if (k.vk == FK(2)) { cmd(CM_SAVE); break; }
                if (k.vk == FK(3)) { cmd(CM_OPEN); break; }
                if (k.vk == FK(9)) { cmd(CM_MAKE); break; }
                break;
        }
    }

    void helpKey(const Key& k) {
        int n = 0;
        while (kHelpText[n]) ++n;
        switch (k.vk) {
            case VK_UP: helpTop = std::max(0, helpTop - 1); break;
            case VK_DOWN: helpTop++; break;
            case VK_PRIOR: helpTop = std::max(0, helpTop - 10); break;
            case VK_NEXT: helpTop += 10; break;
            case VK_HOME: helpTop = 0; break;
            default:
                if (k.vk == VK_ESCAPE || k.vk == VK_RETURN || k.vk == FK(1) || (k.alt && k.vk == FK(3))) helpOpen = false;
                break;
        }
    }

    // ============================================================ dialogs
    Dialog& newDialog(const char* title, int w, int h) {
        Dialog d;
        d.title = title;
        d.w = std::min(w, W - 2);
        d.h = std::min(h, H - 2);
        d.x = (W - d.w) / 2;
        d.y = std::max(1, (H - d.h) / 2);
        dialogs.push_back(std::move(d));
        return dialogs.back();
    }
    static Ctl label(int x, int y, const char* t, int link) {
        Ctl c{Ctl::LABEL, x, y, Screen::hotLen(t)};
        c.text = t;
        c.link = link;
        return c;
    }
    static Ctl stat(int x, int y, int w, const std::u32string& v) {
        Ctl c{Ctl::STATIC, x, y, w};
        c.value = v;
        return c;
    }
    static Ctl input(int x, int y, int w, const std::u32string& v) {
        Ctl c{Ctl::INPUT, x, y, w};
        c.value = v;
        c.icur = (int)v.size();
        return c;
    }
    static Ctl check(int x, int y, int w, const char* t, bool on) {
        Ctl c{Ctl::CHECK, x, y, w};
        c.text = t;
        c.checked = on;
        return c;
    }
    static Ctl button(int x, int y, const char* t, int id, bool def = false) {
        Ctl c{Ctl::BUTTON, x, y, std::max(10, Screen::hotLen(t) + 4)};
        c.text = t;
        c.id = id;
        c.isDefault = def;
        return c;
    }
    static Ctl list(int x, int y, int w, int h) {
        Ctl c{Ctl::LIST, x, y, w, h};
        return c;
    }
    static Ctl radio(int x, int y, int w, std::vector<std::u32string> items, int sel) {
        Ctl c{Ctl::RADIO, x, y, w, (int)items.size()};
        c.items = std::move(items);
        c.sel = sel;
        return c;
    }
    void focusFirst(Dialog& d) {
        for (int i = 0; i < (int)d.c.size(); ++i)
            if (d.canFocus(i)) { d.focus = i; return; }
    }

    // buttons: ids 1..n in order; Esc = 0. no buttons = any key closes
    void messageBox(const char* title, std::vector<std::u32string> lines, std::vector<const char*> buttons,
                    std::function<void(int)> done) {
        int w = 40;
        for (auto& l : lines) w = std::max(w, (int)l.size() + 6);
        int h = (int)lines.size() + (buttons.empty() ? 3 : 5);
        Dialog& d = newDialog(title, w, h);
        for (int i = 0; i < (int)lines.size(); ++i) d.c.push_back(stat(3, 1 + i, w - 5, lines[i]));
        int bw = 0;
        for (auto* b : buttons) bw += std::max(10, Screen::hotLen(b) + 4) + 2;
        int bx = (w - bw) / 2;
        for (int i = 0; i < (int)buttons.size(); ++i) {
            d.c.push_back(button(bx, h - 3, buttons[i], i + 1, i == 0));
            bx += std::max(10, Screen::hotLen(buttons[i]) + 4) + 2;
        }
        focusFirst(d);
        d.onButton = [done](Dialog&, int id) {
            if (done) done(id);
            return true;
        };
    }

    void drawDialog(Screen& s, Dialog& d) {
        uint8_t bg = d.help ? cHelp : cDlg;
        s.fill(d.x, d.y, d.w, d.h, U' ', bg);
        s.box(d.x, d.y, d.w, d.h, cDlgFrame, true);
        s.shadow(d.x, d.y, d.w, d.h);
        std::u32string t = U(" ") + U(d.title.c_str()) + U(" ");
        s.text(d.x + (d.w - (int)t.size()) / 2, d.y, t, cDlgFrame);
        s.text(d.x + 2, d.y, "[", cDlgFrame);
        s.put(d.x + 3, d.y, 0x25A0, cDlgIcon);
        s.text(d.x + 4, d.y, "]", cDlgFrame);
        bool top = &d == &dialogs.back();
        for (int i = 0; i < (int)d.c.size(); ++i) {
            Ctl& c = d.c[i];
            int x = d.x + c.x, y = d.y + c.y;
            bool f = top && d.focus == i;
            switch (c.type) {
                case Ctl::LABEL: {
                    bool lf = top && c.link == d.focus;
                    s.hot(x, y, c.text.c_str(), lf ? cDlgLabelF : cDlg, lf ? cDlgLabelF : cDlgHot);
                    break;
                }
                case Ctl::STATIC: s.text(x, y, c.value, bg, c.w); break;
                case Ctl::INPUT: {
                    s.fill(x, y, c.w, 1, U' ', cInput);
                    if (c.icur < c.iscroll) c.iscroll = c.icur;
                    if (c.icur >= c.iscroll + c.w - 2) c.iscroll = c.icur - c.w + 3;
                    std::u32string vis = c.value.substr(std::min((size_t)c.iscroll, c.value.size()));
                    s.text(x + 1, y, vis, (f && c.fresh && !c.value.empty()) ? cInputSel : cInput, c.w - 2);
                    if (c.iscroll > 0) s.put(x, y, 0x25C4, AT(LIGHTGREEN, BLUE));
                    if ((int)c.value.size() - c.iscroll > c.w - 2) s.put(x + c.w - 1, y, 0x25BA, AT(LIGHTGREEN, BLUE));
                    if (f) {
                        s.curOn = true;
                        s.curX = x + 1 + c.icur - c.iscroll;
                        s.curY = y;
                        s.curBlock = false;
                    }
                    break;
                }
                case Ctl::CHECK: {
                    s.fill(x, y, c.w, 1, U' ', cClus);
                    s.text(x + 1, y, c.checked ? "[X]" : "[ ]", f ? cClusF : cClus);
                    s.hot(x + 5, y, c.text.c_str(), f ? cClusF : cClus, f ? cClusF : cClusHot);
                    if (f) { s.curOn = true; s.curX = x + 2; s.curY = y; s.curBlock = false; }
                    break;
                }
                case Ctl::RADIO: {
                    for (int k = 0; k < (int)c.items.size(); ++k) {
                        s.fill(x, y + k, c.w, 1, U' ', cClus);
                        bool on = k == c.sel;
                        uint8_t at = (f && on) ? cClusF : cClus;
                        s.put(x + 1, y + k, U'(', at);
                        s.put(x + 2, y + k, on ? 0x2022 : U' ', at);
                        s.put(x + 3, y + k, U')', at);
                        s.text(x + 5, y + k, c.items[k], at, c.w - 6);
                    }
                    if (f) { s.curOn = true; s.curX = x + 2; s.curY = y + c.sel; s.curBlock = false; }
                    break;
                }
                case Ctl::BUTTON: {
                    uint8_t at = f ? cBtnF : cBtn;
                    s.fill(x, y, c.w, 1, U' ', at);
                    int tl = Screen::hotLen(c.text.c_str());
                    s.hot(x + (c.w - tl) / 2, y, c.text.c_str(), at, f ? cBtnF : cBtnHot);
                    if (c.isDefault && !f) s.text(x + (c.w - tl) / 2 + tl, y, "", at);
                    s.put(x + c.w, y, 0x2584, cBtnShadow);
                    for (int k = x + 1; k <= x + c.w; ++k) s.put(k, y + 1, 0x2580, cBtnShadow);
                    break;
                }
                case Ctl::LIST: {
                    int n = (int)c.items.size();
                    if (c.sel < c.top) c.top = c.sel;
                    if (c.sel >= c.top + c.h) c.top = c.sel - c.h + 1;
                    for (int r = 0; r < c.h; ++r) {
                        int idx = c.top + r;
                        uint8_t at = cList;
                        if (idx == c.sel && idx < n) at = f ? cListSelF : cListSel;
                        s.fill(x, y + r, c.w, 1, U' ', at);
                        if (idx < n) s.text(x + 1, y + r, c.items[idx], at, c.w - 2);
                    }
                    // scrollbar
                    s.put(x + c.w, y, 0x25B2, cScroll);
                    s.put(x + c.w, y + c.h - 1, 0x25BC, cScroll);
                    for (int r = 1; r < c.h - 1; ++r) s.put(x + c.w, y + r, 0x2592, cScroll);
                    if (n > 1 && c.h > 2) s.put(x + c.w, y + 1 + (c.sel * (c.h - 3)) / (n - 1), 0x25A0, cScroll);
                    break;
                }
            }
        }
    }

    void closeDialog(int id) {
        Dialog d = std::move(dialogs.back());
        dialogs.pop_back();
        if (d.onButton) {
            bool close = d.onButton(d, id);
            if (!close) dialogs.push_back(std::move(d));
        }
    }
    void pressButton(Dialog& d, int id) {
        // allow the callback to keep the dialog open (returns false)
        auto cb = d.onButton;
        if (!cb) { dialogs.pop_back(); return; }
        size_t depth = dialogs.size();
        bool close = cb(d, id);
        if (close) {
            // the dialog may have spawned another dialog on top; remove ours
            if (dialogs.size() >= depth) dialogs.erase(dialogs.begin() + (depth - 1));
        }
    }
    void moveFocus(Dialog& d, int dir) {
        int n = (int)d.c.size();
        for (int k = 1; k <= n; ++k) {
            int i = ((d.focus + dir * k) % n + n) % n;
            if (d.canFocus(i)) { d.focus = i; return; }
        }
    }
    void dialogKey(const Key& k) {
        Dialog& d = dialogs.back();
        if (d.kind == DK_COMPILE && (A.run.running || runWatch)) {  // Esc / Ctrl-Break stops the compiler or program
            if (k.vk == VK_ESCAPE || k.vk == VK_CANCEL || (k.ctrl && k.vk == FK(2))) A.runStop();
            eatChar = true;
            return;
        }
        bool anyButton = false;
        for (auto& c : d.c) if (c.type == Ctl::BUTTON) anyButton = true;
        if (!anyButton) {  // "press any key"
            pressButton(d, 0);
            eatChar = true;
            return;
        }
        if (k.vk == VK_ESCAPE) { pressButton(d, 0); return; }
        if (k.vk == VK_TAB) { moveFocus(d, k.shift ? -1 : 1); return; }
        if (k.alt && k.vk >= 'A' && k.vk <= 'Z') { hotKey(d, (char)k.vk); return; }
        Ctl& c = d.c[d.focus];
        if (k.vk == VK_RETURN) {
            if (c.type == Ctl::BUTTON) { pressButton(d, c.id); return; }
            if (c.type == Ctl::LIST && d.onList) { d.onList(d, d.focus, true); return; }
            for (auto& b : d.c)
                if (b.type == Ctl::BUTTON && b.isDefault) { pressButton(d, b.id); return; }
            return;
        }
        switch (c.type) {
            case Ctl::INPUT: {
                auto& v = c.value;
                switch (k.vk) {
                    case VK_LEFT: if (c.icur > 0) --c.icur; c.fresh = false; break;
                    case VK_RIGHT: if (c.icur < (int)v.size()) ++c.icur; c.fresh = false; break;
                    case VK_HOME: c.icur = 0; c.fresh = false; break;
                    case VK_END: c.icur = (int)v.size(); c.fresh = false; break;
                    case VK_BACK:
                        if (c.fresh) { v.clear(); c.icur = 0; }
                        else if (c.icur > 0) v.erase(--c.icur, 1);
                        c.fresh = false;
                        break;
                    case VK_DELETE:
                        if (c.fresh) { v.clear(); c.icur = 0; }
                        else if (c.icur < (int)v.size()) v.erase(c.icur, 1);
                        c.fresh = false;
                        break;
                    case VK_DOWN: case VK_UP: moveFocus(d, k.vk == VK_DOWN ? 1 : -1); break;
                    default:
                        if ((k.ctrl && k.vk == 'V') || (k.shift && k.vk == VK_INSERT)) {
                            std::u32string t = A.clipboardText();
                            size_t nl = t.find_first_of(U"\r\n");
                            if (nl != std::u32string::npos) t.resize(nl);
                            if (c.fresh) { v.clear(); c.icur = 0; c.fresh = false; }
                            v.insert(c.icur, t);
                            c.icur += (int)t.size();
                        }
                        break;
                }
                break;
            }
            case Ctl::LIST: {
                int n = (int)c.items.size();
                int old = c.sel;
                switch (k.vk) {
                    case VK_UP: c.sel = std::max(0, c.sel - 1); break;
                    case VK_DOWN: c.sel = std::min(n - 1, c.sel + 1); break;
                    case VK_PRIOR: c.sel = std::max(0, c.sel - c.h); break;
                    case VK_NEXT: c.sel = std::min(n - 1, c.sel + c.h); break;
                    case VK_HOME: c.sel = 0; break;
                    case VK_END: c.sel = n - 1; break;
                    default: break;
                }
                if (c.sel != old && d.onList) d.onList(d, d.focus, false);
                break;
            }
            case Ctl::RADIO:
                if (k.vk == VK_UP) c.sel = std::max(0, c.sel - 1);
                else if (k.vk == VK_DOWN) c.sel = std::min((int)c.items.size() - 1, c.sel + 1);
                break;
            case Ctl::CHECK:
            case Ctl::BUTTON:
                if (k.vk == VK_UP || k.vk == VK_LEFT) moveFocus(d, -1);
                else if (k.vk == VK_DOWN || k.vk == VK_RIGHT) moveFocus(d, 1);
                break;
            default: break;
        }
    }
    void hotKey(Dialog& d, char h) {
        for (int i = 0; i < (int)d.c.size(); ++i) {
            Ctl& c = d.c[i];
            if (c.text.empty()) continue;
            if (hotOf(c.text.c_str()) != h) continue;
            if (c.type == Ctl::LABEL && c.link >= 0) { d.focus = c.link; return; }
            if (c.type == Ctl::BUTTON) { pressButton(d, c.id); return; }
            if (c.type == Ctl::CHECK) { d.focus = i; c.checked = !c.checked; return; }
        }
    }
    void dialogChar(char32_t ch) {
        if (dialogs.empty()) return;
        Dialog& d = dialogs.back();
        Ctl& c = d.c[d.focus];
        if (c.type == Ctl::INPUT) {
            if (ch < 32) return;
            if (c.fresh) { c.value.clear(); c.icur = 0; c.fresh = false; }
            c.value.insert(c.value.begin() + c.icur, ch);
            ++c.icur;
            return;
        }
        if (ch == U' ') {
            if (c.type == Ctl::CHECK) c.checked = !c.checked;
            else if (c.type == Ctl::BUTTON) pressButton(d, c.id);
            return;
        }
        if (c.type == Ctl::LIST && ch > 32) {
            // jump to item starting with the letter
            char32_t u = (char32_t)towupper((wint_t)ch);
            for (int i = 0; i < (int)c.items.size(); ++i) {
                if (!c.items[i].empty() && (char32_t)towupper((wint_t)c.items[i][0]) == u) {
                    c.sel = i;
                    if (d.onList) d.onList(d, d.focus, false);
                    return;
                }
            }
            return;
        }
        if (ch > 32) hotKey(d, (char)towupper((wint_t)ch));
    }
    void dialogMouse(int mx, int my, MouseEv ev) {
        Dialog& d = dialogs.back();
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (d.kind == DK_COMPILE && (A.run.running || runWatch)) return;
        bool anyButton = false;
        for (auto& c : d.c) if (c.type == Ctl::BUTTON) anyButton = true;
        if (!anyButton) { pressButton(d, 0); return; }
        if (my == d.y && mx >= d.x + 2 && mx <= d.x + 4) { pressButton(d, 0); return; }
        for (int i = 0; i < (int)d.c.size(); ++i) {
            Ctl& c = d.c[i];
            int x = d.x + c.x, y = d.y + c.y;
            if (mx < x || mx >= x + c.w + (c.type == Ctl::LIST ? 1 : 0) || my < y || my >= y + c.h) continue;
            if (!d.canFocus(i)) continue;
            d.focus = i;
            switch (c.type) {
                case Ctl::BUTTON: pressButton(d, c.id); return;
                case Ctl::CHECK: c.checked = !c.checked; return;
                case Ctl::RADIO: c.sel = my - y; return;
                case Ctl::INPUT: c.icur = std::clamp(mx - x - 1 + c.iscroll, 0, (int)c.value.size()); c.fresh = false; return;
                case Ctl::LIST: {
                    if (mx == x + c.w) {
                        if (my == y) c.sel = std::max(0, c.sel - 1);
                        else if (my == y + c.h - 1) c.sel = std::min((int)c.items.size() - 1, c.sel + 1);
                        if (d.onList) d.onList(d, i, false);
                        return;
                    }
                    int idx = c.top + (my - y);
                    if (idx < (int)c.items.size()) {
                        c.sel = idx;
                        if (d.onList) d.onList(d, i, ev == ME_DBL);
                    }
                    return;
                }
                default: return;
            }
        }
    }

    // ---------------------------------------------------------------- file dialog
    void refreshFiles(Dialog& d) {
        fdEntries = listDir(fdDir, fdPat);
        // directories always listed
        std::vector<DirEntry> dirs = listDir(fdDir, L"*");
        std::vector<DirEntry> all;
        for (auto& e : dirs) if (e.dir && e.name != L".") all.push_back(e);
        for (auto& e : fdEntries) if (!e.dir) all.push_back(e);
        std::sort(all.begin(), all.end(), [](const DirEntry& a, const DirEntry& b) {
            if (a.name == L"..") return true;
            if (b.name == L"..") return false;
            if (a.dir != b.dir) return !a.dir;  // files first, like Turbo C
            return lowerW(a.name) < lowerW(b.name);
        });
        bool hasParent = false;
        for (auto& e : all) if (e.name == L"..") hasParent = true;
        if (!hasParent && fdDir.size() > 3) {
            DirEntry up;
            up.name = L"..";
            up.dir = true;
            all.insert(all.begin(), up);
        }
        fdEntries = all;
        Ctl& L = d.c[3];
        L.items.clear();
        for (auto& e : fdEntries) {
            std::wstring n = e.name;
            for (auto& ch : n) ch = (wchar_t)towupper(ch);
            L.items.push_back(fromW(e.dir ? n + L"\\" : n));
        }
        L.sel = 0;
        L.top = 0;
        updateInfo(d);
    }
    void updateInfo(Dialog& d) {
        Ctl& L = d.c[3];
        std::wstring dir = fdDir;
        if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
        std::u32string line1 = upperName(dir + fdPat);
        std::u32string line2;
        if (L.sel >= 0 && L.sel < (int)fdEntries.size()) {
            const DirEntry& e = fdEntries[L.sel];
            line2 = upperName(e.name);
            if (e.dir) line2 += U("   Directory");
            else line2 += U("   ") + itou((long long)e.size) + U("   ") + fmtFileTime(e.mtime, false);
        }
        d.c[6].value = line1;
        d.c[7].value = line2;
    }
    void fileDialog(bool save, const char* title, std::function<void(const std::wstring&)> done,
                    const std::wstring& pat = L"*.*") {
        fdDir = A.cwd();
        fdPat = pat;
        Dialog& d = newDialog(title, 52, 20);
        std::u32string initial = fromW(pat);
        if (save && !E().doc->path.empty()) initial = fromW(fileNameOf(E().doc->path));
        d.c.push_back(label(3, 2, "~N~ame", 1));
        d.c.push_back(input(3, 3, 32, initial));
        d.c.push_back(label(3, 5, "~F~iles", 3));
        d.c.push_back(list(3, 6, 32, 10));
        d.c.push_back(button(38, 3, save ? "~S~ave" : "~O~pen", 1, true));
        d.c.push_back(button(38, 6, "Cancel", 0));
        d.c.push_back(stat(2, 17, 47, U("")));
        d.c.push_back(stat(2, 18, 47, U("")));
        d.focus = 1;
        refreshFiles(d);
        d.onList = [this](Dialog& d, int ci, bool activate) {
            Ctl& L = d.c[ci];
            if (L.sel < 0 || L.sel >= (int)fdEntries.size()) return;
            const DirEntry& e = fdEntries[L.sel];
            if (!e.dir) {
                d.c[1].value = fromW(e.name);
                d.c[1].icur = (int)d.c[1].value.size();
                d.c[1].fresh = true;
            }
            updateInfo(d);
            if (activate) {
                if (e.dir) {
                    enterDir(d, e.name);
                } else {
                    // same as pressing the default button
                    for (auto& b : d.c)
                        if (b.type == Ctl::BUTTON && b.isDefault) { pressButton(d, b.id); return; }
                }
            }
        };
        d.onButton = [this, done](Dialog& d, int id) -> bool {
            if (id == 0) return true;
            std::wstring v = toW(d.c[1].value);
            if (d.focus == 3 && d.c[3].sel >= 0 && d.c[3].sel < (int)fdEntries.size() && fdEntries[d.c[3].sel].dir) {
                enterDir(d, fdEntries[d.c[3].sel].name);
                return false;
            }
            if (v.empty()) return false;
            std::wstring full = v;
            bool abs = v.size() > 1 && (v[1] == L':' || (v[0] == L'\\' && v[1] == L'\\'));
            if (!abs) {
                std::wstring dir = fdDir;
                if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
                full = dir + v;
            }
            if (v.find_first_of(L"*?") != std::wstring::npos) {
                fdDir = dirOf(full).empty() ? fdDir : dirOf(full);
                fdPat = fileNameOf(full);
                refreshFiles(d);
                return false;
            }
            if (isDir(full)) {
                fdDir = full;
                refreshFiles(d);
                d.c[1].value = fromW(fdPat);
                d.c[1].icur = (int)d.c[1].value.size();
                return false;
            }
            A.setCwd(dirOf(full));
            done(full);
            return true;
        };
    }
    void enterDir(Dialog& d, const std::wstring& name) {
        if (name == L"..") {
            std::wstring p = dirOf(fdDir);
            if (p.size() == 2 && p[1] == L':') p += L'\\';
            if (!p.empty()) fdDir = p;
        } else {
            std::wstring dir = fdDir;
            if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
            fdDir = dir + name;
        }
        refreshFiles(d);
    }

    void readBlockFile() {
        fileDialog(false, "Read Block From File", [this](const std::wstring& p) {
            std::wstring err;
            Editor& e = E();
            Pos at = e.cur;
            Document tmp;
            if (!loadDocument(p, tmp, err)) { error(err); return; }
            e.beginEdit(0);
            Pos end = e.doc->insert(at, tmp.paras, false);
            e.bb = at;
            e.bk = end;
            e.bbSet = e.bkSet = true;
            e.blockHidden = false;
            e.moveTo(at, false);
        });
    }
    void writeBlockFile() {
        Editor& e = E();
        Pos a, b;
        if (!e.getBlock(a, b)) { statusMsg = U("No block marked"); return; }
        Frag f = e.doc->extract(a, b);
        DocSettings ds = e.doc->set;
        fileDialog(true, "Write Block To File", [this, f, ds](const std::wstring& p0) {
            std::wstring p = p0, err;
            if (extOf(p).empty()) p += L".txt";
            Document d;
            d.paras = f;
            d.set = ds;
            if (extOf(p) == L".pdf") {
                if (!exportPdf(p, d, err)) error(err);
            } else if (!saveDocument(p, fmtFromExt(extOf(p)), d, err)) error(err);
        });
    }
    void printBlock() {
        Editor& e = E();
        Pos a, b;
        if (!e.getBlock(a, b)) { statusMsg = U("No block marked"); return; }
        Editor tmp(std::make_unique<Document>());
        tmp.doc->paras = e.doc->extract(a, b);
        tmp.doc->set = e.doc->set;
        std::wstring err;
        if (!A.print(tmp, 0, 0, true, err) && !err.empty()) error(err);
    }

    void chdirDialog() {
        Dialog& d = newDialog("Change Directory", 50, 9);
        d.c.push_back(label(3, 2, "Directory ~n~ame", 1));
        d.c.push_back(input(3, 3, 42, fromW(A.cwd())));
        d.c.push_back(button(9, 6, "O~K~", 1, true));
        d.c.push_back(button(27, 6, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            std::wstring p = A.fullPath(toW(d.c[1].value));
            if (!isDir(p)) {
                error(L"Invalid directory: " + p);
                return false;
            }
            A.setCwd(p);
            return true;
        };
    }

    void gotoDialog() {
        Dialog& d = newDialog("Go to Line Number", 36, 8);
        d.c.push_back(label(3, 2, "Enter new line ~n~umber", 1));
        d.c.push_back(input(3, 3, 12, U("")));
        d.c.push_back(button(3, 5, "O~K~", 1, true));
        d.c.push_back(button(18, 5, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            int n = (int)strtol(toUtf8(d.c[1].value).c_str(), nullptr, 10);
            Editor& e = E();
            if (n >= 1) e.moveTo(Pos{std::min(n, (int)e.doc->paras.size()) - 1, 0}, false);
            return true;
        };
    }

    // search scope "Selected text": the start, and the end counted back from the end of the
    // document (stays right while replacements change the text in front of it)
    bool scopeOn = false;
    Pos scopeA, scopeBack;
    void setScope(Editor& e, bool on, Pos a, Pos b) {
        scopeOn = on;
        scopeA = a;
        int n = (int)e.doc->paras.size();
        scopeBack = Pos{n - 1 - b.p, (int)e.doc->paras[b.p].t.size() - b.o};
    }
    Pos scopeEnd(Editor& e) {
        int n = (int)e.doc->paras.size();
        int p = std::clamp(n - 1 - scopeBack.p, 0, n - 1);
        int o = std::clamp((int)e.doc->paras[p].t.size() - scopeBack.o, 0, (int)e.doc->paras[p].t.size());
        return Pos{p, o};
    }
    // one search with the scope applied
    bool findOne(bool fromCurrent) {
        Editor& e = E();
        Pos was = e.cur;
        if (!e.findNext(fromCurrent)) return false;
        if (scopeOn) {
            Pos a, b;
            e.selRange(a, b);
            if (a < scopeA || b > scopeEnd(e)) {
                e.endSel();
                e.moveTo(was, false);
                return false;
            }
        }
        return true;
    }
    void notFound() {
        Editor& e = E();
        if (!e.find.error.empty())
            messageBox("Error", {U(""), U("Invalid regular expression:"), e.find.error}, {"O~K~"}, nullptr);
        else messageBox("Information", {U(""), U("Search string not found.")}, {"O~K~"}, nullptr);
    }

    void findDialog(bool replace) {
        Editor& e = E();
        std::u32string initial = e.find.text;
        bool haveSel = false;
        if (e.hasSel()) {
            Pos a, b;
            e.selRange(a, b);
            if (a.p == b.p) initial = e.doc->text(a, b);
            else haveSel = true;
        }
        int base = replace ? 8 : 5;
        int sy = base + 5;
        int h = sy + 6;
        Dialog& d = newDialog(replace ? "Replace Text" : "Find Text", 60, h);
        d.c.push_back(label(3, 2, "~T~ext to find", 1));
        d.c.push_back(input(3, 3, 54, initial));
        if (replace) {
            d.c.push_back(label(3, 5, "~N~ew text", 3));
            d.c.push_back(input(3, 6, 54, e.find.repl));
        }
        d.c.push_back(label(3, base, "Options", -1));
        int iCase = (int)d.c.size();
        d.c.push_back(check(3, base + 1, 27, "~C~ase sensitive", e.find.matchCase));
        int iWhole = (int)d.c.size();
        d.c.push_back(check(3, base + 2, 27, "~W~hole words only", e.find.wholeWord));
        int iRegex = (int)d.c.size();
        d.c.push_back(check(3, base + 3, 27, "~R~egular expression", e.find.regex));
        int iPrompt = -1;
        if (replace) {
            iPrompt = (int)d.c.size();
            d.c.push_back(check(3, base + 4, 27, "~P~rompt on replace", true));
        }
        d.c.push_back(label(33, base, "Direction", -1));
        int iDir = (int)d.c.size();
        d.c.push_back(radio(33, base + 1, 23, {U("Forward"), U("Backward")}, e.find.backward ? 1 : 0));
        d.c.push_back(label(3, sy, "Scope", -1));
        int iScope = (int)d.c.size();
        d.c.push_back(radio(3, sy + 1, 27, {U("Global"), U("Selected text")}, haveSel ? 1 : 0));
        d.c.push_back(label(33, sy, "Origin", -1));
        int iOrigin = (int)d.c.size();
        d.c.push_back(radio(33, sy + 1, 23, {U("From cursor"), U("Entire scope")}, 0));
        int by = sy + 4;
        if (replace) {
            d.c.push_back(button(6, by, "O~K~", 1, true));
            d.c.push_back(button(21, by, "Change ~a~ll", 2));
            d.c.push_back(button(40, by, "Cancel", 0));
        } else {
            d.c.push_back(button(14, by, "O~K~", 1, true));
            d.c.push_back(button(32, by, "Cancel", 0));
        }
        d.focus = 1;
        d.onButton = [=](Dialog& d, int id) {
            if (id == 0) return true;
            Editor& e = E();
            e.find.text = d.c[1].value;
            if (replace) e.find.repl = d.c[3].value;
            e.find.matchCase = d.c[iCase].checked;
            e.find.wholeWord = d.c[iWhole].checked;
            e.find.regex = d.c[iRegex].checked;
            e.find.error.clear();
            bool prompt = replace ? d.c[iPrompt].checked : false;
            e.find.backward = d.c[iDir].sel == 1;
            if (e.find.text.empty()) return true;
            Pos sa, sb;
            bool sel = d.c[iScope].sel == 1 && !e.colSel && e.getBlock(sa, sb);
            setScope(e, sel, sa, sb);
            bool entire = d.c[iOrigin].sel == 1;
            if (entire) {
                Pos start = sel ? (e.find.backward ? sb : sa) : (e.find.backward ? e.doc->end() : Pos{0, 0});
                e.endSel();
                e.moveTo(start, false);
            }
            dialogs.pop_back();
            if (!replace) {
                if (!findOne(entire)) notFound();
                scopeOn = false;
                return false;
            }
            if (id == 2 && !prompt && !sel) {
                int n = e.replaceAll();
                if (!e.find.error.empty()) notFound();
                else messageBox("Information", {U(""), itou(n) + U(" occurrence(s) replaced.")}, {"O~K~"}, nullptr);
                return false;
            }
            replaceStep(id == 2, prompt, 0, entire);
            return false;
        };
    }
    void replaceStep(bool all, bool prompt, int count, bool fromCurrent = false) {
        Editor& e = E();
        for (int guard = 0;; ++guard) {
            if (guard > 200000 || !findOne(fromCurrent)) {
                e.endSel();
                if (count == 0) notFound();
                else if (all) messageBox("Information", {U(""), itou(count) + U(" occurrence(s) replaced.")}, {"O~K~"}, nullptr);
                scopeOn = false;
                return;
            }
            fromCurrent = false;
            if (!prompt) {
                e.replaceCurrent();
                ++count;
                if (!all) {
                    scopeOn = false;
                    return;
                }
                continue;
            }
            break;
        }
        messageBox("Information", {U(""), U("Replace this occurrence?")}, {"~Y~es", "~N~o", "~A~ll", "Cancel"},
                   [this, all, count](int id) {
                       Editor& e = E();
                       if (id == 1) {
                           e.replaceCurrent();
                           if (all) replaceStep(true, true, count + 1);
                           else scopeOn = false;
                       } else if (id == 2) {
                           Pos a, b;
                           e.selRange(a, b);
                           e.endSel();
                           e.moveTo(e.find.backward ? a : b, false);
                           if (all) replaceStep(true, true, count);
                           else replaceStep(false, true, count);
                       } else if (id == 3) {
                           e.replaceCurrent();
                           replaceStep(true, false, count + 1);
                       } else {
                           e.endSel();
                           scopeOn = false;
                       }
                   });
    }

    void optionsDialog() {
        Editor& e = E();
        Dialog& d = newDialog("Environment", 58, 22);
        d.c.push_back(label(3, 2, "Editor options", -1));
        d.c.push_back(check(3, 3, 30, "~A~uto indent mode", A.set.autoIndent));
        d.c.push_back(check(3, 4, 30, "~W~ord wrap", A.set.tcWrap));
        d.c.push_back(check(3, 5, 30, "Word~S~tar cursor keys", A.set.wordstar));
        d.c.push_back(check(3, 6, 30, "~9~-dot VGA font", A.set.nineDot));
        d.c.push_back(check(3, 7, 30, "~B~linking cursor", A.set.blink));
        d.c.push_back(label(36, 2, "~T~ab size", 7));
        d.c.push_back(input(36, 3, 8, itou(e.doc->set.tab)));
        d.c.push_back(label(36, 5, "~L~eft margin", 9));
        d.c.push_back(input(36, 6, 8, itou(e.doc->set.marginL)));
        d.c.push_back(label(36, 8, "~R~ight margin", 11));
        d.c.push_back(input(36, 9, 8, itou(e.doc->set.marginR)));
        d.c.push_back(label(3, 12, "Lines per ~p~age", 13));
        d.c.push_back(input(3, 13, 8, itou(e.doc->set.linesPerPage)));
        d.c.push_back(button(14, 18, "O~K~", 1, true));
        d.c.push_back(button(32, 18, "Cancel", 0));
        d.c.push_back(label(18, 12, "~G~rammar style", 17));
        d.c.push_back(radio(18, 13, 16, {U("Casual"), U("Standard"), U("Formal")}, std::clamp(A.set.gramLevel, 0, 2)));
        d.c.push_back(check(3, 8, 30, "S~y~ntax highlighting", A.set.syntax));
        d.c.push_back(check(3, 9, 30, "Line ~n~umbers", A.set.lineNumbers));
        d.c.push_back(check(3, 10, 30, "~H~ighlight matching pair", A.set.bracketMatch));
        d.focus = 1;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            Editor& e = E();
            A.set.autoIndent = d.c[1].checked;
            A.set.tcWrap = d.c[2].checked;
            A.set.wordstar = d.c[3].checked;
            A.set.blink = d.c[5].checked;
            if (d.c[4].checked != A.set.nineDot) A.setFont9(d.c[4].checked);
            auto num = [&](int i) { return (int)strtol(toUtf8(d.c[i].value).c_str(), nullptr, 10); };
            int tab = num(7), L = num(9), R = num(11), lpp = num(13);
            if (tab >= 1 && tab <= 40) e.doc->set.tab = tab;
            if (L >= 0 && R > L + 10 && R < 250) { e.doc->set.marginL = L; e.doc->set.marginR = R; }
            if (lpp >= 10 && lpp <= 200) e.doc->set.linesPerPage = lpp;
            A.set.gramLevel = d.c[17].sel;
            A.set.syntax = d.c[18].checked;
            A.set.lineNumbers = d.c[19].checked;
            A.set.bracketMatch = d.c[20].checked;
            e.doc->touch();
            for (auto& ed : A.eds) ed->autoIndent = A.set.autoIndent;
            A.saveSettings();
            return true;
        };
    }

    // ---------------------------------------------------------------- thesaurus
    std::vector<std::vector<std::u32string>> thSenses;
    Pos thA, thB;
    bool thHave = false;

    void thesFill(Dialog& d, const std::u32string& word) {
        thSenses.clear();
        d.c[3].items.clear();
        d.c[5].items.clear();
        d.c[3].sel = d.c[5].sel = 0;
        d.c[3].top = d.c[5].top = 0;
        ThesEntry te;
        if (word.empty() || !thesLookup(word, te)) {
            d.c[9].value = word.empty() ? U("") : U("Not found: ") + word;
            return;
        }
        d.c[9].value = U("Found: ") + te.head;
        for (const ThesGroup& g : te.groups) {
            std::u32string pos = U("(") + U(thesPosName(g.pos)) + U(") ");
            for (const auto& s : g.senses) {
                std::u32string line = pos;
                for (size_t i = 0; i < s.size(); ++i) line += (i ? U(", ") : U("")) + s[i];
                d.c[3].items.push_back(line);
                thSenses.push_back(s);
            }
            if (!g.antonyms.empty()) {
                std::u32string line = pos + U("antonyms: ");
                for (size_t i = 0; i < g.antonyms.size(); ++i) line += (i ? U(", ") : U("")) + g.antonyms[i];
                d.c[3].items.push_back(line);
                thSenses.push_back(g.antonyms);
            }
        }
        if (!thSenses.empty()) d.c[5].items = thSenses[0];
    }

    void thesDialog() {
        Editor& e = E();
        if (!thesAvailable()) { error(L"Thesaurus data not found"); return; }
        Pos a, b;
        thHave = e.wordAt(a, b);
        std::u32string word;
        if (thHave) {
            thA = a;
            thB = b;
            word = e.doc->text(a, b);
        }
        Dialog& d = newDialog("Thesaurus", 66, 21);
        d.c.push_back(label(3, 2, "~W~ord", 1));
        d.c.push_back(input(3, 3, 34, word));
        d.c.push_back(label(3, 5, "~M~eanings", 3));
        d.c.push_back(list(3, 6, 38, 10));
        d.c.push_back(label(44, 5, "~S~ynonyms", 5));
        d.c.push_back(list(44, 6, 18, 10));
        d.c.push_back(button(41, 2, "~R~eplace", 1, true));
        d.c.push_back(button(54, 2, "~L~ook up", 2));
        d.c.push_back(button(54, 17, "Cancel", 0));
        d.c.push_back(stat(3, 17, 46, U("")));
        thesFill(d, word);
        d.focus = d.c[3].items.empty() ? 1 : 3;
        d.onList = [this](Dialog& d, int ci, bool act) {
            if (ci == 3) {
                int s = d.c[3].sel;
                d.c[5].items = (s >= 0 && s < (int)thSenses.size()) ? thSenses[s] : std::vector<std::u32string>{};
                d.c[5].sel = 0;
                d.c[5].top = 0;
                if (act) d.focus = 5;
            } else if (ci == 5) {
                int s = d.c[5].sel;
                if (s >= 0 && s < (int)d.c[5].items.size()) {
                    d.c[1].value = d.c[5].items[s];
                    d.c[1].icur = (int)d.c[1].value.size();
                    d.c[1].fresh = true;
                }
                if (act) pressButton(d, 1);
            }
        };
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            if (id == 2 || (id == 1 && d.focus == 1 && d.c[3].items.empty())) {
                thesFill(d, d.c[1].value);
                d.focus = d.c[3].items.empty() ? 1 : 3;
                return false;
            }
            // Replace: the selected synonym, or whatever is typed in Word
            std::u32string w = d.c[1].value;
            if (d.focus == 5 && d.c[5].sel < (int)d.c[5].items.size()) w = d.c[5].items[d.c[5].sel];
            if (!thHave || w.empty()) return true;
            E().replaceWord(thA, thB, w);
            return true;
        };
    }


    // ---------------------------------------------------------------- recent / encoding / integration
    void recentDialog() {
        Dialog& d = newDialog("Recent Files", 64, 16);
        d.c.push_back(label(3, 2, "~F~iles", 1));
        Ctl L = list(3, 3, 44, 10);
        for (auto& r : A.set.recent) L.items.push_back(fromW(r));
        if (L.items.empty()) L.items.push_back(U("(none yet)"));
        d.c.push_back(L);
        d.c.push_back(button(50, 3, "~O~pen", 1, true));
        d.c.push_back(button(50, 6, "~R~emove", 2));
        d.c.push_back(button(50, 10, "Cancel", 0));
        d.focus = 1;
        d.onList = [this](Dialog& d, int, bool act) {
            if (act) pressButton(d, 1);
        };
        d.onButton = [this](Dialog& d, int id) {
            int sel = d.c[1].sel;
            if (id == 0 || sel < 0 || sel >= (int)A.set.recent.size()) return true;
            std::wstring p = A.set.recent[sel];
            if (id == 2) {
                A.set.recent.erase(A.set.recent.begin() + sel);
                d.c[1].items.erase(d.c[1].items.begin() + sel);
                if (d.c[1].items.empty()) d.c[1].items.push_back(U("(none yet)"));
                d.c[1].sel = std::min(sel, (int)d.c[1].items.size() - 1);
                A.saveSettings();
                return false;
            }
            dialogs.pop_back();
            std::wstring err;
            if (!A.open(p, 0, err) && !err.empty()) error(err);
            return false;
        };
    }

    void revert() {
        Editor& e = E();
        if (e.doc->path.empty()) { error(L"This window has no file to reload"); return; }
        auto go = [this]() {
            std::wstring err;
            if (!A.reload(E(), ENC_AUTO, err)) error(err);
            else statusMsg = U("Reloaded");
        };
        if (e.doc->dirty)
            messageBox("Confirm", {U(""), U("Discard changes to ") + dosName(e) + U(" and reload?")}, {"~Y~es", "~N~o"},
                       [go](int id) { if (id == 1) go(); });
        else go();
    }

    static int encIndex(TextEnc e, bool bom) {
        switch (e) {
            case ENC_UTF8: return bom ? 1 : 0;
            case ENC_UTF16LE: return 2;
            case ENC_UTF16BE: return 3;
            case ENC_CP1252: return 4;
            case ENC_CP437: return 5;
            default: return 0;
        }
    }
    static TextEnc encAt(int i, bool& bom) {
        static const TextEnc t[] = {ENC_UTF8, ENC_UTF8, ENC_UTF16LE, ENC_UTF16BE, ENC_CP1252, ENC_CP437};
        bom = i == 1 || i == 2 || i == 3;
        return t[std::clamp(i, 0, 5)];
    }

    void encodingDialog() {
        Editor& e = E();
        Document& doc = *e.doc;
        Dialog& d = newDialog("Text Encoding", 60, 17);
        d.c.push_back(label(3, 2, "~E~ncoding", 1));
        d.c.push_back(radio(3, 3, 26, {U("UTF-8"), U("UTF-8 with BOM"), U("UTF-16 LE (Unicode)"), U("UTF-16 BE"),
                                       U("ANSI (Windows-1252)"), U("DOS (code page 437)")},
                            encIndex(doc.textEnc, doc.bom)));
        d.c.push_back(label(32, 2, "~L~ine endings", 3));
        d.c.push_back(radio(32, 3, 24, {U("CRLF (Windows)"), U("LF (Unix)"), U("CR (old Mac)")}, (int)doc.eol));
        d.c.push_back(check(32, 7, 24, "~F~inal newline", doc.finalNewline));
        d.c.push_back(check(32, 8, 24, "F~o~llow file (tail)", doc.follow));
        d.c.push_back(stat(3, 10, 54, doc.mixedEol ? U("This file had mixed line endings; saving makes them all the same.")
                                                   : U("Used when the document is saved as plain text.")));
        d.c.push_back(button(3, 13, "O~K~", 1, true));
        d.c.push_back(button(17, 13, "~R~eload as", 2));
        d.c.push_back(button(35, 13, "Cancel", 0));
        d.focus = 1;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            Editor& e = E();
            Document& doc = *e.doc;
            bool bom;
            TextEnc enc = encAt(d.c[1].sel, bom);
            if (id == 2) {
                if (doc.path.empty()) { dialogs.pop_back(); error(L"This window has no file to reload"); return false; }
                auto go = [this, enc]() {
                    std::wstring err;
                    if (!A.reload(E(), enc, err)) error(err);
                };
                dialogs.pop_back();
                if (doc.dirty)
                    messageBox("Confirm", {U(""), U("Discard changes and reload as ") + U(encName(enc, false)) + U("?")},
                               {"~Y~es", "~N~o"}, [go](int id) { if (id == 1) go(); });
                else go();
                return false;
            }
            Eol eol = (Eol)std::clamp(d.c[3].sel, 0, 2);
            bool fin = d.c[4].checked;
            if (enc != doc.textEnc || bom != doc.bom || eol != doc.eol || fin != doc.finalNewline ||
                (doc.mixedEol && d.c[3].sel >= 0))
                doc.dirty = doc.dirty || enc != doc.textEnc || bom != doc.bom || eol != doc.eol ||
                            fin != doc.finalNewline;
            doc.textEnc = enc;
            doc.bom = bom;
            doc.eol = eol;
            doc.finalNewline = fin;
            if (d.c[5].checked != doc.follow) {
                if (d.c[5].checked && doc.path.empty()) {
                    dialogs.pop_back();
                    error(L"Save the file first: follow mode watches a file on disk");
                    return false;
                }
                A.setFollow(e, d.c[5].checked);
            }
            return true;
        };
    }

    void integrationDialog() {
        Dialog& d = newDialog("Windows Integration", 62, 16);
        d.c.push_back(check(3, 2, 56, "\"~E~dit with RetroWrite\" in Explorer + Open with", A.shellRegistered()));
        d.c.push_back(check(3, 3, 56, "~R~eplace Notepad (asks for administrator)", A.notepadReplaced()));
        d.c.push_back(check(3, 5, 56, "~O~ne window: open files in the running copy", A.set.singleInstance));
        d.c.push_back(check(3, 6, 56, "Re~s~tore open files at start-up", A.set.restoreSession));
        d.c.push_back(check(3, 7, 56, "~W~atch open files for changes on disk", A.set.watchFiles));
        d.c.push_back(stat(3, 9, 56, U("Command line:  file.txt:120   -n120 file   +120 file")));
        d.c.push_back(stat(3, 10, 56, U("/new opens a second window, /wp or /tc picks the look.")));
        d.c.push_back(button(14, 12, "O~K~", 1, true));
        d.c.push_back(button(32, 12, "Cancel", 0));
        d.focus = 0;
        d.onButton = [this](Dialog& d, int id) {
            if (id == 0) return true;
            A.set.singleInstance = d.c[2].checked;
            A.set.restoreSession = d.c[3].checked;
            A.set.watchFiles = d.c[4].checked;
            A.saveSettings();
            std::vector<std::u32string> problems;
            if (d.c[0].checked != A.shellRegistered() && !A.shellRegister(d.c[0].checked))
                problems.push_back(U("Couldn't change the Explorer menu entries."));
            if (d.c[1].checked != A.notepadReplaced() && !A.notepadReplace(d.c[1].checked))
                problems.push_back(U("Notepad setting not changed (administrator approval needed)."));
            dialogs.pop_back();
            if (!problems.empty()) {
                problems.insert(problems.begin(), U(""));
                messageBox("Error", problems, {"O~K~"}, nullptr);
            }
            return false;
        };
    }

    void windowList() {
        syncWins();
        Dialog& d = newDialog("Window List", 56, 15);
        d.c.push_back(label(3, 2, "~W~indows", 1));
        Ctl L = list(3, 3, 36, 9);
        for (int i = 0; i < (int)wl.size(); ++i)
            L.items.push_back(itou(i + 1) + U("  ") + winTitle(wl[i]) + (wl[i]->doc->dirty ? U(" *") : U("")));
        L.sel = std::max(0, activeWin());
        d.c.push_back(L);
        d.c.push_back(button(43, 3, "O~K~", 1, true));
        d.c.push_back(button(43, 6, "~D~elete", 2));
        d.c.push_back(button(43, 9, "Cancel", 0));
        d.focus = 1;
        d.onList = [this](Dialog& d, int ci, bool act) {
            if (act) pressButton(d, 1);
        };
        d.onButton = [this](Dialog& d, int id) {
            int sel = d.c[1].sel;
            syncWins();
            if (sel < 0 || sel >= (int)wl.size()) return true;
            Editor* w = wl[sel];
            if (id == 1) {
                activate(w);
                msgFocus = false;
            }
            if (id == 2) {
                dialogs.pop_back();
                closeWindow(w);
                return false;
            }
            return true;
        };
    }
};

}  // namespace

Theme* makeTCTheme(App& a) { return new TCTheme(a); }
