// lotus.cpp - Lotus 1-2-3 Release 2 (Lotus Development Corporation, 1985-1989), the DOS
// spreadsheet: the three-line control panel with the mode indicator, the slash-key menus (a line
// of commands with the highlighted one's submenu or description beneath), POINT mode for ranges,
// the function keys F1-F10, /Graph drawn on the text screen, and .WK1 files.
//
// The worksheet lives in apps/sheet/core (Sheet); it stays loaded while other looks are used, so
// switching to a word processor and back keeps it. /Print Document hands a range to the word
// processing looks as a new document.
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <ctime>
#include "look.h"
#include "sheet.h"
#include "session.h"

using namespace look;
using sheet::Range;
using sheet::Sheet;

namespace {

// ================================================================ the workbook (one per session)
struct Book {
    Sheet sh;
    std::wstring path;    // "" = never saved
    bool dirty = false;
    std::vector<Sheet> undo, redo;
};
Book& book() {
    static Book b;
    return b;
}

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::u32string padTo(std::u32string s, int w) {
    if ((int)s.size() > w) s.resize(std::max(0, w));
    while ((int)s.size() < w) s += U' ';
    return s;
}
std::u32string upper32(std::u32string s) { return upper(s); }

const char* kTopicNames[] = {"Moving the cell pointer", "Entering data", "Editing and pointing",
                             "Function keys", "@Functions", "Commands", "Files", "Graphs"};
const char* const* kTopics[] = {
    (const char* const[]){
        "MOVING THE CELL POINTER",
        "",
        "  Arrow keys      one cell in that direction",
        "  PgUp / PgDn     one screen up / down",
        "  Tab, Ctrl-Right one screen right      Shift-Tab, Ctrl-Left  one screen left",
        "  Home            cell A1 (or the first cell below/right of the titles)",
        "  End + arrow     to the next boundary between filled and empty cells",
        "  End + Home      the lower right corner of the active area",
        "  F5 (GoTo)       type an address or a range name",
        "  F6 (Window)     the other window, when the screen is split",
        "  Mouse           click a cell; the wheel scrolls",
        nullptr},
    (const char* const[]){
        "ENTERING DATA",
        "",
        "  Type into the current cell and press Enter or an arrow key.",
        "  An entry that starts with  0-9 + - . ( @ # $  is a VALUE (number or formula);",
        "  anything else is a LABEL (text).  Label prefixes:",
        "     '  left aligned     \"  right aligned     ^  centred     \\  repeated",
        "  A formula that starts with a cell address needs a +:  +A1*B1",
        "  Operators, highest first:  ^   - + (sign)   * /   + -   = <> < > <= >=",
        "     #NOT#   #AND# #OR#   & (joins strings)",
        "  Ranges are written A1..C5 (type one dot or two).  50% is 0.5.",
        "  Dates are numbers: @DATE(89,10,19), shown with /Range Format Date.",
        nullptr},
    (const char* const[]){
        "EDITING AND POINTING",
        "",
        "  F2 (Edit) puts the current cell's entry on the second line of the control",
        "  panel: Left/Right, Home/End, Backspace, Del, Ins (overtype); Enter stores it.",
        "  Esc clears the line; Esc again leaves the cell unchanged.",
        "",
        "  POINT: while typing a formula, after an operator or ( press an arrow key to",
        "  point at a cell instead of typing its address.  Press . (period) to anchor",
        "  and stretch a range, then type the next operator or press Enter.",
        "  F4 (Abs) cycles the address before the cursor: $A$1  A$1  $A1  A1.",
        "  F3 (Name) lists the range names to choose from.",
        "  Commands that ask for a range start in POINT mode: move to stretch the",
        "  highlight, Esc or Backspace to start over, or just type an address or name.",
        "  Alt-F4 or Ctrl-Z undoes the last change (Ctrl-Y redoes it).",
        nullptr},
    (const char* const[]){
        "FUNCTION KEYS",
        "",
        "  F1  Help          F2  Edit          F3  Name (list range names)",
        "  F4  Abs           F5  GoTo          F6  Window (switch windows)",
        "  F7  Query         F8  Table         F9  Calc (recalculate; in a",
        "  F10 Graph (draw the current graph)      formula, turns it into its value)",
        "  Alt-F4 Undo       End  End key (shows END)",
        "  /  (or <)  the command menu         Esc  back out",
        "",
        "  Ctrl-Shift-L chooses another look (word processors share their documents;",
        "  the worksheet stays loaded until you leave RetroWrite).",
        nullptr},
    (const char* const[]){
        "@FUNCTIONS",
        "",
        "  Math: @ABS @INT @ROUND(x,n) @MOD(x,y) @SQRT @EXP @LN @LOG @PI @RAND",
        "        @SIN @COS @TAN @ASIN @ACOS @ATAN @ATAN2(x,y)",
        "  Lists: @SUM @AVG @COUNT @MIN @MAX @STD @VAR      (ranges or values)",
        "  Logic: @IF(cond,a,b) @CHOOSE(n,a,b,..) @TRUE @FALSE @ISERR @ISNA",
        "         @ISNUMBER @ISSTRING @ERR @NA",
        "  Dates: @DATE(y,m,d) @NOW @TODAY @DAY @MONTH @YEAR @DATEVALUE(\"19-Oct-89\")",
        "         @TIME(h,m,s) @HOUR @MINUTE @SECOND @TIMEVALUE",
        "  Money: @PMT(prin,int,term) @PV @FV @NPV(int,range) @IRR(guess,range)",
        "         @RATE @TERM @CTERM @SLN @SYD @DDB",
        "  Tables: @VLOOKUP(x,range,col) @HLOOKUP @INDEX(range,col,row) @COLS @ROWS",
        "  Database: @DSUM @DAVG @DCOUNT @DMIN @DMAX @DSTD @DVAR (input,field,criteria)",
        "  Strings: @LENGTH @LEFT @RIGHT @MID(s,start,n) @FIND(x,s,start) @REPLACE",
        "         @UPPER @LOWER @PROPER @TRIM @CLEAN @REPEAT @EXACT @STRING(x,dec)",
        "         @VALUE @CHAR @CODE @S @N @CELL(attr,range) @CELLPOINTER(attr)",
        nullptr},
    (const char* const[]){
        "COMMANDS   (press / then the first letter of each word)",
        "",
        "  Worksheet  Global (Format, Label-Prefix, Column-Width, Recalculation,",
        "             Protection, Default, Zero)  Insert  Delete  Column  Erase",
        "             Titles  Window  Status  Page",
        "  Range      Format  Label  Erase  Name  Protect  Unprotect  Value  Transpose",
        "  Copy  Move  File  Print  Graph  Data (Fill, Sort, Distribution)  System  Quit",
        "",
        "  Menus: Left/Right move the highlight; the line below shows its submenu or",
        "  what it does.  Enter or the first letter chooses; Esc goes back one level.",
        "  /Print, /Graph and /Data Sort stay on their menus until you choose Quit.",
        nullptr},
    (const char* const[]){
        "FILES",
        "",
        "  /File Retrieve and Save use 1-2-3 Release 2 worksheet files (.WK1) - the",
        "  same files later 1-2-3s, Quattro, Excel and LibreOffice open.  .WKS (Release",
        "  1A) files can be retrieved too.  Retrieve and Save also take .CSV files",
        "  (values only).  /File Import reads .PRN/.CSV/.TXT into the worksheet at the",
        "  cell pointer: Numbers splits comma-separated lines, Text keeps each line as",
        "  one label.  /File Xtract saves part of the worksheet, Combine brings another",
        "  file in (Copy, Add or Subtract).",
        "",
        "  /Print Printer prints a range on a Windows printer; File writes a .PRN text",
        "  file; Document puts it into a new RetroWrite document for the word",
        "  processor looks (Ctrl-Shift-L).",
        nullptr},
    (const char* const[]){
        "GRAPHS",
        "",
        "  /Graph Type picks Line, Bar, XY, Stacked-Bar or Pie.  X is the range of",
        "  labels along the bottom (for XY the X values); A to F are up to six data",
        "  ranges.  Group sets X and A-F at once from a block of columns or rows.",
        "  View (or F10 in READY mode) draws the graph; any key returns.",
        "  Options: Legend, Titles, Grid, Color / B&W.  Name keeps several graphs with",
        "  the worksheet for this session (Create, Use, Delete, Reset).",
        nullptr},
};

// ================================================================ half-block pixels (graphs)
struct Pix {
    int w = 0, h = 0;
    std::vector<uint8_t> p;
    void init(int W, int H) {
        w = W;
        h = H;
        p.assign((size_t)std::max(0, w * h), 255);
    }
    void set(int x, int y, uint8_t c) {
        if (x >= 0 && y >= 0 && x < w && y < h) p[(size_t)y * w + x] = c;
    }
    void rect(int x0, int y0, int x1, int y1, uint8_t c) {
        if (x0 > x1) std::swap(x0, x1);
        if (y0 > y1) std::swap(y0, y1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) set(x, y, c);
    }
    void line(int x0, int y0, int x1, int y1, uint8_t c) {
        int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
        for (;;) {
            set(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * e;
            if (e2 >= dy) { e += dy; x0 += sx; }
            if (e2 <= dx) { e += dx; y0 += sy; }
        }
    }
    void blit(Screen& s, int sx, int sy, uint8_t bg) {
        for (int cy = 0; cy * 2 < h; ++cy)
            for (int cx = 0; cx < w; ++cx) {
                uint8_t a = p[(size_t)(cy * 2) * w + cx];
                uint8_t b = cy * 2 + 1 < h ? p[(size_t)(cy * 2 + 1) * w + cx] : 255;
                if (a == 255 && b == 255) continue;
                uint8_t fa = a == 255 ? bg : a, fb = b == 255 ? bg : b;
                if (fa == fb) s.put(sx + cx, sy + cy, 0x2588, AT(fa, bg));
                else s.put(sx + cx, sy + cy, 0x2580, (uint8_t)(((fb & 15) << 4) | fa));
            }
    }
};

// ================================================================ the look
class LotusTheme : public LookBase {
public:
    explicit LotusTheme(App& a, int variant = 0) : LookBase(a), B(book()), qp(variant == 1), sym(variant == 2) {
        pane[0].curC = B.sh.curC;
        pane[0].curR = B.sh.curR;
        pane[0].top = B.sh.topR;
        pane[0].left = B.sh.leftC;
    }
    const wchar_t* name() const override { return qp ? L"Quattro Pro" : sym ? L"Lotus Symphony" : L"Lotus 1-2-3"; }
    bool idle() const override { return mode() == "READY"; }

    void onActivate() override { adoptCurrentDocument(); }

    bool requestClose() override {
        cancelAll();
        quitAsk();
        return false;
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        adoptCurrentDocument();
        uint8_t bg = scheme() == 2 ? BLUE : BLACK;
        cText = AT(scheme() == 2 ? WHITE : LIGHTGRAY, bg);
        cBright = AT(WHITE, bg);
        uint8_t hiBg = scheme() == 1 ? LIGHTGRAY : CYAN;
        cBorder = AT(BLACK, hiBg);
        cPointer = AT(BLACK, hiBg);
        cMenuHi = AT(BLACK, hiBg);
        cMode = AT(BLACK, hiBg);
        cUnprot = AT(scheme() == 1 ? WHITE : LIGHTGREEN, bg);
        if (qp) qpColors();
        s.clear(cText);
        s.curOn = false;
        if (graphOn) {
            drawGraph(s);
            return;
        }
        if (helpOn) {
            drawHelp(s);
            return;
        }
        if (listOn) {
            drawFileList(s);
            return;
        }
        if (sym) {
            symDraw(s);
            return;
        }
        drawPanes(s);
        if (qp) {
            qpDrawInput(s);
            qpDrawStatus(s);
            qpDrawMenus(s);
        } else {
            drawControlPanel(s);
            drawStatus(s);
        }
        if (statOn) drawStatusScreen(s);
    }

    // ============================================================ keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (graphOn || statOn) {  // any key returns
            graphOn = statOn = false;
            eatChar = true;
            return;
        }
        if (helpOn) {
            helpKey(k);
            eatChar = true;
            return;
        }
        if (listOn) {
            if (k.vk == VK_ESCAPE || k.vk == VK_RETURN) listOn = false;
            else if (k.vk == VK_DOWN || k.vk == VK_NEXT) listTop += k.vk == VK_DOWN ? 1 : H - 4;
            else if (k.vk == VK_UP || k.vk == VK_PRIOR) listTop = std::max(0, listTop - (k.vk == VK_UP ? 1 : H - 4));
            eatChar = true;
            return;
        }
        if (!errText.empty()) {  // ERROR mode: Esc or Enter
            if (k.vk == VK_ESCAPE || k.vk == VK_RETURN) errText.clear();
            eatChar = true;
            return;
        }
        msg.clear();
        if (k.vk == FK(1)) {
            helpOn = true;
            helpTopic = -1;
            eatChar = true;
            return;
        }
        if ((k.alt && k.vk == FK(4)) || (k.ctrl && !k.alt && k.vk == 'Z')) {
            eatChar = true;
            if (pr.type == Prompt::NONE && !ra.on && !pk.on && !editing && menus.empty()) undoLast();
            return;
        }
        if (k.ctrl && !k.alt && k.vk == 'Y' && !editing && menus.empty() && !ra.on && !pk.on && pr.type == Prompt::NONE) {
            eatChar = true;
            redoLast();
            return;
        }
        if (sym && symKey(k)) return;
        if (pr.type != Prompt::NONE) {
            promptKeyL(k);
            return;
        }
        if (pk.on) {
            pickKey(k);
            return;
        }
        if (ra.on) {
            rangeKey(k);
            return;
        }
        if (editing) {
            entryKey(k);
            return;
        }
        if (!menus.empty()) {
            menuKey(k);
            return;
        }
        readyKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (graphOn || helpOn || listOn || statOn || !errText.empty()) return;
        if (sym && SW().type == W_COMM && !symBusy()) {
            comm().typeChar(c);
            return;
        }
        if (c < 32 || c == 127) return;
        if (pr.type != Prompt::NONE) {
            promptChar(c);
            return;
        }
        if (pk.on) {
            if (pk.fresh) pk.input.clear();
            pk.fresh = false;
            pk.input.push_back(c);
            return;
        }
        if (ra.on) {
            rangeChar(c);
            return;
        }
        if (editing) {
            entryChar(c);
            return;
        }
        if (!menus.empty()) {
            menuChar(c);
            return;
        }
        if (sym && symChar(c)) return;
        // READY
        if (c == U'/' || c == U'<') {
            if (qp) {
                menus.clear();
                openMenu(qpBar());  // the bar is active; a letter or Enter pulls a menu down
            } else openMenu(mainMenu());
            return;
        }
        if (protectedHere()) return;
        startEntry(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (graphOn || statOn) {
            graphOn = statOn = false;
            return;
        }
        if (helpOn) {
            if (helpTopic < 0) {
                int i = y - 4;
                if (i >= 0 && i < (int)(sizeof kTopicNames / sizeof *kTopicNames)) helpTopic = i;
            } else helpTopic = -1;
            return;
        }
        if (listOn) {
            listOn = false;
            return;
        }
        if (!errText.empty()) {
            errText.clear();
            return;
        }
        if (qp && qpMouse(x, y)) return;
        if (!qp && y == (sym ? 0 : 1) && !menus.empty() && pr.type == Prompt::NONE && !ra.on && !pk.on) {
            for (const auto& h : menuHits)
                if (x >= h.first && x < h.first + (int)menus.back().items[h.second].name.size()) {
                    menus.back().sel = h.second;
                    choose(h.second);
                    return;
                }
            return;
        }
        // a worksheet cell?
        for (int p = 0; p < (split ? 2 : 1); ++p) {
            for (const auto& cp : geo[p].cols)
                if (x >= cp.x && x < cp.x + cp.w)
                    for (const auto& rp : geo[p].rows)
                        if (y == rp.second) {
                            if (editing && !vpoint) commitEntry(0, 0);
                            if (menus.empty() && pr.type == Prompt::NONE && !pk.on) {
                                if (p != ap && !ra.on && !vpoint) ap = p;
                                moveTo(cp.c, rp.first);
                            }
                            return;
                        }
        }
    }
    void onWheel(int lines) override {
        if (helpOn || graphOn || listOn) return;
        if (!menus.empty() || pr.type != Prompt::NONE || pk.on) return;
        Pane& p = pane[ap];
        moveTo(p.curC, std::clamp(p.curR + lines, 0, sheet::MAXROW - 1));
    }

private:
    Book& B;
    bool qp = false;  // the Quattro Pro look: pull-down menus, input line, status line
    bool sym = false; // the Symphony look: windows of five types over the same worksheet
    Sheet& S() { return B.sh; }
    const Sheet& S() const { return B.sh; }

    uint8_t cText = AT(LIGHTGRAY, BLACK), cBright = AT(WHITE, BLACK), cBorder = AT(BLACK, CYAN),
            cPointer = AT(BLACK, CYAN), cMenuHi = AT(BLACK, CYAN), cMode = AT(BLACK, CYAN),
            cUnprot = AT(LIGHTGREEN, BLACK);
    int scheme() const { return A.opt("lotus.screen", 0); }  // 0 colour, 1 monochrome, 2 blue

    // ---------------------------------------------------------------- windows
    struct Pane {
        int top = 0, left = 0, curC = 0, curR = 0;
    } pane[2];
    int ap = 0;           // active pane
    int split = 0;        // 0 none, 1 horizontal (stacked), 2 vertical (side by side)
    int splitAt = 0;      // screen row / column where the second window starts
    bool sync = true;
    struct ColPos {
        int c, x, w;
    };
    struct Geo {
        int x = 0, y = 4, w = 76, h = 20;   // the cells area (after the borders)
        std::vector<ColPos> cols;            // visible columns (titles first)
        std::vector<std::pair<int, int>> rows;  // (row, screen y)
        int lastFullCol = 0;
    } geo[2];
    bool endKey = false;

    // ---------------------------------------------------------------- entry (LABEL / VALUE / EDIT)
    bool editing = false;
    bool editMode = false;    // EDIT (F2) rather than LABEL/VALUE
    bool isValue = false;
    std::u32string ebuf;
    int ecur = 0;
    bool overtype = false;
    // POINT inside a formula
    bool vpoint = false;
    size_t vpStart = 0;
    bool vpAnch = false;
    int vpAc = 0, vpAr = 0, vpC = 0, vpR = 0;

    // ---------------------------------------------------------------- range prompt (POINT)
    struct RangeAsk {
        bool on = false;
        std::u32string label;
        bool anchored = false;
        int ac = 0, ar = 0;       // anchor
        int oc = 0, orr = 0;      // where the pointer was
        std::u32string typed;
        bool typing = false;
        std::function<void(const Range&)> done;
        size_t depth = 0;
    } ra;

    // ---------------------------------------------------------------- list prompt (files, names)
    struct Pick {
        bool on = false;
        std::u32string label, prefix;   // prefix: the directory shown before the input
        std::vector<std::u32string> items;
        int sel = 0;
        std::u32string input;
        std::function<void(const std::u32string&)> done;
        bool names = false;
        bool fresh = false;  // the input holds the default: the first key typed replaces it
        size_t depth = 0;
    } pk;

    // ---------------------------------------------------------------- menus
    struct MenuT;
    struct Item {
        std::string name, desc;
        std::function<void()> act;
        std::function<MenuT()> sub;
    };
    struct MenuT {
        std::vector<Item> items;
        int sel = 0;
        bool sticky = false;
    };
    std::vector<MenuT> menus;
    std::vector<std::pair<int, int>> menuHits;  // x, item
    size_t promptDepth = 0;

    // ---------------------------------------------------------------- other screens
    bool helpOn = false, graphOn = false, statOn = false, listOn = false;
    int helpTopic = -1, helpSel = 0;
    std::vector<std::u32string> listLines;
    int listTop = 0;
    std::u32string errText;
    std::u32string listTitle;

    // print state
    int printTarget = 0;  // 0 printer, 1 file, 2 document
    std::wstring printFile;

    // ============================================================ helpers
    std::string mode() const {
        if (!errText.empty()) return "ERROR";
        if (helpOn) return "HELP";
        if (statOn) return "STAT";
        if (listOn || (pk.on && !pk.names)) return "FILES";
        if (pk.on && pk.names) return "NAMES";
        if (ra.on || vpoint) return "POINT";
        if (editing) return editMode ? "EDIT" : isValue ? "VALUE" : "LABEL";
        if (pr.type != Prompt::NONE) return "EDIT";
        if (!menus.empty()) return "MENU";
        return "READY";
    }
    void error(const char* m) {
        errText = U(m);
        A.beep();
    }
    void error(const std::u32string& m) {
        errText = m;
        A.beep();
    }
    void touch() {
        B.dirty = true;
    }
    void pushUndo() {
        B.undo.push_back(S());
        size_t n = S().cells.size(), keep = n > 50000 ? 2 : n > 10000 ? 5 : 20;  // big sheets: fewer copies
        while (B.undo.size() > keep) B.undo.erase(B.undo.begin());
        B.redo.clear();
    }
    void undoLast() {
        if (B.undo.empty()) {
            A.beep();
            return;
        }
        B.redo.push_back(S());
        S() = B.undo.back();
        B.undo.pop_back();
        touch();
        clampPanes();
        say(U("Undone"));
    }
    void redoLast() {
        if (B.redo.empty()) {
            A.beep();
            return;
        }
        B.undo.push_back(S());
        S() = B.redo.back();
        B.redo.pop_back();
        touch();
        clampPanes();
    }
    void clampPanes() {
        for (auto& p : pane) {
            p.curC = std::clamp(p.curC, 0, sheet::MAXCOL - 1);
            p.curR = std::clamp(p.curR, 0, sheet::MAXROW - 1);
        }
        syncSheet();
    }
    void syncSheet() {
        S().curC = pane[ap].curC;
        S().curR = pane[ap].curR;
        S().topR = pane[ap].top;
        S().leftC = pane[ap].left;
    }
    bool protectedHere() {
        if (!S().protect) return false;
        const sheet::Cell* c = S().get(pane[ap].curC, pane[ap].curR);
        if (!c || (c->fmt & sheet::F_PROT)) {
            error("Protected cell");
            return true;
        }
        return false;
    }
    bool protectedRange(const Range& r) {
        if (!S().protect) return false;
        for (int c = r.c1; c <= r.c2; ++c)
            for (int rr = r.r1; rr <= r.r2; ++rr) {
                const sheet::Cell* cl = S().get(c, rr);
                if (!cl || (cl->fmt & sheet::F_PROT)) {
                    error("Protected cell");
                    return true;
                }
            }
        return false;
    }
    void cancelAll() {
        pr = Prompt{};
        ra = RangeAsk{};
        pk = Pick{};
        editing = vpoint = false;
        menus.clear();
        helpOn = graphOn = statOn = listOn = false;
        errText.clear();
    }

    // when a command (or the prompt it opened) is finished: back to the nearest menu that stays
    // open (/Print, /Graph, /Data Sort), or to READY
    void settle() {
        if (pr.type != Prompt::NONE || ra.on || pk.on) return;
        while (!menus.empty() && !menus.back().sticky) menus.pop_back();
    }
    void afterPrompt(size_t depth) {
        if (pr.type != Prompt::NONE || ra.on || pk.on) return;
        if (menus.size() > depth) return;  // the command opened another menu
        settle();
    }

    // ============================================================ the workbook in a document?
    // a .WK1/.WKS (or, into an empty worksheet, .CSV) file opened as a document - from the command
    // line, Explorer or drag and drop - becomes the worksheet
    const void* lastDoc = nullptr;
    std::wstring lastDocPath;
    void adoptCurrentDocument() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastDocPath) return;
        lastDoc = e.doc.get();
        lastDocPath = e.doc->path;
        std::wstring ext = extOf(e.doc->path);
        bool wk = ext == L".wk1" || ext == L".wks";
        if (!wk && ext != L".csv") return;
        if (ext == L".csv" && (B.dirty || !S().empty())) return;
        if (B.dirty) {
            say(U("Worksheet changes not saved: use /File Retrieve to open ") + fromW(fileNameOf(e.doc->path)));
            return;
        }
        std::wstring p = e.doc->path;
        if (retrieveFile(p, true) && wk && !e.doc->dirty) {
            A.closeDoc(A.curEd);  // the worksheet's bytes shown as text are no use
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastDocPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }

    // ============================================================ geometry and scrolling
    int borderW() const { return 4; }
    void layoutPane(int p, int x, int y, int w, int h) {
        Geo& g = geo[p];
        g.x = x + borderW();
        g.y = y + 1;
        g.w = std::max(1, w - borderW());
        g.h = std::max(1, h - 1);
        g.cols.clear();
        g.rows.clear();
        const Sheet& sh = S();
        Pane& pn = pane[p];
        int cx = g.x;
        int tc0 = sh.titleCols ? sh.titleC : 0;
        for (int c = tc0; c < tc0 + sh.titleCols && c < sheet::MAXCOL; ++c) {
            int cw = sh.colWidth(c);
            if (cw <= 0) continue;
            g.cols.push_back({c, cx, std::min(cw, g.x + g.w - cx)});
            cx += cw;
            if (cx >= g.x + g.w) break;
        }
        int firstScroll = pn.left;
        if (sh.titleCols && firstScroll < sh.titleC + sh.titleCols) firstScroll = sh.titleC + sh.titleCols;
        g.lastFullCol = firstScroll;
        for (int c = firstScroll; c < sheet::MAXCOL && cx < g.x + g.w; ++c) {
            int cw = sh.colWidth(c);
            if (cw <= 0) continue;
            int vis = std::min(cw, g.x + g.w - cx);
            g.cols.push_back({c, cx, vis});
            if (vis == cw) g.lastFullCol = c;
            cx += cw;
        }
        int ry = g.y;
        for (int r = sh.titleR; r < sh.titleR + sh.titleRows && ry < g.y + g.h; ++r) g.rows.push_back({r, ry++});
        int firstRow = pn.top;
        if (sh.titleRows && firstRow < sh.titleR + sh.titleRows) firstRow = sh.titleR + sh.titleRows;
        for (int r = firstRow; r < sheet::MAXROW && ry < g.y + g.h; ++r) g.rows.push_back({r, ry++});
    }
    // scroll pane p so its pointer shows
    void ensureVisible(int p) {
        Pane& pn = pane[p];
        const Sheet& sh = S();
        Geo& g = geo[p];
        int titleRowsShown = sh.titleRows;
        int rowsVis = std::max(1, g.h - titleRowsShown);
        bool inTitleRows = sh.titleRows && pn.curR >= sh.titleR && pn.curR < sh.titleR + sh.titleRows;
        if (!inTitleRows) {
            if (pn.curR < pn.top) pn.top = pn.curR;
            if (pn.curR >= pn.top + rowsVis) pn.top = pn.curR - rowsVis + 1;
        }
        bool inTitleCols = sh.titleCols && pn.curC >= sh.titleC && pn.curC < sh.titleC + sh.titleCols;
        if (!inTitleCols) {
            if (pn.curC < pn.left) pn.left = pn.curC;
            int titleW = 0;
            for (int c = sh.titleC; c < sh.titleC + sh.titleCols; ++c) titleW += sh.colWidth(c);
            int room = g.w - titleW;
            for (;;) {  // does pn.left..curC fit?
                int used = 0;
                for (int c = pn.left; c <= pn.curC; ++c) used += sh.colWidth(c);
                if (used <= room || pn.left >= pn.curC) break;
                ++pn.left;
            }
        }
        if (sync && split) {
            Pane& o = pane[1 - p];
            if (split == 1) o.left = pn.left;  // stacked windows share columns
            else o.top = pn.top;              // side by side: rows
        }
    }
    void moveTo(int c, int r) {
        c = std::clamp(c, 0, sheet::MAXCOL - 1);
        r = std::clamp(r, 0, sheet::MAXROW - 1);
        if (ra.on || vpoint) {
            // pointing moves the pointer only
        }
        Pane& p = pane[ap];
        p.curC = c;
        p.curR = r;
        ensureVisible(ap);
        syncSheet();
        if (vpoint) updatePointText();
    }
    int curC() const { return pane[ap].curC; }
    int curR() const { return pane[ap].curR; }

    // the next column to the right/left that is not hidden
    int stepCol(int c, int d) const {
        int n = c;
        do {
            n += d;
        } while (n >= 0 && n < sheet::MAXCOL && S().colWidth(n) == 0);
        if (n < 0 || n >= sheet::MAXCOL) return c;
        return n;
    }
    bool filled(int c, int r) const {
        const sheet::Cell* cl = S().get(c, r);
        return cl && cl->kind != sheet::C_EMPTY;
    }
    // End + arrow: to the edge of the block of filled (or empty) cells
    void endMove(int dc, int dr) {
        int c = curC(), r = curR();
        auto inb = [](int cc, int rr) { return cc >= 0 && rr >= 0 && cc < sheet::MAXCOL && rr < sheet::MAXROW; };
        bool here = filled(c, r);
        bool next = inb(c + dc, r + dr) && filled(c + dc, r + dr);
        if (here && next) {
            while (inb(c + dc, r + dr) && filled(c + dc, r + dr)) { c += dc; r += dr; }
        } else {
            c += dc;
            r += dr;
            while (inb(c, r) && !filled(c, r)) {
                if (!inb(c + dc, r + dr)) break;
                c += dc;
                r += dr;
            }
        }
        moveTo(c, r);
    }
    void pageMove(int dir, bool horiz) {
        Geo& g = geo[ap];
        if (!horiz) {
            int n = std::max(1, (int)g.rows.size() - S().titleRows);
            Pane& p = pane[ap];
            int nr = std::clamp(p.curR + dir * n, 0, sheet::MAXROW - 1);
            p.top = std::clamp(p.top + dir * n, 0, sheet::MAXROW - 1);
            moveTo(p.curC, nr);
            return;
        }
        int n = 0;
        for (const auto& cp : g.cols)
            if (cp.c >= pane[ap].left) ++n;
        n = std::max(1, n - 1);
        Pane& p = pane[ap];
        int c = p.curC;
        for (int i = 0; i < n; ++i) c = stepCol(c, dir);
        int l = p.left;
        for (int i = 0; i < n; ++i) l = stepCol(l, dir);
        p.left = l;
        moveTo(c, p.curR);
    }
    // arrow keys, PgUp/PgDn, Tab, Home, End: shared by READY, POINT and the range prompt
    bool navKey(const Key& k) {
        Pane& p = pane[ap];
        int titleEndR = S().titleRows ? S().titleR + S().titleRows : 0;
        int titleEndC = S().titleCols ? S().titleC + S().titleCols : 0;
        if (k.vk == VK_END && !k.ctrl) {
            endKey = !endKey;
            return true;
        }
        if (endKey) {
            endKey = false;
            switch (k.vk) {
                case VK_UP: endMove(0, -1); return true;
                case VK_DOWN: endMove(0, 1); return true;
                case VK_LEFT: endMove(-1, 0); return true;
                case VK_RIGHT: endMove(1, 0); return true;
                case VK_HOME: {
                    Range e = S().extent();
                    moveTo(e.c2, e.r2);
                    return true;
                }
                default: break;
            }
        }
        switch (k.vk) {
            case VK_UP:
                if (p.curR > 0 && !(titleEndR && p.curR == titleEndR && !ra.on && !vpoint)) moveTo(p.curC, p.curR - 1);
                else A.beep();
                return true;
            case VK_DOWN: moveTo(p.curC, p.curR + 1); return true;
            case VK_LEFT:
                if (k.ctrl) pageMove(-1, true);
                else if (p.curC > 0 && !(titleEndC && p.curC == titleEndC && !ra.on && !vpoint)) moveTo(stepCol(p.curC, -1), p.curR);
                else A.beep();
                return true;
            case VK_RIGHT:
                if (k.ctrl) pageMove(1, true);
                else moveTo(stepCol(p.curC, 1), p.curR);
                return true;
            case VK_TAB: pageMove(k.shift ? -1 : 1, true); return true;
            case VK_PRIOR: pageMove(-1, false); return true;
            case VK_NEXT: pageMove(1, false); return true;
            case VK_HOME:
                if (k.ctrl) moveTo(0, 0);
                else moveTo(titleEndC, titleEndR);
                return true;
            default: return false;
        }
    }

    // ============================================================ READY
    void readyKey(const Key& k) {
        if (navKey(k)) {
            eatChar = k.vk == VK_TAB;
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; endKey = false; return;
            case VK_RETURN: eatChar = true; return;
            case VK_DELETE:  // erase the cell (1-2-3 /Range Erase on one cell)
                if (protectedHere()) return;
                if (filled(curC(), curR())) {
                    pushUndo();
                    S().eraseRange(Range(curC(), curR(), curC(), curR()));
                    touch();
                }
                return;
            case VK_BACK: eatChar = true; return;
            default: break;
        }
        if (k.vk == FK(2)) {
            if (protectedHere()) return;
            beginEdit();
            return;
        }
        if (k.vk == FK(3)) {  // names list (for reading / going there)
            if (S().names.empty()) {
                error("No range names defined");
                return;
            }
            askName(U("Range names: "), [this](const std::u32string& n) {
                Range r;
                if (S().rangeOf(S8(n), r)) moveTo(r.c1, r.r1);
            });
            return;
        }
        if (k.vk == FK(5)) {
            gotoAsk();
            return;
        }
        if (k.vk == FK(6)) {
            if (split) {
                ap = 1 - ap;
                syncSheet();
            }
            return;
        }
        if (k.vk == FK(7) || k.vk == FK(8)) {
            error("Data Query and Data Table are not available in this version");
            return;
        }
        if (k.vk == FK(9)) {
            S().recalc();
            return;
        }
        if (k.vk == FK(10)) {
            viewGraph();
            return;
        }
    }

    void gotoAsk() {
        ask(U("Enter address to go to: "), U8(sheet::cellName(curC(), curR())), [this](const std::u32string& v) {
            Range r;
            if (!S().rangeOf(S8(v), r)) {
                error("Invalid cell or range address");
                return;
            }
            moveTo(r.c1, r.r1);
        });
        promptDepth = menus.size();
    }

    // ============================================================ entering data
    void startEntry(char32_t c) {
        editing = true;
        editMode = false;
        isValue = (c >= U'0' && c <= U'9') || c == U'+' || c == U'-' || c == U'.' || c == U'(' || c == U'@' ||
                  c == U'#' || c == U'$';
        ebuf.assign(1, c);
        ecur = 1;
        overtype = false;
        vpoint = false;
    }
    void beginEdit() {
        editing = true;
        editMode = true;
        std::string t = S().contents(curC(), curR());
        isValue = !t.empty() && !std::strchr("'\"^\\|", t[0]);
        ebuf = U8(t);
        ecur = (int)ebuf.size();
        overtype = false;
        vpoint = false;
    }
    // may an arrow key start POINT here? (after an operator, an open bracket or a comma)
    bool pointable() const {
        if (!isValue || editMode) return false;
        if (ebuf.empty()) return false;
        char32_t c = ebuf.back();
        return std::u32string(U"+-*/^(,=<>&#.").find(c) != std::u32string::npos;
    }
    // stores the entry; then moves (dc, dr). false: a formula error (now in EDIT mode)
    bool commitEntry(int dc, int dr) {
        if (vpoint) endPoint();
        std::string t = S8(ebuf);
        if (t.empty()) {  // nothing typed: nothing changes
            editing = false;
            return true;
        }
        pushUndo();
        std::string err;
        if (!S().enter(curC(), curR(), t, err)) {
            B.undo.pop_back();
            A.beep();
            editMode = true;
            editing = true;
            say(U8(err));
            return false;
        }
        touch();
        editing = false;
        if (dc || dr) moveTo(dc < 0 ? stepCol(curC(), -1) : dc > 0 ? stepCol(curC(), 1) : curC(), std::clamp(curR() + dr, 0, sheet::MAXROW - 1));
        return true;
    }
    void entryKey(const Key& k) {
        if (vpoint) {
            pointInEntryKey(k);
            return;
        }
        switch (k.vk) {
            case VK_RETURN: eatChar = true; commitEntry(0, 0); return;
            case VK_ESCAPE:
                eatChar = true;
                if (editMode && !ebuf.empty()) {
                    ebuf.clear();
                    ecur = 0;
                } else editing = false;
                return;
            case VK_BACK:
                eatChar = true;
                if (ecur > 0) ebuf.erase(--ecur, 1);
                if (ebuf.empty() && !editMode) editing = false;
                return;
            case VK_DELETE:
                if (editMode && ecur < (int)ebuf.size()) ebuf.erase(ecur, 1);
                return;
            case VK_INSERT: overtype = !overtype; return;
            case VK_HOME:
                if (editMode) ecur = 0;
                else if (commitEntry(0, 0)) moveTo(0, 0);
                return;
            case VK_END:
                if (editMode) ecur = (int)ebuf.size();
                return;
            case VK_LEFT:
            case VK_RIGHT:
                if (editMode) {
                    if (k.ctrl) ecur = k.vk == VK_LEFT ? std::max(0, ecur - 5) : std::min((int)ebuf.size(), ecur + 5);
                    else ecur = std::clamp(ecur + (k.vk == VK_LEFT ? -1 : 1), 0, (int)ebuf.size());
                    return;
                }
                if (pointable()) {
                    beginPoint();
                    pointInEntryKey(k);
                    return;
                }
                commitEntry(k.vk == VK_LEFT ? -1 : 1, 0);
                return;
            case VK_UP:
            case VK_DOWN:
            case VK_PRIOR:
            case VK_NEXT:
            case VK_TAB:
                if (pointable() && k.vk != VK_TAB) {
                    beginPoint();
                    pointInEntryKey(k);
                    return;
                }
                if (k.vk == VK_TAB) eatChar = true;
                if (commitEntry(0, 0)) navKey(k);
                return;
            default: break;
        }
        if (k.vk == FK(2)) {  // VALUE/LABEL -> EDIT
            editMode = !editMode;
            return;
        }
        if (k.vk == FK(3) && isValue) {
            if (S().names.empty()) return;
            askName(U("Range names: "), [this](const std::u32string& n) {
                ebuf.insert(ecur, n);
                ecur += (int)n.size();
            });
            return;
        }
        if (k.vk == FK(4) && isValue) {
            absCycle();
            return;
        }
        if (k.vk == FK(9) && isValue) {  // the formula becomes its value
            std::string err;
            sheet::NodeP n = S().parse(S8(ebuf), err);
            if (!n) {
                A.beep();
                return;
            }
            sheet::Value v = S().eval(*n, curC(), curR());
            if (v.t == sheet::V_NUM) {
                char b[40];
                std::snprintf(b, sizeof b, "%.15g", v.n);
                ebuf = U(b);
            } else if (v.t == sheet::V_STR) ebuf = U("'") + U8(v.s);
            ecur = (int)ebuf.size();
            return;
        }
    }
    void entryChar(char32_t c) {
        if (vpoint) {
            // an operator ends pointing and goes on typing; '.' anchors
            if (c == U'.') {
                if (!vpAnch) {
                    vpAnch = true;
                    vpAc = vpC;
                    vpAr = vpR;
                } else {
                    std::swap(vpAc, vpC);
                    std::swap(vpAr, vpR);
                    moveTo(vpC, vpR);
                }
                updatePointText();
                return;
            }
            endPoint();
        }
        if (overtype && editMode && ecur < (int)ebuf.size()) ebuf[ecur++] = c;
        else ebuf.insert(ebuf.begin() + ecur++, c);
        if (ebuf.size() > 240) {
            ebuf.resize(240);
            ecur = std::min(ecur, 240);
            A.beep();
        }
    }
    // F4: $A$1 -> A$1 -> $A1 -> A1 on the address before the cursor
    void absCycle() {
        int e = ecur;
        int b = e;
        while (b > 0 && (std::isalnum((int)(ebuf[b - 1] < 128 ? ebuf[b - 1] : 0)) || ebuf[b - 1] == U'$')) --b;
        std::string t = S8(ebuf.substr(b, e - b));
        size_t p = 0;
        sheet::Ref r;
        if (t.empty() || !sheet::parseRef(t, p, r) || p != t.size()) {
            A.beep();
            return;
        }
        bool ac = r.absC, ar = r.absR;
        if (!ac && !ar) ac = ar = true;
        else if (ac && ar) ac = false;
        else if (!ac && ar) { ac = true; ar = false; }
        else ac = false;
        std::u32string nr = U8(sheet::cellName(r.col, r.row, ac, ar));
        ebuf.replace(b, e - b, nr);
        ecur = b + (int)nr.size();
    }

    // ---- POINT while typing a formula
    void beginPoint() {
        vpoint = true;
        vpStart = ebuf.size();
        vpAnch = false;
        vpC = curC();
        vpR = curR();
        origC = curC();
        origR = curR();
        updatePointText();
    }
    int origC = 0, origR = 0;
    void updatePointText() {
        if (!vpoint) return;
        vpC = curC();
        vpR = curR();
        std::string a = sheet::cellName(vpC, vpR);
        if (vpAnch) a = sheet::rangeName(Range(vpAc, vpAr, vpC, vpR));
        if (vpAnch && vpAc == vpC && vpAr == vpR) a = a + ".." + a;
        ebuf.resize(vpStart);
        ebuf += U8(a);
        ecur = (int)ebuf.size();
    }
    void endPoint() {
        vpoint = false;
        moveTo(origC, origR);
    }
    void pointInEntryKey(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE:  // drop the address, back to typing
                eatChar = true;
                if (vpAnch) {
                    vpAnch = false;
                    moveTo(vpAc, vpAr);
                    updatePointText();
                    return;
                }
                ebuf.resize(vpStart);
                ecur = (int)ebuf.size();
                endPoint();
                return;
            case VK_BACK:
                eatChar = true;
                ebuf.resize(vpStart);
                ecur = (int)ebuf.size();
                endPoint();
                return;
            case VK_RETURN:
                eatChar = true;
                commitEntry(0, 0);
                return;
            default: break;
        }
        if (k.vk == FK(4)) {
            absCycle();
            return;
        }
        if (k.vk == FK(3)) {
            if (S().names.empty()) return;
            askName(U("Range names: "), [this](const std::u32string& n) {
                ebuf.resize(vpStart);
                ebuf += n;
                ecur = (int)ebuf.size();
                endPoint();
            });
            return;
        }
        if (navKey(k)) {
            if (k.vk == VK_TAB) eatChar = true;
            return;
        }
    }

    // ============================================================ drawing the worksheet
    void drawPanes(Screen& s) {
        int top = (qp || sym) ? 2 : 3, bottom = H - 2;  // column border row .. last cell row
        int h = bottom - top + 1;
        if (split == 1) {
            int at = std::clamp(splitAt, top + 2, bottom - 1);
            layoutPane(0, 0, top, W, at - top);
            layoutPane(1, 0, at, W, bottom - at + 1);
        } else if (split == 2) {
            int at = std::clamp(splitAt, borderW() + 2, W - borderW() - 2);
            layoutPane(0, 0, top, at, h);
            layoutPane(1, at, top, W - at, h);
        } else layoutPane(0, 0, top, W, h);
        for (int p = 0; p < (split ? 2 : 1); ++p) {
            ensureVisible(p);
            int x0 = geo[p].x - borderW(), y0 = geo[p].y - 1;
            layoutPane(p, x0, y0, geo[p].w + borderW(), geo[p].h + 1);
            drawPane(s, p);
        }
    }
    void drawPane(Screen& s, int p) {
        const Sheet& sh = S();
        Geo& g = geo[p];
        int px = g.x - borderW();
        // column letters
        s.fill(g.x, g.y - 1, g.w, 1, U' ', cBorder);
        for (const ColPos& cp : g.cols) {
            std::string l = sheet::colName(cp.c);
            int lx = cp.x + (sh.colWidth(cp.c) - (int)l.size()) / 2;
            for (int i = 0; i < (int)l.size(); ++i)
                if (lx + i < cp.x + cp.w) s.put(lx + i, g.y - 1, (char32_t)l[i], cBorder);
        }
        bool pointing = (ra.on && ra.anchored) || (vpoint && vpAnch);
        Range hl;
        if (ra.on && ra.anchored) hl = Range(ra.ac, ra.ar, curC(), curR());
        if (vpoint && vpAnch) hl = Range(vpAc, vpAr, curC(), curR());
        int nTitle = 0;
        for (const ColPos& cp : g.cols)
            if (sh.titleCols && cp.c >= sh.titleC && cp.c < sh.titleC + sh.titleCols) ++nTitle;
        for (const auto& rp : g.rows) {
            int r = rp.first, y = rp.second;
            std::string num = std::to_string(r + 1);
            s.fill(px, y, borderW(), 1, U' ', cBorder);
            s.text(px, y, num.c_str(), cBorder, borderW());
            // the title columns and the scrolling columns are two runs of text
            auto run = [&](size_t from, size_t to) {
                if (from >= to) return;
                int c1 = g.cols[from].c, c2 = g.cols[to - 1].c;
                std::u32string t = U8(sh.rowText(r, c1, c2));
                int x = g.cols[from].x;
                int maxw = g.x + g.w - x;
                s.text(x, y, t, cText, maxw);
            };
            run(0, nTitle);
            run(nTitle, g.cols.size());
            for (const ColPos& cp : g.cols) {
                const sheet::Cell* cl = sh.get(cp.c, r);
                uint8_t at = 0;
                if (sh.protect && cl && !(cl->fmt & sheet::F_PROT)) at = cUnprot;
                bool isPtr = p == ap && cp.c == curC() && r == curR() && !helpOn;
                if ((pointing && hl.contains(cp.c, r)) || isPtr) at = cPointer;
                if (at)
                    for (int i = 0; i < cp.w; ++i) s.attr(cp.x + i, y, at);
            }
        }
        // the frame between two windows
        if (split == 2 && p == 1)
            for (int y = g.y - 1; y < g.y + g.h; ++y) s.put(px - 1 < 0 ? 0 : px - 1, y, U' ', cText);
    }

    std::u32string clockText() const {
        int clock = A.opt("lotus.clock", 0);
        if (clock == 2) return U"";
        if (clock == 3) return B.path.empty() ? U"" : fromW(fileNameOf(B.path));
        SYSTEMTIME t;
        GetLocalTime(&t);
        static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        char b[64];
        if (clock == 1) std::snprintf(b, sizeof b, "%02d/%02d/%02d %02d:%02d", t.wMonth, t.wDay, t.wYear % 100, t.wHour, t.wMinute);
        else {
            int h = t.wHour % 12 == 0 ? 12 : t.wHour % 12;
            std::snprintf(b, sizeof b, "%02d-%s-%02d  %02d:%02d %s", t.wDay, mon[t.wMonth - 1], t.wYear % 100, h, t.wMinute,
                          t.wHour < 12 ? "AM" : "PM");
        }
        return U(b);
    }

    void drawStatus(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cText);
        if (!errText.empty()) s.text(0, y, errText, cBright, W - 30);
        else if (!msg.empty() && !editing) s.text(0, y, fitMsg(msg, W - 30), cBright, W - 30);
        else s.text(0, y, clockText(), cText);
        std::vector<const char*> ind;
        if (endKey) ind.push_back("END");
        if (S().circular) ind.push_back("CIRC");
        if (S().needCalc) ind.push_back("CALC");
        if (A.capsLock()) ind.push_back("CAPS");
        if (editing && overtype) ind.push_back("OVR");
        if (!B.undo.empty()) ind.push_back("UNDO");
        int x = W;
        for (int i = (int)ind.size() - 1; i >= 0; --i) {
            int n = (int)std::strlen(ind[i]);
            x -= n + 1;
            s.text(x, y, ind[i], cMode);
        }
    }

    void drawControlPanel(Screen& s) {
        const Sheet& sh = S();
        // line 1: the current cell, its format, width, protection and contents; the mode at the right
        std::string m = mode();
        if (sym && m == "READY") m = typeName(SW().type);
        std::u32string mi = U(m.c_str());
        int mx = W - (int)mi.size() - 2;
        s.fill(mx, 0, (int)mi.size() + 2, 1, U' ', cMode);
        s.text(mx + 1, 0, mi, cMode);
        int c = curC(), r = curR();
        if (vpoint) { c = origC; r = origR; }
        if (ra.on) { c = ra.oc; r = ra.orr; }
        std::string l1 = sheet::cellName(c, r) + ": ";
        const sheet::Cell* cl = sh.get(c, r);
        if (cl) {
            std::string ft = sheet::formatTag(cl->fmt);
            if (!ft.empty()) l1 += ft + " ";
        }
        if (sh.width[c]) l1 += "[W" + std::to_string(sh.width[c]) + "] ";
        if (cl && !(cl->fmt & sheet::F_PROT)) l1 += "U ";
        if (!(editing && !vpoint) || true) l1 += sh.contents(c, r);
        s.text(0, 0, U8(l1), cText, mx - 1);
        // line 2 and 3
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, 1, cText, cText, W);
            return;
        }
        if (pk.on) {
            drawPick(s);
            return;
        }
        if (ra.on) {
            std::u32string t = ra.label;
            if (ra.typing) t += ra.typed;
            else if (ra.anchored) t += U8(sheet::rangeName(Range(ra.ac, ra.ar, curC(), curR())));
            else t += U8(sheet::cellName(curC(), curR()));
            if (ra.anchored && !ra.typing && ra.ac == curC() && ra.ar == curR()) t += U("..") + U8(sheet::cellName(curC(), curR()));
            s.text(0, 1, t, cText, W);
            s.curOn = true;
            s.curX = std::min(W - 1, (int)t.size());
            s.curY = 1;
            s.curBlock = false;
            return;
        }
        if (editing) {
            int room = W - 1;
            int scroll = std::max(0, ecur - room + 1);
            s.text(0, 1, ebuf.substr(std::min((size_t)scroll, ebuf.size())), cText, room);
            s.curOn = true;
            s.curX = ecur - scroll;
            s.curY = 1;
            s.curBlock = overtype;
            if (!msg.empty() && !sym) s.text(0, 2, fitMsg(msg, W), cBright, W);
            return;
        }
        if (!menus.empty()) {
            drawMenu(s);
            return;
        }
    }

    void drawMenu(Screen& s) {
        MenuT& m = menus.back();
        menuHits.clear();
        int x = 0, my = sym ? 0 : 1;  // Symphony's control panel is two lines: the menu takes both
        if (sym) s.fill(0, 0, std::max(0, W - 8), 2, U' ', cText);
        for (int i = 0; i < (int)m.items.size(); ++i) {
            const std::string& n = m.items[i].name;
            menuHits.push_back({x, i});
            if (i == m.sel) {
                s.text(x, my, n.c_str(), cMenuHi);
            } else s.text(x, my, n.c_str(), cText);
            x += (int)n.size() + 2;
        }
        const Item& it = m.items[m.sel];
        std::string d = it.desc;
        if (d.empty() && it.sub) {
            MenuT sm = it.sub();
            for (size_t i = 0; i < sm.items.size(); ++i) d += (i ? "  " : "") + sm.items[i].name;
        }
        s.text(0, my + 1, U8(d), cText, W);
    }

    void drawPick(Screen& s) {
        std::u32string t = pk.label + pk.prefix + pk.input;
        int py = sym ? 0 : 1;
        if (sym) s.fill(0, 0, std::max(0, W - 8), 2, U' ', cText);
        s.text(0, py, t, cText, W - (sym ? 8 : 0));
        s.curOn = true;
        s.curX = std::min(W - 1, (int)t.size());
        s.curY = py;
        s.curBlock = false;
        if (pk.items.empty()) {
            s.text(0, py + 1, pk.names ? "(no range names)" : "(no matching files)", cText);
            return;
        }
        int cw = 2;
        for (const auto& i : pk.items) cw = std::max(cw, (int)i.size() + 2);
        cw = std::max(cw, 14);
        int perLine = std::max(1, W / cw);
        int first = (pk.sel / perLine) * perLine;
        for (int i = 0; i < perLine && first + i < (int)pk.items.size(); ++i) {
            int k = first + i;
            s.text(i * cw, py + 1, pk.items[k], k == pk.sel && pk.input.empty() ? cMenuHi : cText, cw - 1);
        }
    }

    void drawStatusScreen(Screen& s) {
        const Sheet& sh = S();
        int bw = std::min(W - 2, 72), bh = 15, x = (W - bw) / 2, y = 4;
        s.fill(x, y, bw, bh, U' ', cText);
        s.box(x, y, bw, bh, cBright, false);
        std::vector<std::string> l;
        int n = 0;
        for (const auto& kv : sh.cells)
            if (kv.second.kind != sheet::C_EMPTY) ++n;
        l.push_back("Worksheet: " + std::to_string(n) + " cells in use; active area " + sheet::rangeName(sh.extent()));
        l.push_back("File: " + (B.path.empty() ? std::string("(not saved)") : toUtf8(fromW(B.path))));
        l.push_back("");
        l.push_back(std::string("Recalculation:  Natural, ") + (sh.autoCalc ? "Automatic" : "Manual"));
        l.push_back("Circular reference: " + std::string(sh.circular ? "Yes" : "(None)"));
        l.push_back("");
        std::string gf = sheet::formatTag(sh.globalFmt);
        l.push_back("Cell display:   Format " + gf + "   Label-Prefix " + std::string(1, sh.labelPrefix));
        l.push_back("                Column-Width " + std::to_string(sh.globalWidth));
        l.push_back(std::string("Zero suppression: ") + (sh.zeroBlank ? "On" : "Off"));
        l.push_back(std::string("Global protection: ") + (sh.protect ? "Enabled" : "Disabled"));
        l.push_back("Range names: " + std::to_string(sh.names.size()));
        l.push_back("");
        l.push_back("Press any key to continue");
        for (int i = 0; i < (int)l.size(); ++i) s.text(x + 2, y + 1 + i, U8(l[i]), cText, bw - 4);
    }

    void drawFileList(Screen& s) {
        s.text(0, 0, listTitle, cBright, W);
        s.text(W - 8, 0, " FILES ", cMode);
        for (int i = 0; i + 2 < H - 1 && listTop + i < (int)listLines.size(); ++i) s.text(0, 2 + i, listLines[listTop + i], cText, W);
        s.text(0, H - 1, "Esc or Enter returns;  Up/Down/PgUp/PgDn scroll", cText);
    }

    // ============================================================ help
    void drawHelp(Screen& s) {
        s.text(W - 7, 0, " HELP ", cMode);
        if (helpTopic < 0) {
            s.text(2, 1, "1-2-3 Help Index", cBright);
            int n = (int)(sizeof kTopicNames / sizeof *kTopicNames);
            for (int i = 0; i < n; ++i) s.text(4, 4 + i, kTopicNames[i], i == helpSel ? cMenuHi : cText);
            s.text(2, H - 2, "Up/Down choose a topic, Enter shows it;  Esc returns to the worksheet", cText, W - 4);
            return;
        }
        const char* const* t = kTopics[helpTopic];
        for (int i = 0; t[i] && 1 + i < H - 2; ++i) s.text(i == 0 ? 2 : 0, 1 + i, t[i], i == 0 ? cBright : cText, W);
        s.text(2, H - 2, "PgDn/PgUp: next/previous topic   Backspace or F1: Help Index   Esc: worksheet", cText, W - 4);
    }
    void helpKey(const Key& k) {
        int n = (int)(sizeof kTopicNames / sizeof *kTopicNames);
        if (k.vk == VK_ESCAPE) {
            helpOn = false;
            return;
        }
        if (helpTopic >= 0) {
            if (k.vk == VK_BACK || k.vk == FK(1)) helpTopic = -1;
            else if (k.vk == VK_NEXT || k.vk == VK_DOWN) helpTopic = (helpTopic + 1) % n;
            else if (k.vk == VK_PRIOR || k.vk == VK_UP) helpTopic = (helpTopic + n - 1) % n;
            return;
        }
        if (k.vk == VK_UP) helpSel = (helpSel + n - 1) % n;
        else if (k.vk == VK_DOWN) helpSel = (helpSel + 1) % n;
        else if (k.vk == VK_RETURN) helpTopic = helpSel;
    }

    // ============================================================ text prompts
    void askL(const char* label, const std::u32string& def, std::function<void(const std::u32string&)> cb) {
        size_t depth = menus.size();
        ask(U(label), def, [this, cb, depth](const std::u32string& v) {
            cb(v);
            afterPrompt(depth);
        });
    }
    void askNum(const char* label, double def, double lo, double hi, std::function<void(double)> cb) {
        char b[40];
        std::snprintf(b, sizeof b, "%.15g", def);
        askL(label, U(b), [this, lo, hi, cb](const std::u32string& v) {
            std::string t = S8(v);
            std::string err;
            sheet::NodeP n = S().parse(t, err);  // 1-2-3 takes a formula here too
            sheet::Value val;
            if (n) val = S().eval(*n, curC(), curR());
            if (!n || val.t != sheet::V_NUM || val.n < lo || val.n > hi) {
                error("Invalid number");
                return;
            }
            cb(val.n);
        });
    }
    void promptKeyL(const Key& k) {
        bool wasText = pr.type == Prompt::TEXT;
        size_t depth = menus.size();
        if (k.vk == VK_ESCAPE && wasText) {  // back to the menu that asked
            pr = Prompt{};
            eatChar = true;
            (void)depth;
            return;
        }
        promptKey(k);
    }

    // ============================================================ range prompts (POINT mode)
    void askRange(const char* label, bool anchored, std::function<void(const Range&)> cb, const Range* def = nullptr) {
        ra = RangeAsk{};
        ra.on = true;
        ra.label = U(label);
        ra.oc = curC();
        ra.orr = curR();
        ra.depth = menus.size();
        ra.done = std::move(cb);
        if (def) {
            ra.anchored = true;
            ra.ac = def->c1;
            ra.ar = def->r1;
            moveTo(def->c2, def->r2);
        } else if (anchored) {
            ra.anchored = true;
            ra.ac = curC();
            ra.ar = curR();
        }
    }
    void finishRange(const Range& r) {
        auto cb = ra.done;
        size_t depth = ra.depth;
        int oc = ra.oc, orr = ra.orr;
        ra = RangeAsk{};
        moveTo(oc, orr);
        if (cb) cb(r);
        afterPrompt(depth);
    }
    void rangeKey(const Key& k) {
        switch (k.vk) {
            case VK_RETURN: {
                eatChar = true;
                Range r;
                if (ra.typing) {
                    if (!S().rangeOf(S8(ra.typed), r)) {
                        error("Invalid cell or range address");
                        return;
                    }
                } else if (ra.anchored) r = Range(ra.ac, ra.ar, curC(), curR());
                else r = Range(curC(), curR(), curC(), curR());
                finishRange(r);
                return;
            }
            case VK_ESCAPE:
                eatChar = true;
                if (ra.typing) {
                    ra.typing = false;
                    ra.typed.clear();
                } else if (ra.anchored) {
                    ra.anchored = false;
                    moveTo(ra.ac, ra.ar);
                } else {
                    int oc = ra.oc, orr = ra.orr;
                    ra = RangeAsk{};
                    moveTo(oc, orr);
                }
                return;
            case VK_BACK:
                eatChar = true;
                if (ra.typing) {
                    if (!ra.typed.empty()) ra.typed.pop_back();
                    if (ra.typed.empty()) ra.typing = false;
                } else {
                    ra.anchored = false;
                    moveTo(ra.oc, ra.orr);
                }
                return;
            default: break;
        }
        if (k.vk == FK(3)) {
            if (S().names.empty()) {
                A.beep();
                return;
            }
            RangeAsk keep = ra;
            ra.on = false;
            askName(U("Range names: "), [this, keep](const std::u32string& n) {
                ra = keep;
                Range r;
                if (S().rangeOf(S8(n), r)) finishRange(r);
            });
            pk.depth = 1000000;  // the range prompt finishes the command
            return;
        }
        if (navKey(k)) {
            ra.typing = false;
            ra.typed.clear();
            if (k.vk == VK_TAB) eatChar = true;
        }
    }
    void rangeChar(char32_t c) {
        if (c == U'.' && !ra.typing) {
            if (!ra.anchored) {
                ra.anchored = true;
                ra.ac = curC();
                ra.ar = curR();
            } else {  // move the free corner round the range
                int nc = ra.ac, nr = curR();
                ra.ac = curC();
                moveTo(nc, nr);
            }
            return;
        }
        ra.typing = true;
        ra.typed.push_back(c);
    }

    // ============================================================ list prompts (files, names)
    void askPick(const std::u32string& label, const std::u32string& prefix, std::vector<std::u32string> items,
                 const std::u32string& input, bool names, std::function<void(const std::u32string&)> cb) {
        pk = Pick{};
        pk.on = true;
        pk.label = label;
        pk.prefix = prefix;
        pk.items = std::move(items);
        pk.input = input;
        pk.fresh = !input.empty();
        pk.names = names;
        pk.depth = menus.size();
        pk.done = std::move(cb);
    }
    void askName(const std::u32string& label, std::function<void(const std::u32string&)> cb) {
        std::vector<std::u32string> v;
        for (const auto& n : S().names) v.push_back(U8(n.name));
        std::sort(v.begin(), v.end());
        askPick(label, U"", v, U"", true, cb);
    }
    void pickKey(const Key& k) {
        int n = (int)pk.items.size();
        int cw = 14;
        for (const auto& i : pk.items) cw = std::max(cw, (int)i.size() + 2);
        int perLine = std::max(1, W / cw);
        switch (k.vk) {
            case VK_LEFT: if (n) pk.sel = (pk.sel + n - 1) % n; pk.input.clear(); return;
            case VK_RIGHT: if (n) pk.sel = (pk.sel + 1) % n; pk.input.clear(); return;
            case VK_UP: pk.sel = std::max(0, pk.sel - perLine); pk.input.clear(); return;
            case VK_DOWN: if (n) pk.sel = std::min(n - 1, pk.sel + perLine); pk.input.clear(); return;
            case VK_HOME: pk.sel = 0; return;
            case VK_END: pk.sel = std::max(0, n - 1); return;
            case VK_BACK:
                eatChar = true;
                if (pk.fresh) pk.input.clear();
                pk.fresh = false;
                if (!pk.input.empty()) pk.input.pop_back();
                return;
            case VK_ESCAPE:
                eatChar = true;
                if (!pk.input.empty()) pk.input.clear();
                else pk = Pick{};
                return;
            case VK_RETURN: {
                eatChar = true;
                std::u32string v = !pk.input.empty() ? pk.input : (n ? pk.items[pk.sel] : U"");
                if (v.empty()) return;
                auto cb = pk.done;
                size_t depth = pk.depth;
                pk = Pick{};
                if (cb) cb(v);
                afterPrompt(depth);
                return;
            }
            default: break;
        }
        if (k.vk == FK(3) && !pk.names) {  // full screen list of the files
            listTitle = pk.label + pk.prefix;
            listLines = pk.items;
            listTop = 0;
            listOn = true;
        }
    }

    // a file name: the directory, the files matching the patterns, and a name to type
    void pickFile(const char* label, std::vector<std::wstring> patterns, const std::wstring& def,
                  std::function<void(const std::wstring&)> cb) {
        std::wstring dir = B.path.empty() ? A.cwd() : dirOf(B.path);  // where the worksheet came from
        if (dir.empty() || !isDir(dir)) dir = A.cwd();
        while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
        std::vector<std::u32string> items;
        for (const auto& pat : patterns)
            for (const DirEntry& d : listDir(dir, pat))
                if (!d.dir) items.push_back(fromW(d.name));
        std::sort(items.begin(), items.end());
        items.erase(std::unique(items.begin(), items.end()), items.end());
        std::wstring dflt = def;
        std::wstring defExt = patterns.empty() ? L"" : patterns[0].substr(1);
        std::wstring base = dir.back() == L'\\' ? dir : dir + L"\\";
        askPick(U(label), fromW(base), items, fromW(dflt), false, [this, base, defExt, cb](const std::u32string& v) {
            std::wstring p = toW(v);
            if (p.find(L':') == std::wstring::npos && (p.empty() || (p[0] != L'\\' && p[0] != L'/'))) p = base + p;
            if (extOf(p).empty() && !defExt.empty() && defExt != L".*") p += defExt;
            cb(p);
        });
    }

    // ============================================================ menus
    static Item it(const char* n, const char* d, std::function<void()> a) { return Item{n, d, std::move(a), nullptr}; }
    static Item sub(const char* n, std::function<MenuT()> b, const char* d = "") { return Item{n, d, nullptr, std::move(b)}; }
    void openMenu(MenuT m) {
        menus.push_back(std::move(m));
    }
    void menuKey(const Key& k) {
        if (qp) {
            qpMenuKey(k);
            return;
        }
        MenuT& m = menus.back();
        int n = (int)m.items.size();
        switch (k.vk) {
            case VK_LEFT: m.sel = (m.sel + n - 1) % n; return;
            case VK_RIGHT:
            case VK_SPACE: m.sel = (m.sel + 1) % n; eatChar = k.vk == VK_SPACE; return;
            case VK_HOME: m.sel = 0; return;
            case VK_END: m.sel = n - 1; return;
            case VK_ESCAPE:
                eatChar = true;
                menus.pop_back();
                return;
            case VK_RETURN:
                eatChar = true;
                choose(m.sel);
                return;
            default: break;
        }
        if (k.vk == FK(1)) {
            helpOn = true;
            helpTopic = 5;
        }
    }
    void menuChar(char32_t c) {
        if (qp) {
            qpMenuChar(c);
            return;
        }
        MenuT& m = menus.back();
        char32_t u = upc(c);
        for (int i = 0; i < (int)m.items.size(); ++i)
            if (!m.items[i].name.empty() && upc((char32_t)(unsigned char)m.items[i].name[0]) == u) {
                m.sel = i;
                choose(i);
                return;
            }
        A.beep();
    }
    void choose(int i) {
        Item item = menus.back().items[i];
        size_t depth = menus.size();
        if (item.sub) {
            openMenu(item.sub());
            return;
        }
        if (item.act) item.act();
        afterPrompt(depth);
    }
    // a "No  Yes" question as 1-2-3 asks it
    MenuT noYes(const char* noDesc, const char* yesDesc, std::function<void()> yes) {
        MenuT m;
        m.items = {it("No", noDesc, [] {}), it("Yes", yesDesc, std::move(yes))};
        return m;
    }

    // ============================================================ the command tree
    MenuT mainMenu() {
        MenuT m;
        m.items = {
            sub("Worksheet", [this] { return worksheetMenu(); }),
            sub("Range", [this] { return rangeMenu(); }),
            it("Copy", "Copy a cell or range of cells", [this] { copyMove(false); }),
            it("Move", "Move a cell or range of cells", [this] { copyMove(true); }),
            sub("File", [this] { return fileMenu(); }),
            sub("Print", [this] { return printTargetMenu(); }),
            it("Graph", "Create a graph", [this] { openMenu(graphMenu()); }),
            sub("Data", [this] { return dataMenu(); }),
            it("System", "Leave 1-2-3 temporarily and use operating system", [this] {
                A.runCommand(L"echo (Type EXIT and press ENTER to return to 1-2-3)");
            }),
            sub("Quit", [this] { return quitMenu(); }, "End 1-2-3 session (Have you saved your work?)"),
        };
        return m;
    }

    // ---------------------------------------------------------------- /Copy, /Move
    void copyMove(bool move) {
        askRange(move ? "Enter range to move FROM: " : "Enter range to copy FROM: ", true, [this, move](const Range& from) {
            askRange(move ? "Enter range to move TO: " : "Enter range to copy TO: ", false, [this, move, from](const Range& to) {
                pushUndo();
                if (move) S().move(from, to.c1, to.r1);
                else S().copyTo(from, to);
                touch();
            });
        });
    }

    // ---------------------------------------------------------------- /Worksheet
    MenuT worksheetMenu() {
        MenuT m;
        m.items = {
            sub("Global", [this] { return globalMenu(); }),
            sub("Insert", [this] { return insDelMenu(false); }),
            sub("Delete", [this] { return insDelMenu(true); }),
            sub("Column", [this] { return columnMenu(); }),
            sub("Erase", [this] {
                return noYes("Do not erase the worksheet; return to READY mode", "Erase the entire worksheet from memory", [this] {
                    pushUndo();
                    S().clear();
                    B.path.clear();
                    B.dirty = false;
                    pane[0] = pane[1] = Pane{};
                    split = 0;
                    ap = 0;
                });
            }, "Erase the entire worksheet from memory"),
            sub("Titles", [this] { return titlesMenu(); }),
            sub("Window", [this] { return windowMenu(); }),
            it("Status", "Display worksheet settings", [this] { statOn = true; }),
            it("Page", "Insert a page break above the cell pointer", [this] {
                pushUndo();
                S().insertRows(curR(), 1);
                sheet::Cell& c = S().at(curC(), curR());
                c.kind = sheet::C_LABEL;
                c.prefix = '|';
                c.text = "::";
                touch();
            }),
        };
        return m;
    }
    MenuT globalMenu() {
        MenuT m;
        m.items = {
            sub("Format", [this] { return formatMenu(true); }),
            sub("Label-Prefix", [this] {
                MenuT l;
                auto set = [this](char p) { return [this, p] { S().labelPrefix = p; touch(); }; };
                l.items = {it("Left", "Left-align labels in cells", set('\'')), it("Right", "Right-align labels in cells", set('"')),
                           it("Center", "Center labels in cells", set('^'))};
                return l;
            }),
            it("Column-Width", "Set default column width", [this] {
                askNum("Enter global column width (1..240): ", S().globalWidth, 1, 240, [this](double v) {
                    S().globalWidth = (int)v;
                    touch();
                });
            }),
            sub("Recalculation", [this] {
                MenuT r;
                r.items = {
                    it("Natural", "Recalculate in natural order", [] {}),
                    it("Columnwise", "Recalculate column by column (natural order is used)", [] {}),
                    it("Rowwise", "Recalculate row by row (natural order is used)", [] {}),
                    it("Automatic", "Recalculate whenever a cell changes", [this] { S().autoCalc = true; S().recalc(); touch(); }),
                    it("Manual", "Recalculate only when F9 (CALC) is pressed", [this] { S().autoCalc = false; touch(); }),
                    it("Iteration", "Specify number of recalculation passes (one is used)", [] {}),
                };
                return r;
            }),
            sub("Protection", [this] {
                MenuT p;
                p.items = {it("Enable", "Turn worksheet protection on", [this] { S().protect = true; touch(); }),
                           it("Disable", "Turn worksheet protection off", [this] { S().protect = false; touch(); })};
                return p;
            }),
            sub("Default", [this] { return defaultMenu(); }),
            sub("Zero", [this] {
                MenuT z;
                z.items = {it("No", "Display zeros as 0", [this] { S().zeroBlank = false; touch(); }),
                           it("Yes", "Display zeros as blanks", [this] { S().zeroBlank = true; touch(); })};
                return z;
            }),
        };
        return m;
    }
    MenuT defaultMenu() {
        MenuT m;
        m.sticky = true;
        m.items = {
            sub("Printer", [this] {
                MenuT p;
                p.items = {
                    it("Left", "Default left margin", [this] { askNum("Default left margin (0..240): ", S().print.left, 0, 240, [this](double v) { S().print.left = (int)v; }); }),
                    it("Right", "Default right margin", [this] { askNum("Default right margin (0..240): ", S().print.right, 0, 240, [this](double v) { S().print.right = (int)v; }); }),
                    it("Top", "Default top margin", [this] { askNum("Default top margin (0..32): ", S().print.top, 0, 32, [this](double v) { S().print.top = (int)v; }); }),
                    it("Bottom", "Default bottom margin", [this] { askNum("Default bottom margin (0..32): ", S().print.bottom, 0, 32, [this](double v) { S().print.bottom = (int)v; }); }),
                    it("Pg-Length", "Default lines per page", [this] { askNum("Default page length (10..100): ", S().print.pageLen, 10, 100, [this](double v) { S().print.pageLen = (int)v; }); }),
                };
                return p;
            }),
            it("Directory", "Specify default directory", [this] {
                askL("Enter default directory: ", fromW(A.cwd()), [this](const std::u32string& v) {
                    std::wstring d = A.fullPath(toW(v));
                    if (!isDir(d)) error("Directory does not exist");
                    else A.setCwd(d);
                });
            }),
            it("Status", "Display default settings", [this] { statOn = true; }),
            it("Update", "Save current global defaults", [this] { A.saveSettings(); say(U("Defaults saved")); }),
            sub("Other", [this] {
                MenuT o;
                o.items = {
                    sub("Clock", [this] {
                        MenuT c;
                        auto set = [this](int v) { return [this, v] { A.setOpt("lotus.clock", v); }; };
                        c.items = {it("Standard", "Display date and time as DD-MMM-YY HH:MM AM/PM", set(0)),
                                   it("International", "Display date and time as MM/DD/YY HH:MM", set(1)),
                                   it("None", "Do not display the date and time", set(2)),
                                   it("Filename", "Display the name of the current file", set(3))};
                        return c;
                    }),
                    sub("Screen", [this] {
                        MenuT c;
                        auto set = [this](int v) { return [this, v] { A.setOpt("lotus.screen", v); }; };
                        c.items = {it("Color", "Colour display: cyan borders and cell pointer", set(0)),
                                   it("Monochrome", "Monochrome display: reverse-video borders", set(1)),
                                   it("Blue", "White on blue, as Release 2.3 and 2.4", set(2))};
                        return c;
                    }),
                };
                return o;
            }),
            it("Quit", "Return to READY mode", [this] { menus.pop_back(); }),
        };
        return m;
    }
    MenuT formatMenu(bool global) {
        MenuT m;
        auto apply = [this, global](uint8_t f) {
            if (global) {
                S().globalFmt = f;
                touch();
                return;
            }
            askRange("Enter range to format: ", true, [this, f](const Range& r) {
                if (protectedRange(r)) return;
                pushUndo();
                S().formatRange(r, f);
                touch();
            });
        };
        auto dec = [this, apply](uint8_t type) {
            return [this, apply, type] {
                askNum("Enter number of decimal places (0..15): ", 2, 0, 15, [apply, type](double v) { apply((uint8_t)(type | (int)v)); });
            };
        };
        m.items = {
            it("Fixed", "Fixed number of decimal places (x.xx)", dec(sheet::F_FIXED)),
            it("Scientific", "Exponential notation (x.xxE+xx)", dec(sheet::F_SCI)),
            it("Currency", "Currency format ($x,xxx.xx)", dec(sheet::F_CURRENCY)),
            it(",", "Comma format (x,xxx.xx)", dec(sheet::F_COMMA)),
            it("General", "Standard format (x.xx or x.xxEn)", [apply] { apply(sheet::F_GENERAL); }),
            it("+/-", "Horizontal bar graph format (+++ or ---)", [apply] { apply(sheet::F_PLUSMINUS); }),
            it("Percent", "Percent format (x.xx%)", dec(sheet::F_PERCENT)),
            sub("Date", [this, apply] {
                MenuT d;
                d.items = {
                    it("1", "(DD-MMM-YY)", [apply] { apply(sheet::F_D1); }),
                    it("2", "(DD-MMM)", [apply] { apply(sheet::F_D2); }),
                    it("3", "(MMM-YY)", [apply] { apply(sheet::F_D3); }),
                    it("4", "(Long Intn'l)  MM/DD/YY", [apply] { apply(sheet::F_D4); }),
                    it("5", "(Short Intn'l)  MM/DD", [apply] { apply(sheet::F_D5); }),
                    sub("Time", [apply] {
                        MenuT t;
                        t.items = {it("1", "(HH:MM:SS AM/PM)", [apply] { apply(sheet::F_D6); }),
                                   it("2", "(HH:MM AM/PM)", [apply] { apply(sheet::F_D7); }),
                                   it("3", "(Long Intn'l)  HH:MM:SS (24 hour)", [apply] { apply(sheet::F_D8); }),
                                   it("4", "(Short Intn'l)  HH:MM (24 hour)", [apply] { apply(sheet::F_D9); })};
                        return t;
                    }),
                };
                return d;
            }),
            it("Text", "Display formulas instead of values", [apply] { apply(sheet::F_TEXT); }),
            it("Hidden", "Do not display cell contents", [apply] { apply(sheet::F_HIDDEN); }),
        };
        if (!global) m.items.push_back(it("Reset", "Return the format to the global format", [apply] { apply(sheet::F_DEFAULT); }));
        return m;
    }
    MenuT insDelMenu(bool del) {
        MenuT m;
        auto go = [this, del](bool cols) {
            return [this, del, cols] {
                const char* l = del ? (cols ? "Enter range of columns to delete: " : "Enter range of rows to delete: ")
                                    : (cols ? "Enter column insert range: " : "Enter row insert range: ");
                askRange(l, true, [this, del, cols](const Range& r) {
                    if (del && protectedRange(cols ? Range(r.c1, 0, r.c2, sheet::MAXROW - 1) : Range(0, r.r1, sheet::MAXCOL - 1, r.r2)))
                        return;
                    pushUndo();
                    if (cols) del ? S().deleteCols(r.c1, r.cols()) : S().insertCols(r.c1, r.cols());
                    else del ? S().deleteRows(r.r1, r.rows()) : S().insertRows(r.r1, r.rows());
                    touch();
                });
            };
        };
        m.items = {it("Column", del ? "Delete one or more entire columns" : "Insert one or more blank columns to the left of the cell pointer", go(true)),
                   it("Row", del ? "Delete one or more entire rows" : "Insert one or more blank rows above the cell pointer", go(false))};
        return m;
    }
    MenuT columnMenu() {
        MenuT m;
        m.items = {
            it("Set-Width", "Specify width for current column", [this] {
                int c = curC();
                askNum("Enter column width (1..240): ", S().colWidth(c) ? S().colWidth(c) : S().globalWidth, 1, 240, [this, c](double v) {
                    pushUndo();
                    S().setWidth(c, (int)v);
                    touch();
                });
            }),
            it("Reset-Width", "Return current column to global width", [this] {
                pushUndo();
                S().setWidth(curC(), 0);
                touch();
            }),
            it("Hide", "Hide one or more columns", [this] {
                askRange("Specify column to hide: ", true, [this](const Range& r) {
                    pushUndo();
                    for (int c = r.c1; c <= r.c2; ++c) S().hidden[c] = true;
                    touch();
                    if (S().hidden[curC()]) moveTo(std::min(sheet::MAXCOL - 1, r.c2 + 1), curR());
                });
            }),
            it("Display", "Redisplay one or more hidden columns", [this] {
                bool any = false;
                for (bool h : S().hidden) any = any || h;
                if (!any) {
                    error("No hidden columns");
                    return;
                }
                askRange("Specify hidden columns to redisplay: ", true, [this](const Range& r) {
                    pushUndo();
                    for (int c = r.c1; c <= r.c2; ++c) S().hidden[c] = false;
                    touch();
                });
            }),
        };
        return m;
    }

    MenuT titlesMenu() {
        MenuT m;
        auto set = [this](bool rows, bool cols) {
            return [this, rows, cols] {
                Pane& p = pane[ap];
                if (rows) {
                    if (p.curR == p.top) { error("Titles: move the cell pointer below the title rows"); return; }
                    S().titleR = p.top;
                    S().titleRows = p.curR - p.top;
                }
                if (cols) {
                    if (p.curC == p.left) { error("Titles: move the cell pointer right of the title columns"); return; }
                    S().titleC = p.left;
                    S().titleCols = p.curC - p.left;
                }
                touch();
            };
        };
        m.items = {it("Both", "Freeze all rows and columns above and to the left of the cell pointer", set(true, true)),
                   it("Horizontal", "Freeze all rows above the cell pointer", set(true, false)),
                   it("Vertical", "Freeze all columns to the left of the cell pointer", set(false, true)),
                   it("Clear", "Unfreeze all title rows and columns", [this] {
                       S().titleRows = S().titleCols = 0;
                       touch();
                   })};
        return m;
    }
    MenuT windowMenu() {
        MenuT m;
        m.items = {
            it("Horizontal", "Split the screen horizontally at the current row", [this] {
                int y = -1;
                for (const auto& rp : geo[ap].rows)
                    if (rp.first == curR()) y = rp.second;
                if (y < 6 || split) { error("Cannot split the window here"); return; }
                split = 1;
                splitAt = y;
                pane[1] = pane[0];
                ap = 0;
            }),
            it("Vertical", "Split the screen vertically at the current column", [this] {
                int x = -1;
                for (const auto& cp : geo[ap].cols)
                    if (cp.c == curC()) x = cp.x;
                if (x < borderW() + 4 || split) { error("Cannot split the window here"); return; }
                split = 2;
                splitAt = x;
                pane[1] = pane[0];
                ap = 0;
            }),
            it("Sync", "Synchronize scrolling in windows", [this] { sync = true; }),
            it("Unsync", "Scroll windows independently", [this] { sync = false; }),
            it("Clear", "Return to full screen", [this] {
                if (split) pane[0] = pane[ap];
                split = 0;
                ap = 0;
                syncSheet();
            }),
        };
        return m;
    }

    // ---------------------------------------------------------------- /Range
    MenuT rangeMenu() {
        MenuT m;
        m.items = {
            sub("Format", [this] { return formatMenu(false); }),
            sub("Label", [this] {
                MenuT l;
                auto set = [this](char p) {
                    return [this, p] {
                        askRange("Enter range of labels: ", true, [this, p](const Range& r) {
                            pushUndo();
                            S().labelRange(r, p);
                            touch();
                        });
                    };
                };
                l.items = {it("Left", "Left-align labels in cells", set('\'')), it("Right", "Right-align labels in cells", set('"')),
                           it("Center", "Center labels in cells", set('^'))};
                return l;
            }),
            it("Erase", "Erase a cell or range of cells", [this] {
                askRange("Enter range to erase: ", true, [this](const Range& r) {
                    if (protectedRange(r)) return;
                    pushUndo();
                    S().eraseRange(r);
                    touch();
                });
            }),
            sub("Name", [this] { return nameMenu(); }),
            it("Justify", "Fill a column of long labels into a block of the given width", [this] { justify(); }),
            it("Protect", "Prevent changes to a range when protection is enabled", [this] {
                askRange("Enter range to protect: ", true, [this](const Range& r) {
                    pushUndo();
                    S().protectRange(r, true);
                    touch();
                });
            }),
            it("Unprotect", "Allow changes to a range when protection is enabled", [this] {
                askRange("Enter range to unprotect: ", true, [this](const Range& r) {
                    pushUndo();
                    S().protectRange(r, false);
                    touch();
                });
            }),
            it("Value", "Copy a range, converting formulas to values", [this] {
                askRange("Enter range to copy FROM: ", true, [this](const Range& from) {
                    askRange("Enter range to copy TO: ", false, [this, from](const Range& to) {
                        pushUndo();
                        S().valuesOf(from, to.c1, to.r1);
                        touch();
                    });
                });
            }),
            it("Transpose", "Copy a range, switching columns and rows", [this] {
                askRange("Enter range to copy FROM: ", true, [this](const Range& from) {
                    askRange("Enter range to copy TO: ", false, [this, from](const Range& to) {
                        pushUndo();
                        S().transpose(from, to.c1, to.r1);
                        touch();
                    });
                });
            }),
        };
        return m;
    }
    // /Range Justify: the labels of a column re-wrapped to the width of the range
    void justify() {
        askRange("Enter justify range: ", true, [this](const Range& r) {
            int width = 0;
            for (int c = r.c1; c <= r.c2; ++c) width += S().colWidth(c);
            width = std::max(width, 1);
            std::string text;
            int last = r.r1;
            for (int rr = r.r1; rr < sheet::MAXROW; ++rr) {
                const sheet::Cell* cl = S().get(r.c1, rr);
                if (!cl || cl->kind != sheet::C_LABEL) break;
                if (r.rows() > 1 && rr > r.r2) break;
                text += (text.empty() ? "" : " ") + cl->text;
                last = rr;
            }
            if (text.empty()) {
                error("Justify: the first cell must hold a label");
                return;
            }
            std::vector<std::string> lines;
            std::string cur;
            size_t a = 0;
            while (a < text.size()) {
                size_t b = text.find(' ', a);
                std::string w = text.substr(a, b == std::string::npos ? std::string::npos : b - a);
                a = b == std::string::npos ? text.size() : b + 1;
                if (w.empty()) continue;
                if (!cur.empty() && sheet::utf8Len(cur) + 1 + sheet::utf8Len(w) > width) {
                    lines.push_back(cur);
                    cur.clear();
                }
                cur += (cur.empty() ? "" : " ") + w;
            }
            if (!cur.empty()) lines.push_back(cur);
            pushUndo();
            for (int rr = r.r1; rr <= last; ++rr) S().erase(r.c1, rr);
            for (size_t i = 0; i < lines.size() && r.r1 + (int)i < sheet::MAXROW; ++i) {
                sheet::Cell& c = S().at(r.c1, r.r1 + (int)i);
                c.kind = sheet::C_LABEL;
                c.prefix = '\'';
                c.text = lines[i];
            }
            S().changed();
            touch();
        });
    }
    // a name in formulas becomes the address it stood for (before /Range Name Delete or Reset)
    static sheet::NodeP unname(const sheet::NodeP& n, const std::string& name, const Range& r) {
        auto o = std::make_shared<sheet::Node>(*n);
        if (o->op == sheet::N_NAME && (name.empty() || o->str == name)) {
            if (r.c1 == r.c2 && r.r1 == r.r2) {
                o->op = sheet::N_REF;
                o->a.col = r.c1;
                o->a.row = r.r1;
            } else {
                o->op = sheet::N_RANGE;
                o->a.col = r.c1;
                o->a.row = r.r1;
                o->b.col = r.c2;
                o->b.row = r.r2;
            }
            o->a.absC = o->a.absR = o->b.absC = o->b.absR = false;
        }
        for (auto& k : o->kids) k = unname(k, name, r);
        return o;
    }
    void dropName(const std::string& name) {
        int i = S().findName(name);
        if (i < 0) return;
        Range r = S().names[i].r;
        for (auto& kv : S().cells)
            if (kv.second.kind == sheet::C_FORMULA) kv.second.expr = unname(kv.second.expr, S().names[i].name, r);
        S().names.erase(S().names.begin() + i);
    }
    MenuT nameMenu() {
        MenuT m;
        m.items = {
            it("Create", "Create or modify a range name", [this] {
                askL("Enter name: ", U"", [this](const std::u32string& v) {
                    std::string n = S8(upper32(v));
                    while (!n.empty() && n.back() == ' ') n.pop_back();
                    Range dummy;
                    size_t p = 0;
                    sheet::Ref rf;
                    bool isAddr = sheet::parseRef(n, p, rf) && p == n.size();
                    if (n.empty() || n.size() > 15 || isAddr || n.find_first_of("+-*/^&(),.@#$<>=;\" ") != std::string::npos) {
                        error("Invalid range name");
                        return;
                    }
                    int i = S().findName(n);
                    Range def = i >= 0 ? S().names[i].r : Range(curC(), curR(), curC(), curR());
                    askRange("Enter range: ", true, [this, n](const Range& r) {
                        pushUndo();
                        int j = S().findName(n);
                        if (j >= 0) S().names[j].r = r;
                        else S().names.push_back({n, r});
                        S().changed();
                        touch();
                    }, i >= 0 ? &def : nullptr);
                });
            }),
            it("Delete", "Delete a range name", [this] {
                askName(U("Enter name to delete: "), [this](const std::u32string& v) {
                    if (S().findName(S8(v)) < 0) {
                        error("Range name does not exist");
                        return;
                    }
                    pushUndo();
                    dropName(S8(upper32(v)));
                    S().changed();
                    touch();
                });
            }),
            sub("Labels", [this] {
                MenuT l;
                auto go = [this](int dc, int dr) {
                    return [this, dc, dr] {
                        askRange("Enter label range: ", true, [this, dc, dr](const Range& r) {
                            pushUndo();
                            for (int c = r.c1; c <= r.c2; ++c)
                                for (int rr = r.r1; rr <= r.r2; ++rr) {
                                    const sheet::Cell* cl = S().get(c, rr);
                                    if (!cl || cl->kind != sheet::C_LABEL) continue;
                                    std::string n = S8(upper32(U8(cl->text))).substr(0, 15);
                                    int tc = c + dc, tr = rr + dr;
                                    if (n.empty() || tc < 0 || tr < 0) continue;
                                    int j = S().findName(n);
                                    Range t(tc, tr, tc, tr);
                                    if (j >= 0) S().names[j].r = t;
                                    else S().names.push_back({n, t});
                                }
                            S().changed();
                            touch();
                        });
                    };
                };
                l.items = {it("Right", "Each label in range names the cell to its right", go(1, 0)),
                           it("Down", "Each label in range names the cell below it", go(0, 1)),
                           it("Left", "Each label in range names the cell to its left", go(-1, 0)),
                           it("Up", "Each label in range names the cell above it", go(0, -1))};
                return l;
            }),
            sub("Reset", [this] {
                return noYes("Keep all range names", "Delete all range names", [this] {
                    pushUndo();
                    while (!S().names.empty()) dropName(S().names[0].name);
                    S().changed();
                    touch();
                });
            }, "Delete all range names"),
            it("Table", "Create a table of range names", [this] {
                askRange("Enter range for table: ", false, [this](const Range& r) {
                    pushUndo();
                    std::vector<sheet::NamedRange> v = S().names;
                    std::sort(v.begin(), v.end(), [](const sheet::NamedRange& a, const sheet::NamedRange& b) { return a.name < b.name; });
                    for (size_t i = 0; i < v.size() && r.r1 + (int)i < sheet::MAXROW; ++i) {
                        std::string e;
                        S().enter(r.c1, r.r1 + (int)i, "'" + v[i].name, e);
                        S().enter(std::min(sheet::MAXCOL - 1, r.c1 + 1), r.r1 + (int)i, "'" + sheet::rangeName(v[i].r), e);
                    }
                    touch();
                });
            }),
        };
        return m;
    }

    // ---------------------------------------------------------------- /File
    static bool readAll(const std::wstring& p, std::string& out) {
        FILE* f = _wfopen(p.c_str(), L"rb");
        if (!f) return false;
        char buf[65536];
        size_t n;
        out.clear();
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
        return true;
    }
    static bool writeAll(const std::wstring& p, const std::string& d) {
        FILE* f = _wfopen(p.c_str(), L"wb");
        if (!f) return false;
        bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
        return std::fclose(f) == 0 && ok;
    }
    static bool isTextSheet(const std::wstring& p) {
        std::wstring e = extOf(p);
        return e == L".csv" || e == L".txt" || e == L".prn" || e == L".tsv";
    }
    // a worksheet file into a Sheet (WK1/WKS, or CSV text)
    bool loadInto(const std::wstring& p, Sheet& sh, std::string& err) {
        std::string bytes;
        if (!readAll(p, bytes)) {
            err = "File not found";
            return false;
        }
        if (isTextSheet(p)) {
            sh = Sheet();
            sh.loadCSV(bytes, 0, 0, false);
            for (int c = 0; c < sheet::MAXCOL; ++c) {  // widen columns to their text, like a fresh import
                int w = 0;
                auto it = sh.cells.lower_bound(Sheet::key(c, 0));
                auto end = sh.cells.upper_bound(Sheet::key(c, sheet::MAXROW - 1));
                for (; it != end; ++it) {
                    sheet::Value v = sh.value(c, (int)(it->first & 0xFFFF));
                    int len = v.t == sheet::V_STR ? sheet::utf8Len(v.s) + 1 : 0;
                    w = std::max(w, len);
                }
                if (w > sh.globalWidth) sh.width[c] = std::min(w, 40);
            }
            return true;
        }
        return sh.loadWK1(bytes, err) || false;
    }
    bool retrieveFile(const std::wstring& p, bool report) {
        Sheet sh;
        std::string err;
        if (!loadInto(p, sh, err)) {
            if (report) error(U8(err));
            return false;
        }
        B.undo.clear();
        B.redo.clear();
        B.sh = std::move(sh);
        B.path = p;
        B.dirty = false;
        split = 0;
        ap = 0;
        pane[0] = Pane{};
        pane[0].curC = S().curC;
        pane[0].curR = S().curR;
        pane[0].top = S().topR;
        pane[0].left = S().leftC;
        A.addRecent(p);
        if (!err.empty()) say(U8(err));
        return true;
    }
    bool saveTo(const std::wstring& p) {
        syncSheet();
        std::string data = isTextSheet(p) ? S().saveCSV(S().extent()) : S().saveWK1(extOf(p) == L".wq1");
        if (!writeAll(p, data)) {
            error("Disk error: the file could not be written");
            return false;
        }
        B.path = p;
        B.dirty = false;
        A.addRecent(p);
        say(U("Saved ") + fromW(fileNameOf(p)) + (isTextSheet(p) ? U(" (values only)") : U("")));
        return true;
    }
    void saveAsk(std::function<void()> then = nullptr) {
        pickFile("Enter save file name: ", {qp ? L"*.wq1" : L"*.wk1", qp ? L"*.wk1" : L"*.wq1"}, B.path.empty() ? L"" : fileNameOf(B.path), [this, then](const std::wstring& p) {
            if (fileExists(p)) {
                MenuT m;
                m.items = {
                    it("Cancel", "Cancel command -- Do not replace the file on disk", [] {}),
                    it("Replace", "Replace the file on disk", [this, p, then] { if (saveTo(p) && then) then(); }),
                    it("Backup", "Rename existing file to .BAK and save current file", [this, p, then] {
                        std::wstring bak = p.substr(0, p.size() - extOf(p).size()) + L".bak";
                        deleteFileW(bak);
                        renameFileW(p, bak);
                        if (saveTo(p) && then) then();
                    }),
                };
                openMenu(m);
                return;
            }
            if (saveTo(p) && then) then();
        });
    }
    MenuT fileMenu() {
        MenuT m;
        m.items = {
            it("Retrieve", "Erase the current worksheet from memory and display the selected worksheet", [this] {
                auto go = [this] {
                    pickFile("Name of file to retrieve: ", {L"*.wk1", L"*.wq1", L"*.wks", L"*.csv"}, L"", [this](const std::wstring& p) {
                        retrieveFile(p, true);
                    });
                };
                if (B.dirty) {
                    openMenu(noYes("Do not retrieve the file; return to READY mode",
                                   "Worksheet changes not saved! Retrieve file anyway?", go));
                    return;
                }
                go();
            }),
            it("Save", "Save the entire worksheet in a worksheet file", [this] { saveAsk(); }),
            sub("Combine", [this] { return combineMenu(); }),
            sub("Xtract", [this] {
                MenuT x;
                auto go = [this](bool values) {
                    return [this, values] {
                        askRange("Enter xtract range: ", true, [this, values](const Range& r) {
                            pickFile("Enter xtract file name: ", {L"*.wk1"}, L"", [this, values, r](const std::wstring& p) {
                                Sheet t;
                                t.globalFmt = S().globalFmt;
                                t.globalWidth = S().globalWidth;
                                Sheet tmp = S();
                                if (values) tmp.valuesOf(r, r.c1, r.r1);
                                tmp.copy(r, 0, 0);  // relative references follow the block to A1
                                for (int c = r.c1; c <= r.c2; ++c) t.width[c - r.c1] = S().width[c];
                                for (int c = 0; c < r.cols(); ++c)
                                    for (int rr = 0; rr < r.rows(); ++rr)
                                        if (const sheet::Cell* cl = tmp.get(c, rr)) t.cells[Sheet::key(c, rr)] = *cl;
                                t.recalc();
                                std::string data = isTextSheet(p) ? t.saveCSV(t.extent()) : t.saveWK1(extOf(p) == L".wq1");
                                if (!writeAll(p, data)) error("Disk error: the file could not be written");
                                else say(U("Extracted ") + U8(sheet::rangeName(r)) + U(" to ") + fromW(fileNameOf(p)));
                            });
                        });
                    };
                };
                x.items = {it("Formulas", "Save formulas and values in a worksheet file", go(false)),
                           it("Values", "Save only current values in a worksheet file", go(true))};
                return x;
            }),
            sub("Erase", [this] { return fileKindMenu(true); }),
            sub("List", [this] { return fileKindMenu(false); }),
            sub("Import", [this] {
                MenuT im;
                auto go = [this](bool text) {
                    return [this, text] {
                        pickFile("Enter name of file to import: ", {L"*.prn", L"*.csv", L"*.txt"}, L"", [this, text](const std::wstring& p) {
                            std::string bytes;
                            if (!readAll(p, bytes)) {
                                error("File not found");
                                return;
                            }
                            pushUndo();
                            S().loadCSV(bytes, curC(), curR(), text);
                            touch();
                        });
                    };
                };
                im.items = {it("Text", "Import each line of the file as a single label", go(true)),
                            it("Numbers", "Import numbers and quoted text; values separated by commas", go(false))};
                return im;
            }),
            it("Directory", "Display and/or set the current directory", [this] {
                askL("Enter current directory: ", fromW(A.cwd()), [this](const std::u32string& v) {
                    std::wstring d = A.fullPath(toW(v));
                    if (!isDir(d)) error("Directory does not exist");
                    else A.setCwd(d);
                });
            }),
        };
        return m;
    }
    MenuT fileKindMenu(bool erase) {
        MenuT m;
        auto go = [this, erase](std::vector<std::wstring> pats) {
            return [this, erase, pats] {
                if (!erase) {
                    listTitle = U("Files in ") + fromW(A.cwd());
                    listLines.clear();
                    listTop = 0;
                    for (const auto& pat : pats)
                        for (const DirEntry& d : listDir(A.cwd(), pat)) {
                            if (d.dir) continue;
                            std::u32string l = padTo(fromW(d.name), 40);
                            l += fmtFileTime(d.mtime, false);
                            char b[32];
                            std::snprintf(b, sizeof b, "%12llu", d.size);
                            l += U("  ") + U(b);
                            listLines.push_back(l);
                        }
                    if (listLines.empty()) listLines.push_back(U("(no files)"));
                    listOn = true;
                    return;
                }
                pickFile("Enter name of file to erase: ", pats, L"", [this](const std::wstring& p) {
                    if (!fileExists(p)) {
                        error("File not found");
                        return;
                    }
                    openMenu(noYes("Do not erase the file", "Erase the file from disk", [this, p] {
                        if (!deleteFileW(p)) error("The file could not be erased");
                    }));
                });
            };
        };
        m.items = {it("Worksheet", "Worksheet files (.WK1 .WKS)", go({L"*.wk1", L"*.wks"})),
                   it("Print", "Print files (.PRN)", go({L"*.prn"})),
                   it("Graph", "Graph files (.PIC)", go({L"*.pic"})),
                   it("Other", "All files", go({L"*.*"}))};
        return m;
    }
    MenuT combineMenu() {
        MenuT m;
        auto how = [this](int op) {  // 0 copy, 1 add, 2 subtract
            return [this, op] {
                MenuT w;
                auto go = [this, op](bool whole) {
                    return [this, op, whole] {
                        auto pickIt = [this, op](const std::u32string& rangeText) {
                            pickFile("Name of file to combine: ", {L"*.wk1", L"*.wq1", L"*.wks", L"*.csv"}, L"", [this, op, rangeText](const std::wstring& p) {
                                combine(p, op, rangeText);
                            });
                        };
                        if (whole) pickIt(U"");
                        else askL("Enter range name or address: ", U"", pickIt);
                    };
                };
                w.items = {it("Entire-File", "Incorporate an entire file", go(true)),
                           it("Named/Specified-Range", "Incorporate a range from a file", go(false))};
                openMenu(w);
            };
        };
        m.items = {it("Copy", "Copy data from a file on disk to the worksheet", how(0)),
                   it("Add", "Add values from a file on disk to the worksheet", how(1)),
                   it("Subtract", "Subtract values from a file on disk from the worksheet", how(2))};
        return m;
    }
    void combine(const std::wstring& p, int op, const std::u32string& rangeText) {
        Sheet src;
        std::string err;
        if (!loadInto(p, src, err)) {
            error(U8(err));
            return;
        }
        Range r = src.extent();
        if (!rangeText.empty() && !src.rangeOf(S8(rangeText), r)) {
            error("Range not found in that file");
            return;
        }
        pushUndo();
        int dc = curC() - r.c1, dr = curR() - r.r1;
        for (const auto& kv : src.cells) {
            int c = (int)(kv.first >> 16), rr = (int)(kv.first & 0xFFFF);
            if (!r.contains(c, rr) || kv.second.kind == sheet::C_EMPTY) continue;
            int tc = c + dc, tr = rr + dr;
            if (tc >= sheet::MAXCOL || tr >= sheet::MAXROW) continue;
            if (op == 0) {
                sheet::Cell cl = kv.second;
                if (cl.kind == sheet::C_FORMULA) cl.expr = sheet::shiftNode(cl.expr, dc, dr);
                S().cells[Sheet::key(tc, tr)] = cl;
                continue;
            }
            sheet::Value v = src.value(c, rr);
            if (v.t != sheet::V_NUM) continue;
            sheet::Cell& d = S().at(tc, tr);
            if (d.kind == sheet::C_EMPTY || d.kind == sheet::C_NUM) {
                double base = d.kind == sheet::C_NUM ? d.num : 0;
                d.kind = sheet::C_NUM;
                d.num = op == 1 ? base + v.n : base - v.n;
            }
        }
        S().changed();
        touch();
    }

    // ---------------------------------------------------------------- /Print
    MenuT printTargetMenu() {
        MenuT m;
        m.items = {
            it("Printer", "Send print output directly to a printer", [this] {
                printTarget = 0;
                openMenu(printMenu());
            }),
            it("File", "Send print output to a text file (.PRN)", [this] {
                pickFile("Enter print file name: ", {L"*.prn"}, L"", [this](const std::wstring& p) {
                    printTarget = 1;
                    printFile = p;
                    fileOut.clear();
                    openMenu(printMenu());
                });
            }),
            it("Document", "Send print output to a new RetroWrite document (for the word processors)", [this] {
                printTarget = 2;
                openMenu(printMenu());
            }),
        };
        return m;
    }
    std::vector<std::string> fileOut;
    int fileLine = 0;  // lines on the current page of a .PRN file
    MenuT printMenu() {
        MenuT m;
        m.sticky = true;
        m.items = {
            it("Range", "Specify a range to print", [this] {
                Range def = S().print.range;
                askRange("Enter print range: ", true, [this](const Range& r) {
                    S().print.range = r;
                    S().print.hasRange = true;
                    touch();
                }, S().print.hasRange ? &def : nullptr);
            }),
            it("Line", "Advance paper one line", [this] {
                if (printTarget == 1) { fileOut.push_back(""); ++fileLine; }
            }),
            it("Page", "Advance paper to top of page", [this] {
                if (printTarget == 1) {
                    while (fileLine % S().print.pageLen) { fileOut.push_back(""); ++fileLine; }
                    fileLine = 0;
                }
            }),
            it("Options", "Change print settings", [this] { openMenu(printOptions()); }),
            sub("Clear", [this] {
                MenuT c;
                c.items = {
                    it("All", "Clear all print settings", [this] { S().print = sheet::PrintSet{}; touch(); }),
                    it("Range", "Clear the print range", [this] { S().print.hasRange = false; touch(); }),
                    it("Borders", "Clear the border rows and columns", [this] { S().print.hasBorderCols = S().print.hasBorderRows = false; touch(); }),
                    it("Format", "Reset margins, page length and setup", [this] {
                        sheet::PrintSet d;
                        S().print.left = d.left; S().print.right = d.right; S().print.top = d.top;
                        S().print.bottom = d.bottom; S().print.pageLen = d.pageLen;
                        touch();
                    }),
                };
                return c;
            }),
            it("Align", "Reset to beginning of page", [this] { fileLine = 0; }),
            it("Go", "Print the specified range", [this] { printGo(); }),
            it("Quit", "Return to READY mode", [this] {
                if (printTarget == 1 && !fileOut.empty()) {
                    std::string d;
                    for (const auto& l : fileOut) d += sheet::utf8ToCp437(l) + "\r\n";
                    if (!writeAll(printFile, d)) error("Disk error: the print file could not be written");
                    else say(U("Printed to ") + fromW(fileNameOf(printFile)));
                    fileOut.clear();
                }
                menus.clear();
            }),
        };
        return m;
    }
    MenuT printOptions() {
        MenuT m;
        m.sticky = true;
        m.items = {
            it("Header", "Specify a header line (| separates left, centre, right; # page, @ date)", [this] {
                askL("Enter header line: ", U8(S().print.header), [this](const std::u32string& v) { S().print.header = S8(v); touch(); });
            }),
            it("Footer", "Specify a footer line (| separates left, centre, right; # page, @ date)", [this] {
                askL("Enter footer line: ", U8(S().print.footer), [this](const std::u32string& v) { S().print.footer = S8(v); touch(); });
            }),
            sub("Margins", [this] {
                MenuT mm;
                mm.items = {
                    it("Left", "Left margin", [this] { askNum("Enter left margin (0..240): ", S().print.left, 0, 240, [this](double v) { S().print.left = (int)v; touch(); }); }),
                    it("Right", "Right margin", [this] { askNum("Enter right margin (0..240): ", S().print.right, 0, 240, [this](double v) { S().print.right = (int)v; touch(); }); }),
                    it("Top", "Top margin", [this] { askNum("Enter top margin (0..32): ", S().print.top, 0, 32, [this](double v) { S().print.top = (int)v; touch(); }); }),
                    it("Bottom", "Bottom margin", [this] { askNum("Enter bottom margin (0..32): ", S().print.bottom, 0, 32, [this](double v) { S().print.bottom = (int)v; touch(); }); }),
                };
                return mm;
            }),
            sub("Borders", [this] {
                MenuT b;
                b.items = {
                    it("Columns", "Print the columns of a range to the left of each page", [this] {
                        askRange("Enter range for border columns: ", true, [this](const Range& r) {
                            S().print.borderCols = r;
                            S().print.hasBorderCols = true;
                            touch();
                        });
                    }),
                    it("Rows", "Print the rows of a range at the top of each page", [this] {
                        askRange("Enter range for border rows: ", true, [this](const Range& r) {
                            S().print.borderRows = r;
                            S().print.hasBorderRows = true;
                            touch();
                        });
                    }),
                };
                return b;
            }),
            it("Setup", "Specify a printer setup string (kept, not sent: Windows prints)", [this] {
                askL("Enter setup string: ", U"", [](const std::u32string&) {});
            }),
            it("Pg-Length", "Specify the number of lines per page", [this] {
                askNum("Enter lines per page (10..100): ", S().print.pageLen, 10, 100, [this](double v) { S().print.pageLen = (int)v; touch(); });
            }),
            sub("Other", [this] {
                MenuT o;
                o.items = {
                    it("As-Displayed", "Print the range as it appears on the screen", [this] { S().print.asFormulas = false; }),
                    it("Cell-Formulas", "Print cell contents, one cell per line", [this] { S().print.asFormulas = true; }),
                    it("Formatted", "Print with page breaks, headers and footers", [this] { printUnformatted = false; }),
                    it("Unformatted", "Print without page breaks, headers and footers", [this] { printUnformatted = true; }),
                };
                return o;
            }),
            it("Quit", "Return to the Print menu", [this] { menus.pop_back(); }),
        };
        return m;
    }
    bool printUnformatted = false;

    std::string headerLine(const std::string& spec, int page, int width) {
        std::string t;
        char date[32];
        SYSTEMTIME st;
        GetLocalTime(&st);
        static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        std::snprintf(date, sizeof date, "%02d-%s-%02d", st.wDay, mon[st.wMonth - 1], st.wYear % 100);
        for (char c : spec) {
            if (c == '#') t += std::to_string(page);
            else if (c == '@') t += date;
            else t += c;
        }
        std::string parts[3];
        int k = 0;
        for (char c : t) {
            if (c == '|' && k < 2) ++k;
            else parts[k] += c;
        }
        std::string line(std::max(0, width), ' ');
        auto place = [&](const std::string& s, int x) {
            for (size_t i = 0; i < s.size() && x + (int)i < width; ++i)
                if (x + (int)i >= 0) line[x + i] = s[i];
        };
        place(parts[0], 0);
        place(parts[1], (width - (int)parts[1].size()) / 2);
        place(parts[2], width - (int)parts[2].size());
        while (!line.empty() && line.back() == ' ') line.pop_back();
        return line;
    }
    // the print range as lines, with margins, borders, headers and page breaks
    std::vector<std::string> printLinesFor(bool paginate) {
        const sheet::PrintSet& ps = S().print;
        Range r = ps.range;
        int width = std::max(1, ps.right - ps.left);
        std::string margin(std::max(0, ps.left), ' ');
        std::vector<std::string> body;
        std::vector<bool> breakBefore;
        if (ps.asFormulas) {
            for (auto& l : S().printLines(r, true)) {
                body.push_back(l);
                breakBefore.push_back(false);
            }
        } else {
            for (int rr = r.r1; rr <= r.r2; ++rr) {
                const sheet::Cell* pc = S().get(r.c1, rr);
                if (pc && pc->kind == sheet::C_LABEL && pc->prefix == '|') {  // "|::" page break; other | rows are not printed
                    if (pc->text.compare(0, 2, "::") == 0 && !breakBefore.empty()) breakBefore.back() = true;
                    continue;
                }
                std::string l;
                if (ps.hasBorderCols) l = S().rowText(rr, ps.borderCols.c1, ps.borderCols.c2);
                l += S().rowText(rr, r.c1, r.c2);
                body.push_back(l);
                breakBefore.push_back(false);
            }
        }
        std::vector<std::string> borderRows;
        if (ps.hasBorderRows && !ps.asFormulas)
            for (int rr = ps.borderRows.r1; rr <= ps.borderRows.r2; ++rr) {
                std::string l;
                if (ps.hasBorderCols) l = S().rowText(rr, ps.borderCols.c1, ps.borderCols.c2);
                borderRows.push_back(l + S().rowText(rr, r.c1, r.c2));
            }
        auto fit = [&](std::string l) {
            l = sheet::utf8Sub(l, 0, width);
            while (!l.empty() && l.back() == ' ') l.pop_back();
            return l.empty() ? l : margin + l;
        };
        std::vector<std::string> out;
        if (!paginate) {
            for (auto& b : borderRows) out.push_back(fit(b));
            for (auto& l : body) out.push_back(fit(l));
            return out;
        }
        int hdr = ps.header.empty() ? 0 : 2, ftr = ps.footer.empty() ? 0 : 2;
        int per = std::max(1, ps.pageLen - ps.top - ps.bottom - hdr - ftr - (int)borderRows.size());
        int page = 1;
        size_t i = 0;
        while (i < body.size()) {
            for (int k = 0; k < ps.top; ++k) out.push_back("");
            if (hdr) {
                out.push_back(margin + headerLine(ps.header, page, width));
                out.push_back("");
            }
            for (auto& b : borderRows) out.push_back(fit(b));
            int n = 0;
            while (i < body.size() && n < per) {
                out.push_back(fit(body[i]));
                ++n;
                if (breakBefore[i++]) break;
            }
            for (; n < per; ++n) out.push_back("");
            if (ftr) {
                out.push_back("");
                out.push_back(margin + headerLine(ps.footer, page, width));
            }
            for (int k = 0; k < ps.bottom; ++k) out.push_back("");
            ++page;
        }
        return out;
    }
    void printGo() {
        if (!S().print.hasRange) {
            error("No print range specified");
            return;
        }
        if (printTarget == 1) {
            auto l = printLinesFor(!printUnformatted);
            fileOut.insert(fileOut.end(), l.begin(), l.end());
            fileLine += (int)l.size();
            return;
        }
        // Printer and Document go through a word-processing document
        auto lines = printLinesFor(false);
        std::u32string text;
        if (!S().print.header.empty()) text += U8(headerLine(S().print.header, 1, S().print.right - S().print.left)) + U("\n\n");
        for (const auto& l : lines) text += U8(l) + U("\n");
        if (!S().print.footer.empty()) text += U("\n") + U8(headerLine(S().print.footer, 1, S().print.right - S().print.left)) + U("\n");
        int keep = A.curEd;
        Editor* e = A.newDoc();
        e->insertText(text);
        e->docHome(false);
        if (printTarget == 0) {
            e->doc->dirty = false;
            std::wstring err;
            if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(fromW(err));
            A.closeDoc(A.curEd);
            A.selectDoc(std::min(keep, (int)A.eds.size() - 1));
            return;
        }
        e->doc->dirty = true;
        say(U("The range is in a new document: Ctrl-Shift-L and a word processor show it"));
    }

    // ---------------------------------------------------------------- /Graph
    MenuT graphMenu() {
        MenuT m;
        m.sticky = true;
        auto setRange = [this](int which) {  // -1 = X
            return [this, which] {
                sheet::GraphSet& g = S().graph;
                bool has = which < 0 ? g.hasX : g.has[which];
                Range def = which < 0 ? g.x : g.ser[which];
                std::string l = which < 0 ? std::string("Enter X axis range: ") : std::string("Enter ") + "ABCDEF"[which] + " range: ";
                labelHold = l;
                askRange(labelHold.c_str(), true, [this, which](const Range& r) {
                    sheet::GraphSet& g2 = S().graph;
                    if (which < 0) { g2.x = r; g2.hasX = true; }
                    else { g2.ser[which] = r; g2.has[which] = true; }
                    touch();
                }, has ? &def : nullptr);
            };
        };
        m.items = {
            sub("Type", [this] {
                MenuT t;
                auto set = [this](int ty) { return [this, ty] { S().graph.type = ty; touch(); }; };
                t.items = {it("Line", "Line graph", set(sheet::G_LINE)), it("Bar", "Bar graph", set(sheet::G_BAR)),
                           it("XY", "XY graph", set(sheet::G_XY)), it("Stacked-Bar", "Stacked bar graph", set(sheet::G_STACKED)),
                           it("Pie", "Pie chart", set(sheet::G_PIE))};
                return t;
            }),
            it("X", "Set X range", setRange(-1)),
            it("A", "Set first data range", setRange(0)),
            it("B", "Set second data range", setRange(1)),
            it("C", "Set third data range", setRange(2)),
            it("D", "Set fourth data range", setRange(3)),
            it("E", "Set fifth data range", setRange(4)),
            it("F", "Set sixth data range", setRange(5)),
            sub("Reset", [this] {
                MenuT r;
                auto clr = [this](int which) {
                    return [this, which] {
                        sheet::GraphSet& g = S().graph;
                        if (which == -2) { std::string n = g.name; g = sheet::GraphSet{}; g.name = n; }
                        else if (which == -1) g.hasX = false;
                        else g.has[which] = false;
                        touch();
                    };
                };
                r.items = {it("Graph", "Clear all current graph settings", clr(-2)), it("X", "Clear X range", clr(-1)),
                           it("A", "Clear A range", clr(0)), it("B", "Clear B range", clr(1)), it("C", "Clear C range", clr(2)),
                           it("D", "Clear D range", clr(3)), it("E", "Clear E range", clr(4)), it("F", "Clear F range", clr(5))};
                return r;
            }),
            it("View", "View the current graph", [this] { viewGraph(); }),
            it("Options", "Legends, titles, grid lines, colour", [this] { openMenu(graphOptions()); }),
            sub("Name", [this] { return graphNameMenu(); }),
            sub("Group", [this] {
                MenuT gm;
                auto go = [this](bool cols) {
                    return [this, cols] {
                        askRange("Enter group range: ", true, [this, cols](const Range& r) {
                            sheet::GraphSet& g = S().graph;
                            int n = cols ? r.cols() : r.rows();
                            for (int i = 0; i < 6; ++i) g.has[i] = false;
                            for (int i = 0; i < n && i < 7; ++i) {
                                Range one = cols ? Range(r.c1 + i, r.r1, r.c1 + i, r.r2) : Range(r.c1, r.r1 + i, r.c2, r.r1 + i);
                                if (i == 0) { g.x = one; g.hasX = true; }
                                else { g.ser[i - 1] = one; g.has[i - 1] = true; }
                            }
                            touch();
                        });
                    };
                };
                gm.items = {it("Columnwise", "First column is the X range, the next columns are A-F", go(true)),
                            it("Rowwise", "First row is the X range, the next rows are A-F", go(false))};
                return gm;
            }, "Set X and A-F from a block of columns or rows"),
            it("Quit", "Return to READY mode", [this] { menus.clear(); }),
        };
        return m;
    }
    std::string labelHold;
    MenuT graphOptions() {
        MenuT m;
        m.sticky = true;
        m.items = {
            sub("Legend", [this] {
                MenuT l;
                for (int i = 0; i < 6; ++i) {
                    std::string n(1, "ABCDEF"[i]);
                    l.items.push_back(Item{n, "Legend for the " + n + " range", [this, i] {
                        labelHold = std::string("Enter legend for ") + "ABCDEF"[i] + " range: ";
                        askL(labelHold.c_str(), U8(S().graph.legend[i]), [this, i](const std::u32string& v) {
                            S().graph.legend[i] = S8(v);
                            touch();
                        });
                    }, nullptr});
                }
                return l;
            }),
            sub("Titles", [this] {
                MenuT t;
                auto set = [this](int which, const char* label) {
                    return [this, which, label] {
                        std::string* f[] = {&S().graph.title1, &S().graph.title2, &S().graph.xtitle, &S().graph.ytitle};
                        std::string* target = f[which];
                        askL(label, U8(*target), [this, which](const std::u32string& v) {
                            std::string* g[] = {&S().graph.title1, &S().graph.title2, &S().graph.xtitle, &S().graph.ytitle};
                            *g[which] = S8(v);
                            touch();
                        });
                    };
                };
                t.items = {it("First", "Assign first line of graph title", set(0, "Enter graph title, top line: ")),
                           it("Second", "Assign second line of graph title", set(1, "Enter graph title, second line: ")),
                           it("X-Axis", "Assign X-axis title", set(2, "Enter X axis title: ")),
                           it("Y-Axis", "Assign Y-axis title", set(3, "Enter Y axis title: "))};
                return t;
            }),
            sub("Grid", [this] {
                MenuT g;
                auto set = [this](bool h, bool v) { return [this, h, v] { S().graph.gridH = h; S().graph.gridV = v; touch(); }; };
                g.items = {it("Horizontal", "Draw grid lines across the graph", set(true, false)),
                           it("Vertical", "Draw grid lines up the graph", set(false, true)),
                           it("Both", "Draw grid lines both ways", set(true, true)),
                           it("Clear", "No grid lines", set(false, false))};
                return g;
            }),
            it("Color", "Show graph in colour", [this] { S().graph.color = true; touch(); }),
            it("B&W", "Show graph in black and white", [this] { S().graph.color = false; touch(); }),
            it("Quit", "Return to the Graph menu", [this] { menus.pop_back(); }),
        };
        return m;
    }
    MenuT graphNameMenu() {
        MenuT m;
        auto names = [this] {
            std::vector<std::u32string> v;
            for (const auto& g : S().graphs) v.push_back(U8(g.name));
            return v;
        };
        m.items = {
            it("Use", "Make a named graph current and draw it", [this, names] {
                askPick(U("Enter name of graph to make current: "), U"", names(), U"", true, [this](const std::u32string& v) {
                    std::string n = S8(upper32(v));
                    for (const auto& g : S().graphs)
                        if (g.name == n) {
                            S().graph = g;
                            viewGraph();
                            return;
                        }
                    error("Graph name does not exist");
                });
            }),
            it("Create", "Keep the current graph settings under a name", [this] {
                askL("Enter graph name: ", U"", [this](const std::u32string& v) {
                    std::string n = S8(upper32(v)).substr(0, 15);
                    if (n.empty()) return;
                    S().graph.name = n;
                    for (auto& g : S().graphs)
                        if (g.name == n) {
                            g = S().graph;
                            touch();
                            return;
                        }
                    S().graphs.push_back(S().graph);
                    touch();
                });
            }),
            it("Delete", "Delete a named graph", [this, names] {
                askPick(U("Enter name of graph to delete: "), U"", names(), U"", true, [this](const std::u32string& v) {
                    std::string n = S8(upper32(v));
                    auto& gs = S().graphs;
                    gs.erase(std::remove_if(gs.begin(), gs.end(), [&](const sheet::GraphSet& g) { return g.name == n; }), gs.end());
                    touch();
                });
            }),
            it("Reset", "Delete all named graphs", [this] {
                S().graphs.clear();
                touch();
            }),
        };
        return m;
    }

    // ---------------------------------------------------------------- drawing a graph
    std::vector<double> seriesValues(const Range& r) {
        std::vector<double> v;
        bool across = r.rows() == 1 && r.cols() > 1;
        int n = across ? r.cols() : r.rows();
        for (int i = 0; i < n; ++i) {
            sheet::Value x = across ? S().value(r.c1 + i, r.r1) : S().value(r.c1, r.r1 + i);
            v.push_back(x.t == sheet::V_NUM ? x.n : 0);
        }
        return v;
    }
    std::vector<std::u32string> xLabels(const Range& r) {
        std::vector<std::u32string> v;
        bool across = r.rows() == 1 && r.cols() > 1;
        int n = across ? r.cols() : r.rows();
        for (int i = 0; i < n; ++i) {
            int c = across ? r.c1 + i : r.c1, rr = across ? r.r1 : r.r1 + i;
            std::u32string t = U8(S().display(c, rr, 40));
            while (!t.empty() && t.back() == U' ') t.pop_back();
            while (!t.empty() && t[0] == U' ') t.erase(0, 1);
            v.push_back(t);
        }
        return v;
    }
    void viewGraph() {
        const sheet::GraphSet& g = S().graph;
        bool any = false;
        for (int i = 0; i < 6; ++i) any = any || g.has[i];
        if (!any) {
            error("No graph ranges are defined (use /Graph A to F, or Group)");
            return;
        }
        graphOn = true;
    }
    static std::u32string numLabel(double v) {
        char b[32];
        double a = std::fabs(v);
        if (a >= 1e6) std::snprintf(b, sizeof b, "%.3gM", v / 1e6);
        else if (a >= 1e4) std::snprintf(b, sizeof b, "%.0f", v);
        else if (a == std::floor(a)) std::snprintf(b, sizeof b, "%.0f", v);
        else std::snprintf(b, sizeof b, "%.2g", v);
        return U(b);
    }
    void drawGraph(Screen& s) {
        const sheet::GraphSet& g = S().graph;
        s.clear(AT(LIGHTGRAY, BLACK));
        static const uint8_t colors[] = {LIGHTRED, LIGHTGREEN, LIGHTCYAN, YELLOW, LIGHTMAGENTA, LIGHTBLUE};
        static const uint8_t grays[] = {WHITE, LIGHTGRAY, DARKGRAY, WHITE, LIGHTGRAY, DARKGRAY};
        auto col = [&](int i) { return g.color ? colors[i % 6] : grays[i % 6]; };
        uint8_t txt = AT(WHITE, BLACK);
        int y = 0;
        auto centre = [&](const std::string& t, int row, uint8_t at) {
            std::u32string u = U8(t);
            s.text(std::max(0, (W - (int)u.size()) / 2), row, u, at, W);
        };
        if (!g.title1.empty()) centre(g.title1, y++, txt);
        if (!g.title2.empty()) centre(g.title2, y++, AT(LIGHTGRAY, BLACK));
        std::vector<int> ser;
        std::vector<std::vector<double>> vals;
        for (int i = 0; i < 6; ++i)
            if (g.has[i]) {
                ser.push_back(i);
                vals.push_back(seriesValues(g.ser[i]));
            }
        size_t n = 0;
        for (auto& v : vals) n = std::max(n, v.size());
        std::vector<std::u32string> labels = g.hasX ? xLabels(g.x) : std::vector<std::u32string>();
        // legend line
        int legendY = H - 1;
        {
            int x = 2;
            for (size_t k = 0; k < ser.size(); ++k) {
                std::string lg = g.legend[ser[k]];
                if (lg.empty() || g.type == sheet::G_PIE) continue;
                s.put(x, legendY, 0x2588, AT(col(ser[k]), BLACK));
                x += 2;
                x += s.text(x, legendY, U8(lg), txt, W - x) + 3;
            }
        }
        int top = y + 1, bottom = H - 4;  // cell rows of the plot area
        if (g.type == sheet::G_PIE) {
            const std::vector<double>& v = vals[0];
            double total = 0;
            for (double q : v) total += std::max(0.0, q);
            if (total <= 0) {
                centre("(nothing to draw: the A range has no positive values)", H / 2, txt);
                return;
            }
            Pix px;
            int ph = (bottom - top + 1) * 2;
            int pw = W;
            px.init(pw, ph);
            int cx = pw / 2, cy = ph / 2, rad = std::min(ph / 2 - 1, pw / 4);
            const double kPi = 3.14159265358979323846;
            std::vector<double> start;
            double acc = 0;
            for (double q : v) {
                start.push_back(acc);
                acc += std::max(0.0, q) / total * 2 * kPi;
            }
            start.push_back(2 * kPi);
            for (int yy = -rad; yy <= rad; ++yy)
                for (int xx = -rad; xx <= rad; ++xx) {
                    if (xx * xx + yy * yy > rad * rad) continue;
                    double a = std::atan2(-(double)yy, (double)xx);  // counter-clockwise from 3 o'clock
                    a = std::fmod(kPi / 2 - a + 4 * kPi, 2 * kPi);   // clockwise from 12 o'clock
                    size_t k = 0;
                    while (k + 1 < start.size() && a >= start[k + 1]) ++k;
                    px.set(cx + xx, cy + yy, col((int)k));
                }
            px.blit(s, 0, top, BLACK);
            for (size_t k = 0; k < v.size(); ++k) {  // labels outside the slices
                if (v[k] <= 0) continue;
                double mid = (start[k] + start[k + 1]) / 2;
                double lx = cx + std::sin(mid) * (rad + 3), ly = cy - std::cos(mid) * (rad + 2);
                char pct[16];
                std::snprintf(pct, sizeof pct, " %.1f%%", v[k] / total * 100);
                std::u32string t = (k < labels.size() ? labels[k] : U"") + U(pct);
                int tx = (int)lx, ty = top + (int)(ly / 2);
                if (std::sin(mid) < 0) tx -= (int)t.size();
                tx = std::clamp(tx, 0, std::max(0, W - (int)t.size()));
                s.text(tx, std::clamp(ty, top, bottom), t, txt);
            }
            return;
        }
        if (n == 0) return;
        // value scale
        double lo = 0, hi = 0;
        bool xy = g.type == sheet::G_XY;
        std::vector<double> xv;
        if (xy) xv = g.hasX ? seriesValues(g.x) : std::vector<double>();
        if (g.type == sheet::G_STACKED) {
            for (size_t i = 0; i < n; ++i) {
                double pos = 0, neg = 0;
                for (auto& v : vals)
                    if (i < v.size()) (v[i] >= 0 ? pos : neg) += v[i];
                hi = std::max(hi, pos);
                lo = std::min(lo, neg);
            }
        } else
            for (auto& v : vals)
                for (double q : v) {
                    hi = std::max(hi, q);
                    lo = std::min(lo, q);
                }
        if (hi == lo) hi = lo + 1;
        double span = hi - lo, step = std::pow(10.0, std::floor(std::log10(span / 5)));
        for (double m : {1.0, 2.0, 5.0, 10.0})
            if (span / (step * m) <= 6) { step *= m; break; }
        lo = std::floor(lo / step) * step;
        hi = std::ceil(hi / step) * step;
        int axisW = 9;
        int ptop = top * 2, pbot = bottom * 2 + 1;  // pixel rows (2 per cell)
        int pleft = axisW, pright = W - 2;
        Pix px;
        px.init(W, (bottom + 1) * 2);
        auto ypix = [&](double v) { return pbot - (int)std::lround((v - lo) / (hi - lo) * (pbot - ptop)); };
        // grid and axes
        for (double t = lo; t <= hi + step / 2; t += step) {
            int yy = ypix(t);
            if (g.gridH) for (int x = pleft; x <= pright; x += 2) px.set(x, yy, DARKGRAY);
            std::u32string l = numLabel(t);
            s.text(std::max(0, axisW - 1 - (int)l.size()), yy / 2, l, txt);
        }
        double xlo = 0, xhi = 1;
        if (xy && !xv.empty()) {
            xlo = *std::min_element(xv.begin(), xv.end());
            xhi = *std::max_element(xv.begin(), xv.end());
            if (xhi == xlo) xhi = xlo + 1;
        }
        int slot = std::max(1, (pright - pleft) / (int)n);
        auto xcentre = [&](size_t i) {
            if (xy) {
                double xval = i < xv.size() ? xv[i] : 0;
                return pleft + 2 + (int)std::lround((xval - xlo) / (xhi - xlo) * (pright - pleft - 4));
            }
            return pleft + slot * (int)i + slot / 2;
        };
        if (g.gridV)
            for (size_t i = 0; i < n; ++i)
                for (int yy = ptop; yy <= pbot; yy += 2) px.set(xcentre(i), yy, DARKGRAY);
        for (int yy = ptop; yy <= pbot; ++yy) px.set(pleft, yy, LIGHTGRAY);
        int zero = ypix(std::clamp(0.0, lo, hi));
        for (int x = pleft; x <= pright; ++x) px.set(x, zero, LIGHTGRAY);
        // the data
        if (g.type == sheet::G_BAR) {
            int ns = (int)vals.size();
            int bw = std::max(1, (slot * 7 / 10) / std::max(1, ns));
            for (size_t i = 0; i < n; ++i)
                for (int k = 0; k < ns; ++k) {
                    if (i >= vals[k].size()) continue;
                    int x0 = pleft + slot * (int)i + (slot - bw * ns) / 2 + k * bw;
                    px.rect(x0, ypix(vals[k][i]), x0 + bw - 1, zero, col(ser[k]));
                }
        } else if (g.type == sheet::G_STACKED) {
            int bw = std::max(1, slot * 6 / 10);
            for (size_t i = 0; i < n; ++i) {
                double pos = 0, neg = 0;
                int x0 = pleft + slot * (int)i + (slot - bw) / 2;
                for (size_t k = 0; k < vals.size(); ++k) {
                    if (i >= vals[k].size()) continue;
                    double q = vals[k][i];
                    double& base = q >= 0 ? pos : neg;
                    px.rect(x0, ypix(base), x0 + bw - 1, ypix(base + q), col(ser[k]));
                    base += q;
                }
            }
        } else {  // line and XY
            for (size_t k = 0; k < vals.size(); ++k) {
                for (size_t i = 0; i < vals[k].size(); ++i) {
                    int x = xcentre(i), yy = ypix(vals[k][i]);
                    if (i > 0 && !xy) px.line(xcentre(i - 1), ypix(vals[k][i - 1]), x, yy, col(ser[k]));
                    px.rect(x - 1, yy, x + 1, yy, col(ser[k]));  // a small mark at each point
                    px.rect(x, yy - 1, x, yy + 1, col(ser[k]));
                }
            }
        }
        px.blit(s, 0, 0, BLACK);
        // x labels and titles
        if (!xy) {
            for (size_t i = 0; i < labels.size() && i < n; ++i) {
                std::u32string l = labels[i].substr(0, std::max(1, slot - 1));
                s.text(xcentre(i) - (int)l.size() / 2, bottom + 1, l, txt);
            }
        } else {
            s.text(pleft, bottom + 1, numLabel(xlo), txt);
            std::u32string hl = numLabel(xhi);
            s.text(pright - (int)hl.size(), bottom + 1, hl, txt);
        }
        if (!g.xtitle.empty()) centre(g.xtitle, bottom + 2, AT(LIGHTGRAY, BLACK));
        if (!g.ytitle.empty()) {
            std::u32string t = U8(g.ytitle);
            for (size_t i = 0; i < t.size() && top + (int)i <= bottom; ++i) s.put(0, top + (int)i, t[i], AT(LIGHTGRAY, BLACK));
        }
    }

    // ---------------------------------------------------------------- /Data
    struct SortSet {
        bool has = false;
        Range data;
        int key1 = -1, key2 = -1;
        bool asc1 = false, asc2 = true;
    } sortSet;
    MenuT dataMenu() {
        MenuT m;
        m.items = {
            it("Fill", "Fill a range with numbers", [this] {
                askRange("Enter fill range: ", true, [this](const Range& r) {
                    askNum("Start: ", fillStart, -1e300, 1e300, [this, r](double a) {
                        fillStart = a;
                        askNum("Step: ", fillStep, -1e300, 1e300, [this, r, a](double st) {
                            fillStep = st;
                            askNum("Stop: ", fillStop, -1e300, 1e300, [this, r, a, st](double sp) {
                                fillStop = sp;
                                if (protectedRange(r)) return;
                                pushUndo();
                                S().fill(r, a, st, sp);
                                touch();
                            });
                        });
                    });
                });
            }),
            it("Sort", "Sort database records", [this] { openMenu(sortMenu()); }),
            it("Distribution", "Calculate frequency distribution of a range", [this] {
                askRange("Enter values range: ", true, [this](const Range& vr) {
                    askRange("Enter bin range: ", true, [this, vr](const Range& br) {
                        std::vector<double> bins;
                        for (int r = br.r1; r <= br.r2; ++r) {
                            sheet::Value v = S().value(br.c1, r);
                            bins.push_back(v.t == sheet::V_NUM ? v.n : 0);
                        }
                        std::vector<int> cnt(bins.size() + 1, 0);
                        for (int c = vr.c1; c <= vr.c2; ++c)
                            for (int r = vr.r1; r <= vr.r2; ++r) {
                                sheet::Value v = S().value(c, r);
                                if (v.t != sheet::V_NUM) continue;
                                size_t k = 0;
                                while (k < bins.size() && v.n > bins[k]) ++k;
                                ++cnt[k];
                            }
                        pushUndo();
                        int oc = std::min(sheet::MAXCOL - 1, br.c1 + 1);
                        for (size_t k = 0; k < cnt.size() && br.r1 + (int)k < sheet::MAXROW; ++k) {
                            sheet::Cell& cl = S().at(oc, br.r1 + (int)k);
                            uint8_t f = cl.fmt;
                            cl = sheet::Cell{};
                            cl.fmt = f;
                            cl.kind = sheet::C_NUM;
                            cl.num = cnt[k];
                        }
                        S().changed();
                        touch();
                    });
                });
            }),
        };
        return m;
    }
    double fillStart = 0, fillStep = 1, fillStop = 8191;
    MenuT sortMenu() {
        MenuT m;
        m.sticky = true;
        auto key = [this](bool primary) {
            return [this, primary] {
                askRange(primary ? "Primary sort key: " : "Secondary sort key: ", false, [this, primary](const Range& r) {
                    askL("Sort order (A or D): ", primary ? U"D" : U"A", [this, primary, r](const std::u32string& v) {
                        bool asc = !v.empty() && upc(v[0]) == U'A';
                        if (!v.empty() && upc(v[0]) != U'A' && upc(v[0]) != U'D') {
                            error("Sort order must be A or D");
                            return;
                        }
                        if (primary) { sortSet.key1 = r.c1; sortSet.asc1 = asc; }
                        else { sortSet.key2 = r.c1; sortSet.asc2 = asc; }
                    });
                });
            };
        };
        m.items = {
            it("Data-Range", "Select records to be sorted", [this] {
                Range def = sortSet.data;
                askRange("Enter data range: ", true, [this](const Range& r) {
                    sortSet.data = r;
                    sortSet.has = true;
                }, sortSet.has ? &def : nullptr);
            }),
            it("Primary-Key", "Specify primary order for records", key(true)),
            it("Secondary-Key", "Specify order for records with same primary key", key(false)),
            it("Reset", "Clear data range and sort keys", [this] { sortSet = SortSet{}; }),
            it("Go", "Sort data and return to READY mode", [this] {
                if (!sortSet.has) { error("Data-Range not specified"); return; }
                if (sortSet.key1 < 0) { error("Primary-Key not specified"); return; }
                if (protectedRange(sortSet.data)) return;
                pushUndo();
                S().sort(sortSet.data, sortSet.key1, sortSet.asc1, sortSet.key2, sortSet.asc2);
                touch();
                menus.clear();
            }),
            it("Quit", "Return to READY mode", [this] { menus.clear(); }),
        };
        return m;
    }

    // ---------------------------------------------------------------- /Quit
    MenuT quitMenu() {
        return noYes("Do not end 1-2-3 session; return to READY mode", "End 1-2-3 session (Have you saved your work?)", [this] {
            if (B.dirty) {
                openMenu(noYes("Return to READY mode (use /File Save to save the worksheet)",
                               "Worksheet changes not saved! End 1-2-3 anyway?", [this] {
                                   B.dirty = false;
                                   exitCheck();
                               }));
                return;
            }
            exitCheck();
        });
    }
    void quitAsk() { openMenu(quitMenu()); }
    // ============================================================ Quattro Pro
    // The same worksheet and commands behind Quattro's screen: the menu bar on the top line with
    // pull-down menus (letters in a brighter colour pick an item, Left/Right move along the bar),
    // the input line, and the status line with the file name and the mode indicator.
    uint8_t qBar = AT(BLACK, CYAN), qHot = AT(WHITE, CYAN), qSel = AT(WHITE, BLUE), qSelHot = AT(YELLOW, BLUE),
            qStatus = AT(BLACK, LIGHTGRAY), qFrame = AT(BLACK, LIGHTGRAY);
    int qpScheme() const { return A.opt("quattro.screen", 0); }  // 0 colour, 1 monochrome, 2 blue
    void qpColors() {
        int sc = qpScheme();
        uint8_t bg = sc == 2 ? BLUE : BLACK;
        cText = AT(sc == 2 ? WHITE : LIGHTGRAY, bg);
        cBright = AT(WHITE, bg);
        if (sc == 1) {
            qBar = AT(BLACK, LIGHTGRAY);
            qHot = AT(WHITE, LIGHTGRAY);
            qSel = AT(LIGHTGRAY, BLACK);
            qSelHot = AT(WHITE, BLACK);
            qStatus = AT(BLACK, LIGHTGRAY);
            qFrame = AT(BLACK, LIGHTGRAY);
            cPointer = AT(BLACK, LIGHTGRAY);
        } else {
            qBar = AT(BLACK, CYAN);
            qHot = AT(WHITE, CYAN);
            qSel = AT(WHITE, BLUE);
            qSelHot = AT(YELLOW, BLUE);
            qStatus = AT(BLACK, CYAN);
            qFrame = sc == 2 ? AT(BLACK, CYAN) : AT(BLACK, LIGHTGRAY);
            cPointer = AT(BLACK, CYAN);
        }
        cBorder = qFrame;
        cMenuHi = qSel;
        cMode = qStatus;
    }
    // menu names mark their key letter with '&' ("Save &As"); "&&" is a real '&'
    static std::string plain(const std::string& n) {
        std::string o;
        for (size_t i = 0; i < n.size(); ++i) {
            if (n[i] == '&' && i + 1 < n.size() && n[i + 1] == '&') { o += '&'; ++i; continue; }
            if (n[i] != '&') o += n[i];
        }
        return o;
    }
    static char hotkey(const std::string& n) {
        for (size_t i = 0; i + 1 < n.size(); ++i) {
            if (n[i] == '&' && n[i + 1] == '&') { ++i; continue; }
            if (n[i] == '&') return (char)std::toupper((unsigned char)n[i + 1]);
        }
        return n.empty() ? 0 : (char)std::toupper((unsigned char)n[0]);
    }
    void qpText(Screen& s, int x, int y, const std::string& n, uint8_t at, uint8_t hot) {
        char hk = hotkey(n);
        bool marked = false;
        for (size_t i = 0; i + 1 < n.size(); ++i)
            if (n[i] == '&' && n[i + 1] != '&') marked = true;
        bool done = false;
        for (size_t i = 0; i < n.size(); ++i) {
            char c = n[i];
            bool h = false;
            if (c == '&') {
                if (i + 1 < n.size() && n[i + 1] == '&') { ++i; }
                else continue;
            }
            if (!done && ((marked && i > 0 && n[i - 1] == '&' && c != '&') || (!marked && std::toupper((unsigned char)c) == hk))) {
                h = true;
                done = true;
            }
            s.put(x++, y, (char32_t)(unsigned char)c, h ? hot : at);
        }
    }

    // ---- the bar and the pull-downs
    MenuT qpBar() {
        MenuT m;
        const char* names[] = {"&File", "&Edit", "&Style", "&Graph", "&Print", "&Database", "&Tools", "&Options", "&Window", "&?"};
        for (int i = 0; i < 10; ++i) m.items.push_back(sub(names[i], [this, i] { return qpPull(i); }));
        return m;
    }
    void qpOpen(int i) {
        menus.clear();
        MenuT bar = qpBar();
        bar.sel = i;
        openMenu(bar);
        openMenu(qpPull(i));
    }
    MenuT qpPull(int i) {
        MenuT m;
        m.sticky = i == 3 || i == 4;  // Graph and Print stay open while you set them up
        switch (i) {
            case 0:
                m.items = {
                    it("&New", "Start a new spreadsheet", [this] {
                        auto go = [this] {
                            pushUndo();
                            S().clear();
                            B.path.clear();
                            B.dirty = false;
                            pane[0] = pane[1] = Pane{};
                            split = 0;
                            ap = 0;
                        };
                        if (B.dirty) openMenu(noYes("Keep the current spreadsheet", "Lose your changes?", go));
                        else go();
                    }),
                    it("&Open", "Open a spreadsheet file", [this] { fileMenu().items[0].act(); }),
                    it("&Retrieve", "Replace the current spreadsheet with a file", [this] { fileMenu().items[0].act(); }),
                    it("&Save", "Save the spreadsheet under its name", [this] {
                        if (B.path.empty()) saveAsk();
                        else saveTo(B.path);
                    }),
                    it("Save &As", "Save the spreadsheet under a new name", [this] { saveAsk(); }),
                    it("&Close", "Close the spreadsheet", [this] { qpPull(0).items[0].act(); }),
                    sub("&Erase", [this] { return fileKindMenu(true); }, "Erase a file from disk"),
                    it("&Directory", "Change the current directory", [this] { fileMenu().items[7].act(); }),
                    sub("&Utilities", [this] {
                        MenuT u;
                        u.items = {it("&DOS Shell", "Go to a command prompt", [this] { A.runCommand(L"echo (Type EXIT to return to Quattro Pro)"); }),
                                   sub("&File Manager", [this] { return fileKindMenu(false); }, "List files")};
                        return u;
                    }),
                    sub("E&xit", [this] { return quitMenu(); }, "Leave Quattro Pro"),
                };
                break;
            case 1:
                m.items = {
                    it("&Copy", "Copy a block of cells  Ctrl-C", [this] { copyMove(false); }),
                    it("&Move", "Move a block of cells", [this] { copyMove(true); }),
                    it("&Erase Block", "Erase a block of cells  Ctrl-E", [this] { rangeMenu().items[2].act(); }),
                    it("&Undo", "Undo the last change  Alt-F5", [this] { undoLast(); }),
                    sub("&Insert", [this] { return qpRowsCols(false); }),
                    sub("&Delete", [this] { return qpRowsCols(true); }),
                    sub("&Names", [this] { return nameMenu(); }),
                    it("&Fill", "Fill a block with numbers", [this] { dataMenu().items[0].act(); }),
                    it("&Values", "Copy a block, formulas become values", [this] { rangeMenu().items[7].act(); }),
                    it("&Transpose", "Copy a block, rows become columns", [this] { rangeMenu().items[8].act(); }),
                };
                break;
            case 2:
                m.items = {
                    sub("&Alignment", [this] {
                        MenuT a;
                        auto set = [this](char p) {
                            return [this, p] {
                                askRange("Block to be modified: ", true, [this, p](const Range& r) {
                                    pushUndo();
                                    S().labelRange(r, p);
                                    touch();
                                });
                            };
                        };
                        a.items = {it("&General", "Labels left, numbers right", set('\'')), it("&Left", "Left-align labels", set('\'')),
                                   it("&Right", "Right-align labels", set('"')), it("&Center", "Center labels", set('^'))};
                        return a;
                    }),
                    sub("&Numeric Format", [this] { return formatMenu(false); }),
                    sub("&Protection", [this] {
                        MenuT p;
                        p.items = {rangeMenu().items[5], rangeMenu().items[6]};
                        p.items[0].name = "&Protect";
                        p.items[1].name = "&Unprotect";
                        return p;
                    }),
                    it("&Column Width", "Set the width of the current column  Ctrl-W", [this] { columnMenu().items[0].act(); }),
                    it("&Reset Width", "Back to the default width", [this] { columnMenu().items[1].act(); }),
                    sub("&Hide Column", [this] {
                        MenuT h;
                        h.items = {columnMenu().items[2], columnMenu().items[3]};
                        h.items[0].name = "&Hide";
                        h.items[1].name = "&Expose";
                        return h;
                    }),
                    it("&Insert Break", "Start a new page here when printing", [this] { worksheetMenu().items[8].act(); }),
                };
                break;
            case 3: {
                MenuT g = graphMenu();
                auto& gi = g.items;  // Type X A B C D E F Reset View Options Name Group Quit
                MenuT series;
                series.items = {gi[2], gi[3], gi[4], gi[5], gi[6], gi[7], gi[1], gi[12]};
                const char* sn[] = {"&1st Series", "&2nd Series", "&3rd Series", "&4th Series", "&5th Series", "&6th Series",
                                    "&X-Axis Series", "&Group"};
                for (int k = 0; k < 8; ++k) series.items[k].name = sn[k];
                MenuT opts = graphOptions();
                m.items = {
                    gi[0],
                    sub("&Series", [series] { return series; }),
                    sub("&Text", [opts] {
                        MenuT t = opts.items[1].sub();
                        const char* tn[] = {"1st &Line", "&2nd Line", "&X-Title", "&Y-Title"};
                        for (int k = 0; k < 4 && k < (int)t.items.size(); ++k) t.items[k].name = tn[k];
                        return t;
                    }),
                    sub("&Legends", [opts] { return opts.items[0].sub(); }),
                    sub("&Overall", [opts] {
                        MenuT o;
                        o.items = {opts.items[2], opts.items[3], opts.items[4]};
                        o.items[0].name = "&Grid";
                        o.items[1].name = "&Color";
                        o.items[2].name = "&B&&W";
                        return o;
                    }),
                    gi[8],
                    gi[11],
                    it("&Fast Graph", "Graph a block: the first column is X, the next ones the series", [this] {
                        askRange("Fast Graph: ", true, [this](const Range& r) {
                            sheet::GraphSet& g2 = S().graph;
                            for (int k = 0; k < 6; ++k) g2.has[k] = false;
                            for (int k = 0; k < r.cols() && k < 7; ++k) {
                                Range one(r.c1 + k, r.r1, r.c1 + k, r.r2);
                                if (k == 0) { g2.x = one; g2.hasX = true; }
                                else { g2.ser[k - 1] = one; g2.has[k - 1] = true; }
                            }
                            touch();
                            viewGraph();
                        });
                    }),
                    gi[9],
                    it("&Quit", "Leave the Graph menu", [this] { menus.clear(); }),
                };
                const char* nm[] = {"Graph &Type", "&Series", "&Text", "&Legends", "&Overall", "&Reset", "&Name", "&Fast Graph", "&View", "&Quit"};
                for (int k = 0; k < (int)m.items.size(); ++k) m.items[k].name = nm[k];
                break;
            }
            case 4: {
                MenuT p = printMenu();  // Range Line Page Options Clear Align Go Quit
                MenuT o = printOptions();
                m.items = {
                    p.items[0],
                    sub("&Headings", [o] { return o.items[3].sub(); }),
                    sub("&Destination", [this] {
                        MenuT d;
                        d.items = {it("&Printer", "Print on a Windows printer", [this] { printTarget = 0; }),
                                   it("&File", "Print to a text file (.PRN)", [this] {
                                       pickFile("Enter print file name: ", {L"*.prn"}, L"", [this](const std::wstring& f) {
                                           printTarget = 1;
                                           printFile = f;
                                           fileOut.clear();
                                       });
                                   }),
                                   it("&Document", "Print into a new RetroWrite document", [this] { printTarget = 2; })};
                        return d;
                    }),
                    it("&Layout", "Headers, footers, margins, page length", [this] { openMenu(printOptions()); }),
                    sub("&Format", [o] { return o.items[6].sub(); }),
                    it("&Spreadsheet Print", "Print the block", [this] {
                        printGo();
                        if (printTarget == 1) printMenu().items.back().act();  // write the file now
                    }),
                    sub("&Adjust Printer", [p] {
                        MenuT a;
                        a.items = {p.items[5], p.items[1], p.items[2]};
                        a.items[0].name = "&Align";
                        a.items[1].name = "&Skip Line";
                        a.items[2].name = "&Form Feed";
                        return a;
                    }),
                    it("&Quit", "Leave the Print menu", [this] { menus.clear(); }),
                };
                const char* nm[] = {"&Block", "&Headings", "&Destination", "&Layout", "&Format", "&Spreadsheet Print", "&Adjust Printer", "&Quit"};
                for (int k = 0; k < (int)m.items.size(); ++k) m.items[k].name = nm[k];
                break;
            }
            case 5:
                m.items = {
                    it("&Sort", "Sort a block of records", [this] {
                        MenuT so = sortMenu();
                        const char* nm[] = {"&Block", "&1st Key", "&2nd Key", "&Reset", "&Go", "&Quit"};
                        for (int k = 0; k < (int)so.items.size(); ++k) so.items[k].name = nm[k];
                        openMenu(so);
                    }),
                    it("&Frequency", "Count values that fall in each bin", [this] { dataMenu().items[2].act(); }),
                };
                break;
            case 6: {
                MenuT f = fileMenu();
                m.items = {f.items[6], f.items[2], f.items[3]};
                m.items[0].name = "&Import";
                m.items[1].name = "&Combine";
                m.items[2].name = "&Xtract";
                m.items.push_back(it("&Frequency", "Count values that fall in each bin", [this] { dataMenu().items[2].act(); }));
                break;
            }
            case 7: {
                MenuT g = globalMenu();  // Format Label-Prefix Column-Width Recalculation Protection Default Zero
                m.items = {
                    sub("&Colors", [this] {
                        MenuT c;
                        auto set = [this](int v) { return [this, v] { A.setOpt("quattro.screen", v); }; };
                        c.items = {it("&Color", "Colour palette", set(0)), it("&Monochrome", "Monochrome palette", set(1)),
                                   it("&Blue", "White on blue", set(2))};
                        return c;
                    }),
                    sub("&Formats", [g] {
                        MenuT f;
                        f.items = {g.items[0], g.items[1], g.items[2], g.items[6]};
                        f.items[0].name = "&Numeric Format";
                        f.items[1].name = "&Align Labels";
                        f.items[2].name = "&Global Width";
                        f.items[3].name = "&Hide Zeros";
                        return f;
                    }),
                    g.items[3],
                    g.items[4],
                    it("&Update", "Save the options", [this] { A.saveSettings(); say(U("Options saved")); }),
                };
                m.items[2].name = "&Recalculation";
                m.items[3].name = "&Protection";
                break;
            }
            case 8: {
                MenuT w = windowMenu();  // Horizontal Vertical Sync Unsync Clear
                m.items = {w.items[4], w.items[1], w.items[0], sub("&Options", [this] {
                               MenuT o;
                               MenuT w2 = windowMenu();
                               o.items = {sub("&Locked Titles", [this] { return titlesMenu(); }), w2.items[2], w2.items[3]};
                               o.items[1].name = "&Sync";
                               o.items[2].name = "&Unsync";
                               return o;
                           })};
                m.items[0].name = "&Zoom";
                m.items[1].name = "&Tile";
                m.items[2].name = "&Stack";
                break;
            }
            default:
                m.items = {it("&Help", "Help screens  F1", [this] {
                    helpOn = true;
                    helpTopic = -1;
                })};
                break;
        }
        return m;
    }
    MenuT qpRowsCols(bool del) {
        MenuT m = insDelMenu(del);
        std::swap(m.items[0], m.items[1]);
        m.items[0].name = "&Rows";
        m.items[1].name = "&Columns";
        return m;
    }

    // ---- keys in the menus
    void qpMenuKey(const Key& k) {
        MenuT& m = menus.back();
        int n = (int)m.items.size();
        if (menus.size() == 1) {  // the bar alone: pick a menu
            switch (k.vk) {
                case VK_LEFT: m.sel = (m.sel + n - 1) % n; return;
                case VK_RIGHT: m.sel = (m.sel + 1) % n; return;
                case VK_HOME: m.sel = 0; return;
                case VK_END: m.sel = n - 1; return;
                case VK_DOWN:
                case VK_RETURN:
                    eatChar = true;
                    openMenu(qpPull(m.sel));
                    return;
                case VK_ESCAPE:
                    eatChar = true;
                    menus.clear();
                    return;
                default: break;
            }
            if (k.vk == FK(1)) {
                helpOn = true;
                helpTopic = 5;
            }
            return;
        }
        switch (k.vk) {
            case VK_UP: m.sel = (m.sel + n - 1) % n; return;
            case VK_DOWN: m.sel = (m.sel + 1) % n; return;
            case VK_HOME: m.sel = 0; return;
            case VK_END: m.sel = n - 1; return;
            case VK_LEFT:
            case VK_RIGHT: {
                if (k.vk == VK_RIGHT && menus.size() > 2 && m.items[m.sel].sub) {
                    choose(m.sel);
                    return;
                }
                if (k.vk == VK_LEFT && menus.size() > 2) {
                    menus.pop_back();
                    return;
                }
                if (k.vk == VK_RIGHT && m.items[m.sel].sub && menus.size() == 2) {
                    choose(m.sel);
                    return;
                }
                MenuT& bar = menus[0];  // along the bar, the pull-down follows
                int b = (bar.sel + (k.vk == VK_LEFT ? 9 : 1)) % 10;
                qpOpen(b);
                return;
            }
            case VK_ESCAPE:
                eatChar = true;
                menus.pop_back();
                return;
            case VK_RETURN:
                eatChar = true;
                choose(m.sel);
                return;
            default: break;
        }
        if (k.vk == FK(1)) {
            helpOn = true;
            helpTopic = 5;
        }
    }
    void qpMenuChar(char32_t c) {
        MenuT& m = menus.back();
        char32_t u = upc(c);
        for (int i = 0; i < (int)m.items.size(); ++i)
            if ((char32_t)(unsigned char)hotkey(m.items[i].name) == u) {
                m.sel = i;
                choose(i);
                return;
            }
        A.beep();
    }

    // ---- drawing
    struct QBox {
        int menu, x, y, w, h;
    };
    std::vector<QBox> qBoxes;
    std::vector<std::pair<int, int>> qBarX;  // x and width of each bar item
    void qpDrawMenus(Screen& s) {
        // the bar is always there; it is active while menus are open
        s.fill(0, 0, W, 1, U' ', qBar);
        qBarX.clear();
        const char* names[] = {"&File", "&Edit", "&Style", "&Graph", "&Print", "&Database", "&Tools", "&Options", "&Window", "&?"};
        int x = 1;
        int active = !menus.empty() ? menus[0].sel : -1;
        for (int i = 0; i < 10; ++i) {
            int w = (int)plain(names[i]).size() + 2;
            bool sel = i == active;
            s.fill(x, 0, w, 1, U' ', sel ? qSel : qBar);
            qpText(s, x + 1, 0, names[i], sel ? qSel : qBar, sel ? qSelHot : qHot);
            qBarX.push_back({x, w});
            x += w + 1;
        }
        qBoxes.clear();
        int bx = 0, by = 1;
        for (size_t lv = 1; lv < menus.size(); ++lv) {
            const MenuT& m = menus[lv];
            int w = 0;
            for (const Item& itm : m.items) w = std::max(w, (int)plain(itm.name).size() + (itm.sub ? 3 : 0));
            w += 4;
            int h = (int)m.items.size() + 2;
            if (lv == 1) {
                bx = qBarX[std::max(0, active)].first;
                by = 1;
            } else {
                const QBox& pb = qBoxes.back();
                bx = pb.x + pb.w - 3;
                by = pb.y + menus[lv - 1].sel + 1;
            }
            bx = std::max(0, std::min(bx, W - w - 2));
            by = std::max(1, std::min(by, H - h - 1));
            s.fill(bx, by, w, h, U' ', qBar);
            s.box(bx, by, w, h, qBar, false);
            s.shadow(bx, by, w, h);
            for (int i = 0; i < (int)m.items.size(); ++i) {
                bool sel = i == m.sel;
                uint8_t a = sel ? qSel : qBar;
                s.fill(bx + 1, by + 1 + i, w - 2, 1, U' ', a);
                qpText(s, bx + 2, by + 1 + i, m.items[i].name, a, sel ? qSelHot : qHot);
                if (m.items[i].sub) s.put(bx + w - 3, by + 1 + i, 0x25BA, a);
            }
            qBoxes.push_back({(int)lv, bx, by, w, h});
        }
    }
    void qpDrawInput(Screen& s) {
        int y = 1;
        s.fill(0, y, W, 1, U' ', cText);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, y, cText, cText, W);
            return;
        }
        if (pk.on) {
            std::u32string t = pk.label + pk.prefix + pk.input;
            s.text(0, y, t, cText, W);
            s.curOn = true;
            s.curX = std::min(W - 1, (int)t.size());
            s.curY = y;
            s.curBlock = false;
            // the choices in a box
            int n = (int)pk.items.size();
            int bw = 16;
            for (auto& i : pk.items) bw = std::max(bw, (int)i.size() + 4);
            int rows = std::min(n, std::max(1, H - 8));
            int top = std::max(0, std::min(pk.sel - rows / 2, n - rows));
            int bx = std::min(W - bw - 1, (int)pk.label.size()), by = 2;
            s.fill(bx, by, bw, rows + 2, U' ', qBar);
            s.box(bx, by, bw, rows + 2, qBar, false);
            if (n == 0) s.text(bx + 2, by + 1, pk.names ? "(no names)" : "(no files)", qBar);
            for (int i = 0; i < rows && top + i < n; ++i)
                s.text(bx + 2, by + 1 + i, pk.items[top + i], top + i == pk.sel && pk.input.empty() ? qSel : qBar, bw - 4);
            return;
        }
        if (ra.on) {
            std::u32string t = ra.label;
            if (ra.typing) t += ra.typed;
            else if (ra.anchored) t += U8(sheet::rangeName(Range(ra.ac, ra.ar, curC(), curR())));
            else t += U8(sheet::cellName(curC(), curR()));
            if (ra.anchored && !ra.typing && ra.ac == curC() && ra.ar == curR()) t += U("..") + U8(sheet::cellName(curC(), curR()));
            s.text(0, y, t, cText, W);
            s.curOn = true;
            s.curX = std::min(W - 1, (int)t.size());
            s.curY = y;
            return;
        }
        if (editing) {
            int room = W - 1;
            int scroll = std::max(0, ecur - room + 1);
            s.text(0, y, ebuf.substr(std::min((size_t)scroll, ebuf.size())), cText, room);
            s.curOn = true;
            s.curX = ecur - scroll;
            s.curY = y;
            s.curBlock = overtype;
            return;
        }
        // the current cell: address, format, width, protection and contents
        const Sheet& sh = S();
        int c = curC(), r = curR();
        std::string l = sheet::cellName(c, r) + ": ";
        const sheet::Cell* cl = sh.get(c, r);
        if (cl) {
            std::string ft = sheet::formatTag(cl->fmt);
            if (!ft.empty()) l += ft + " ";
        }
        if (cl && !(cl->fmt & sheet::F_PROT)) l += "U ";
        if (sh.width[c]) l += "[W" + std::to_string(sh.width[c]) + "] ";
        l += sh.contents(c, r);
        s.text(0, y, U8(l), cText, W);
    }
    void qpDrawStatus(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', qStatus);
        std::u32string left;
        if (!errText.empty()) left = errText;
        else if (menus.size() > 1) {
            const MenuT& m = menus.back();
            const Item& itm = m.items[m.sel];
            left = U8(itm.desc);
            if (left.empty() && itm.sub) {
                MenuT sm = itm.sub();
                std::string d;
                for (size_t i = 0; i < sm.items.size(); ++i) d += (i ? "  " : "") + plain(sm.items[i].name);
                left = U8(d);
            }
        } else if (!msg.empty()) left = msg;
        else left = (B.path.empty() ? U("SHEET1.WQ1") : fromW(upperW(fileNameOf(B.path)))) + U("  [1]");
        s.text(1, y, left, qStatus, W - 22);
        std::vector<std::string> ind;
        if (endKey) ind.push_back("END");
        if (S().circular) ind.push_back("CIRC");
        if (S().needCalc) ind.push_back("CALC");
        if (A.capsLock()) ind.push_back("CAP");
        if (editing && overtype) ind.push_back("OVR");
        std::string md = mode();
        if (md == "MENU") md = "MENU";
        ind.push_back(md);
        int x = W;
        for (int i = (int)ind.size() - 1; i >= 0; --i) {
            int n = (int)ind[i].size();
            x -= n + 1;
            bool modeInd = i == (int)ind.size() - 1;
            s.text(x, y, ind[i].c_str(), modeInd ? AT(WHITE, qStatus >> 4 == CYAN ? BLUE : BLACK) : qStatus);
        }
    }
    static std::wstring upperW(std::wstring s) {
        for (auto& c : s) c = (wchar_t)towupper(c);
        return s;
    }
    bool qpMouse(int x, int y) {
        if (pr.type != Prompt::NONE || ra.on || pk.on) return false;
        if (y == 0) {
            for (int i = 0; i < (int)qBarX.size(); ++i)
                if (x >= qBarX[i].first && x < qBarX[i].first + qBarX[i].second) {
                    if (editing) commitEntry(0, 0);
                    qpOpen(i);
                    return true;
                }
            return true;
        }
        for (int b = (int)qBoxes.size() - 1; b >= 0; --b) {
            const QBox& q = qBoxes[b];
            if (x >= q.x && x < q.x + q.w && y > q.y && y < q.y + q.h - 1) {
                while ((int)menus.size() > q.menu + 1) menus.pop_back();
                MenuT& m = menus[q.menu];
                m.sel = y - q.y - 1;
                choose(m.sel);
                return true;
            }
        }
        if (!menus.empty()) {  // a click outside the menus closes them
            menus.clear();
            return true;
        }
        return false;
    }
    // ============================================================ Lotus Symphony
    // The same worksheet as 1-2-3, seen through Symphony's windows: each window has a name and a
    // type - SHEET (1-2-3's worksheet and commands), DOC (word processing; each paragraph is a
    // long label in one column of the worksheet), GRAPH (the current graph), FORM (a data-entry
    // form over a database range of the worksheet) or COMM (the communications session). F9 is
    // SERVICES (Window, File, Print, Configuration, New, Exit), F10 the window type's MENU,
    // Alt-F10 TYPE changes the window's type, Alt-F9 SWITCH goes back to the previous type, F6
    // WINDOW goes to the next window, F8 CALC recalculates.
    enum WinType { W_SHEET = 0, W_DOC, W_GRAPH, W_FORM, W_COMM };
    struct SymWin {
        std::string name = "MAIN";
        int type = W_SHEET, prevType = W_SHEET;
        Pane pn;
        int docC = 0, docR = 0, margin = 72;   // DOC: where its paragraphs are stored
        int dbC = -1, dbR = 0;                 // FORM: the database's field-name row
        std::vector<std::string> fields;       // FORM: field names
        std::vector<char> ftype;               // 'L' label, 'N' number
        std::vector<int> fwidth;
        int rec = 0, field = 0;
    };
    static std::vector<SymWin>& symWins() {
        static std::vector<SymWin> w(1);
        return w;
    }
    static int& symCurRef() {
        static int c = 0;
        return c;
    }
    SymWin& SW() {
        auto& w = symWins();
        int& c = symCurRef();
        if (c < 0 || c >= (int)w.size()) c = 0;
        return w[c];
    }
    static const char* typeName(int t) {
        static const char* n[] = {"SHEET", "DOC", "GRAPH", "FORM", "COMM"};
        return n[std::clamp(t, 0, 4)];
    }
    bool symBusy() const { return pr.type != Prompt::NONE || pk.on || ra.on || editing || !menus.empty(); }

    void symUseWindow(int i) {
        auto& w = symWins();
        if (i < 0 || i >= (int)w.size()) return;
        symLeaveDoc();
        SW().pn = pane[0];
        symCurRef() = i;
        pane[0] = SW().pn;
        split = 0;
        ap = 0;
        symEnter();
    }
    void symEnter() {
        if (SW().type == W_DOC) symLoadDoc();
        if (SW().type == W_COMM) comm().init(A.hwnd);
    }
    void symSetType(int t) {
        if (SW().type == t) return;
        symLeaveDoc();
        if (t == W_DOC && SW().type != W_DOC && SW().docC == 0 && SW().docR == 0) {
            // a DOC window keeps its text in the worksheet: at the cell pointer
            SW().docC = curC();
            SW().docR = curR();
        }
        SW().prevType = SW().type;
        SW().type = t;
        symEnter();
    }

    // ---------------------------------------------------------------- drawing
    void symDraw(Screen& s) {
        int t = SW().type;
        if (t == W_SHEET) {
            drawPanes(s);
        } else if (t == W_DOC) {
            symDrawDoc(s);
        } else if (t == W_GRAPH) {
            const sheet::GraphSet& g = S().graph;
            bool any = false;
            for (int i = 0; i < 6; ++i) any = any || g.has[i];
            if (any) drawGraph(s);
            else {
                s.clear(cText);
                s.text(2, 4, "No graph ranges are defined: F10 (MENU) sets them, as /Graph does in 1-2-3.", cText, W - 4);
            }
        } else if (t == W_FORM) {
            symDrawForm(s);
        } else if (t == W_COMM) {
            symDrawComm(s);
        }
        s.fill(0, 0, W, 2, U' ', cText);
        drawControlPanel(s);
        if (t != W_SHEET && !symBusy()) {
            s.fill(0, 0, std::max(0, W - 10), 1, U' ', cText);
            s.fill(0, 1, W, 1, U' ', cText);
        }
        if (t == W_DOC && !symBusy()) symDocPanel(s);
        if (t == W_FORM && !symBusy()) symFormPanel(s);
        if (t == W_COMM && !symBusy()) symCommPanel(s);
        symStatus(s);
        if (statOn) drawStatusScreen(s);
    }
    void symStatus(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cText);
        if (!errText.empty()) s.text(0, y, errText, cBright, W - 30);
        else if (!msg.empty() && !editing) s.text(0, y, fitMsg(msg, W - 30), cBright, W - 30);
        else s.text(0, y, clockText(), cText);
        std::vector<std::string> ind;
        if (endKey) ind.push_back("END");
        if (S().circular) ind.push_back("CIRC");
        if (S().needCalc) ind.push_back("CALC");
        if (A.capsLock()) ind.push_back("CAPS");
        if ((editing || docEd) && overtype) ind.push_back("OVR");
        std::u32string name = U8(SW().name);
        int x = W - (int)name.size() - 2;
        s.fill(x, y, (int)name.size() + 2, 1, U' ', cMode);
        s.text(x + 1, y, name, cMode);
        for (int i = (int)ind.size() - 1; i >= 0; --i) {
            x -= (int)ind[i].size() + 1;
            s.text(x, y, ind[i].c_str(), cMode);
        }
    }

    // ---------------------------------------------------------------- keys
    // true: handled. Function keys work in every window type; the other keys go to the
    // window's own handler unless a menu or prompt has them.
    bool symKey(const Key& k) {
        bool busy = symBusy();
        int t = SW().type;
        if (!busy) {
            if (!k.alt && !k.ctrl && k.vk == FK(9)) {
                eatChar = true;
                openMenu(servicesMenu());
                return true;
            }
            if (!k.alt && !k.ctrl && k.vk == FK(10)) {
                eatChar = true;
                symTypeMenuKey();
                return true;
            }
            if (k.alt && k.vk == FK(10)) {
                eatChar = true;
                openMenu(typeMenu());
                return true;
            }
            if (k.alt && k.vk == FK(9)) {
                eatChar = true;
                symSetType(SW().prevType);
                return true;
            }
            if (!k.alt && !k.ctrl && k.vk == FK(6)) {
                eatChar = true;
                symUseWindow((symCurRef() + 1) % (int)symWins().size());
                say(U("Window ") + U8(SW().name));
                return true;
            }
            if (k.alt && k.vk == FK(6)) {
                eatChar = true;
                say(U("Every window is shown full screen (zoomed)"));
                return true;
            }
            if (!k.alt && !k.ctrl && k.vk == FK(8)) {
                eatChar = true;
                S().recalc();
                return true;
            }
        }
        if (busy) return false;
        switch (t) {
            case W_DOC: symDocKey(k); return true;
            case W_FORM: symFormKey(k); return true;
            case W_COMM: symCommKey(k); return true;
            case W_GRAPH:
                if (k.vk == VK_ESCAPE) eatChar = true;
                return true;
            default: break;
        }
        // SHEET: 1-2-3's keys, except F9 / F10 above and F7 USER
        if (k.vk == FK(7)) {
            say(U("USER: no macro is named \\M ... (macros are not in this version)"));
            return true;
        }
        return false;
    }
    bool symChar(char32_t c) {
        if (symBusy()) return false;
        switch (SW().type) {
            case W_DOC: symDocChar(c); return true;
            case W_FORM: symFormChar(c); return true;
            case W_COMM:
                if (c >= 32 || c == 8 || c == 9 || c == 13 || c == 27 || c < 32) comm().typeChar(c);
                return true;
            case W_GRAPH: return true;
            default: break;
        }
        if (c == U'/' || c == U'<') {
            openMenu(sheetMenu());
            return true;
        }
        return false;
    }
    void symTypeMenuKey() {
        switch (SW().type) {
            case W_SHEET: openMenu(sheetMenu()); break;
            case W_DOC: openMenu(docMenu()); break;
            case W_GRAPH: openMenu(graphMenu()); break;
            case W_FORM: openMenu(formMenu()); break;
            case W_COMM: openMenu(commMenu()); break;
        }
    }

    // ---------------------------------------------------------------- menus
    MenuT typeMenu() {
        MenuT m;
        for (int t = 0; t < 5; ++t) {
            static const char* d[] = {"Spreadsheet", "Word processing", "Graph of the current graph settings",
                                      "Data entry form over a database range", "Communications"};
            m.items.push_back(it(typeName(t), d[t], [this, t] { symSetType(t); }));
        }
        m.sel = SW().type;
        return m;
    }
    MenuT servicesMenu() {
        MenuT m;
        m.items = {
            sub("Window", [this] { return windowSvc(); }, "Use  Create  Delete  Settings  Rename"),
            sub("File", [this] { return fileMenu(); }, "Save  Retrieve  Combine  Xtract  Erase  List  Import  Directory"),
            sub("Print", [this] { return printTargetMenu(); }, "Print a range of the worksheet"),
            sub("Configuration", [this] { return defaultMenu(); }, "Printer, directory, screen and clock settings"),
            sub("New", [this] {
                    return noYes("Do not erase", "Erase the worksheet and every window", [this] {
                        pushUndo();
                        S().clear();
                        B.path.clear();
                        symWins().assign(1, SymWin{});
                        symCurRef() = 0;
                        docEd.reset();
                        pane[0] = Pane{};
                        touch();
                    });
                }, "Erase the worksheet and start over"),
            sub("Exit", [this] { return quitMenu(); }, "End the Symphony session"),
        };
        return m;
    }
    MenuT windowSvc() {
        MenuT m;
        m.items = {
            sub("Use", [this] {
                    MenuT u;
                    for (int i = 0; i < (int)symWins().size(); ++i)
                        u.items.push_back(it(symWins()[i].name.c_str(), typeName(symWins()[i].type), [this, i] { symUseWindow(i); }));
                    u.sel = symCurRef();
                    return u;
                }, "Make another window the current one"),
            it("Create", "Create a new window", [this] {
                askL("Name for new window: ", U(""), [this](const std::u32string& v) {
                    std::string n = S8(upper(v));
                    if (n.empty()) return;
                    for (auto& w : symWins())
                        if (w.name == n) {
                            error("A window with that name already exists");
                            return;
                        }
                    MenuT tm;
                    for (int t = 0; t < 5; ++t)
                        tm.items.push_back(it(typeName(t), "Type of the new window", [this, n, t] {
                            symLeaveDoc();
                            SW().pn = pane[0];
                            SymWin w;
                            w.name = n;
                            symWins().push_back(w);
                            symCurRef() = (int)symWins().size() - 1;
                            pane[0] = Pane{};
                            if (t == W_DOC) {  // its text goes to the right of what the worksheet holds
                                Range e = S().extent();
                                SW().docC = S().empty() ? 0 : std::min(sheet::MAXCOL - 1, e.c2 + 2);
                                SW().docR = 0;
                            }
                            SW().type = t;
                            SW().prevType = W_SHEET;
                            symEnter();
                        }));
                    openMenu(tm);
                });
            }),
            sub("Delete", [this] {
                    MenuT d;
                    for (int i = 0; i < (int)symWins().size(); ++i) {
                        if (i == symCurRef()) continue;
                        d.items.push_back(it(symWins()[i].name.c_str(), "Delete this window (the worksheet keeps its contents)", [this, i] {
                            auto& w = symWins();
                            std::string cur = SW().name;
                            w.erase(w.begin() + i);
                            for (int k = 0; k < (int)w.size(); ++k)
                                if (w[k].name == cur) symCurRef() = k;
                        }));
                    }
                    if (d.items.empty()) d.items.push_back(it("(none)", "The current window cannot be deleted", [] {}));
                    return d;
                }, "Delete a window"),
            sub("Settings", [this] {
                    MenuT st;
                    st.items = {
                        sub("Type", [this] { return typeMenu(); }, "SHEET  DOC  GRAPH  FORM  COMM"),
                        it("Restrict", "DOC: the cell where the window's text starts", [this] {
                            askRange("Text starts at: ", false, [this](const Range& r) {
                                symLeaveDoc();
                                SW().docC = r.c1;
                                SW().docR = r.r1;
                                if (SW().type == W_DOC) symLoadDoc();
                            });
                        }),
                        it("Margin", "DOC: the right margin", [this] {
                            askNum("Right margin: ", SW().margin, 10, 240, [this](double v) {
                                SW().margin = (int)v;
                            });
                        }),
                    };
                    return st;
                }, "Type  Restrict  Margin"),
            it("Rename", "Rename the current window", [this] {
                askL("New name: ", U8(SW().name), [this](const std::u32string& v) {
                    std::string n = S8(upper(v));
                    if (!n.empty()) SW().name = n;
                });
            }),
        };
        return m;
    }
    MenuT sheetMenu() {
        MenuT rm = rangeMenu(), dm = dataMenu(), gm = globalMenu();
        MenuT range;
        auto pickItem = [](MenuT& from, int i, const char* rename = nullptr) {
            Item x = from.items[std::min(i, (int)from.items.size() - 1)];
            if (rename) x.name = rename;
            return x;
        };
        range.items = {pickItem(rm, 1, "Label-Alignment"), pickItem(rm, 3), pickItem(dm, 0), pickItem(rm, 8), pickItem(rm, 7, "Values"),
                       pickItem(rm, 5), pickItem(rm, 6), pickItem(dm, 2)};
        MenuT settings = gm;
        settings.items.push_back(sub("Titles", [this] { return titlesMenu(); }, "Freeze rows or columns on the screen"));
        MenuT m;
        m.items = {
            it("Copy", "Copy a cell or range of cells", [this] { copyMove(false); }),
            it("Move", "Move a cell or range of cells", [this] { copyMove(true); }),
            it("Erase", "Erase a range", [this] {
                askRange("Range to erase: ", true, [this](const Range& r) {
                    if (protectedRange(r)) return;
                    pushUndo();
                    S().eraseRange(r);
                    touch();
                });
            }),
            sub("Insert", [this] { return insDelMenu(false); }, "Columns  Rows"),
            sub("Delete", [this] { return insDelMenu(true); }, "Columns  Rows"),
            sub("Width", [this] { return columnMenu(); }, "Set  Restore  Hide  Display"),
            sub("Format", [this] { return formatMenu(false); }, "Currency  Punctuated  Fixed  ..."),
            sub("Range", [range] { return range; }, "Label-Alignment  Name  Fill  Transpose  Values  Protect  Distribution"),
            it("Graph", "Graph settings (the GRAPH window draws it)", [this] { openMenu(graphMenu()); }),
            sub("Query", [this] { return sortMenu(); }, "Record-Sort: sort a database range"),
            sub("Settings", [settings] { return settings; }, "Global format, label prefix, width, recalculation, protection, titles"),
        };
        return m;
    }

    // ---------------------------------------------------------------- DOC
    std::unique_ptr<Editor> docEd;
    int docVer = -1;
    int docRows = 0;          // how many rows the text used when loaded / last stored
    int docBlock = 0;         // 0 none, 1 Erase, 2 Copy, 3 Move (marking the block), 4 Copy/Move: where to?
    void symLoadDoc() {
        SymWin& w = SW();
        docEd = std::make_unique<Editor>(std::make_shared<Document>());
        setLayout(*docEd, true, std::max(10, w.margin), 8, 0, false);
        int last = w.docR - 1;
        for (const auto& kv : S().cells) {
            int c = (int)(kv.first >> 16), r = (int)(kv.first & 0xFFFF);
            if (c == w.docC && r >= w.docR && kv.second.kind != sheet::C_EMPTY) last = std::max(last, r);
        }
        std::u32string text;
        for (int r = w.docR; r <= last; ++r) {
            if (r > w.docR) text += U'\n';
            const sheet::Cell* c = S().get(w.docC, r);
            if (!c) continue;
            if (c->kind == sheet::C_LABEL) text += U8(c->text);
            else text += U8(S().contents(w.docC, r));
        }
        if (!text.empty()) docEd->insertText(text);
        docEd->docHome(false);
        docEd->doc->dirty = false;
        docVer = docEd->doc->version;
        docRows = last - w.docR + 1;
        docBlock = 0;
    }
    // the paragraphs back into the worksheet column
    void symStoreDoc() {
        if (!docEd || docEd->doc->version == docVer) return;
        SymWin& w = SW();
        std::u32string all = docEd->doc->text(Pos{}, docEd->doc->end());
        std::vector<std::u32string> paras(1);
        for (char32_t c : all) {
            if (c == U'\n') paras.emplace_back();
            else paras.back() += c;
        }
        while (!paras.empty() && paras.back().empty()) paras.pop_back();
        int n = (int)paras.size();
        for (int i = 0; i < std::max(n, docRows); ++i) {
            int r = w.docR + i;
            if (r >= sheet::MAXROW) break;
            if (i >= n || paras[i].empty()) {
                S().erase(w.docC, r);
                continue;
            }
            sheet::Cell& c = S().at(w.docC, r);
            c.kind = sheet::C_LABEL;
            c.text = S8(paras[i]);
            c.prefix = '\'';
            c.expr.reset();
        }
        docRows = n;
        docVer = docEd->doc->version;
        S().changed();
        B.dirty = true;
    }
    void symLeaveDoc() {
        if (SW().type == W_DOC && docEd) symStoreDoc();
    }
    void symDrawDoc(Screen& s) {
        if (!docEd) symLoadDoc();
        Editor& e = *docEd;
        setLayout(e, true, std::max(10, std::min(SW().margin, W - 1)), 8, 0, false);
        s.clear(cText);
        TextStyle st;
        st.text = cText;
        st.bold = cBright;
        st.under = cText;
        st.ital = cText;
        st.boldUnder = cBright;
        st.sel = cPointer;
        st.realUnder = false;
        st.hardPage = U'-';
        st.pageAttr = cText;
        int h = H - 3;
        drawText(s, e, 0, 2, W, h, st, !symBusy());
        s.curBlock = overtype;
        if (symBusy()) s.curOn = s.curOn && (pr.type != Prompt::NONE);
    }
    void symDocPanel(Screen& s) {
        Editor& e = *docEd;
        e.ensureLayout();
        int line = e.lay.lineOf(e.cur) + 1;
        int page = (line - 1) / 54 + 1;
        std::u32string l = U("Line ") + itou(line) + U("    Char ") + itou(e.curCol() + 1) + U("    Page ") + itou(page);
        if (docBlock == 1) l = U("Erase what block?  (move to highlight it, Enter erases, Esc cancels)");
        if (docBlock == 2 || docBlock == 3) l = docBlock == 2 ? U("Copy what block?  (highlight it, then Enter)") : U("Move what block?  (highlight it, then Enter)");
        if (docBlock == 4) l = U("To where?  (move the cursor, then Enter)");
        s.text(0, 0, l, cText, W - 8);
        std::u32string where = U8(sheet::cellName(SW().docC, SW().docR + e.cur.p));
        s.text(0, 1, U("Text stored in ") + where, cText, W);
    }
    void symDocKey(const Key& k) {
        if (!docEd) symLoadDoc();
        Editor& e = *docEd;
        bool ext = docBlock >= 1 && docBlock <= 3;
        int rows = std::max(1, H - 4);
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            if (docBlock) {
                docBlock = 0;
                e.selOn = false;
            }
            return;
        }
        if (docBlock && k.vk == VK_RETURN) {
            eatChar = true;
            if (docBlock == 1) {
                if (e.hasSel()) e.deleteSel();
                docBlock = 0;
            } else if (docBlock == 2 || docBlock == 3) {
                if (!e.hasSel()) return;
                if (docBlock == 3) e.cut();
                else e.copy();
                e.selOn = false;
                docBlock = 4;
            } else if (docBlock == 4) {
                e.paste(e.clip);
                docBlock = 0;
            }
            symStoreDoc();
            return;
        }
        if (k.ctrl) {
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(ext); return;
                case VK_RIGHT: e.wordRight(ext); return;
                case VK_HOME: e.docHome(ext); return;
                case VK_END: e.docEnd(ext); return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: e.left(ext); return;
            case VK_RIGHT: e.right(ext); return;
            case VK_UP: e.up(ext); return;
            case VK_DOWN: e.down(ext); return;
            case VK_HOME: e.lineHome(ext); return;
            case VK_END: e.lineEnd(ext); return;
            case VK_PRIOR: e.pageUp(rows, ext); return;
            case VK_NEXT: e.pageDown(rows, ext); return;
            default: break;
        }
        if (docBlock) return;
        switch (k.vk) {
            case VK_RETURN: eatChar = true; e.newline(); break;
            case VK_BACK: eatChar = true; e.backspace(); break;
            case VK_DELETE: e.del(); break;
            case VK_INSERT: overtype = !overtype; break;
            case VK_TAB: eatChar = true; e.insertText(U"     "); break;
            case FK(2): say(U("Paragraphs are justified as you type")); break;
            case FK(5):
                askNum("Go to line: ", e.lay.lineOf(e.cur) + 1, 1, 1e9, [this](double v) {
                    Editor& ed = *docEd;
                    ed.docHome(false);
                    ed.down(false, (int)v - 1);
                });
                break;
            default: break;
        }
        symStoreDoc();
    }
    void symDocChar(char32_t c) {
        if (!docEd || docBlock || c < 32) return;
        docEd->overwrite = overtype;
        docEd->typeChar(c);
        symStoreDoc();
    }
    MenuT docMenu() {
        MenuT m;
        auto block = [this](int kind) {
            return [this, kind] {
                docBlock = kind;
                docEd->anchor = docEd->cur;
                docEd->selOn = true;
                docEd->selSticky = true;
            };
        };
        m.items = {
            it("Copy", "Copy a block of text", block(2)),
            it("Move", "Move a block of text", block(3)),
            it("Erase", "Erase a block of text", block(1)),
            it("Search", "Find text", [this] {
                askL("Search for: ", docEd->find.text, [this](const std::u32string& v) {
                    if (v.empty()) return;
                    docEd->find.text = v;
                    docEd->find.backward = false;
                    if (!docEd->findNext()) error("String not found");
                    docEd->selOn = false;
                });
            }),
            it("Replace", "Replace text", [this] {
                askL("Replace what: ", docEd->find.text, [this](const std::u32string& a) {
                    if (a.empty()) return;
                    askL("Replace with: ", docEd->find.repl, [this, a](const std::u32string& b) {
                        docEd->find.text = a;
                        docEd->find.repl = b;
                        docEd->docHome(false);
                        int n = docEd->replaceAll();
                        symStoreDoc();
                        say(itou(n) + U(" replaced"));
                    });
                });
            }),
            it("Justify", "Reform paragraphs to the margins", [this] { say(U("Paragraphs are justified as you type")); }),
            sub("Format", [this] {
                    MenuT f;
                    f.items = {it("Margins", "Right margin of the window", [this] {
                        askNum("Right margin: ", SW().margin, 10, 240, [this](double v) { SW().margin = (int)v; });
                    })};
                    return f;
                }, "Margins"),
            it("Page", "Insert a page break", [this] {
                docEd->hardPage();
                symStoreDoc();
            }),
            it("Line-Marker", "Go to a line", [this] {
                askNum("Go to line: ", 1, 1, 1e9, [this](double v) {
                    docEd->docHome(false);
                    docEd->down(false, (int)v - 1);
                });
            }),
            it("Quit", "Return to typing", [] {}),
        };
        return m;
    }

    // ---------------------------------------------------------------- FORM
    bool fEditing = false;
    std::u32string fBuf;
    int fCur = 0;
    int formRecords() {
        SymWin& w = SW();
        if (w.dbC < 0) return 0;
        int n = 0;
        for (int r = w.dbR + 1; r < sheet::MAXROW; ++r) {
            bool any = false;
            for (int f = 0; f < (int)w.fields.size(); ++f) {
                const sheet::Cell* c = S().get(w.dbC + f, r);
                if (c && c->kind != sheet::C_EMPTY) any = true;
            }
            if (!any) break;
            ++n;
        }
        return n;
    }
    std::string formValue(int rec, int f) {
        SymWin& w = SW();
        int r = w.dbR + 1 + rec;
        const sheet::Cell* c = S().get(w.dbC + f, r);
        if (!c || c->kind == sheet::C_EMPTY) return "";
        if (c->kind == sheet::C_LABEL) return c->text;
        int al = 0;
        std::string d = S().display(w.dbC + f, r, 30, &al);
        size_t a = d.find_first_not_of(' ');
        return a == std::string::npos ? "" : d.substr(a, d.find_last_not_of(' ') - a + 1);
    }
    void symDrawForm(Screen& s) {
        s.clear(cText);
        SymWin& w = SW();
        if (w.dbC < 0) {
            s.text(2, 3, "This FORM window has no database yet.", cBright);
            s.text(2, 5, "In a SHEET window type the field names down a column, e.g.", cText);
            s.text(6, 6, "Name", cText);
            s.text(6, 7, "Phone:L:14", cText);
            s.text(6, 8, "Amount:N:10", cText);
            s.text(2, 10, "(name, then :L for text or :N for numbers, then the width), then", cText);
            s.text(2, 11, "come back here and choose F10 Generate and point at those labels.", cText);
            return;
        }
        int n = formRecords();
        int lw = 0;
        for (auto& f : w.fields) lw = std::max(lw, (int)f.size());
        int x0 = 3, vx = x0 + lw + 2;
        std::u32string head = w.rec >= n ? U("New record") : U("Record ") + itou(w.rec + 1) + U(" of ") + itou(n);
        s.text(x0, 3, head, cBright);
        s.box(x0 - 2, 4, std::min(W - 2, vx + 44) - (x0 - 2), (int)w.fields.size() + 2, cText, false);
        for (int f = 0; f < (int)w.fields.size(); ++f) {
            int y = 5 + f;
            s.text(x0, y, U8(w.fields[f]), cText);
            int fw = std::min(w.fwidth[f], W - vx - 3);
            bool sel = f == w.field;
            std::u32string v = sel && fEditing ? fBuf : U8(w.rec < n ? formValue(w.rec, f) : std::string());
            s.fill(vx, y, fw, 1, U' ', sel ? cPointer : cBorder);
            s.text(vx, y, v, sel ? cPointer : cBorder, fw);
            if (sel && fEditing) {
                s.curOn = true;
                s.curX = vx + std::min(fCur, fw - 1);
                s.curY = y;
                s.curBlock = false;
            }
        }
        s.text(x0, 7 + (int)w.fields.size(), "Up/Down field  PgUp/PgDn record  Ins new  Del delete  F10 menu", cText, W - 4);
    }
    void symFormPanel(Screen& s) {
        SymWin& w = SW();
        if (w.dbC < 0) {
            s.text(0, 0, "FORM: F10 Generate makes a form from a list of field names", cText, W - 8);
            return;
        }
        std::string cell = sheet::cellName(w.dbC + w.field, w.dbR + 1 + w.rec);
        s.text(0, 0, U8("Database " + sheet::rangeName(Range(w.dbC, w.dbR, w.dbC + (int)w.fields.size() - 1, w.dbR + std::max(1, formRecords()))) +
                        "    field " + w.fields[w.field] + " in " + cell),
               cText, W - 8);
    }
    void formCommit() {
        SymWin& w = SW();
        if (!fEditing) return;
        fEditing = false;
        std::string t = S8(fBuf);
        int c = w.dbC + w.field, r = w.dbR + 1 + w.rec;
        pushUndo();
        if (t.empty()) S().erase(c, r);
        else {
            std::string err;
            std::string in = w.ftype[w.field] == 'N' ? t : "'" + t;
            if (!S().enter(c, r, in, err)) {
                error(U8(err.empty() ? std::string("Invalid entry") : err));
                return;
            }
        }
        touch();
    }
    void symFormKey(const Key& k) {
        SymWin& w = SW();
        if (w.dbC < 0) {
            if (k.vk == VK_ESCAPE) eatChar = true;
            return;
        }
        int n = formRecords(), nf = (int)w.fields.size();
        if (fEditing) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; fEditing = false; return;
                case VK_RETURN:
                case VK_TAB:
                case VK_DOWN:
                    eatChar = k.vk != VK_DOWN;
                    formCommit();
                    if (k.vk == VK_RETURN && w.field == nf - 1) {  // the last field: on to the next (or a new) record
                        ++w.rec;
                        w.field = 0;
                        return;
                    }
                    w.field = (w.field + 1) % nf;
                    return;
                case VK_UP:
                    formCommit();
                    w.field = (w.field + nf - 1) % nf;
                    return;
                case VK_LEFT: if (fCur > 0) --fCur; return;
                case VK_RIGHT: if (fCur < (int)fBuf.size()) ++fCur; return;
                case VK_HOME: fCur = 0; return;
                case VK_END: fCur = (int)fBuf.size(); return;
                case VK_BACK: eatChar = true; if (fCur > 0) fBuf.erase(--fCur, 1); return;
                case VK_DELETE: if (fCur < (int)fBuf.size()) fBuf.erase(fCur, 1); return;
                case VK_PRIOR:
                case VK_NEXT: formCommit(); break;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; return;
            case VK_UP: w.field = (w.field + nf - 1) % nf; return;
            case VK_DOWN:
            case VK_TAB: eatChar = true; w.field = (w.field + 1) % nf; return;
            case VK_PRIOR: if (w.rec > 0) --w.rec; return;
            case VK_NEXT: if (w.rec < n) ++w.rec; return;  // past the last: a new record
            case VK_HOME: w.rec = 0; return;
            case VK_END: w.rec = std::max(0, n - 1); return;
            case VK_INSERT: w.rec = n; w.field = 0; return;
            case VK_RETURN:
            case FK(2):
                eatChar = true;
                fEditing = true;
                fBuf = U8(w.rec < n ? formValue(w.rec, w.field) : std::string());
                fCur = (int)fBuf.size();
                return;
            case VK_DELETE:
                if (w.rec >= n) return;
                openMenu(noYes("Do not delete", "Delete this record", [this] {
                    SymWin& ww = SW();
                    pushUndo();
                    int nn = formRecords();
                    Range src(ww.dbC, ww.dbR + 2 + ww.rec, ww.dbC + (int)ww.fields.size() - 1, ww.dbR + nn);
                    Range last(ww.dbC, ww.dbR + nn, ww.dbC + (int)ww.fields.size() - 1, ww.dbR + nn);
                    if (ww.rec + 1 < nn) S().move(src, ww.dbC, ww.dbR + 1 + ww.rec);
                    S().eraseRange(last);
                    if (ww.rec >= formRecords() && ww.rec > 0) --ww.rec;
                    touch();
                }));
                return;
            default: return;
        }
    }
    void symFormChar(char32_t c) {
        SymWin& w = SW();
        if (w.dbC < 0 || c < 32) return;
        if (!fEditing) {
            fEditing = true;
            fBuf.clear();
            fCur = 0;
        }
        fBuf.insert(fBuf.begin() + fCur++, c);
    }
    MenuT formMenu() {
        MenuT m;
        m.items = {
            it("Generate", "Make a form from a column of field names", [this] {
                askRange("Range of field names: ", true, [this](const Range& r) {
                    std::vector<std::string> names;
                    std::vector<char> types;
                    std::vector<int> widths;
                    for (int row = r.r1; row <= r.r2; ++row)
                        for (int col = r.c1; col <= r.c2; ++col) {
                            const sheet::Cell* c = S().get(col, row);
                            if (!c || c->kind != sheet::C_LABEL || c->text.empty()) continue;
                            std::string spec = c->text, nm = spec;
                            char ty = 'L';
                            int wd = 20;
                            size_t a = spec.find(':');
                            if (a != std::string::npos) {
                                nm = spec.substr(0, a);
                                std::string rest = spec.substr(a + 1);
                                if (!rest.empty()) ty = (char)std::toupper((unsigned char)rest[0]);
                                size_t b = rest.find(':');
                                if (b != std::string::npos) wd = std::clamp(std::atoi(rest.substr(b + 1).c_str()), 1, 60);
                            }
                            if (ty != 'N') ty = 'L';
                            names.push_back(nm);
                            types.push_back(ty);
                            widths.push_back(wd);
                        }
                    if (names.empty()) {
                        error("No field names in that range");
                        return;
                    }
                    SymWin& w = SW();
                    w.fields = names;
                    w.ftype = types;
                    w.fwidth = widths;
                    w.dbC = r.c1;
                    w.dbR = r.r2 + 2;
                    w.rec = 0;
                    w.field = 0;
                    pushUndo();
                    for (int f = 0; f < (int)names.size(); ++f) {  // the database's field-name row
                        sheet::Cell& c = S().at(w.dbC + f, w.dbR);
                        c.kind = sheet::C_LABEL;
                        c.text = names[f];
                        c.prefix = '\'';
                        c.expr.reset();
                        S().setWidth(w.dbC + f, std::max(widths[f] + 1, 9));
                    }
                    touch();
                    say(U("Database range starts at ") + U8(sheet::cellName(w.dbC, w.dbR)));
                });
            }),
            it("Criteria", "Find a record: field=value", [this] {
                if (SW().dbC < 0) return;
                askL("Find (field=text): ", U(""), [this](const std::u32string& v) {
                    std::string q = S8(v);
                    size_t eq = q.find('=');
                    SymWin& w = SW();
                    int f = 0;
                    std::string want = q;
                    if (eq != std::string::npos) {
                        std::string fn = q.substr(0, eq);
                        want = q.substr(eq + 1);
                        f = -1;
                        for (int i = 0; i < (int)w.fields.size(); ++i)
                            if (S8(upper(U8(w.fields[i]))) == S8(upper(U8(fn)))) f = i;
                        if (f < 0) {
                            error("No such field");
                            return;
                        }
                    }
                    std::string lw = S8(upper(U8(want)));
                    int n = formRecords();
                    for (int k = 1; k <= n; ++k) {
                        int rec = (w.rec + k) % n;
                        if (S8(upper(U8(formValue(rec, f)))).find(lw) != std::string::npos) {
                            w.rec = rec;
                            w.field = f;
                            return;
                        }
                    }
                    error("No matching record");
                });
            }),
            it("Record-Sort", "Sort the records by a field", [this] {
                if (SW().dbC < 0) return;
                askL("Sort by field: ", U8(SW().fields[SW().field]), [this](const std::u32string& v) {
                    SymWin& w = SW();
                    int f = -1;
                    for (int i = 0; i < (int)w.fields.size(); ++i)
                        if (upper(U8(w.fields[i])) == upper(v)) f = i;
                    if (f < 0) {
                        error("No such field");
                        return;
                    }
                    int n = formRecords();
                    if (n < 2) return;
                    pushUndo();
                    S().sort(Range(w.dbC, w.dbR + 1, w.dbC + (int)w.fields.size() - 1, w.dbR + n), f, true, -1, true);
                    touch();
                });
            }),
            sub("Initialize", [this] {
                    return noYes("Keep the records", "Erase every record of the database", [this] {
                        SymWin& w = SW();
                        int n = formRecords();
                        if (n) {
                            pushUndo();
                            S().eraseRange(Range(w.dbC, w.dbR + 1, w.dbC + (int)w.fields.size() - 1, w.dbR + n));
                            touch();
                        }
                        w.rec = 0;
                    });
                }, "Erase all the records"),
            it("Quit", "Return to the form", [] {}),
        };
        return m;
    }

    // ---------------------------------------------------------------- COMM
    static Session& comm() { return Session::get(); }
    int capR = -1, capC = 0;          // Capture Range: the next row
    std::string capLine;
    void symDrawComm(Screen& s) {
        Session& S2 = comm();
        S2.init(A.hwnd);
        S2.poll();
        int rows = std::max(1, H - 3);
        S2.resize(W, rows);
        s.clear(cText);
        Terminal& t = S2.term;
        for (int y = 0; y < rows && y < t.rows; ++y)
            for (int x = 0; x < W && x < t.cols; ++x) {
                const TCell& c = t.at(x, y);
                s.put(x, 2 + y, c.ch, c.at, c.fx);
            }
        if (!symBusy() && t.cursorOn) {
            s.curOn = true;
            s.curX = std::min(t.cx, W - 1);
            s.curY = 2 + t.cy;
            s.curBlock = false;
        }
    }
    void symCommPanel(Screen& s) {
        Session& S2 = comm();
        std::string l;
        if (S2.xfer && !S2.xfer->done) {
            const XferStatus& st = S2.xfer->st;
            l = std::string(protoName(S2.xfer->proto)) + (S2.xfer->sending ? " sending " : " receiving ") + st.file + "  " +
                std::to_string(st.bytes) + (st.total ? "/" + std::to_string(st.total) : "") + " bytes  " + std::to_string(S2.cps()) +
                " cps   (Esc aborts)";
        } else if (S2.online()) {
            l = "On-line to " + S2.connName + "  " + S2.elapsed();
        } else if (S2.dialing()) {
            l = "Calling " + S2.connName + "...  (Esc cancels)";
        } else {
            l = "Off-line: F10 Phone Call dials";
        }
        if (capR >= 0) l += "   Capturing to " + sheet::cellName(capC, capR);
        else if (S2.capturing()) l += "   Capturing to " + S2.capPath;
        s.text(0, 0, U8(l), cText, W - 8);
        if (!S2.status.empty() && GetTickCount64() - S2.statusAt < 8000) s.text(0, 1, U8(S2.status), cText, W);
    }
    void symCommKey(const Key& k) {
        Session& S2 = comm();
        if (k.vk == VK_ESCAPE) {
            if (S2.xfer && !S2.xfer->done) {
                eatChar = true;
                S2.cancelXfer();
                return;
            }
            if (S2.dialing()) {
                eatChar = true;
                S2.cancelDial();
                return;
            }
        }
        if (k.vk == VK_RETURN || k.vk == VK_BACK || k.vk == VK_TAB || k.vk == VK_ESCAPE) eatChar = true;
        if (S2.online()) S2.key(k.vk, k.shift, k.ctrl, k.alt);
    }
    void commCaptureHook() {
        comm().textHook = [this](char32_t c) {
            if (capR < 0) return;
            if (c == U'\n') {
                if (!capLine.empty()) {
                    sheet::Cell& cl = S().at(capC, capR);
                    cl.kind = sheet::C_LABEL;
                    cl.text = capLine;
                    cl.prefix = '\'';
                    cl.expr.reset();
                    B.dirty = true;
                }
                capLine.clear();
                if (++capR >= sheet::MAXROW) capR = -1;
                return;
            }
            if (c >= 32 && capLine.size() < 240) capLine += S8(std::u32string(1, c));
        };
    }
    MenuT commMenu() {
        MenuT m;
        m.items = {
            sub("Phone", [this] {
                    MenuT p;
                    p.items = {
                        it("Call", "Call a Telnet address (host:port) or an entry of the dialing directory", [this] {
                            askL("Call (address or directory entry): ", U(""), [this](const std::u32string& v) {
                                std::string a = S8(v);
                                if (a.empty()) return;
                                Session& S2 = comm();
                                for (int i = 0; i < (int)S2.book.entries.size(); ++i)
                                    if (S8(upper(U8(S2.book.entries[i].name))) == S8(upper(v))) {
                                        S2.dial(i);
                                        return;
                                    }
                                S2.dialAddress(a, "Telnet");
                            });
                        }),
                        it("Answer", "Wait for a caller (host mode)", [this] { comm().hostMode(); }),
                        it("Hangup", "End the call", [this] { comm().hangup(); }),
                    };
                    return p;
                }, "Call  Answer  Hangup"),
            it("Login", "Run a log-in script (.SCR)", [this] {
                askL("Script: ", U(""), [this](const std::u32string& v) {
                    std::string err;
                    if (!v.empty() && !comm().runScript(S8(v), err)) error(U8(err));
                });
            }),
            it("Transmit-Range", "Send the text of a worksheet range, line by line", [this] {
                askRange("Range to transmit: ", true, [this](const Range& r) {
                    std::vector<std::string> lines = S().printLines(r, false);
                    std::string out;
                    for (std::string l : lines) {
                        while (!l.empty() && l.back() == ' ') l.pop_back();
                        out += l + "\r";
                    }
                    comm().send(out);
                });
            }),
            sub("Capture", [this] {
                    MenuT c;
                    c.items = {
                        it("Range", "Put what arrives into the worksheet, one line per row", [this] {
                            askRange("Capture to (first cell): ", false, [this](const Range& r) {
                                capC = r.c1;
                                capR = r.r1;
                                capLine.clear();
                                commCaptureHook();
                            });
                        }),
                        it("File", "Capture to a text file", [this] {
                            askL("Capture file: ", U8(comm().cfg.get("CaptureFile")), [this](const std::u32string& v) {
                                std::string err;
                                if (!comm().captureOn(S8(v), err)) error(U8(err));
                            });
                        }),
                        it("Off", "Stop capturing", [this] {
                            capR = -1;
                            comm().captureOff();
                        }),
                    };
                    return c;
                }, "Range  File  Off"),
            sub("File-Transfer", [this] {
                    MenuT f;
                    auto pick = [this](bool up) {
                        MenuT pm;
                        for (int p : {XP_XMODEM, XP_XMODEM_CRC, XP_XMODEM_1K, XP_YMODEM, XP_ZMODEM, XP_KERMIT}) {
                            pm.items.push_back(it(protoName(p), up ? "Send with this protocol" : "Receive with this protocol", [this, p, up] {
                                Session& S2 = comm();
                                if (up) {
                                    askL("File to send: ", U8(S2.uploadDir() + "\\"), [this, p](const std::u32string& v) {
                                        std::string err;
                                        if (!comm().upload(p, {S8(v)}, err)) error(U8(err));
                                    });
                                } else if (protoBatch(p)) {
                                    std::string err;
                                    if (!S2.download(p, "", err)) error(U8(err));
                                } else {
                                    askL("Save as: ", U(""), [this, p](const std::u32string& v) {
                                        std::string err;
                                        if (!v.empty() && !comm().download(p, S8(v), err)) error(U8(err));
                                    });
                                }
                            }));
                        }
                        return pm;
                    };
                    f.items = {sub("Send", [pick] { return pick(true); }, "Send a file"),
                               sub("Receive", [pick] { return pick(false); }, "Receive a file")};
                    return f;
                }, "Send  Receive"),
            it("Break", "Send a break signal", [this] {
                if (comm().conn) comm().conn->sendBreak();
            }),
            sub("Settings", [this] {
                    MenuT st;
                    st.items = {
                        sub("Terminal", [this] {
                                MenuT t;
                                for (int e = 0; e < EM_COUNT; ++e)
                                    t.items.push_back(it(emuName(e), "Terminal emulation", [e] { comm().setEmulation(e); }));
                                return t;
                            }, "ANSI  VT100  VT102  AVATAR  TTY"),
                        sub("Echo", [this] {
                                MenuT t;
                                t.items = {it("No", "The remote echoes what you type", [] { comm().localEcho = false; }),
                                           it("Yes", "Show what you type (half duplex)", [] { comm().localEcho = true; })};
                                return t;
                            }, "No  Yes"),
                    };
                    return st;
                }, "Terminal  Echo"),
            it("Quit", "Back to the terminal", [] {}),
        };
        return m;
    }

};

}  // namespace

Theme* makeLotusTheme(App& a) { return new LotusTheme(a); }
Theme* makeQuattroTheme(App& a) { return new LotusTheme(a, 1); }
Theme* makeSymphonyTheme(App& a) { return new LotusTheme(a, 2); }
