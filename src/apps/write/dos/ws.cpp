// ws.cpp - WordStar 3.3 style front end
//
// The No-File menu, help-level menus at the top of the screen, the ^K/^Q/^O/^P prefix
// commands, the ruler line and the flag column at the right edge.  Print controls (^PB,
// ^PS, ^PY) are kept as character attributes and shown as ^B/^S/^Y markers (^OD toggles
// them), so the same document still opens in the other looks.  Lines starting with a dot
// are WordStar dot commands; .pa/.pl/.mt/.mb/.po are obeyed when printing.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
#include "app.h"
#include "merge.h"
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

namespace {

const char* posLong(char p) {
    return p == 'n' ? "noun" : p == 'v' ? "verb" : p == 'a' ? "adjective" : p == 'r' ? "adverb" : "";
}

struct WSScheme {
    const char* name;
    uint8_t text, hi, dim, block, inv;
};
const WSScheme kWS[] = {
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(DARKGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY)},
    {"Green screen", AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(GREEN, BLACK), AT(BLACK, GREEN), AT(BLACK, GREEN)},
    {"Amber", AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK), AT(BLACK, BROWN), AT(BLACK, BROWN)},
    {"Blue (WordStar 4)", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(BLUE, LIGHTGRAY), AT(BLUE, LIGHTGRAY)},
};
const int kNumWS = (int)(sizeof kWS / sizeof kWS[0]);

// ---------------------------------------------------------------- menus (~x~ = highlighted)
// WordStar 7 (1992): the pull-down menus; each item runs the classic keystrokes shown beside it
struct WS7Item {
    const char* label;  // "~O~pen/Switch..."; nullptr = separator
    const char* keys;   // "^KD"
};
struct WS7Menu {
    const char* title;
    std::vector<WS7Item> items;
};
const std::vector<WS7Menu>& ws7Menus() {
    static const std::vector<WS7Menu> m = {
        {"~F~ile", {{"~O~pen/Switch...", "^KR"}, {"~S~ave", "^KS"}, {"Save ~a~nd Close", "^KD"}, {"Sa~v~e and Exit", "^KX"},
                    {"A~b~andon Changes", "^KQ"}, {nullptr, nullptr}, {"~P~rint...", "^KP"}, {nullptr, nullptr},
                    {"~C~opy...", "^KO"}, {"~D~elete...", "^KJ"}, {"~R~ename...", "^KE"}, {"C~h~ange Drive/Directory...", "^KL"},
                    {"~F~ile List", "^KF"}, {nullptr, nullptr}, {"E~x~it WordStar", "^KX"}}},
        {"~E~dit", {{"~U~ndo", "^U"}, {nullptr, nullptr}, {"Mark Block ~B~eginning", "^KB"}, {"Mark Block ~E~nd", "^KK"},
                    {"~C~opy Block", "^KC"}, {"~M~ove Block", "^KV"}, {"~D~elete Block", "^KY"}, {"~W~rite Block to File...", "^KW"},
                    {"Co~l~umn Block Mode", "^KN"}, {"~H~ide/Display Block", "^KH"}, {nullptr, nullptr},
                    {"~F~ind...", "^QF"}, {"Find and ~R~eplace...", "^QA"}, {"~N~ext Find", "^L"}, {nullptr, nullptr},
                    {"Go to ~P~age...", "^QI"}, {"Go to Beginning of Fi~l~e", "^QR"}, {"Go to End of File", "^QC"}}},
        {"~V~iew", {{"~C~ommand Tags", "^OD"}, {"~P~age Breaks", "^OP"}, {"~R~uler Line", "^OT"}, {nullptr, nullptr},
                    {"~F~ollow File (Tail)", "^QT"}, {"~H~elp Level...", "^JH"}}},
        {"~I~nsert", {{"~F~ile...", "^KR"}, {"~P~age Break", "^ENTER"}, {"~N~ote (Footnote)", "^PF"}}},
        {"~S~tyle", {{"~B~old", "^PB"}, {"~U~nderline", "^PS"}, {"~I~talics", "^PY"}, {"~S~trikeout", "^PX"},
                     {"Su~b~script", "^PV"}, {"Su~p~erscript", "^PT"}, {"~D~ouble Strike", "^PD"}}},
        {"~L~ayout", {{"~C~enter Line", "^OC"}, {"~A~lign Paragraph", "^B"}, {"~J~ustification", "^OJ"}, {nullptr, nullptr},
                      {"~L~eft Margin...", "^OL"}, {"~R~ight Margin...", "^OR"}, {"Release ~M~argins", "^OX"},
                      {"Set ~T~ab...", "^OI"}, {"C~l~ear Tab...", "^ON"}, {"~P~aragraph Tab", "^OG"},
                      {"Ruler ~F~rom Text", "^OF"}, {nullptr, nullptr}, {"Page ~S~etup...", "^OU"}}},
        {"~U~tilities", {{"~S~pelling Check", "^QL"}, {"~T~hesaurus", "^QJ"}, {"~W~ord Count", "^K?"}, {nullptr, nullptr},
                         {"~M~ailMerge...", "^KM"}, {"Run ~D~OS Command...", "^KF"}, {nullptr, nullptr},
                         {"~R~evisions...", "^OK"}, {"~O~utline...", "^OO"}, {"~B~ackups...", "^OB"}}},
        {"~W~indow", {{"~S~witch Document", "^KR"}, {"Word ~W~rap", "^OW"}}},
        {"~H~elp", {{"~H~elp", "^J"}, {"Help ~L~evel...", "^JH"}, {"~S~tatus Line", "^JS"}, {"~F~lag Characters", "^JF"},
                    {nullptr, nullptr}, {"~A~bout WordStar 7...", "ABOUT"}}},
    };
    return m;
}

const char* kMainMenu[] = {
    "                     < < <   M A I N   M E N U   > > >",
    "  --Cursor Movement--       | -Delete- | -Miscellaneous- | -Other Menus-",
    "~^S~ char left ~^D~ char right | ~^G~ char  | ~^I~ Tab  ~^B~ Reform | (from Main)",
    "~^A~ word left ~^F~ word right | ~DEL~ chr lf| ~^V~ INSERT ON/OFF | ~^J~ Help ~^K~ Block",
    "~^E~ line up   ~^X~ line down  | ~^T~ word rt| ~^L~ Find again | ~^Q~ Quick ~^P~ Print",
    "    --Scrolling--           | ~^Y~ line  | ~RETURN~ End paragraph| ~^O~ Onscreen",
    "~^W~ line up   ~^Z~ line down  |          | ~^N~ Insert a RETURN|",
    "~^R~ screen up ~^C~ screen down|          | ~^U~ Undo/stop   |",
    nullptr};
const char* kBlockMenu[] = {
    "                     < < <   B L O C K   M E N U   > > >",
    "  -Saving Files-          | -Block Operations-  |  -File Operations-",
    "~S~ Save & resume edit      | ~B~ Begin  ~K~ End      | ~R~ Read   ~P~ Print",
    "~D~ Save--done edit         | ~H~ Hide/display      | ~O~ Copy   ~E~ Rename",
    "~X~ Save & exit to system   | ~C~ Copy   ~Y~ Delete   | ~J~ Delete",
    "~Q~ Abandon file            | ~V~ Move   ~W~ Write    |  -Disk Operations-",
    "  -Place Markers-         | ~N~ Column mode now %N| ~L~ Change logged disk",
    "~0-9~ Set/hide 0-9          | ~M~ MailMerge ~?~ Words| ~F~ Directory",
    nullptr};
const char* kQuickMenu[] = {
    "                     < < <   Q U I C K   M E N U   > > >",
    "  --Cursor Movement--          | -Delete-   |  -Miscellaneous-",
    "~S~ left side    ~D~ right side    | ~Y~ line rt  | ~F~ Find text in file",
    "~E~ top scrn     ~X~ bottom scrn   | ~DEL~ line lf| ~A~ Find & Replace",
    "~R~ top file     ~C~ end file      |            | ~L~ Find misspelling (SpellStar)",
    "~B~ top block    ~K~ end block     |            | ~J~ Thesaurus (Word Finder)",
    "~0-9~ marker      ~P~ previous      |            | ~I~ Go to page   ~T~ Tail (follow)",
    "~V~ last Find or Block            |  Spacebar returns you to the Main Menu",
    nullptr};
const char* kOnscreenMenu[] = {
    "                 < < <   O N S C R E E N   M E N U   > > >",
    "  -Margins & Tabs-     | -Line Functions-    |  ---More Toggles---",
    "~L~ Set left margin      | ~C~ Center text       | ~J~ Justify          now %J",
    "~R~ Set right margin     |                     | ~D~ Print display    now %D",
    "~X~ Release margins      |    --Toggles--      | ~P~ Page break       now %P",
    "~I~ Set tab  ~N~ Clear tab | ~W~ Word wrap  now %W | -RetroWrite extras-",
    "~G~ Paragraph tab        | ~T~ Ruler line now %T | ~K~ Revisions ~O~ Outline",
    "~F~ Ruler from line      |                     | ~U~ Page setup ~B~ Backups",
    nullptr};
const char* kPrintMenu[] = {
    "                     < < <   P R I N T   M E N U   > > >",
    "  -Special Effects-          | -Printing Changes-   | -Other Features-",
    "(begin and end)              | ~A~ Alternate pitch    | ~C~ Printing pause",
    "~B~ Bold      ~D~ Double strike  | ~N~ Standard pitch     | ~Y~ Other ribbon (italic)",
    "~S~ Underscore ~X~ Strikeout     |                      | ~RETURN~ Overprint line",
    "~V~ Subscript  ~T~ Superscript   | ~H~ Overprint char     |",
    "~F~ Footnote (RetroWrite extra: insert one, or edit the one at the cursor)",
    "  Bold, underscore and ribbon (italic) are kept; the others are not available.",
    nullptr};
const char* kHelpMenu[] = {
    "                      < < <   H E L P   M E N U   > > >",
    "~H~ Display and set the help level      | ~R~ Ruler line",
    "~B~ Paragraph reform explained          | ~S~ Status line",
    "~F~ Flag characters (right-hand column) | ~V~ Moving text",
    "~D~ Dot commands (print formatting)     | ~K~ RetroWrite keys and looks",
    "~M~ Margins and tabs                    | ~X~ RetroWrite extras",
    "~P~ Place markers                       | Spacebar returns you to editing",
    nullptr};
const char* kNoFileMenu[] = {
    "             < < <   N O - F I L E   M E N U   > > >",
    "   --Preliminary Commands--  |   --File Commands--   | -System Commands-",
    "~L~  Change logged disk drive  | ~P~  PRINT a file        | ~R~  Run a program",
    "~F~  File directory now %F    | ~O~  COPY a file         | ~X~  EXIT to system",
    "~H~  Set help level            | ~Y~  DELETE a file       |",
    "  --Commands to open a file--| ~E~  RENAME a file       | -WordStar Options-",
    "~D~  Open a document file      | ~S~  Run SpellStar       | ~M~  Run MailMerge",
    "~N~  Open a non-document file  | ~U~  Recent files        | ~T~  Look  ~C~  Colours",
    nullptr};

const char* kHelpPages[][16] = {
    {"B", "PARAGRAPH REFORM", "", "RetroWrite re-forms paragraphs by itself as you type or delete, so the",
     "text always fits between the margins.  ^B therefore just moves the cursor",
     "to the start of the next paragraph, the way WordStar did after a reform.", "",
     "A paragraph ends where you press RETURN (shown by < in the flag column).", nullptr},
    {"F", "FLAG CHARACTERS", "", "The right-hand column shows what is at the end of each screen line:", "",
     "   <   a RETURN (end of paragraph)          (blank)  the line was wrapped",
     "   P   page break (soft, or ^ENTER for a hard one)", "   :   a dot command line          ?  a dot command WordStar doesn't know",
     "   .   past the end of the file", nullptr},
    {"D", "DOT COMMANDS", "", "A line that starts with a dot is a print command (document files only).",
     "It is not printed.  RetroWrite obeys these when it prints or makes a PDF:",
     "   .pa        new page                 .pl n   page length (66 = 11 inches)",
     "   .mt n      top margin lines (3)     .mb n   bottom margin lines (8)",
     "   .po n      page offset (left margin columns)",
     "   .he text   heading   .fo text  footing   (# in them = the page number)",
     "   .pn n      first page number        .op     omit page numbers",
     "   .pc n      page number column.  Page numbers print at the bottom centre",
     "              unless .op or a .fo is given.   .cp .lh .ig .. are ignored.",
     "Saving as .DOCX/.RTF turns .he/.fo/.pn/.op into real headers and footers",
     "(the dot lines stay).  ^OU puts a file's own headers back as dot lines.",
     "MailMerge: .df file  .rv a,b,c  &name&  (No-File M, or ^KM).", nullptr},
    {"M", "MARGINS AND TABS", "", "^OL sets the left margin of the current paragraph (new paragraphs keep",
     "it); ^OR sets the right margin for the document.  At the prompt, press",
     "ESCAPE to use the column the cursor is in.", "",
     "^OI sets a tab stop (type # before the column for a decimal tab), ^ON",
     "clears one (A clears them all: tabs go back to every few columns), ^OF",
     "takes the left margin and the tab stops from the line the cursor is on",
     "(a line of text, or a ruler line typed with - ! and #).  Tab stops apply",
     "from the cursor's paragraph to the end (or to the selected paragraphs).",
     "^OG indents the paragraph to the next tab stop, ^OC centres the line.", nullptr},
    {"P", "PLACE MARKERS", "", "^K0 to ^K9 set a marker at the cursor (again at the same spot hides it).",
     "^Q0 to ^Q9 jump to a marker.  ^QP returns to the previous position,",
     "^QB / ^QK go to the beginning / end of the marked block.", nullptr},
    {"R", "RULER LINE", "", "The line of dashes under the menu.  L = left margin, R = right margin,",
     "! = tab stop, # = decimal tab stop.  ^OT turns it on and off.", nullptr},
    {"S", "STATUS LINE", "", "Top line:  drive:FILENAME  PAGE  LINE  COL  and INSERT ON when inserting.",
     "In a non-document file it shows FC= (character position in the file) and",
     "FL= (line in the file) instead of page and line, plus the text encoding.",
     "^K, ^Q, ^O, ^P or ^J at the far left means WordStar waits for the 2nd key.", nullptr},
    {"V", "MOVING TEXT", "", "^KB marks the beginning, ^KK the end of a block (shown highlighted).",
     "^KC copies it to the cursor, ^KV moves it, ^KY deletes it, ^KW writes it",
     "to a file, ^KR reads a file in at the cursor, ^KH hides the block.",
     "Shift+arrows also select; Shift-Del cuts, Ctrl-Ins copies, Shift-Ins pastes.", "",
     "^KN turns column mode on: the block is then the rectangle between ^KB and",
     "^KK (columns of a table of figures, say), and ^KC ^KV ^KY ^KW work on it.", "",
     "FOOTNOTES (RetroWrite extra): ^PF puts a numbered footnote at the cursor",
     "and opens its text for editing; ^PF on a footnote number edits that note.",
     "Press ^KD when done (^KQ abandons the changes).", nullptr},
    {"X", "RETROWRITE EXTRAS (things WordStar 3.3 did not have)", "",
     "ESC + letter/digit  shorthand: types the glossary entry of that name",
     "                    (as in WordStar 4).  ESC ? lists and defines them.",
     "^K?  word count     ^KM  MailMerge-print this file (.df/.rv/&name&)",
     "^OK  revisions: track changes, next/previous, accept/reject, comments",
     "^OO  outline        ^OU  page setup (headers, footers, page numbers)",
     "^OB  backups: .BAK copy on every save (WordStar always made one) and the",
     "     timed backup.  ^PF footnotes.  ^KN column blocks.",
     "Inserted text is underlined, deleted text struck through; a comment shows",
     "as a highlighted sign; on it, the line above the ruler shows its text.",
     "Non-document (N) files: Ctrl-Shift-B compiles / runs them (output and",
     "error list).  Macros: Ctrl-Shift-R record, Ctrl-Shift-P play.", nullptr},
    {"K", "RETROWRITE KEYS AND LOOKS", "", "Ctrl-Shift-T  next look (WordPerfect, Turbo C, WordStar, Word).",
     "Alt-Enter full screen.  Arrows, Home/End, PgUp/PgDn, Ctrl+arrows, Del and",
     "Backspace work as usual.  ^U undoes (or stops a command), Ctrl-Shift-U redoes.",
     "F1 help  F2 undo  F3 underline  F4 bold  F5 delete line  F6 delete word",
     "F7 reform  F8 centre  F9 begin block  F10 end block.", "",
     "^QL checks spelling from the cursor, ^QJ looks the word up in the thesaurus.",
     "^Ctrl-Enter puts in a hard page break.  No-File menu T switches looks.",
     "Ctrl-Shift-R records a keystroke macro (again stops), Ctrl-Shift-P plays one.",
     "Ctrl-Shift-W word count, -G glossary, -D revisions, -J outline, -H page",
     "setup, -M mail merge, -B compile/run a non-document file, -O settings.", nullptr},
};

struct WPrompt {
    enum Type { NONE, TEXT, YESNO, KEY } type = NONE;
    std::u32string label, input;
    int icur = 0;
    bool fresh = true;
    std::function<void(const std::u32string&)> onText;
    std::function<void(bool)> onYes;
    std::function<void(char32_t)> onKey;
    std::function<void(int)> onArrow;
    std::function<void()> onEsc;  // ESCAPE has a meaning (e.g. "use cursor column")
};

struct CellInfo {
    char32_t ch;
    uint8_t at, fx;
    int p;        // paragraph (-1: no character here - padding or a table border)
    int off;      // character offset in the paragraph (markers: offset of the next char)
    bool marker;
    int lcol;     // layout column (markers: the column of the next char)
    uint8_t kind; // RC_* (markers: RC_TEXT)
};

class WSTheme : public Theme {
public:
    explicit WSTheme(App& a, bool seven = false) : A(a), v7(seven) {}
    ~WSTheme() override {
        if (noteEd && !A.eds.empty()) finishNote(true);  // switching looks keeps the footnote
    }
    const wchar_t* name() const override { return v7 ? L"WordStar 7" : L"WordStar 3.3"; }

    void onActivate() override {
        Editor& e = E();
        if (!v7 && e.doc->empty() && !e.doc->dirty && e.doc->path.empty() && A.eds.size() == 1) enterNoFile();
        else noFile = false;
        pr = WPrompt{};
        prefix = 0;
        mode = M_EDIT;
        for (auto& x : A.eds) {
            x->autoIndent = false;
            x->enterEndsFormat = false;
        }
        loadDir();
    }
    bool idle() const override { return pr.type == WPrompt::NONE && !prefix && mode == M_EDIT && !noFile && !msgWait && mOpen < 0; }

    bool requestClose() override {
        pr = WPrompt{};
        prefix = 0;
        mode = M_EDIT;
        if (noteEd) finishNote(true);
        exitCheck();
        return false;
    }

    void onDiskChanged(int i) override {
        Editor& e = *A.eds[i];
        A.ignoreDiskChange(e);
        noFile = false;
        mOpen = -1;
        askKey(U("FILE ") + wsName(e) + U(" WAS CHANGED BY ANOTHER PROGRAM.") +
                   (e.doc->dirty ? U(" YOUR EDITS WOULD BE LOST.") : U("")) +
                   U("\nR  reload it     F  follow it (reload whenever it grows)     K  keep this copy"),
               [this, i](char32_t c) {
                   if (i >= (int)A.eds.size()) return;
                   Editor& e = *A.eds[i];
                   std::wstring err;
                   if (c == U'R') {
                       if (!A.reload(e, ENC_AUTO, err)) error(err);
                   } else if (c == U'F') {
                       e.doc->dirty = false;
                       A.setFollow(e, true);
                       info(U("FOLLOWING ") + wsName(e) + U("  (^QT turns following off)"));
                   }
               });
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        checkNoFile();
        if (!A.notice.empty()) {
            info(A.notice);
            A.notice.clear();
        }
        const WSScheme& C = sch();
        s.clear(C.text);
        s.curOn = false;
        if (mode == M_HELPPAGE) {
            drawHelpPage(s);
            return;
        }
        if (noFile) {
            drawNoFile(s);
            return;
        }
        drawEdit(s);
    }

    // ============================================================ input
    void onKey(const Key& k) override {
        eatChar = false;
        checkNoFile();
        if (msgWait) {  // "Press ESCAPE key"
            msgWait = false;
            msg.clear();
            eatChar = true;
            return;
        }
        msg.clear();
        if (v7 && mOpen >= 0) {
            menuKey7(k);
            eatChar = true;
            return;
        }
        if (v7 && pr.type == WPrompt::NONE && mode == M_EDIT && !prefix && !noFile && k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            const auto& m = ws7Menus();
            for (int i = 0; i < (int)m.size(); ++i)
                if (hot7(m[i].title) == (char)k.vk) {
                    openMenu7(i);
                    eatChar = true;
                    return;
                }
        }
        if (pr.type != WPrompt::NONE) {
            promptKey(k);
            return;
        }
        if (mode == M_HELPPAGE) {
            mode = M_EDIT;
            eatChar = true;
            return;
        }
        if (mode == M_SPELL) { spellKey(k); return; }
        if (mode == M_THES) { thesKey(k); return; }
        if (noFile) {
            noFileKey(k);
            return;
        }
        editKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (pr.type != WPrompt::NONE) {
            promptChar(c);
            return;
        }
        if (mode != M_EDIT || noFile) return;
        if (prefix) return;  // handled in onKey
        if (c < 32) return;
        E().typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (v7 && mouse7(x, y, ev)) return;
        if (noFile || mode != M_EDIT || pr.type != WPrompt::NONE || prefix) return;
        Editor& e = E();
        if (y < textY || y >= textY + textRows || x >= W - 1) return;
        if (ev == ME_DOWN || (ev == ME_MOVE && dragging)) {
            Pos p = posAtScreen(e, x, y);
            if (ev == ME_DOWN) {
                e.endSel();
                e.moveTo(p, false);
                dragging = true;
            } else {
                if (!e.selOn) {
                    e.anchor = e.cur;
                    e.selOn = true;
                }
                e.moveTo(p, true);
            }
        } else if (ev == ME_UP) {
            dragging = false;
        }
    }

    void onWheel(int lines) override {
        if (noFile || mode != M_EDIT) return;
        scrollBy(lines);
    }

private:
    App& A;
    const bool v7;           // WordStar 7: menu bar, the status line under it, its function keys
    int mOpen = -1, mSel = 0;  // WordStar 7: the open pull-down menu and its highlighted item
    enum Mode { M_EDIT, M_HELPPAGE, M_SPELL, M_THES } mode = M_EDIT;
    bool noFile = true;
    bool showDir = true;
    bool showRuler = true;
    bool showCodes = true;   // ^OD print control display
    bool showPages = true;   // ^OP page break display
    bool justifyOn = false;  // ^OJ (new paragraphs)
    bool marRel = false;
    bool colMode = false;    // ^KN column (box) blocks
    // footnote being edited (^PF): a scratch editor shown in the WordStar screen
    std::unique_ptr<Editor> noteEd;
    int noteId = 0;          // 0 = a new note (inserted at the cursor when done)
    int noteNum = 1;
    int prefix = 0;          // 'K','Q','O','P','J', or kEsc (shorthand)
    static constexpr int kEsc = 0x1B;
    std::vector<std::pair<std::u32string, std::u32string>> shorthand;  // ESC key -> text preview
    WPrompt pr;
    std::u32string msg;
    bool msgWait = false;
    bool eatChar = false;
    bool dragging = false;
    bool noScroll = false;
    int W = 80, H = 25;
    int textY = 2, textRows = 20;
    int helpPage = 0;
    std::vector<DirEntry> dir;
    std::set<const Document*> nondoc;
    std::set<const Document*> nowrap;
    Pos prevPos{0, 0};
    Pos lastFindPos{0, 0};
    // find / replace
    bool lastWasReplace = false;
    bool replNoAsk = false;
    int replCount = 0;
    // FC= cache for non-document mode
    const Document* fcDoc = nullptr;
    int fcVersion = -1;
    std::vector<long long> fcPrefix;
    // spell
    std::vector<std::u32string> spSugg;
    Pos spA, spB;
    std::u32string spWord;
    // thesaurus
    std::vector<std::u32string> thWords;
    std::vector<std::u32string> thLines;
    Pos thA, thB;
    std::u32string thHead;

    // the No-File menu stays up until a file is opened (here, by drag and drop, from Explorer...)
    const Document* nfDoc = nullptr;
    std::wstring nfPath;
    int nfVersion = 0;
    void enterNoFile() {
        noFile = true;
        nfDoc = E().doc.get();
        nfPath = E().doc->path;
        nfVersion = E().doc->version;
    }
    void checkNoFile() {
        if (!noFile) return;
        const Document* d = E().doc.get();
        if (d != nfDoc || d->path != nfPath || d->version != nfVersion) noFile = false;
    }

    Editor& E() { return noteEd ? *noteEd : A.ed(); }
    const WSScheme& sch() const {
        if (v7) return kWS[std::clamp(A.opt("ws7.colors", 3), 0, kNumWS - 1)];
        return kWS[std::clamp(A.set.wsColors, 0, kNumWS - 1)];
    }

    // ------------------------------------------------------------ WordStar 7 menus
    static char hot7(const char* t) {
        const char* h = strchr(t, '~');
        return h ? (char)toupper((unsigned char)h[1]) : 0;
    }
    static int len7(const char* t) {
        int n = 0;
        for (; *t; ++t) if (*t != '~') ++n;
        return n;
    }
    int barX7(int i) const {
        int x = 1;
        for (int j = 0; j < i; ++j) x += len7(ws7Menus()[j].title) + 2;
        return x;
    }
    void barColors7(uint8_t& bar, uint8_t& hot, uint8_t& sel, uint8_t& selHot) const {
        bool mono = (sch().text & 0xF0) == 0;
        bar = AT(BLACK, LIGHTGRAY);
        hot = mono ? AT(WHITE, LIGHTGRAY) : AT(RED, LIGHTGRAY);
        sel = AT(WHITE, BLACK);
        selHot = mono ? AT(WHITE, BLACK) : AT(LIGHTRED, BLACK);
    }
    int text7(Screen& s, int x, int y, const char* t, uint8_t a, uint8_t ha) {
        int n = 0;
        bool h = false;
        for (; *t; ++t) {
            if (*t == '~') { h = !h; continue; }
            s.put(x + n++, y, (char32_t)(unsigned char)*t, h ? ha : a);
        }
        return n;
    }
    void drawBar7(Screen& s) {
        uint8_t bar, hot, sel, selHot;
        barColors7(bar, hot, sel, selHot);
        s.fill(0, 0, W, 1, U' ', bar);
        const auto& m = ws7Menus();
        for (int i = 0; i < (int)m.size(); ++i) {
            int x = barX7(i);
            bool on = mOpen == i;
            if (on) s.fill(x - 1, 0, len7(m[i].title) + 2, 1, U' ', sel);
            text7(s, x, 0, m[i].title, on ? sel : bar, on ? selHot : hot);
        }
        if (mOpen < 0) return;
        const WS7Menu& M = m[mOpen];
        int lw = 0, kw = 0;
        for (const WS7Item& it : M.items)
            if (it.label) {
                lw = std::max(lw, len7(it.label));
                kw = std::max(kw, (int)strlen(it.keys));
            }
        int w = lw + kw + 6, h = (int)M.items.size() + 2;
        int x = std::max(0, std::min(barX7(mOpen) - 1, W - w)), y = 1;
        s.fill(x, y, w, h, U' ', bar);
        s.box(x, y, w, h, bar, false);
        for (int i = 0; i < (int)M.items.size(); ++i) {
            const WS7Item& it = M.items[i];
            int yy = y + 1 + i;
            if (!it.label) {
                s.put(x, yy, 0x251C, bar);
                for (int k = x + 1; k < x + w - 1; ++k) s.put(k, yy, 0x2500, bar);
                s.put(x + w - 1, yy, 0x2524, bar);
                continue;
            }
            bool on = i == mSel;
            uint8_t a = on ? sel : bar;
            s.fill(x + 1, yy, w - 2, 1, U' ', a);
            text7(s, x + 2, yy, it.label, a, on ? selHot : hot);
            if (strcmp(it.keys, "ABOUT") != 0) s.text(x + w - 2 - (int)strlen(it.keys), yy, it.keys, a);
        }
        // shadow
        if ((sch().text & 0xF0) != 0) s.shadow(x, y, w, h);
    }
    void openMenu7(int i) {
        mOpen = i;
        mSel = 0;
        const auto& it = ws7Menus()[i].items;
        while (mSel < (int)it.size() && !it[mSel].label) ++mSel;
    }
    void stepItem7(int d) {
        const auto& it = ws7Menus()[mOpen].items;
        int n = (int)it.size();
        for (int k = 0; k < n; ++k) {
            mSel = (mSel + d + n) % n;
            if (it[mSel].label) return;
        }
    }
    void menuKey7(const Key& k) {
        int n = (int)ws7Menus().size();
        switch (k.vk) {
            case VK_ESCAPE: mOpen = -1; return;
            case VK_LEFT: openMenu7((mOpen + n - 1) % n); return;
            case VK_RIGHT: openMenu7((mOpen + 1) % n); return;
            case VK_UP: stepItem7(-1); return;
            case VK_DOWN: stepItem7(1); return;
            case VK_RETURN: run7(ws7Menus()[mOpen].items[mSel].keys); return;
            default: break;
        }
        if (k.vk >= 'A' && k.vk <= 'Z') {
            if (k.alt) {
                for (int i = 0; i < n; ++i)
                    if (hot7(ws7Menus()[i].title) == (char)k.vk) { openMenu7(i); return; }
                return;
            }
            const auto& it = ws7Menus()[mOpen].items;
            for (int i = 0; i < (int)it.size(); ++i)
                if (it[i].label && hot7(it[i].label) == (char)k.vk) {
                    mSel = i;
                    run7(it[i].keys);
                    return;
                }
        }
    }
    bool mouse7(int x, int y, MouseEv ev) {
        if (noFile || pr.type != WPrompt::NONE) return false;
        if (mOpen >= 0) {
            const WS7Menu& M = ws7Menus()[mOpen];
            int lw = 0, kw = 0;
            for (const WS7Item& it : M.items)
                if (it.label) {
                    lw = std::max(lw, len7(it.label));
                    kw = std::max(kw, (int)strlen(it.keys));
                }
            int w = lw + kw + 6, bx = std::max(0, std::min(barX7(mOpen) - 1, W - w));
            int i = y - 2;
            if (x > bx && x < bx + w - 1 && i >= 0 && i < (int)M.items.size()) {
                if (M.items[i].label) {
                    mSel = i;
                    if (ev == ME_UP || ev == ME_DBL) run7(M.items[i].keys);
                }
                return true;
            }
            if (ev == ME_DOWN && y != 0) { mOpen = -1; return true; }
        }
        if (y == 0 && (ev == ME_DOWN || ev == ME_RDOWN)) {
            const auto& m = ws7Menus();
            for (int i = 0; i < (int)m.size(); ++i) {
                int bx = barX7(i);
                if (x >= bx - 1 && x <= bx + len7(m[i].title)) {
                    if (mOpen == i) mOpen = -1;
                    else openMenu7(i);
                    return true;
                }
            }
            mOpen = -1;
            return true;
        }
        return mOpen >= 0;
    }
    // run a menu item: its WordStar keystrokes, as if typed
    void run7(const char* keys) {
        mOpen = -1;
        if (strcmp(keys, "ABOUT") == 0) {
            info(U("WORDSTAR 7 - look, after WordStar International's WordStar 7.0 (1992).  RetroWrite"));
            return;
        }
        if (strcmp(keys, "^ENTER") == 0) {
            E().hardPage();
            return;
        }
        std::string t = keys;
        for (size_t i = 0; i < t.size(); ++i) {
            Key k;
            if (t[i] == '^' && i + 1 < t.size()) {
                k.vk = (unsigned char)t[++i];
                k.ctrl = true;
            } else {
                k.vk = t[i] == '?' ? 0xBF : (unsigned char)t[i];
            }
            onKey(k);
            if (k.vk == 0xBF) onChar(U'?');
            eatChar = false;
        }
    }
    bool isNondoc(const Editor& e) const {
        if (nondoc.count(e.doc.get())) return true;
        std::wstring ext = extOf(e.doc->path);
        static const wchar_t* code[] = {L".c", L".h", L".cpp", L".hpp", L".cc", L".asm", L".bat", L".cmd", L".pas", L".bas",
                                        L".py", L".js", L".java", L".cs", L".ini", L".mak", L".json", L".xml", L".log", nullptr};
        for (int i = 0; code[i]; ++i)
            if (ext == code[i]) return true;
        return false;
    }

    static std::u32string upper(const std::u32string& s) {
        std::u32string o = s;
        for (auto& c : o)
            if (c >= U'a' && c <= U'z') c -= 32;
        return o;
    }
    std::u32string wsName(const Editor& e) const {
        if (e.doc->path.empty()) return U("UNTITLED");
        std::wstring p = e.doc->path;
        std::u32string drive = (p.size() > 1 && p[1] == L':') ? fromW(p.substr(0, 2)) : U("");
        return upper(drive + fromW(fileNameOf(p)));
    }

    // ---------------------------------------------------------------- messages / prompts
    void info(const std::u32string& m) {
        msg = m;
        msgWait = false;
    }
    void error(const std::u32string& m) {
        msg = U("*** ") + upper(m) + U(" ***  Press ESCAPE key");
        msgWait = true;
    }
    void error(const std::wstring& m) { error(fromW(m)); }

    void ask(const std::u32string& label, const std::u32string& def, std::function<void(const std::u32string&)> done) {
        pr = WPrompt{};
        pr.type = WPrompt::TEXT;
        pr.label = label;
        pr.input = def;
        pr.icur = (int)def.size();
        pr.onText = std::move(done);
    }
    void askYN(const std::u32string& label, std::function<void(bool)> done) {
        pr = WPrompt{};
        pr.type = WPrompt::YESNO;
        pr.label = label;
        pr.onYes = std::move(done);
    }
    void askKey(const std::u32string& label, std::function<void(char32_t)> done) {
        pr = WPrompt{};
        pr.type = WPrompt::KEY;
        pr.label = label;
        pr.onKey = std::move(done);
    }
    void cancelPrompt() {
        pr = WPrompt{};
        info(U("*** INTERRUPTED ***"));
    }

    void promptKey(const Key& k) {
        bool ctrlU = k.ctrl && !k.alt && k.vk == 'U';
        if (k.vk == VK_ESCAPE && pr.onEsc) {
            auto f = pr.onEsc;
            pr = WPrompt{};
            eatChar = true;
            f();
            return;
        }
        if (ctrlU || k.vk == VK_ESCAPE) {
            cancelPrompt();
            eatChar = true;
            return;
        }
        if (pr.type == WPrompt::KEY) {
            // letters arrive through onChar; Ctrl+letter counts as the letter
            if (k.ctrl && !k.alt && k.vk >= 'A' && k.vk <= 'Z') {
                auto f = pr.onKey;
                pr = WPrompt{};
                eatChar = true;
                f((char32_t)k.vk);
            } else if (k.vk == VK_RETURN) {
                auto f = pr.onKey;
                pr = WPrompt{};
                eatChar = true;
                f(U'\r');
            }
            return;
        }
        if (pr.type == WPrompt::YESNO) return;
        std::u32string& in = pr.input;
        switch (k.vk) {
            case VK_RETURN: {
                auto f = pr.onText;
                std::u32string v = in;
                pr = WPrompt{};
                eatChar = true;
                f(v);
                return;
            }
            case VK_LEFT: if (pr.icur > 0) --pr.icur; pr.fresh = false; break;
            case VK_RIGHT: if (pr.icur < (int)in.size()) ++pr.icur; pr.fresh = false; break;
            case VK_HOME: pr.icur = 0; pr.fresh = false; break;
            case VK_END: pr.icur = (int)in.size(); pr.fresh = false; break;
            case VK_BACK:
                if (pr.fresh) { in.clear(); pr.icur = 0; }
                else if (pr.icur > 0) in.erase(--pr.icur, 1);
                pr.fresh = false;
                break;
            case VK_DELETE:
                if (pr.icur < (int)in.size()) in.erase(pr.icur, 1);
                pr.fresh = false;
                break;
            case VK_UP:
            case VK_DOWN:
                if (pr.onArrow) pr.onArrow(k.vk == VK_UP ? -1 : 1);
                break;
            default:
                if (k.ctrl && !k.alt && k.vk == 'R' && !in.size()) {
                    // ^R recalls the last answer (WordStar 4 style): the current file name
                    in = fromW(E().doc->path);
                    pr.icur = (int)in.size();
                } else if ((k.shift && k.vk == VK_INSERT) || (k.ctrl && k.vk == 'V')) {
                    std::u32string t = A.clipboardText();
                    size_t nl = t.find_first_of(U"\r\n");
                    if (nl != std::u32string::npos) t.resize(nl);
                    if (pr.fresh) { in.clear(); pr.icur = 0; pr.fresh = false; }
                    in.insert(pr.icur, t);
                    pr.icur += (int)t.size();
                }
                break;
        }
    }

    void promptChar(char32_t c) {
        if (c < 32) return;
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        switch (pr.type) {
            case WPrompt::YESNO:
                if (u == U'Y' || u == U'N') {
                    auto f = pr.onYes;
                    pr = WPrompt{};
                    f(u == U'Y');
                }
                return;
            case WPrompt::KEY: {
                auto f = pr.onKey;
                pr = WPrompt{};
                f(u);
                return;
            }
            case WPrompt::TEXT:
                if (pr.fresh) { pr.input.clear(); pr.icur = 0; pr.fresh = false; }
                pr.input.insert(pr.input.begin() + pr.icur, c);
                ++pr.icur;
                return;
            default: return;
        }
    }

    // ============================================================ drawing helpers
    // menu with ~hot~ markup and %X placeholders for toggles; "|" separates columns, which are
    // padded to line up
    std::string expand(const char* line) {
        std::string l = line;
        auto rep = [&](const char* key, bool on) {
            size_t p = l.find(key);
            if (p != std::string::npos) l.replace(p, 2, on ? "ON " : "OFF");
        };
        Editor& e = E();
        rep("%J", justifyOn);
        rep("%D", showCodes);
        rep("%P", showPages);
        rep("%W", !nowrap.count(e.doc.get()) && !isNondoc(e));
        rep("%T", showRuler);
        rep("%F", showDir);
        rep("%N", colMode);
        return l;
    }
    static std::vector<std::string> splitBar(const std::string& l) {
        std::vector<std::string> out;
        size_t s = 0;
        while (true) {
            size_t b = l.find('|', s);
            std::string cell = l.substr(s, b == std::string::npos ? std::string::npos : b - s);
            if (b != std::string::npos)
                while (!cell.empty() && cell.back() == ' ') cell.pop_back();
            if (!out.empty())
                while (!cell.empty() && cell[0] == ' ') cell.erase(0, 1);
            out.push_back(cell);
            if (b == std::string::npos) break;
            s = b + 1;
        }
        return out;
    }

    int drawMenu(Screen& s, int y, const char** m) {
        const WSScheme& C = sch();
        std::vector<std::string> lines;
        for (int i = 0; m[i]; ++i) lines.push_back(expand(m[i]));
        std::vector<int> width;
        for (auto& l : lines) {
            auto cells = splitBar(l);
            if (cells.size() < 2) continue;
            for (size_t c = 0; c + 1 < cells.size(); ++c) {
                if (width.size() <= c) width.resize(c + 1, 0);
                width[c] = std::max(width[c], Screen::hotLen(cells[c].c_str()));
            }
        }
        for (size_t i = 0; i < lines.size(); ++i) {
            auto cells = splitBar(lines[i]);
            int x = 0;
            for (size_t c = 0; c < cells.size(); ++c) {
                s.hot(x, y + (int)i, cells[c].c_str(), C.text, C.hi);
                if (c + 1 < cells.size()) {
                    x += (c < width.size() ? width[c] : Screen::hotLen(cells[c].c_str())) + 1;
                    s.put(x, y + (int)i, U'|', C.text);
                    ++x;
                    if (W - x > 60) ++x;  // room to breathe on wide screens
                }
            }
        }
        return (int)lines.size();
    }

    // prompt (and message) lines under the status line; returns rows used
    int drawPrompt(Screen& s, int y) {
        const WSScheme& C = sch();
        if (pr.type == WPrompt::NONE) return 0;
        std::u32string label = pr.label;
        int row = y;
        size_t start = 0;
        int x = 0;
        while (true) {
            size_t nl = label.find(U'\n', start);
            std::u32string part = label.substr(start, nl == std::u32string::npos ? std::u32string::npos : nl - start);
            x = s.text(0, row, part, C.hi);
            if (nl == std::u32string::npos) break;
            start = nl + 1;
            ++row;
        }
        if (pr.type == WPrompt::TEXT) {
            int x0 = x + 1;
            s.text(x0, row, pr.input, C.text, W - x0 - 1);
            s.curX = x0 + pr.icur;
            s.curY = row;
            s.curOn = true;
            s.curBlock = false;
            if (pr.onArrow) s.text(0, row + 1, "(Up/Down: recently used files)", C.dim);
        } else {
            s.curX = x + 1;
            s.curY = row;
            s.curOn = true;
            s.curBlock = false;
        }
        return row - y + 1 + (pr.onArrow ? 1 : 0);
    }

    void drawFKeys(Screen& s) {
        const WSScheme& C = sch();
        static const char* lab3[] = {"HELP", "UNDO", "UNDLIN", "BOLD", "DELLIN", "DELWRD", "REFORM", "CENTER", "BEGBLK", "ENDBLK"};
        static const char* lab7[] = {"Help", "Undo", "Undrln", "Bold", "DelLin", "DelWrd", "Align", "Ruler", "Save", "Done"};
        const char** lab = v7 ? lab7 : lab3;
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', C.text);
        int x = 0, slot = std::max(8, W / 10);
        for (int i = 0; i < 10; ++i) {
            std::u32string n = itou(i + 1);
            s.text(x, y, n, C.text);
            s.text(x + (int)n.size(), y, lab[i], C.inv, slot - (int)n.size() - (i < 9 ? 1 : 0));
            x += slot;
        }
    }

    void drawStatus(Screen& s) {
        const WSScheme& C = sch();
        Editor& e = E();
        std::u32string st;
        st += prefixLabel();
        st += wsName(e);
        while (st.size() < 20) st += U' ';
        st += U(" ");
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        int col = displayCol(e, e.cur) + 1;
        std::u32string cs = itou(col);
        if (cs.size() < 2) cs = U("0") + cs;
        if (noteEd) {
            st = prefixLabel() + U("FOOTNOTE ") +
                 itou(noteNum) + U("  LINE ") + itou(e.lay.lineOf(e.cur) + 1) + U(" COL ") + cs +
                 U("   Press ^KD when done");
        } else if (isNondoc(e)) {
            st += U("FC=") + itou(fileChar(e)) + U(" FL=") + itou(e.cur.p + 1) + U(" COL ") + cs;
        } else {
            st += U("PAGE ") + itou(v.page) + U(" LINE ") + itou(v.lineInPage) + U(" COL ") + cs;
        }
        while (st.size() < 50) st += U' ';
        if (st.back() != U' ') st += U' ';
        if (marRel) st += U("MAR-REL ");
        if (colMode) st += U("COLUMN ");
        if (e.tracking()) st += U("REV-MARK ");
        if (!e.overwrite) st += U("INSERT ON");
        if (e.doc->dirty && !noteEd) st += U("  *");
        int sy = 0;
        if (v7 && !noteEd) {
            // WordStar 7: "C:\LETTER.WS  P1 L1 C1 1.00"  Insert Align" on the line under the menu bar
            sy = 1;
            char ins[16];
            snprintf(ins, sizeof ins, "%.2f\"", (displayCol(e, e.cur)) / 10.0 + 1.0);
            st = prefixLabel() + (e.doc->path.empty() ? U("UNTITLED") : upper(fromW(e.doc->path)));
            st += U("  P") + itou(v.page) + U(" L") + itou(v.lineInPage) + U(" C") + itou(col) + U(" ") + U(ins);
            while (st.size() < 52) st += U' ';
            st += e.overwrite ? U("       ") : U("Insert ");
            st += U("Align");
            if (colMode) st += U(" Column");
            if (e.doc->dirty) st += U(" *");
        } else if (v7) sy = 1;
        s.fill(0, sy, W, 1, U' ', v7 ? C.inv : C.text);
        s.text(0, sy, st, v7 ? C.inv : C.text, W);
        std::u32string enc = (e.doc->fmt == FMT_TXT || e.doc->follow) ? A.encLabel(e) : U("");
        if (!enc.empty() && (int)(st.size() + enc.size() + 2) < W) s.text(W - (int)enc.size() - 1, sy, enc, v7 ? C.inv : C.dim);
    }

    std::u32string prefixLabel() const {
        if (prefix == kEsc) return U("ESC ");
        return prefix ? (U("^") + std::u32string(1, (char32_t)prefix) + U("  ")) : U("    ");
    }

    long long fileChar(Editor& e) {
        const Document& d = *e.doc;
        if (fcDoc != &d || fcVersion != d.version || fcPrefix.size() != d.paras.size() + 1) {
            fcDoc = &d;
            fcVersion = d.version;
            fcPrefix.assign(d.paras.size() + 1, 0);
            int nl = d.eol == EOL_CRLF ? 2 : 1;
            for (size_t i = 0; i < d.paras.size(); ++i) fcPrefix[i + 1] = fcPrefix[i] + (long long)d.paras[i].t.size() + nl;
        }
        return fcPrefix[std::min((size_t)e.cur.p, fcPrefix.size() - 1)] + e.cur.o;
    }

    void setLayout(Editor& e) {
        bool nd = isNondoc(e);
        e.enterEndsFormat = false;
        e.autoIndent = false;
        bool wrap = (!nd && !nowrap.count(e.doc.get())) || e.forceWrap;
        e.lp.wrap = wrap;
        e.lp.width = wrap ? e.doc->set.width() : 100000;
        e.lp.tab = nd ? 8 : e.doc->set.tab;
        e.lp.linesPerPage = nd ? 0 : e.doc->set.linesPerPage;
        e.lp.showPageLines = !nd && showPages;
    }

    uint8_t attrFor(uint8_t a) const {
        const WSScheme& C = sch();
        return (a & (A_BOLD | A_ITALIC)) ? C.hi : C.text;
    }

    // the screen cells of one display line, with ^B/^S/^Y markers where attributes change.
    // Built on Layout::rowCells, so tab stops, table cells, newspaper columns, borders and
    // footnote numbers come out right; markers are only put into plain (one-piece) lines so
    // that table borders and columns stay lined up.
    void lineCells(Editor& e, int li, std::vector<CellInfo>& out) {
        out.clear();
        const WSScheme& C = sch();
        if (li < 0 || li >= (int)e.lay.lines.size()) return;
        const VLine& v = e.lay.lines[li];
        std::vector<RowCell> rc;
        e.lay.rowCells(*e.doc, li, rc);
        bool codes = showCodes && !isNondoc(e) && v.kind == LK_TEXT && v.extra < 0;
        const Para& P = e.doc->paras[std::clamp(v.p, 0, (int)e.doc->paras.size() - 1)];
        auto markers = [&](uint8_t from, uint8_t to, int p, int off, int lcol) {
            static const struct { uint8_t bit; char32_t c; } m[] = {{A_BOLD, U'B'}, {A_UNDER, U'S'}, {A_ITALIC, U'Y'}};
            for (auto& x : m)
                if ((from ^ to) & x.bit) {
                    out.push_back(CellInfo{U'^', C.dim, 0, p, off, true, lcol, RC_TEXT});
                    out.push_back(CellInfo{x.c, C.dim, 0, p, off, true, lcol, RC_TEXT});
                }
        };
        for (int c = 0; c < (int)rc.size(); ++c) {
            const RowCell& r = rc[c];
            if (r.kind == RC_EMPTY || r.kind == RC_BORDER) {
                out.push_back(CellInfo{r.kind == RC_BORDER ? r.ch : U' ', C.text, 0, -1, 0, false, c, r.kind});
                continue;
            }
            bool first = c == 0 || rc[c - 1].p != r.p || rc[c - 1].o != r.o;
            if (codes && first && r.p == v.p && r.o < (int)P.t.size()) {
                uint8_t prev = r.o > 0 ? (uint8_t)P.t[r.o - 1].a : 0;
                if (prev != (uint8_t)P.t[r.o].a) markers(prev, (uint8_t)P.t[r.o].a, r.p, r.o, c);
            }
            uint8_t at = r.kind == RC_NOTE ? C.hi : attrFor(r.a);
            if (e.lockFrom >= 0 && r.p >= e.lockFrom) at = quoteDim(at);  // a reply's quoted thread
            uint8_t fx = (r.a & A_UNDER) && r.kind == RC_TEXT && r.ch != U' ' ? FX_UNDER : 0;
            char32_t ch = r.ch;
            if (r.kind == RC_COMMENT) {  // a comment anchor: an inverse sign (^OK C edits it)
                at = commentAttr(C.text, C.inv);
                ch = COMMENT_GLYPH;
            } else if (r.a & (A_INS | A_DEL)) {  // revision marks: bright + underlined, dim + struck out
                bool mono = A.set.wsColors != 3;
                at = revisionAttr(r.a, at, mono ? C.hi : 0, mono ? C.dim : 0);
                fx |= revisionFx(r.a);
            }
            out.push_back(CellInfo{ch, at, fx, r.p, r.o, false, c, r.kind});
        }
        if (codes && v.lastOfPara && v.e > 0 && v.e == (int)P.t.size() && P.t[v.e - 1].a)
            markers((uint8_t)P.t[v.e - 1].a, 0, v.p, v.e, (int)rc.size());
    }

    static int markerCount(const std::vector<CellInfo>& cells) {
        int n = 0;
        for (const CellInfo& c : cells) n += c.marker;
        return n;
    }

    // screen column (before horizontal scrolling) of a document position
    int displayCol(Editor& e, Pos p) {
        e.ensureLayout();
        int li = e.lay.lineOf(p);
        if (e.lay.lines[li].kind != LK_TEXT) return 0;
        int lc = e.lay.colOf(*e.doc, p);
        std::vector<CellInfo> cells;
        lineCells(e, li, cells);
        int markers = 0;
        for (int i = 0; i < (int)cells.size(); ++i) {
            if (cells[i].marker) { ++markers; continue; }
            if (cells[i].lcol >= lc) return i;
        }
        return lc + markers;
    }

    // line-number gutter (non-document files, when the RetroWrite setting asks for it)
    int gutterW(Editor& e) const {
        if (!A.set.lineNumbers || !isNondoc(e)) return 0;
        int n = (int)e.doc->paras.size(), w = 1;
        while (n >= 10) { n /= 10; ++w; }
        return std::max(4, w) + 1;
    }

    Pos posAtScreen(Editor& e, int x, int y) {
        e.ensureLayout();
        int li = e.top + (y - textY);
        li = std::clamp(li, 0, (int)e.lay.lines.size() - 1);
        std::vector<CellInfo> cells;
        lineCells(e, li, cells);
        int cx = x - gutterW(e) + e.leftCol;
        int lc = cx < 0 ? 0 : cx < (int)cells.size() ? cells[cx].lcol : cx - markerCount(cells);
        return e.lay.posAt(*e.doc, li, lc);
    }

    // column block (^KN column mode): rectangle of paragraphs x layout columns
    bool colBlockRect(Editor& e, int& p0, int& p1, int& c0, int& c1) {
        if (!colMode) return false;
        if (e.hasSel()) return e.colRect(p0, p1, c0, c1);
        if (!e.blockValid() || e.blockHidden) return false;
        e.ensureLayout();
        int ca = e.lay.colOf(*e.doc, e.bb), cb = e.lay.colOf(*e.doc, e.bk);
        p0 = e.bb.p;
        p1 = e.bk.p;
        c0 = std::min(ca, cb);
        c1 = std::max(ca, cb);
        if (c1 == c0) ++c1;
        return true;
    }

    // the tab stops in force for a paragraph: its own set, or the evenly spaced ones
    std::vector<TabStop> stopsOf(Editor& e, int p) {
        const std::vector<TabStop>* ts = e.doc->tabsOf(e.doc->paras[std::clamp(p, 0, (int)e.doc->paras.size() - 1)]);
        if (ts && !ts->empty()) return *ts;
        std::vector<TabStop> v;
        int tab = std::max(1, e.lp.tab), w = std::min(240, std::max(e.doc->set.width(), 80));
        for (int c = tab; c < w; c += tab) v.push_back(TabStop{(int16_t)c, TAB_LEFT});
        return v;
    }

    void drawRuler(Screen& s, int y) {
        const WSScheme& C = sch();
        Editor& e = E();
        int cp = std::clamp(e.cur.p, 0, (int)e.doc->paras.size() - 1);
        const Para& P = e.doc->paras[cp];
        bool nd = isNondoc(e);
        int gw = gutterW(e);
        int L = nd ? 0 : P.indL, R = nd ? W - 2 - gw : std::max(L + 1, e.lp.width - 1 - P.indR);
        int tab = std::max(1, e.lp.tab);
        const std::vector<TabStop>* ts = e.doc->tabsOf(P);
        bool own = ts && !ts->empty();
        int x0 = 0;  // a table cell or newspaper column: the ruler starts at its left edge
        LSeg seg;
        e.ensureLayout();
        if (!nd && e.lay.segOf(e.lay.lineOf(e.cur), e.cur, seg)) x0 = seg.x0;
        if (P.table) {
            const TableDef* t = e.doc->tableOf(P);
            if (t && P.col < t->widths.size()) R = std::max(L + 1, (int)t->widths[P.col] - 1 - P.indR);
        } else if (P.ncols >= 2) {
            R = std::max(L + 1, Layout::columnWidth(e.lp.width, P.ncols) - 1 - P.indR);
        }
        std::u32string r(gw, U' ');
        for (int x = 0; x < W - 1 - gw; ++x) {
            int col = x + e.leftCol - x0;
            char32_t c = U'-';
            if (col < L || col > R) c = U' ';
            if (own) {
                for (const TabStop& t : *ts)
                    if (t.pos == col && col <= R) c = t.kind == TAB_DECIMAL ? U'#' : U'!';
            } else if (col > L && col < R && col % tab == 0) c = U'!';
            if (col == L) c = U'L';
            else if (col == R) c = U'R';
            r += c;
        }
        s.text(0, y, r, C.text);
    }

    void drawEdit(Screen& s) {
        const WSScheme& C = sch();
        Editor& e = E();
        e.colSel = colMode;
        setLayout(e);
        e.ensureLayout();
        int y = v7 ? 2 : 1;
        // menu area: prompt, prefix menu or main menu
        int pRows = drawPrompt(s, y);
        if (pRows) y += pRows;
        else if (mode == M_SPELL) y += drawSpell(s, y);
        else if (mode == M_THES) y += drawThes(s, y);
        else if (prefix == kEsc && A.set.wsHelp >= 2) y += drawShorthand(s, y);
        else if (prefix && A.set.wsHelp >= 2) {
            const char** m = prefix == 'K' ? kBlockMenu : prefix == 'Q' ? kQuickMenu : prefix == 'O' ? kOnscreenMenu
                           : prefix == 'P' ? kPrintMenu : kHelpMenu;
            y += drawMenu(s, y, m);
        } else if (A.set.wsHelp >= 3 && !v7) {  // WordStar 7: the menu bar takes the main menu's place
            y += drawMenu(s, y, kMainMenu);
        }
        if (!msg.empty()) {
            s.fill(0, y, W, 1, U' ', C.text);
            s.text(0, y, fitMsg(msg, W), C.hi, W);
            ++y;
        } else if (pr.type == WPrompt::NONE && mode == M_EDIT && !prefix) {
            // the cursor is on a comment anchor: show its text (RetroWrite extra; ^OK C edits it)
            int id = e.commentAt();
            auto it = id ? e.doc->comments.find(id) : e.doc->comments.end();
            if (it != e.doc->comments.end()) {
                std::u32string t = U("COMMENT") + (it->second.author.empty() ? U("") : U(" (") + it->second.author + U(")")) +
                                   U(": ") + Document::fragText(it->second.text, U"  ");
                s.text(0, y, t, C.dim, W);
                ++y;
            }
        }
        if (showRuler) {
            drawRuler(s, y);
            ++y;
        }
        textY = y;
        textRows = std::max(1, H - 1 - y);
        int gw = gutterW(e);
        int tw = W - 1 - gw;
        if (!noScroll) e.scrollToCursor(textRows, std::max(10, tw - 6));
        noScroll = false;
        Pos a, b;
        bool blk = !colMode && e.getBlock(a, b);
        int cp0 = 0, cp1 = -1, cc0 = 0, cc1 = 0;
        bool cblk = colBlockRect(e, cp0, cp1, cc0, cc1);
        bool nd = isNondoc(e);
        int lang = (nd && A.set.syntax) ? synLangFor(e.doc->path) : SL_NONE;
        Pos brA{-1, -1}, brB{-1, -1};
        bool brk = nd && A.set.bracketMatch && matchBracket(*e.doc, e.cur, brA, brB);
        std::vector<uint8_t> cls;
        int clsPara = -1;
        std::vector<SpellErr> spErr;  // spell as you type (document files only)
        int spPara = -1;
        std::vector<CellInfo> cells;
        for (int r = 0; r < textRows; ++r) {
            int li = e.top + r;
            int sy = textY + r;
            if (li >= (int)e.lay.lines.size()) {
                s.put(W - 1, sy, U'.', C.dim);
                continue;
            }
            const VLine& v = e.lay.lines[li];
            if (v.kind == LK_SOFTPAGE || v.kind == LK_HARDPAGE) {
                s.fill(0, sy, W - 1, 1, U'-', C.dim);
                s.put(W - 1, sy, U'P', C.hi);
                continue;
            }
            if (gw && v.kind == LK_TEXT && v.s == 0) {
                std::u32string num = itou(v.p + 1);
                while ((int)num.size() < gw - 1) num = U" " + num;
                s.text(0, sy, num, C.dim, gw - 1);
            }
            lineCells(e, li, cells);
            for (int i = 0; i < (int)cells.size(); ++i) {
                int x = i - e.leftCol;
                if (x < 0 || x >= tw) continue;
                const CellInfo& c = cells[i];
                if (c.kind == RC_EMPTY && !c.marker) continue;
                uint8_t at = c.at;
                if (lang != SL_NONE && c.kind == RC_TEXT && !c.marker && c.p >= 0) {
                    if (clsPara != c.p) {
                        synLine(*e.doc, lang, c.p, cls);
                        clsPara = c.p;
                    }
                    if (c.off < (int)cls.size() && cls[c.off] != SY_TEXT) {
                        uint8_t sa = synAttr(cls[c.off], at, 2);
                        if (sa != at) at = cls[c.off] == SY_COMMENT ? C.dim : C.hi;
                    }
                }
                if (brk && c.p >= 0 && !c.marker && ((c.p == brA.p && c.off == brA.o) || (c.p == brB.p && c.off == brB.o)))
                    at = C.inv;
                bool in = false;
                if (c.p >= 0 && !c.marker && c.kind != RC_BORDER) {
                    if (blk) in = Pos{c.p, c.off} >= a && Pos{c.p, c.off} < b;
                    if (cblk) in = c.p >= cp0 && c.p <= cp1 && c.lcol >= cc0 && c.lcol < cc1;
                }
                uint8_t fx = c.fx;
                if (!nd && c.kind == RC_TEXT && !c.marker && c.p >= 0) {
                    if (spPara != c.p) {
                        spPara = c.p;
                        const std::vector<SpellErr>* se = A.spellLive(*e.doc, c.p);
                        if (se && !(e.doc->paras[c.p].t.size() && e.doc->paras[c.p].t[0].c == U'.')) spErr = *se;
                        else spErr.clear();
                    }
                    for (const SpellErr& er : spErr)
                        if (c.off >= er.start && c.off < er.start + er.len) {
                            fx |= FX_WAVY;
                            break;
                        }
                }
                s.put(gw + x, sy, c.ch, in ? C.block : at, in ? 0 : fx);
            }
            if (v.kind != LK_TEXT) {
                s.put(W - 1, sy, e.leftCol > 0 ? U'+' : U' ', C.hi);
                continue;
            }
            // flag column
            char32_t flag = U' ';
            const Para& P = e.doc->paras[v.p];
            bool dotLine = !nd && v.s == 0 && !P.t.empty() && P.t[0].c == U'.';
            if (dotLine) flag = knownDot(P) ? U':' : U'?';
            else if (v.lastOfPara && v.p + 1 < (int)e.doc->paras.size()) flag = U'<';
            if (e.leftCol > 0 && flag == U' ') flag = U'+';  // scrolled sideways
            s.put(W - 1, sy, flag, flag == U'<' ? C.text : C.hi);
        }
        // cursor
        if (pr.type == WPrompt::NONE && mode == M_EDIT && !msgWait) {
            int li = e.lay.lineOf(e.cur);
            s.curX = gw + displayCol(e, e.cur) - e.leftCol;
            s.curY = textY + li - e.top;
            s.curOn = s.curY >= textY && s.curY < textY + textRows && s.curX >= gw && s.curX < W - 1;
            s.curBlock = e.overwrite;
        }
        drawStatus(s);
        drawFKeys(s);
        if (v7) drawBar7(s);
    }

    static bool knownDot(const Para& P) {
        if (P.t.size() < 2) return false;
        if (P.t[1].c == U'.') return true;  // ".." comment
        if (P.t.size() < 3) return false;
        char32_t a = P.t[1].c | 0x20, b = P.t[2].c | 0x20;
        static const char* k[] = {"pa", "pl", "mt", "mb", "po", "he", "fo", "pn", "op", "pg", "cp", "lh", "hm",
                                  "fm", "ig", "uj", "bp", "cw", "sr", "ls", "lm", "rm", "rr", "tb", nullptr};
        for (int i = 0; k[i]; ++i)
            if ((char32_t)k[i][0] == a && (char32_t)k[i][1] == b) return true;
        return false;
    }

    void drawNoFile(Screen& s) {
        const WSScheme& C = sch();
        s.text(0, 0, "editing no file", C.text);
        int y = 1;
        if (A.set.wsHelp >= 1) y += drawMenu(s, y, kNoFileMenu);
        y += drawPrompt(s, y);
        if (!msg.empty()) s.text(0, y++, fitMsg(msg, W), C.hi, W);
        s.fill(0, y, W, 1, 0x2500, C.dim);
        ++y;
        if (!showDir) return;
        std::u32string head = U("DIRECTORY of disk ") + upper(fromW(A.cwd()));
        s.text(0, y++, head, C.text, W);
        int colW = 16;
        int cols = std::max(1, W / colW);
        int x = 0;
        for (const DirEntry& d : dir) {
            if (y >= H) break;
            std::u32string n = upper(fromW(d.name));
            if ((int)n.size() >= colW) n = n.substr(0, colW - 2) + U("~");
            s.text(x * colW, y, n, d.dir ? C.dim : C.text);
            if (++x >= cols) {
                x = 0;
                ++y;
            }
        }
        if (pr.type == WPrompt::NONE) {
            s.curOn = false;
        }
    }

    void drawHelpPage(Screen& s) {
        const WSScheme& C = sch();
        const char* const* pg = kHelpPages[std::clamp(helpPage, 0, (int)(sizeof kHelpPages / sizeof kHelpPages[0]) - 1)];
        s.text(0, 0, pg[1], C.hi);
        for (int i = 2; pg[i] && i < 16; ++i) s.text(0, i, pg[i], C.text, W);
        s.text(0, H - 1, "Press any key to continue editing.", C.hi);
    }

    // ============================================================ no-file menu
    void loadDir() {
        dir = listDir(A.cwd(), L"*.*");
        dir.erase(std::remove_if(dir.begin(), dir.end(), [](const DirEntry& d) { return d.name == L"." || d.name == L".."; }),
                  dir.end());
        std::stable_sort(dir.begin(), dir.end(), [](const DirEntry& a, const DirEntry& b) {
            if (a.dir != b.dir) return !a.dir;
            return lowerW(a.name) < lowerW(b.name);
        });
    }

    void askFile(const char* label, std::function<void(const std::wstring&)> done, bool recent = false,
                 const std::u32string& def = U"") {
        ask(U(label), def, [this, done](const std::u32string& v) {
            if (v.empty()) return;
            done(A.fullPath(toW(v)));
        });
        if (recent) {
            auto idx = std::make_shared<int>(-1);
            pr.onArrow = [this, idx](int d) {
                int n = (int)A.set.recent.size();
                if (!n) return;
                *idx = std::clamp(*idx + (d < 0 ? 1 : -1), -1, n - 1);
                pr.input = *idx < 0 ? U("") : fromW(A.set.recent[*idx]);
                pr.icur = (int)pr.input.size();
                pr.fresh = false;
            };
        }
    }

    void openFile(const std::wstring& path, bool asNondoc) {
        std::wstring err;
        bool existed = fileExists(path);
        Editor* e = A.open(path, 0, err);
        if (!e) {
            error(err);
            return;
        }
        if (asNondoc) nondoc.insert(e->doc.get());
        else nondoc.erase(e->doc.get());
        noFile = false;
        mode = M_EDIT;
        prefix = 0;
        prevPos = e->cur;
        if (!existed) info(U("NEW FILE"));
        else if (!asNondoc && hasPageSetup(*e->doc) && !hasDotHeadings(*e->doc))
            info(U("FILE HAS ITS OWN HEADERS/PAGE NUMBERS (kept) - ^OU D SHOWS THEM AS DOT LINES"));
    }

    void noFileKey(const Key& k) {
        char32_t u = 0;
        if (k.vk >= 'A' && k.vk <= 'Z') u = (char32_t)k.vk;
        eatChar = true;
        switch (u) {
            case U'D':
            case U'N': {
                bool nd = u == U'N';
                askFile(nd ? "NAME OF NON-DOCUMENT FILE TO EDIT?" : "NAME OF FILE TO EDIT?",
                        [this, nd](const std::wstring& p) { openFile(p, nd); }, true);
                break;
            }
            case U'L':
                ask(U("THE LOGGED DISK DRIVE IS NOW ") + upper(fromW(A.cwd())) + U("\nNEW LOGGED DISK DRIVE (or folder)?"), U(""),
                    [this](const std::u32string& v) {
                        if (v.empty()) return;
                        std::wstring d = toW(v);
                        if (d.size() == 1) d += L":";
                        if (d.size() == 2 && d[1] == L':') d += L"\\";
                        d = A.fullPath(d);
                        if (!isDir(d)) { error(U("NO SUCH DRIVE OR FOLDER")); return; }
                        A.setCwd(d);
                        loadDir();
                    });
                break;
            case U'F': showDir = !showDir; loadDir(); break;
            case U'H': helpLevelPrompt(); break;
            case U'P':
                askFile("NAME OF FILE TO PRINT?", [this](const std::wstring& p) { printFile(p); });
                break;
            case U'O': copyPrompt(); break;
            case U'Y': deletePrompt(); break;
            case U'E': renamePrompt(); break;
            case U'R':
                ask(U("COMMAND?"), U(""), [this](const std::u32string& v) {
                    if (!v.empty()) A.runCommand(toW(v));
                });
                break;
            case U'X': exitCheck(); break;
            case U'M':
                askFile("NAME OF FILE TO MERGE-PRINT?", [this](const std::wstring& p) { mergePrint(p); }, true);
                break;
            case U'S':
                askFile("NAME OF FILE TO CHECK?", [this](const std::wstring& p) {
                    openFile(p, false);
                    if (!noFile) {
                        E().docHome(false);
                        spellStart();
                    }
                }, true);
                break;
            case U'U': recentPrompt(); break;
            case U'T': lookPrompt(); break;
            case U'C':
                A.set.wsColors = (A.set.wsColors + 1) % kNumWS;
                A.saveSettings();
                info(U("COLOURS: ") + U(kWS[A.set.wsColors].name));
                break;
            default: eatChar = false; break;
        }
    }

    void recentPrompt() {
        if (A.set.recent.empty()) { error(U("NO RECENT FILES")); return; }
        std::u32string l = U("RECENT FILES:\n");
        for (size_t i = 0; i < A.set.recent.size() && i < 9; ++i)
            l += itou((long long)i + 1) + U("  ") + upper(fromW(A.set.recent[i])) + U("\n");
        l += U("NUMBER OF FILE TO EDIT?");
        askKey(l, [this](char32_t c) {
            int i = (int)c - '1';
            if (i >= 0 && i < (int)A.set.recent.size()) openFile(A.set.recent[i], false);
        });
    }

    void lookPrompt() {
        askKey(U("LOOK:  W WordPerfect 4.2    T Turbo C IDE    M Microsoft Word 5    (ESCAPE: stay)?"), [this](char32_t c) {
            if (c == U'W') A.switchTheme(TH_WP);
            else if (c == U'T') A.switchTheme(TH_TC);
            else if (c == U'M') A.switchTheme(TH_WD);
        });
    }

    void helpLevelPrompt() {
        askKey(U("HELP LEVEL IS NOW ") + itou(A.set.wsHelp) +
                   U("\n  3 all menus on   2 main menu off   1 prefix menus off too   0 no menus\nENTER NEW HELP LEVEL (0, 1, 2, or 3)?"),
               [this](char32_t c) {
                   if (c >= U'0' && c <= U'3') {
                       A.set.wsHelp = (int)(c - U'0');
                       A.saveSettings();
                   }
               });
    }

    void copyPrompt() {
        askFile("NAME OF FILE TO COPY FROM?", [this](const std::wstring& from) {
            askFile("NAME OF FILE TO COPY TO?", [this, from](const std::wstring& to) {
                auto go = [this, from, to]() {
                    if (!copyFileW(from, to)) error(U("CAN'T COPY THE FILE"));
                    loadDir();
                };
                if (fileExists(to)) askYN(U("FILE ") + upper(fromW(to)) + U(" EXISTS -- OVERWRITE? (Y/N)"), [go](bool y) { if (y) go(); });
                else go();
            });
        });
    }
    void deletePrompt() {
        askFile("NAME OF FILE TO DELETE?", [this](const std::wstring& p) {
            if (!fileExists(p)) { error(U("FILE NOT FOUND")); return; }
            for (auto& e : A.eds)
                if (lowerW(e->doc->path) == lowerW(p)) { error(U("CAN'T DELETE A FILE THAT IS OPEN")); return; }
            if (!deleteFileW(p)) error(U("CAN'T DELETE THE FILE"));
            loadDir();
        });
    }
    void renamePrompt() {
        askFile("NAME OF FILE TO RENAME?", [this](const std::wstring& from) {
            if (!fileExists(from)) { error(U("FILE NOT FOUND")); return; }
            askFile("NEW NAME?", [this, from](const std::wstring& to) {
                if (fileExists(to)) { error(U("A FILE WITH THAT NAME EXISTS")); return; }
                if (!renameFileW(from, to)) { error(U("CAN'T RENAME THE FILE")); return; }
                for (auto& e : A.eds)
                    if (lowerW(e->doc->path) == lowerW(from)) e->doc->path = to;
                loadDir();
            });
        });
    }

    // ============================================================ files / printing
    // a copy of the document with dot commands applied, for printing and PDF
    std::unique_ptr<Editor> printCopy(Editor& e) {
        auto d = std::make_unique<Document>();
        d->set = e.doc->set;
        d->path = e.doc->path;
        d->tabSets = e.doc->tabSets;
        d->tables = e.doc->tables;
        d->notes = e.doc->notes;
        d->nextNote = e.doc->nextNote;
        d->styles = e.doc->styles;
        d->comments = e.doc->comments;
        d->nextComment = e.doc->nextComment;
        if (isNondoc(e)) {
            d->paras = e.doc->paras;
            return std::make_unique<Editor>(std::move(d));
        }
        int pl = 66, mt = 3, mb = 8;
        bool pageNext = false;
        std::vector<Para> out;
        for (const Para& P : e.doc->paras) {
            if (!P.t.empty() && P.t[0].c == U'.') {
                std::u32string t;
                for (const Ch& c : P.t) t += c.c;
                if (t.size() >= 3) {
                    std::u32string cmd = t.substr(1, 2);
                    for (auto& c : cmd) c |= 0x20;
                    long n = strtol(toUtf8(t.substr(3)).c_str(), nullptr, 10);
                    if (cmd == U"pa") pageNext = true;
                    else if (cmd == U"pl" && n > 10) pl = (int)n;
                    else if (cmd == U"mt" && n >= 0) mt = (int)n;
                    else if (cmd == U"mb" && n >= 0) mb = (int)n;
                    else if (cmd == U"po" && n >= 0 && n < 60) {
                        int w = d->set.width();
                        d->set.marginL = (int)n + 2;
                        d->set.marginR = d->set.marginL + w - 1;
                    }
                }
                continue;  // dot lines don't print
            }
            out.push_back(P);
            if (pageNext) {
                out.back().pageBefore = true;
                pageNext = false;
            }
        }
        if (out.empty()) out.resize(1);
        dotPageSetup(e.doc->paras, d->set);
        d->paras = std::move(out);
        d->set.linesPerPage = std::max(10, pl - mt - mb);
        return std::make_unique<Editor>(std::move(d));
    }

    void printFile(const std::wstring& path) {
        std::wstring err;
        Editor* src = nullptr;
        for (auto& e : A.eds)
            if (lowerW(e->doc->path) == lowerW(path)) src = e.get();
        std::unique_ptr<Editor> tmp;
        if (!src) {
            tmp = std::make_unique<Editor>(std::make_unique<Document>());
            if (!loadDocument(path, *tmp->doc, err)) { error(err); return; }
            src = tmp.get();
        }
        printQuestions(std::shared_ptr<Editor>(printCopy(*src)), path);
    }

    // WordStar's print questions (the first one): DISK FILE OUTPUT goes to a PDF file.
    // ESCAPE at the question skips it and prints, as ESCAPE did in WordStar.
    void printQuestions(std::shared_ptr<Editor> pc, const std::wstring& srcPath) {
        auto toPrinter = [this, pc, srcPath]() {
            std::wstring err;
            if (!A.print(*pc, 0, 0, true, err)) {
                if (!err.empty()) error(err);
            } else info(U("PRINTING ") + (srcPath.empty() ? U("UNTITLED") : upper(fromW(fileNameOf(srcPath)))));
        };
        askYN(U("DISK FILE OUTPUT (Y/N)?  (Y writes a PDF file;  ESCAPE prints at once)"), [this, pc, srcPath, toPrinter](bool y) {
            if (!y) { toPrinter(); return; }
            std::wstring base = srcPath.empty() ? L"PRINT" : srcPath.substr(0, srcPath.size() - extOf(srcPath).size());
            askFile("NAME OF OUTPUT FILE?", [this, pc](const std::wstring& p0) {
                std::wstring p = p0;
                if (extOf(p).empty()) p += L".pdf";
                std::wstring err;
                if (!A.pdf(*pc, p, err)) error(err.empty() ? std::wstring(L"CAN'T WRITE THE FILE") : err);
                else info(U("WROTE ") + upper(fromW(fileNameOf(p))));
            }, false, fromW(base + L".PDF"));
        });
        pr.onEsc = toPrinter;
    }

    bool saveCurrent(std::function<void()> then) {
        Editor& e = E();
        if (e.doc->path.empty()) {
            askFile("NAME OF FILE TO SAVE TO?", [this, then](const std::wstring& p) {
                std::wstring path = p;
                if (extOf(path).empty()) path += L".doc";
                std::wstring err;
                FileFmt f = extOf(path) == L".doc" ? FMT_TXT : FMT_NONE;
                if (!saveWithDots(E(), path, err, f)) { error(err); return; }
                if (then) then();
            });
            return false;
        }
        std::wstring err;
        FileFmt f = extOf(e.doc->path) == L".doc" && e.doc->fmt != FMT_DOCX ? FMT_TXT : FMT_NONE;
        if (!saveWithDots(e, e.doc->path, err, f)) {
            error(err);
            return false;
        }
        if (then) then();
        return true;
    }

    void doneEditing() {
        // ^KD / ^KQ: close this file, back to the No-File menu
        A.closeDoc(A.curEd);
        enterNoFile();
        prefix = 0;
        mode = M_EDIT;
        loadDir();
    }

    void exitCheck() {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        for (int i = 0; i < (int)A.eds.size(); ++i) {
            if (!A.eds[i]->doc->dirty) continue;
            A.selectDoc(i);
            noFile = false;
            Editor& e = E();
            askKey(U("FILE ") + wsName(e) + U(" HAS BEEN CHANGED.\nS  save it     A  abandon the changes     ESCAPE  go back to editing"),
                   [this](char32_t c) {
                       if (c == U'S') saveCurrent([this]() { exitCheck(); });
                       else if (c == U'A') {
                           E().doc->dirty = false;
                           exitCheck();
                       }
                   });
            return;
        }
        A.quit();
    }

    void writeBlock() {
        Editor& e = E();
        Pos a, b;
        if (!e.getBlock(a, b)) { error(U("NO MARKED BLOCK")); return; }
        Frag f = e.doc->extract(a, b);
        writeFrag(f);
    }
    void writeFrag(const Frag& f) {
        auto src = E().doc;
        askFile("NAME OF FILE TO WRITE MARKED TEXT ON?", [this, f, src](const std::wstring& p) {
            auto go = [this, f, p, src]() {
                Document d;
                d.paras = f;
                d.adopt(*src, d.paras);
                d.set = src->set;
                std::wstring err;
                FileFmt fmt = fmtFromExt(extOf(p));
                if ((fmt == FMT_DOCX || fmt == FMT_RTF) && !nondoc.count(src.get())) dotPageSetup(d.paras, d.set);
                if (!saveDocument(p, fmt, d, err)) error(err);
            };
            if (fileExists(p)) askYN(U("FILE ") + upper(fromW(p)) + U(" EXISTS -- OVERWRITE? (Y/N)"), [go](bool y) { if (y) go(); });
            else go();
        });
    }

    // ============================================================ editing keys
    int pageRows() const { return std::max(1, textRows - 2); }

    void scrollBy(int n) {
        Editor& e = E();
        e.ensureLayout();
        e.top = std::clamp(e.top + n, 0, std::max(0, (int)e.lay.lines.size() - 1));
        int li = e.lay.lineOf(e.cur);
        if (li < e.top) e.moveTo(e.lay.posAt(*e.doc, e.top, e.curCol()), false, true);
        else if (li >= e.top + textRows) e.moveTo(e.lay.posAt(*e.doc, e.top + textRows - 1, e.curCol()), false, true);
        noScroll = true;
    }

    void jump(Pos p) {
        Editor& e = E();
        prevPos = e.cur;
        e.moveTo(e.doc->clamp(p), false);
    }

    void editKey(const Key& k) {
        Editor& e = E();
        // second key of a ^K ^Q ^O ^P ^J command (with or without Ctrl)
        if (prefix) {
            int p = prefix;
            if (k.vk == VK_ESCAPE || k.vk == VK_SPACE || (k.ctrl && k.vk == 'U')) {
                prefix = 0;
                eatChar = true;
                return;
            }
            char32_t u = 0;
            if (k.vk >= 'A' && k.vk <= 'Z') u = (char32_t)k.vk;
            else if (k.vk >= '0' && k.vk <= '9') u = (char32_t)k.vk;
            else if (k.vk == VK_DELETE || k.vk == VK_BACK) u = 0x7F;
            else if (k.vk == VK_RETURN) u = U'\r';
            else if (k.vk == 0xBF) u = U'?';  // the / ? key (^K? word count, ESC ? shorthand list)
            else if (k.vk == 0xBB) u = U'=';
            if (!u) return;  // shift etc.
            prefix = 0;
            eatChar = true;
            prefixCmd(p, u);
            return;
        }
        bool sh = k.shift;
        if (k.vk == VK_ESCAPE && !k.ctrl && !k.alt) {  // ESC: shorthand (WordStar 4 style, RetroWrite extra)
            prefix = kEsc;
            eatChar = true;
            loadShorthand();
            return;
        }
        if (k.ctrl && !k.alt) {
            if (ctrlKey(k)) {
                eatChar = true;
                return;
            }
        }
        if (k.alt) return;
        switch (k.vk) {
            case VK_LEFT: if (k.ctrl) e.wordLeft(sh); else e.left(sh); return;
            case VK_RIGHT: if (k.ctrl) e.wordRight(sh); else e.right(sh); return;
            case VK_UP: e.up(sh); return;
            case VK_DOWN: e.down(sh); return;
            case VK_HOME: if (k.ctrl) jump(Pos{0, 0}); else e.lineHome(sh); return;
            case VK_END: if (k.ctrl) jump(e.doc->end()); else e.lineEnd(sh); return;
            case VK_PRIOR: e.pageUp(pageRows(), sh); return;
            case VK_NEXT: e.pageDown(pageRows(), sh); return;
            case VK_RETURN:
                if (k.ctrl) { e.hardPage(); return; }
                e.newline();
                if (justifyOn) { e.doc->paras[e.cur.p].align = AL_JUSTIFY; e.doc->touchParas(e.cur.p, e.cur.p); }
                return;
            case VK_TAB:
                if (e.inTable()) e.nextCell(sh ? -1 : 1);
                else e.typeChar(U'\t');
                eatChar = true;
                return;
            case VK_BACK: e.backspace(); return;
            case VK_DELETE:
                if (sh) { A.cut(e); return; }
                if (e.hasSel()) e.deleteSel();
                else e.del();
                return;
            case VK_INSERT:
                if (sh) A.paste(e);
                else if (k.ctrl) A.copy(e);
                else e.overwrite = !e.overwrite;
                return;
            default: break;
        }
        if (k.vk >= FK(1) && k.vk <= FK(10) && !k.ctrl && !k.shift) {
            switch (k.vk - FK(1) + 1) {
                case 1: prefix = 'J'; break;
                case 2: e.undo(); break;
                case 3: printCtl(A_UNDER); break;
                case 4: printCtl(A_BOLD); break;
                case 5: e.delLine(); break;
                case 6: e.delWordRight(); break;
                case 7: reform(); break;
                case 8:
                    if (v7) prefixCmd('O', U'T');
                    else e.setAlign(AL_CENTER);
                    break;
                case 9: prefixCmd('K', v7 ? U'S' : U'B'); break;
                case 10: prefixCmd('K', v7 ? U'D' : U'K'); break;
            }
        }
    }

    // Ctrl+letter on the main menu; true if used
    bool ctrlKey(const Key& k) {
        Editor& e = E();
        bool sh = k.shift;
        if (k.vk == VK_RETURN) {
            e.hardPage();
            return true;
        }
        if (k.vk < 'A' || k.vk > 'Z') return false;
        switch (k.vk) {
            case 'S': e.left(sh); break;
            case 'D': e.right(sh); break;
            case 'E': e.up(sh); break;
            case 'X': e.down(sh); break;
            case 'A': e.wordLeft(sh); break;
            case 'F': e.wordRight(sh); break;
            case 'H': e.left(false); break;
            case 'R': e.pageUp(pageRows(), sh); break;
            case 'C': e.pageDown(pageRows(), sh); break;
            case 'W': scrollBy(-1); break;
            case 'Z': scrollBy(1); break;
            case 'G': e.del(); break;
            case 'T': e.delWordRight(); break;
            case 'Y': e.delLine(); break;
            case 'V': e.overwrite = !e.overwrite; break;
            case 'I':
                if (e.inTable()) e.nextCell(1);
                else e.typeChar(U'\t');
                break;
            case 'M': e.newline(); break;
            case 'N': {
                Pos keep = e.cur;
                e.newline();
                e.moveTo(keep, false);
                break;
            }
            case 'B': reform(); break;
            case 'L': findAgain(); break;
            case 'U':
                if (sh) e.redo();
                else e.undo();
                break;
            case 'K': case 'Q': case 'O': case 'P': case 'J': prefix = k.vk; break;
            default: return false;
        }
        return true;
    }

    void reform() {
        Editor& e = E();
        if (e.cur.p + 1 < (int)e.doc->paras.size()) e.moveTo(Pos{e.cur.p + 1, 0}, false);
        else e.lineEnd(false);
    }

    void printCtl(uint8_t mask) {
        Editor& e = E();
        Pos a, b;
        if (e.getBlock(a, b)) {
            e.toggleAttr(mask);
            return;
        }
        e.typingAttr ^= mask;
        info(std::u32string(mask == A_BOLD ? U"^B BOLD" : mask == A_UNDER ? U"^S UNDERSCORE" : U"^Y RIBBON (ITALIC)") +
             ((e.typingAttr & mask) ? U(" ON - type the text, then the same command again") : U(" OFF")));
    }

    void marginPrompt(bool left) {
        Editor& e = E();
        int curCol = e.lay.colOf(*e.doc, e.cur) + 1;
        ask(U(left ? "LEFT" : "RIGHT") + U(" MARGIN COLUMN NUMBER (ESCAPE for cursor column ") + itou(curCol) + U(")?"),
            U(""), [this, left](const std::u32string& v) {
                long n = strtol(toUtf8(v).c_str(), nullptr, 10);
                if (n >= 1) setMargin(left, (int)n);
            });
        pr.onEsc = [this, left, curCol]() { setMargin(left, curCol); };
    }

    void setMargin(bool left, int col) {
        Editor& e = E();
        if (left) {
            Pos a = e.cur, b = e.cur;
            e.getBlock(a, b);
            if (col - 1 >= e.doc->set.width() - 10) { error(U("LEFT MARGIN MUST BE LEFT OF THE RIGHT MARGIN")); return; }
            e.beginEdit(0, a.p, b.p);
            for (int p = a.p; p <= b.p; ++p) e.doc->paras[p].indL = (int16_t)std::max(0, col - 1);
            e.doc->touchParas(a.p, b.p);
        } else {
            if (col < 10 || col > 240) { error(U("RIGHT MARGIN MUST BE BETWEEN 10 AND 240")); return; }
            e.beginEdit(0);
            e.doc->set.marginR = e.doc->set.marginL + col - 1;
            e.doc->touch();
        }
    }

    void prefixCmd(int p, char32_t u) {
        Editor& e = E();
        switch (p) {
            case 'K': blockCmd(u); break;
            case 'Q': quickCmd(u); break;
            case 'O': onscreenCmd(u); break;
            case 'P':
                switch (u) {
                    case U'B': case U'D': printCtl(A_BOLD); break;
                    case U'S': printCtl(A_UNDER); break;
                    case U'Y': printCtl(A_ITALIC); break;
                    case U'F': startNote(); break;
                    default: error(U("That print control is not available in RetroWrite")); break;
                }
                break;
            case 'J': helpCmd(u); break;
            case kEsc: shorthandCmd(u); break;
        }
        (void)e;
    }

    void blockCmd(char32_t u) {
        Editor& e = E();
        if (noteEd) {  // editing a footnote: ^KD finishes, ^KQ abandons, file commands wait
            if (u == U'D' || u == U'X' || u == U'S') {
                finishNote(true);
                return;
            }
            if (u == U'Q') {
                if (!noteEd->doc->dirty) finishNote(false);
                else askYN(U("ABANDON THE CHANGES TO FOOTNOTE ") + itou(noteNum) + U("? (Y/N)"), [this](bool y) {
                    if (y) finishNote(false);
                });
                return;
            }
            if (u == U'P' || u == U'J' || u == U'O' || u == U'E' || u == U'L' || u == U'F' || u == U'M') {
                error(U("FINISH THE FOOTNOTE FIRST (^KD)"));
                return;
            }
        }
        if (colMode && (u == U'C' || u == U'V' || u == U'Y' || u == U'W')) {
            colBlockCmd(u);
            return;
        }
        switch (u) {
            case U'B': e.bb = e.cur; e.bbSet = true; e.blockHidden = false; e.endSel(); break;
            case U'K': e.bk = e.cur; e.bkSet = true; e.blockHidden = false; e.endSel(); break;
            case U'H': e.blockHidden = !e.blockHidden; e.endSel(); break;
            case U'C': blockCopyMove(false); break;
            case U'V': blockCopyMove(true); break;
            case U'Y': {
                Pos a, b;
                if (!e.getBlock(a, b)) { error(U("NO MARKED BLOCK")); break; }
                if (e.hasSel()) e.deleteSel();
                else {
                    e.beginEdit(0, a.p, b.p);
                    e.doc->erase(a, b);
                    e.bbSet = e.bkSet = false;
                    e.moveTo(e.doc->clamp(e.cur), false);
                }
                break;
            }
            case U'W': writeBlock(); break;
            case U'R':
                askFile("NAME OF FILE TO READ?", [this](const std::wstring& path) {
                    std::wstring err;
                    if (!A.insertFile(E(), path, err)) error(err);
                });
                break;
            case U'S': saveCurrent(nullptr); break;
            case U'D': saveCurrent([this]() { doneEditing(); }); break;
            case U'X': saveCurrent([this]() { exitCheck(); }); break;
            case U'Q':
                if (!e.doc->dirty) doneEditing();
                else askYN(U("ABANDON EDITED VERSION OF FILE ") + wsName(e) + U("? (Y/N)"), [this](bool y) {
                    if (y) {
                        E().doc->dirty = false;
                        doneEditing();
                    }
                });
                break;
            case U'P':
                askFile("NAME OF FILE TO PRINT? (RETURN for this file)", [this](const std::wstring& p) { printFile(p); });
                pr.onText = [this](const std::u32string& v) {
                    if (v.empty()) {
                        if (noteEd) { error(U("FINISH THE FOOTNOTE FIRST (^KD)")); return; }
                        printQuestions(std::shared_ptr<Editor>(printCopy(A.ed())), A.ed().doc->path);
                    } else printFile(A.fullPath(toW(v)));
                };
                break;
            case U'J': deletePrompt(); break;
            case U'M': mergePrint(L""); break;
            case U'?': wordCount(); break;
            case U'O': copyPrompt(); break;
            case U'E': renamePrompt(); break;
            case U'L':
                ask(U("NEW LOGGED DISK DRIVE (or folder)?"), U(""), [this](const std::u32string& v) {
                    std::wstring d = A.fullPath(toW(v));
                    if (v.empty()) return;
                    if (!isDir(d)) error(U("NO SUCH DRIVE OR FOLDER"));
                    else A.setCwd(d);
                });
                break;
            case U'F': showDir = !showDir; info(showDir ? U("DIRECTORY DISPLAY ON") : U("DIRECTORY DISPLAY OFF")); break;
            case U'N':
                colMode = !colMode;
                e.colSel = colMode;
                info(colMode ? U("COLUMN MODE NOW ON") : U("COLUMN MODE NOW OFF"));
                break;
            default:
                if (u >= U'0' && u <= U'9') {
                    int i = (int)(u - U'0');
                    if (e.markSet[i] && e.marks[i] == e.cur) e.markSet[i] = false;
                    else {
                        e.marks[i] = e.cur;
                        e.markSet[i] = true;
                    }
                }
                break;
        }
    }

    // ^KC ^KV ^KY ^KW in column mode: the rectangle between ^KB and ^KK (or the selection)
    void colBlockCmd(char32_t u) {
        Editor& e = E();
        int p0, p1, c0, c1;
        if (!colBlockRect(e, p0, p1, c0, c1)) { error(U("NO MARKED BLOCK")); return; }
        bool hadSel = e.hasSel();
        Pos keep = hadSel ? std::min(e.anchor, e.cur) : e.cur;
        e.ensureLayout();
        int keepCol = e.lay.colOf(*e.doc, keep);
        if ((u == U'C' || u == U'V') && !hadSel && keep.p >= p0 && keep.p <= p1 && keepCol >= c0 && keepCol < c1) {
            error(U("CURSOR IS INSIDE THE BLOCK"));
            return;
        }
        // let the editor see the block as a column selection
        e.colSel = true;
        if (!hadSel) {
            e.anchor = e.bb;
            e.cur = e.bk;
            e.selOn = true;
        }
        std::u32string t = e.colText();
        if (u == U'W') {
            e.cur = keep;
            e.selOn = false;
            writeFrag(Document::fragFromText(t));
            return;
        }
        e.doc->track(&keep);
        if (u == U'Y' || u == U'V') e.colDelete();
        e.selOn = false;
        e.doc->untrack(&keep);
        e.moveTo(e.doc->clamp(keep), false);
        if (u == U'Y') {
            e.bbSet = e.bkSet = false;
            return;
        }
        // the rectangle goes in at the cursor column, one line per paragraph
        e.ensureLayout();
        int p = e.cur.p, col = e.lay.colOf(*e.doc, e.cur);
        int lines = 1 + (int)std::count(t.begin(), t.end(), U'\n');
        e.colPaste(t);
        e.ensureLayout();
        int pl = std::min(p + lines - 1, (int)e.doc->paras.size() - 1);
        e.bb = Pos{p, e.offsetForCol(p, col)};
        e.bk = Pos{pl, e.offsetForCol(pl, col + (c1 - c0))};
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
        e.moveTo(e.bb, false);
    }

    // ============================================================ page headings (dot commands)
    static std::u32string paraText(const Para& P) {
        std::u32string t;
        for (const Ch& c : P.t) t += c.c;
        return t;
    }
    static std::u32string dotCmd(const Para& P) {
        if (P.t.size() < 3 || P.t[0].c != U'.') return U"";
        std::u32string c{(char32_t)(P.t[1].c | 0x20), (char32_t)(P.t[2].c | 0x20)};
        return c;
    }
    // the text of a .he / .fo line as a header paragraph: # is the page number
    static Para headLine(const Para& P) {
        Para h;
        size_t i = 3;
        if (i < P.t.size() && P.t[i].c == U' ') ++i;
        for (; i < P.t.size(); ++i) {
            Ch c = P.t[i];
            if (c.c == U'#') c.c = FIELD_PAGE;
            h.t.push_back(c);
        }
        return h;
    }
    // .he .fo .pn .op .pc -> header, footer and page numbers (a document file being printed or
    // saved as DOCX/RTF).  WordStar printed the page number at the bottom centre unless .op or a
    // footing said otherwise; a file whose own settings already have headers / page numbers keeps
    // them.  Returns true if the text has any of these dot commands.
    static bool dotPageSetup(const std::vector<Para>& paras, DocSettings& set) {
        bool pristine = set.header.empty() && set.footer.empty() && set.pageNumPos == 0;
        bool any = false, op = false, fo = false;
        int pc = -1;
        for (const Para& P : paras) {
            std::u32string cmd = dotCmd(P);
            if (cmd.empty()) continue;
            long n = strtol(toUtf8(paraText(P).substr(3)).c_str(), nullptr, 10);
            if (cmd == U"he" || cmd == U"fo") {
                Para h = headLine(P);
                std::vector<Para>& v = cmd == U"he" ? set.header : set.footer;
                v.clear();
                if (!h.t.empty()) v.push_back(h);
                if (cmd == U"fo") fo = true;
                any = true;
            } else if (cmd == U"pn") {
                if (n >= 1) set.pageNumStart = (int)n;
                any = true;
            } else if (cmd == U"op") {
                op = any = true;
            } else if (cmd == U"pc") {
                if (n >= 1) pc = (int)n;
                any = true;
            }
        }
        if (op) set.pageNumPos = 0;
        else if (fo) set.pageNumPos = 0;  // the footing replaces the page number (# puts it in)
        else if (pristine || pc > 0) {
            int w = std::max(10, set.width());
            set.pageNumPos = pc <= 0 ? 6 : pc < w / 3 ? 5 : pc > w * 2 / 3 ? 7 : 6;
        }
        return any;
    }
    // save; a document file going to DOCX/RTF gets its dot-command headings as real headers
    // and footers (the dot lines stay in the text, as in WordStar)
    bool saveWithDots(Editor& e, const std::wstring& path, std::wstring& err, FileFmt f) {
        FileFmt real = f == FMT_NONE ? fmtFromExt(extOf(A.fullPath(path))) : f;
        if ((real == FMT_DOCX || real == FMT_RTF) && !isNondoc(e)) {
            DocSettings keep = e.doc->set;
            if (dotPageSetup(e.doc->paras, e.doc->set)) {
                bool ok = A.save(e, path, err, f);
                e.doc->set = keep;
                return ok;
            }
            e.doc->set = keep;
        }
        return A.save(e, path, err, f);
    }
    static bool hasDotHeadings(const Document& d) {
        for (const Para& P : d.paras) {
            std::u32string c = dotCmd(P);
            if (c == U"he" || c == U"fo" || c == U"pn" || c == U"op") return true;
        }
        return false;
    }
    static bool hasPageSetup(const Document& d) {
        return !d.set.header.empty() || !d.set.footer.empty() || d.set.pageNumPos != 0 || d.set.pageNumStart != 1;
    }
    // ^OU: page setup.  D writes the document's own headers / footers / page numbers as dot
    // lines at the top of the file; S opens the RetroWrite page setup screen
    void pageSetupPrompt() {
        Editor& e = A.ed();
        if (noteEd) { error(U("FINISH THE FOOTNOTE FIRST (^KD)")); return; }
        if (isNondoc(e)) { error(U("PAGE HEADINGS ARE FOR DOCUMENT FILES")); return; }
        askKey(U("PAGE SETUP (RetroWrite extra):  D  put the file's headers/footers/page numbers in as dot lines\n"
                 "S  page setup screen (Ctrl-Shift-H)      Dot commands: .he .fo .pn .op (^JD explains)   ?"),
               [this](char32_t c) {
                   if (c == U'S') A.openPageSetup(A.ed());
                   else if (c == U'D') dotsFromSettings();
               });
    }
    void dotsFromSettings() {
        Editor& e = A.ed();
        const DocSettings& st = e.doc->set;
        if (!hasPageSetup(*e.doc)) { error(U("THIS FILE HAS NO HEADERS, FOOTERS OR PAGE NUMBERS")); return; }
        auto lineOf = [](const char* cmd, const std::vector<Para>& v) {
            Para P;
            for (const char* q = cmd; *q; ++q) P.t.push_back(Ch((char32_t)*q, 0));
            for (size_t i = 0; i < v.size(); ++i) {
                if (i) { P.t.push_back(Ch(U' ', 0)); P.t.push_back(Ch(U' ', 0)); }
                for (const Ch& c : v[i].t) {
                    if (isCommentRef(c.c) || isNoteRef(c.c)) continue;
                    P.t.push_back(Ch(isField(c.c) ? U'#' : (char32_t)c.c, (uint8_t)(c.a & A_FORMAT)));
                }
            }
            return P;
        };
        auto mk = [](const std::string& t) {
            Para P;
            for (char c : t) P.t.push_back(Ch((char32_t)c, 0));
            return P;
        };
        Frag f;
        std::vector<Para> head = st.header, foot = st.footer;
        int pos = st.pageNumPos;
        if (pos >= 1 && pos <= 4) {  // WordStar numbered pages at the top only through # in the heading
            if (head.empty()) head.resize(1);
            Para& h = head.back();
            if (!h.t.empty()) h.t.push_back(Ch(U' ', 0));
            h.t.push_back(Ch(FIELD_PAGE, 0));
        }
        if (!head.empty()) f.push_back(lineOf(".he ", head));
        if (!foot.empty()) f.push_back(lineOf(".fo ", foot));
        if (st.pageNumStart != 1) f.push_back(mk(".pn " + std::to_string(st.pageNumStart)));
        if (pos == 0 || pos <= 4) {
            bool numInFoot = false;
            for (const Para& P : foot)
                for (const Ch& c : P.t) numInFoot |= c.c == FIELD_PAGE;
            if (foot.empty() || !numInFoot) f.push_back(mk(".op"));
        } else if (pos == 5) f.push_back(mk(".pc 1"));
        else if (pos == 7) f.push_back(mk(".pc " + std::to_string(std::max(10, st.width()))));
        int n = (int)f.size();
        f.push_back(Para{});
        e.beginEdit(0, 0, 0);
        e.doc->insert(Pos{0, 0}, f, false);
        e.moveTo(Pos{0, 0}, false);
        info(itou(n) + U(" DOT COMMAND LINE(S) PUT IN AT THE TOP OF THE FILE"));
    }

    // ============================================================ MailMerge
    // merge-print a file (empty = the one being edited): .df names the data file, .rv the field
    // names, &name& the fields (merge.h has the rest)
    void mergePrint(const std::wstring& path) {
        std::shared_ptr<Document> main;
        if (path.empty()) {
            if (noteEd) { error(U("FINISH THE FOOTNOTE FIRST (^KD)")); return; }
            main = A.ed().doc;
        } else {
            for (auto& e : A.eds)
                if (lowerW(e->doc->path) == lowerW(path)) main = e->doc;
            if (!main) {
                main = std::make_shared<Document>();
                std::wstring err;
                if (!loadDocument(path, *main, err)) { error(err.empty() ? std::wstring(L"FILE NOT FOUND") : err); return; }
                main->path = path;
            }
        }
        std::wstring df = mergeDataFileOf(*main);
        if (df.empty()) {
            askFile("NAME OF DATA FILE? (the file has no .DF line)", [this, main](const std::wstring& p) { mergeWith(main, p); });
            return;
        }
        mergeWith(main, df);
    }
    void mergeWith(std::shared_ptr<Document> main, const std::wstring& df) {
        auto md = std::make_shared<MergeData>();
        std::wstring err;
        if (!loadMergeDataFor(*main, df, *md, err)) {
            error(U("DATA FILE ") + upper(fromW(fileNameOf(df))) + U(": ") + fromW(err));
            return;
        }
        askKey(U("MAILMERGE ") + upper(fromW(fileNameOf(main->path))) + U(" WITH ") + upper(fromW(fileNameOf(df))) + U(" (") +
                   itou((long long)md->rows.size()) + U(" RECORDS)\n"
                   "P  print it    D  disk file output (PDF)    E  edit the result as a new file   ?"),
               [this, main, md](char32_t c) {
                   if (c != U'P' && c != U'D' && c != U'E') return;
                   auto out = std::make_shared<Document>();
                   MergeResult res;
                   std::wstring err;
                   if (!mergeDocuments(*main, *md, *out, err, MergeOpts{}, &res)) { error(err); return; }
                   std::u32string done = itou(res.copies) + U(" COPIES FROM ") + itou(res.records) + U(" RECORDS");
                   if (!res.unknown.empty()) done += U("  UNKNOWN FIELD: ") + res.unknown[0];
                   if (c == U'E') {
                       Editor* ne = A.newDoc();
                       ne->doc->takeContent(std::move(*out));
                       ne->doc->path.clear();
                       ne->doc->fmt = FMT_NONE;
                       ne->doc->dirty = true;
                       ne->cur = ne->anchor = Pos{0, 0};
                       ne->top = 0;
                       noFile = false;
                       mode = M_EDIT;
                       info(U("MAILMERGE: ") + done + U(" - ^KS SAVES THEM"));
                       return;
                   }
                   out->path = main->path;
                   Editor tmp(out);
                   auto pc = std::shared_ptr<Editor>(printCopy(tmp));
                   if (c == U'P') {
                       if (!A.print(*pc, 0, 0, true, err)) {
                           if (!err.empty()) error(err);
                       } else info(U("MAILMERGE PRINTED ") + done);
                       return;
                   }
                   std::wstring mp = main->path.empty() ? L"MERGE" : main->path.substr(0, main->path.size() - extOf(main->path).size());
                   askFile("NAME OF OUTPUT FILE?", [this, pc, done](const std::wstring& p0) {
                       std::wstring p = p0, err;
                       if (extOf(p).empty()) p += L".pdf";
                       if (!A.pdf(*pc, p, err)) error(err.empty() ? std::wstring(L"CAN'T WRITE THE FILE") : err);
                       else info(U("WROTE ") + upper(fromW(fileNameOf(p))) + U(": ") + done);
                   }, false, fromW(mp + L"-MRG.PDF"));
               });
    }

    // ============================================================ shorthand (ESC + key)
    void loadShorthand() {
        shorthand.clear();
        for (const std::u32string& n : A.glossaryNames()) {
            if (n.size() != 1) continue;
            Editor tmp(std::make_shared<Document>());
            std::u32string t;
            if (A.glossaryInsert(tmp, n)) t = Document::fragText(tmp.doc->paras, U" | ");
            shorthand.push_back({upper(n), t});
        }
    }
    int drawShorthand(Screen& s, int y) {
        const WSScheme& C = sch();
        s.text(0, y, "                 < < <   S H O R T H A N D   (ESC)   > > >", C.text);
        int rows = 0, half = std::max(20, (W - 2) / 2);
        for (size_t i = 0; i < shorthand.size() && rows < 10; ++i) {
            int col = (int)(i % 2), row = (int)(i / 2);
            if (row >= 5) break;
            s.text(col * half, y + 1 + row, shorthand[i].first, C.hi);
            s.text(col * half + 2, y + 1 + row, shorthand[i].second, C.text, half - 3);
            rows = row + 1;
        }
        if (shorthand.empty()) {
            s.text(0, y + 1, "No shorthand keys defined yet.", C.text);
            rows = 1;
        }
        s.hot(0, y + 1 + rows, "~A-Z 0-9~ type it   ~?~ list / define a key   ~ESC~ or ~Space~ cancels", C.text, C.hi);
        return rows + 2;
    }
    void shorthandCmd(char32_t u) {
        Editor& e = E();
        if ((u >= U'A' && u <= U'Z') || (u >= U'0' && u <= U'9')) {
            if (!A.glossaryInsert(e, std::u32string(1, u)))
                error(U("NO SHORTHAND FOR ESC ") + std::u32string(1, u) + U(" - ESC ? DEFINES ONE"));
            return;
        }
        if (u == U'?' || u == U'=') {
            loadShorthand();
            std::u32string l = U("SHORTHAND:");
            if (shorthand.empty()) l += U(" none defined");
            for (size_t i = 0; i < shorthand.size() && i < 12; ++i) {
                std::u32string t = shorthand[i].second;
                if (t.size() > 14) t = t.substr(0, 13) + U("~");
                l += U("  ") + shorthand[i].first + U("=") + t;
            }
            Pos a, b;
            bool blk = e.getBlock(a, b);
            l += blk ? U("\nKEY TO DEFINE AS THE MARKED BLOCK (A-Z, 0-9; ESCAPE leaves)?")
                     : U("\nKEY TO DEFINE (A-Z, 0-9; ESCAPE leaves)?");
            askKey(l, [this](char32_t k) {
                if (!((k >= U'A' && k <= U'Z') || (k >= U'0' && k <= U'9'))) return;
                Editor& e = E();
                Pos a, b;
                std::u32string name(1, k);
                if (e.getBlock(a, b)) {
                    A.glossaryDefine(name, e.doc->extract(a, b));
                    info(U("ESC ") + name + U(" NOW TYPES THE MARKED BLOCK"));
                    return;
                }
                ask(U("ESC ") + name + U(" TYPES WHAT? (RETURN alone deletes it)"), U(""), [this, name](const std::u32string& v) {
                    if (v.empty()) {
                        if (A.glossaryDelete(name)) info(U("ESC ") + name + U(" DELETED"));
                        return;
                    }
                    A.glossaryDefine(name, Document::fragFromText(v));
                    info(U("ESC ") + name + U(" DEFINED"));
                });
            });
        }
    }

    // ============================================================ RetroWrite extras: ^K? ^OK ^OB
    void wordCount() {
        Editor& e = A.ed();
        App::WordStats w = A.wordStats(e);
        Pos a, b;
        std::u32string m = (e.getBlock(a, b) ? U("BLOCK: ") : U("FILE: ")) + itou(w.words) + U(" WORDS  ") + itou(w.chars) +
                           U(" CHARS  ") + itou(w.paras) + U(" PARAS  ") + itou(w.lines) + U(" LINES  ") +
                           itou(w.pages) + U(" PAGES");
        if (e.doc->wordGoal > 0) m += U("  GOAL ") + itou(e.doc->wordGoal);
        info(m + U("  (Ctrl-Shift-W: goal)"));
    }
    void revisionPrompt() {
        Editor& e = A.ed();
        if (noteEd) { error(U("FINISH THE FOOTNOTE FIRST (^KD)")); return; }
        if (isNondoc(e)) { error(U("REVISION MARKS ARE FOR DOCUMENT FILES")); return; }
        int n = e.revisionCount();
        askKey(U("REVISIONS (RetroWrite extra): ") + itou(n) + U(" IN THE FILE.  T track changes, now ") +
                   (e.tracking() ? U("ON") : U("OFF")) +
                   U("\nN next  P previous  A accept  R reject  W accept all  X reject all  C comment  M more   ?"),
               [this](char32_t c) {
                   Editor& e = A.ed();
                   switch (c) {
                       case U'T':
                           e.setTracking(!e.tracking());
                           info(e.tracking() ? U("REVISION MARKING ON - inserted text underlined, deleted text struck out")
                                             : U("REVISION MARKING OFF"));
                           break;
                       case U'N': case U'P':
                           if (!e.nextRevision(c == U'N' ? 1 : -1)) error(U("NO MORE REVISIONS"));
                           break;
                       case U'A': case U'R': {
                           int k = c == U'A' ? e.acceptRevisions(false) : e.rejectRevisions(false);
                           if (!k) error(U("PUT THE CURSOR ON A REVISION (^OK N FINDS ONE)"));
                           else info(itou(k) + (c == U'A' ? U(" REVISION(S) ACCEPTED") : U(" REVISION(S) REJECTED")));
                           break;
                       }
                       case U'W': case U'X': {
                           int k = c == U'W' ? e.acceptRevisions(true) : e.rejectRevisions(true);
                           info(itou(k) + (c == U'W' ? U(" REVISION(S) ACCEPTED") : U(" REVISION(S) REJECTED")));
                           break;
                       }
                       case U'C': commentPrompt(); break;
                       case U'M': A.openRevisions(e); break;
                       default: break;
                   }
               });
    }
    void commentPrompt() {
        Editor& e = A.ed();
        int id = e.commentAt();
        auto it = id ? e.doc->comments.find(id) : e.doc->comments.end();
        if (it != e.doc->comments.end()) {
            ask(U("COMMENT TEXT? (RETURN alone deletes the comment)"), Document::fragText(it->second.text, U" "),
                [this, id](const std::u32string& v) {
                    Editor& e = A.ed();
                    if (v.empty()) {
                        e.deleteComment(id);
                        info(U("COMMENT DELETED"));
                    } else e.setCommentText(id, Document::fragFromText(v));
                });
            return;
        }
        ask(U("COMMENT TEXT?"), U(""), [this](const std::u32string& v) {
            if (v.empty()) return;
            A.ed().insertComment(Document::fragFromText(v), fromW(A.set.userName));
            info(U("COMMENT INSERTED AT THE CURSOR"));
        });
    }
    void backupPrompt() {
        askKey(U("BACKUPS:  B  NAME.BAK copy of the old file on every save (WordStar's way), now ") +
                   (A.set.keepBak ? U("ON") : U("OFF")) + U("\nT  timed backup every ") + itou(A.set.backupMinutes) +
                   U(" minutes (0 = off)   ?"),
               [this](char32_t c) {
                   if (c == U'B') {
                       A.set.keepBak = !A.set.keepBak;
                       A.saveSettings();
                       info(A.set.keepBak ? U(".BAK FILES ON - saving keeps the previous version as NAME.BAK") : U(".BAK FILES OFF"));
                   } else if (c == U'T') {
                       ask(U("TIMED BACKUP EVERY HOW MANY MINUTES? (0 = off)"), itou(A.set.backupMinutes), [this](const std::u32string& v) {
                           long n = strtol(toUtf8(v).c_str(), nullptr, 10);
                           if (n < 0 || n > 999) { error(U("0 TO 999 MINUTES")); return; }
                           A.set.backupMinutes = (int)n;
                           A.saveSettings();
                           info(n ? U("TIMED BACKUP EVERY ") + itou(n) + U(" MINUTES") : U("TIMED BACKUP OFF"));
                       });
                   }
               });
    }

    // ============================================================ footnotes (^PF)
    void startNote() {
        if (noteEd) { error(U("A FOOTNOTE CAN'T HAVE FOOTNOTES")); return; }
        Editor& m = A.ed();
        if (isNondoc(m)) { error(U("FOOTNOTES ARE FOR DOCUMENT FILES")); return; }
        m.ensureLayout();
        int id = m.footnoteAt();
        if (id && !m.doc->notes.count(id)) id = 0;
        auto d = std::make_shared<Document>();
        d->set = m.doc->set;
        d->tabSets = m.doc->tabSets;  // so the note's paragraphs keep their tab stops
        d->tables = m.doc->tables;
        if (id) d->paras = m.doc->notes[id];
        for (Para& P : d->paras) P.ncols = 0;
        if (d->paras.empty()) d->paras.resize(1);
        d->touch();
        d->dirty = false;
        d->undoStack.clear();
        noteId = id;
        if (id) noteNum = std::max(1, m.lay.noteNumber(id));
        else {  // the number the new note will get: one more than the notes before the cursor
            noteNum = 1;
            for (int p = 0; p <= m.cur.p && p < (int)m.doc->paras.size(); ++p) {
                const auto& t = m.doc->paras[p].t;
                int n = p == m.cur.p ? std::min(m.cur.o, (int)t.size()) : (int)t.size();
                for (int i = 0; i < n; ++i) noteNum += isNoteRef(t[i].c);
            }
        }
        noteEd = std::make_unique<Editor>(d);
        noteEd->colSel = colMode;
        prefix = 0;
        info(U("FOOTNOTE ") + itou(noteNum) + (id ? U(" - edit the text, then ^KD") : U(" - type the text, then ^KD")) +
             U("  (^KQ abandons)"));
    }

    void finishNote(bool keep) {
        if (!noteEd) return;
        std::unique_ptr<Editor> ne = std::move(noteEd);  // E() is the document again from here on
        Editor& m = A.ed();
        if (keep) {
            Frag f = ne->doc->paras;
            // drop trailing empty paragraphs
            while (f.size() > 1 && f.back().t.empty()) f.pop_back();
            m.doc->adopt(*ne->doc, f);
            if (noteId) {
                if (ne->doc->dirty) m.setFootnoteText(noteId, f);
            } else {
                m.insertFootnote(f);
            }
            info(U("FOOTNOTE ") + itou(noteNum) + (noteId ? U(" CHANGED") : U(" INSERTED")));
        } else info(U("FOOTNOTE ") + itou(noteNum) + U(" UNCHANGED"));
        noteId = 0;
        mode = M_EDIT;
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
        if (!e.blockValid() || e.blockHidden) { error(U("NO MARKED BLOCK")); return; }
        if (e.cur > e.bb && e.cur < e.bk) { error(U("CURSOR IS INSIDE THE BLOCK")); return; }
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
        e.moveTo(ns, false);
    }

    void quickCmd(char32_t u) {
        Editor& e = E();
        e.ensureLayout();
        switch (u) {
            case U'S': e.lineHome(false); break;
            case U'D': e.lineEnd(false); break;
            case U'E': e.moveTo(e.lay.posAt(*e.doc, e.top, e.curCol()), false); break;
            case U'X': e.moveTo(e.lay.posAt(*e.doc, e.top + textRows - 1, e.curCol()), false); break;
            case U'R': jump(Pos{0, 0}); break;
            case U'C': jump(e.doc->end()); break;
            case U'B': if (e.bbSet) jump(e.bb); else error(U("NO BLOCK BEGINNING MARKED")); break;
            case U'K': if (e.bkSet) jump(e.bk); else error(U("NO BLOCK END MARKED")); break;
            case U'P': { Pos p = prevPos; jump(p); break; }
            case U'V': jump(lastFindPos); break;
            case U'Y': e.delToLineEnd(); break;
            case 0x7F: {
                Pos s{e.cur.p, 0};
                if (e.cur.o > 0) {
                    e.beginEdit(0, e.cur.p, e.cur.p);
                    e.doc->erase(s, e.cur);
                    e.moveTo(s, false);
                }
                break;
            }
            case U'F': findPrompt(false); break;
            case U'A': findPrompt(true); break;
            case U'L': spellStart(); break;
            case U'J': thesStart(); break;
            case U'T':
                if (e.doc->path.empty()) { error(U("SAVE THE FILE FIRST")); break; }
                A.setFollow(e, !e.doc->follow);
                info(e.doc->follow ? U("FOLLOWING THE FILE - the end updates as it grows") : U("FOLLOW MODE OFF"));
                break;
            case U'I':
                ask(U("PAGE NUMBER?"), U(""), [this](const std::u32string& v) {
                    long n = strtol(toUtf8(v).c_str(), nullptr, 10);
                    Editor& e = E();
                    e.ensureLayout();
                    if (n >= 1) jump(e.lay.posAt(*e.doc, e.lay.firstLineOfPage((int)n), 0));
                });
                break;
            default:
                if (u >= U'0' && u <= U'9') {
                    int i = (int)(u - U'0');
                    if (e.markSet[i]) jump(e.marks[i]);
                    else error(U("MARKER ") + std::u32string(1, u) + U(" NOT SET"));
                }
                break;
        }
    }

    void onscreenCmd(char32_t u) {
        Editor& e = E();
        switch (u) {
            case U'L': marginPrompt(true); break;
            case U'R': marginPrompt(false); break;
            case U'X': marRel = !marRel; break;
            case U'C': e.setAlign(AL_CENTER); break;
            case U'J': {
                justifyOn = !justifyOn;
                Pos a = e.cur, b = e.cur;
                e.getBlock(a, b);
                e.beginEdit(0, a.p, b.p);
                for (int p = a.p; p <= b.p; ++p) e.doc->paras[p].align = justifyOn ? AL_JUSTIFY : AL_LEFT;
                e.doc->touchParas(a.p, b.p);
                info(justifyOn ? U("JUSTIFICATION ON (when printed)") : U("JUSTIFICATION OFF"));
                break;
            }
            case U'D': showCodes = !showCodes; break;
            case U'P': showPages = !showPages; break;
            case U'T': showRuler = !showRuler; break;
            case U'W':
                if (nowrap.count(e.doc.get())) nowrap.erase(e.doc.get());
                else nowrap.insert(e.doc.get());
                break;
            case U'I': {
                int curCol = e.lay.colOf(*e.doc, e.cur) + 1;
                ask(U("SET TAB AT COLUMN (ESCAPE for cursor column ") + itou(curCol) + U(", # for decimal tab)?"), U(""),
                    [this, curCol](const std::u32string& v) {
                        std::u32string t = v;
                        bool dec = false;
                        while (!t.empty() && (t[0] == U' ' || t[0] == U'#')) {
                            if (t[0] == U'#') dec = true;
                            t.erase(0, 1);
                        }
                        if (t.empty() && dec) { setTabAt(curCol, true); return; }
                        long n = strtol(toUtf8(t).c_str(), nullptr, 10);
                        if (n >= 1 && n <= 240) setTabAt((int)n, dec);
                        else if (!v.empty()) error(U("TAB COLUMN MUST BE 1 TO 240"));
                    });
                pr.onEsc = [this, curCol]() { setTabAt(curCol, false); };
                break;
            }
            case U'N': {
                int curCol = e.lay.colOf(*e.doc, e.cur) + 1;
                ask(U("CLEAR TAB AT COLUMN (ESCAPE for cursor column ") + itou(curCol) + U(", A for all)?"), U(""),
                    [this](const std::u32string& v) {
                        if (!v.empty() && (v[0] | 0x20) == U'a') {
                            E().setTabStops({}, true);
                            info(U("ALL TAB STOPS CLEARED - TABS NOW EVERY ") + itou(E().doc->set.tab) + U(" COLUMNS"));
                            return;
                        }
                        long n = strtol(toUtf8(v).c_str(), nullptr, 10);
                        if (n >= 1) clearTabAt((int)n);
                    });
                pr.onEsc = [this, curCol]() { clearTabAt(curCol); };
                break;
            }
            case U'G': {  // paragraph tab: indent to the next tab stop
                const Para& P = e.doc->paras[e.cur.p];
                int to = P.indL + std::max(1, e.doc->set.tab);
                for (const TabStop& t : stopsOf(e, e.cur.p))
                    if (t.pos > P.indL) { to = t.pos; break; }
                e.indent(to - P.indL, 0);
                break;
            }
            case U'F': rulerFromLine(); break;
            case U'K': revisionPrompt(); break;
            case U'O':
                if (isNondoc(e)) { error(U("THE OUTLINE IS FOR DOCUMENT FILES")); break; }
                A.openOutline(A.ed());
                break;
            case U'U': pageSetupPrompt(); break;
            case U'B': backupPrompt(); break;
            case U'S': error(U("Line spacing is not available in RetroWrite")); break;
            case U'V': case U'H': case U'E': error(U("That toggle is not needed in RetroWrite")); break;
            default: break;
        }
    }

    // ^OI / ^ON: one tab stop on or off (cols are 1-based); the first change turns the evenly
    // spaced tabs into real stops, the way WordStar's ruler had them
    void setTabAt(int col, bool dec) {
        Editor& e = E();
        std::vector<TabStop> st = stopsOf(e, e.cur.p);
        st.erase(std::remove_if(st.begin(), st.end(), [col](const TabStop& t) { return t.pos == col - 1; }), st.end());
        st.push_back(TabStop{(int16_t)(col - 1), dec ? TAB_DECIMAL : TAB_LEFT});
        e.setTabStops(st, true);
        info(U(dec ? "DECIMAL TAB SET AT COLUMN " : "TAB SET AT COLUMN ") + itou(col));
    }
    void clearTabAt(int col) {
        Editor& e = E();
        std::vector<TabStop> st = stopsOf(e, e.cur.p);
        size_t n = st.size();
        st.erase(std::remove_if(st.begin(), st.end(), [col](const TabStop& t) { return t.pos == col - 1; }), st.end());
        if (st.size() == n) { error(U("NO TAB STOP AT COLUMN ") + itou(col)); return; }
        if (st.empty()) st.push_back(TabStop{(int16_t)239, TAB_LEFT});  // "no tabs" (an empty set means even spacing)
        e.setTabStops(st, true);
        info(U("TAB CLEARED AT COLUMN ") + itou(col));
    }
    // ^OF: margin and tab stops from the line the cursor is on.  A ruler-like line ("L----!----#")
    // gives ! (and the C/R/D letters) as stops and # as decimal stops; ordinary text gives a stop at
    // the start of every word that follows a gap of spaces.
    void rulerFromLine() {
        Editor& e = E();
        e.ensureLayout();
        int li = e.lay.lineOf(e.cur);
        std::vector<RowCell> all;
        e.lay.rowCells(*e.doc, li, all);
        // only the piece the cursor is in (a table cell or newspaper column), in its own columns
        LSeg seg;
        int x0 = e.lay.segOf(li, e.cur, seg) ? seg.x0 : e.lay.lines[li].x0;
        std::vector<RowCell> rc;
        for (int x = x0; x < (int)all.size(); ++x) {
            if (all[x].kind == RC_BORDER || (all[x].p >= 0 && all[x].p != e.cur.p)) break;
            rc.push_back(all[x]);
        }
        bool ruler = !rc.empty();
        int dashes = 0;
        for (const RowCell& c : rc) {
            if (c.kind == RC_EMPTY || c.kind == RC_TAB || c.ch == U' ') continue;
            if (c.ch == U'-') ++dashes;
            else if (std::u32string(U"!#LRCD").find(c.ch) == std::u32string::npos) ruler = false;
        }
        if (dashes < 3) ruler = false;
        std::vector<TabStop> st;
        int left = -1;
        for (int x = 0; x < (int)rc.size(); ++x) {
            const RowCell& c = rc[x];
            bool txt = c.kind == RC_TEXT || c.kind == RC_NOTE;
            if (!txt || c.ch == U' ') continue;
            if (left < 0) left = x;
            if (ruler) {
                if (c.ch == U'!') st.push_back(TabStop{(int16_t)x, TAB_LEFT});
                else if (c.ch == U'#' || c.ch == U'D') st.push_back(TabStop{(int16_t)x, TAB_DECIMAL});
                else if (c.ch == U'C') st.push_back(TabStop{(int16_t)x, TAB_CENTER});
                else if (c.ch == U'R' && x + 1 < (int)rc.size() && rc[x + 1].ch == U'-') st.push_back(TabStop{(int16_t)x, TAB_RIGHT});
            } else if (x > left && (rc[x - 1].ch == U' ' || rc[x - 1].kind == RC_TAB || rc[x - 1].kind == RC_EMPTY)) {
                st.push_back(TabStop{(int16_t)x, TAB_LEFT});
            }
        }
        if (left < 0) { error(U("THE LINE IS EMPTY")); return; }
        e.setTabStops(st, true);
        if (!e.doc->paras[e.cur.p].table) setMargin(true, left + 1);
        info(U("RULER FROM LINE: LEFT MARGIN ") + itou(left + 1) + U(", ") + itou((long long)st.size()) + U(" TAB STOP(S)"));
    }

    void helpCmd(char32_t u) {
        if (u == U'H') {
            helpLevelPrompt();
            return;
        }
        int n = (int)(sizeof kHelpPages / sizeof kHelpPages[0]);
        for (int i = 0; i < n; ++i)
            if ((char32_t)kHelpPages[i][0][0] == u) {
                helpPage = i;
                mode = M_HELPPAGE;
                return;
            }
        if (u == U'I') {
            helpPage = n - 1;
            mode = M_HELPPAGE;
        }
    }

    // ============================================================ find / replace
    void findPrompt(bool replace) {
        Editor& e = E();
        std::u32string def = e.find.text;
        ask(U("FIND?"), def, [this, replace](const std::u32string& what) {
            if (what.empty()) return;
            E().find.text = what;
            auto opts = [this, replace]() {
                ask(U("OPTIONS? (? for info)"), U(""), [this, replace](const std::u32string& o) { runFind(replace, o); });
            };
            if (replace)
                ask(U("REPLACE WITH?"), E().find.repl, [this, opts](const std::u32string& r) {
                    E().find.repl = r;
                    opts();
                });
            else opts();
        });
    }

    void runFind(bool replace, const std::u32string& o) {
        Editor& e = E();
        if (o == U"?") {
            error(U("Options: B backwards  W whole words  U ignore case  G whole file  N replace without asking  n = n times  X regular expression"));
            return;
        }
        bool global = false;
        int times = 0;
        e.find.backward = e.find.wholeWord = false;
        e.find.matchCase = true;
        e.find.regex = false;
        replNoAsk = false;
        for (size_t i = 0; i < o.size(); ++i) {
            char32_t c = o[i] | 0x20;
            if (c == U'b') e.find.backward = true;
            else if (c == U'w') e.find.wholeWord = true;
            else if (c == U'u') e.find.matchCase = false;
            else if (c == U'g') global = true;
            else if (c == U'n') replNoAsk = true;
            else if (c == U'x') e.find.regex = true;
            else if (o[i] >= U'0' && o[i] <= U'9') times = times * 10 + (int)(o[i] - U'0');
        }
        lastWasReplace = replace;
        prevPos = e.cur;
        if (global) e.moveTo(e.find.backward ? e.doc->end() : Pos{0, 0}, false);
        if (!replace) {
            int n = std::max(1, times);
            for (int i = 0; i < n; ++i)
                if (!e.findNext()) {
                    notFound();
                    return;
                }
            lastFindPos = e.cur;
            return;
        }
        replCount = 0;
        if (replNoAsk && (global || times == 0)) {
            int n = 0;
            while (e.findNext()) {
                e.replaceCurrent();
                ++n;
                if (times && n >= times) break;
            }
            if (!n && !e.find.error.empty()) notFound();
            else info(itou(n) + U(" REPLACEMENT(S)"));
            return;
        }
        replaceStep(times ? times : (global ? 1000000 : 1));
    }

    void replaceStep(int left) {
        Editor& e = E();
        if (left <= 0) return;
        if (!e.findNext()) {
            if (replCount == 0) notFound();
            else info(itou(replCount) + U(" REPLACEMENT(S)"));
            return;
        }
        lastFindPos = e.cur;
        if (replNoAsk) {
            e.replaceCurrent();
            ++replCount;
            replaceStep(left - 1);
            return;
        }
        askKey(U("REPLACE (Y/N):"), [this, left](char32_t c) {
            if (c == U'Y') {
                E().replaceCurrent();
                ++replCount;
            } else {
                E().endSel();
            }
            if (c == U'Y' || c == U'N') replaceStep(left - 1);
        });
    }

    void notFound() {  // the search text is shown as typed (error() would upper-case it)
        const FindOpts& f = E().find;
        msg = U("*** ") + upper(f.error.empty() ? U("NOT FOUND") : f.error) + U(": \"") + f.text + U("\" ***  Press ESCAPE key");
        msgWait = true;
    }

    void findAgain() {
        Editor& e = E();
        if (e.find.text.empty()) { findPrompt(false); return; }
        if (lastWasReplace) {
            replCount = 0;
            replaceStep(1);
        } else if (!e.findNext()) notFound();
        else lastFindPos = e.cur;
    }

    // ============================================================ SpellStar
    void spellStart() {
        if (!spellAvailable()) { error(U("THE WINDOWS SPELL CHECKER IS NOT AVAILABLE")); return; }
        mode = M_SPELL;
        spellNext(E().cur);
    }

    void spellNext(Pos from) {
        Editor& e = E();
        for (int p = from.p; p < (int)e.doc->paras.size(); ++p) {
            const Para& P = e.doc->paras[p];
            if (P.t.empty() || (P.t[0].c == U'.' && !isNondoc(e))) continue;
            std::u32string t;
            t.reserve(P.t.size());
            for (const Ch& c : P.t) t += c.c;
            std::vector<SpellErr> errs = spellCheck(t);
            for (const SpellErr& er : errs) {
                if (p == from.p && er.start < from.o) continue;
                spA = Pos{p, er.start};
                spB = Pos{p, er.start + er.len};
                spWord = t.substr(er.start, er.len);
                spSugg = spellSuggest(spWord);
                if (spSugg.size() > 9) spSugg.resize(9);
                e.moveTo(spA, false);
                e.moveTo(spB, true);
                return;
            }
        }
        mode = M_EDIT;
        e.endSel();
        info(U("SPELLSTAR: NO MORE MISSPELLINGS"));
    }

    int drawSpell(Screen& s, int y) {
        const WSScheme& C = sch();
        s.text(0, y, "S P E L L S T A R      WORD: ", C.text);
        s.text(29, y, spWord, C.hi);
        std::u32string sug = U("  ");
        for (size_t i = 0; i < spSugg.size(); ++i) sug += itou((long long)i + 1) + U(" ") + spSugg[i] + U("   ");
        if (spSugg.empty()) sug = U("  (no suggestions)");
        s.text(0, y + 1, sug, C.text, W);
        s.hot(0, y + 2, "~1-9~ use suggestion  ~R~ retype it  ~I~ ignore everywhere  ~A~ add to dictionary", C.text, C.hi);
        s.hot(0, y + 3, "~B~ or ~Space~ bypass (leave as is)   ~^U~ or ~ESCAPE~ stop checking", C.text, C.hi);
        return 4;
    }

    void spellKey(const Key& k) {
        Editor& e = E();
        eatChar = true;
        if (k.vk == VK_ESCAPE || (k.ctrl && k.vk == 'U')) {
            mode = M_EDIT;
            e.endSel();
            return;
        }
        Pos after = spB;
        if (k.vk >= '1' && k.vk <= '9') {
            int i = k.vk - '1';
            if (i < (int)spSugg.size()) {
                e.replaceWord(spA, spB, spSugg[i]);
                after = Pos{spA.p, spA.o + (int)spSugg[i].size()};
            } else return;
        } else if (k.vk == 'R') {
            ask(U("REPLACE WITH?"), spWord, [this](const std::u32string& v) {
                if (v.empty()) return;
                E().replaceWord(spA, spB, v);
                spellNext(Pos{spA.p, spA.o + (int)v.size()});
            });
            return;
        } else if (k.vk == 'I') {
            spellIgnore(spWord);
        } else if (k.vk == 'A') {
            spellAdd(spWord);
        } else if (k.vk == 'B' || k.vk == VK_SPACE) {
        } else return;
        spellNext(after);
    }

    // ============================================================ thesaurus (Word Finder)
    void thesStart() {
        Editor& e = E();
        if (!thesAvailable()) { error(U("THESAURUS DATA NOT FOUND")); return; }
        if (!e.wordAt(thA, thB)) { error(U("PUT THE CURSOR ON A WORD")); return; }
        thesLook(e.doc->text(thA, thB));
    }

    void thesLook(const std::u32string& w) {
        ThesEntry te;
        thWords.clear();
        thLines.clear();
        if (!thesLookup(w, te)) {
            error(U("WORD FINDER: \"") + w + U("\" NOT FOUND"));
            mode = M_EDIT;
            return;
        }
        thHead = te.head;
        // letters A..Z label up to 26 words; one line per meaning
        char32_t letter = U'A';
        for (const ThesGroup& g : te.groups) {
            auto addLine = [&](const std::vector<std::u32string>& ws, const char* tag) {
                if (letter > U'Z') return;
                std::u32string line = U("(") + U(posLong(g.pos)) + U(tag) + U(") ");
                for (const auto& x : ws) {
                    if (letter > U'Z') break;
                    if (x == te.head) continue;
                    line += std::u32string(1, letter) + U(" ") + x + U("  ");
                    thWords.push_back(x);
                    ++letter;
                }
                thLines.push_back(line);
            };
            for (const auto& sense : g.senses) addLine(sense, "");
            if (!g.antonyms.empty()) addLine(g.antonyms, ", opposite");
        }
        mode = M_THES;
    }

    int drawThes(Screen& s, int y) {
        const WSScheme& C = sch();
        s.text(0, y, "W O R D   F I N D E R      WORD: ", C.text);
        s.text(33, y, thHead, C.hi);
        int rows = std::min((int)thLines.size(), std::max(3, H / 3));
        for (int i = 0; i < rows; ++i) s.text(0, y + 1 + i, thLines[i], C.text, W);
        s.hot(0, y + 1 + rows, "Press a ~letter~ to replace the word,  ~=~ look up another word,  ~ESCAPE~ to stop", C.text,
              C.hi);
        return rows + 2;
    }

    void thesKey(const Key& k) {
        eatChar = true;
        if (k.vk == VK_ESCAPE || (k.ctrl && k.vk == 'U')) {
            mode = M_EDIT;
            return;
        }
        if (k.vk == 0xBB /* = key */) {
            ask(U("WORD TO LOOK UP?"), U(""), [this](const std::u32string& v) {
                if (!v.empty()) thesLook(v);
            });
            return;
        }
        if (k.vk >= 'A' && k.vk <= 'Z') {
            int i = k.vk - 'A';
            if (i < (int)thWords.size()) {
                E().replaceWord(thA, thB, thWords[i]);
                mode = M_EDIT;
            }
        }
    }
};

}  // namespace

Theme* makeWSTheme(App& a) { return new WSTheme(a); }
Theme* makeWS7Theme(App& a) { return new WSTheme(a, true); }
