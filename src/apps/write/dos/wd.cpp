// wd.cpp - Microsoft Word 5.0 for DOS style front end
//
// One document window with the ruler in its top border and a selection bar down the left,
// the two-line COMMAND menu underneath (Esc), command fields like
// "TRANSFER SAVE filename: ____  format: (Word)Text-only RTF", the message line and the
// status line with the scrap {...}.  The cursor is Word's highlighted character.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include "app.h"
#include "merge.h"
#include "revise.h"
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
#ifndef VK_SHIFT
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#endif
#define FK(n) (VK_F1 + (n) - 1)

namespace {

const char* posLong(char p) {
    return p == 'n' ? "noun" : p == 'v' ? "verb" : p == 'a' ? "adjective" : p == 'r' ? "adverb" : "";
}

struct WDScheme {
    const char* name;
    uint8_t text, bold, ital, under, sel, border, menu, menuSel, msg, status, mark;
};
const WDScheme kWD[] = {
    {"Classic", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTCYAN, BLACK), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY),
     AT(LIGHTGRAY, BLACK), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK),
     AT(DARKGRAY, BLACK)},
    {"Blue", AT(WHITE, BLUE), AT(YELLOW, BLUE), AT(LIGHTGREEN, BLUE), AT(LIGHTCYAN, BLUE), AT(BLUE, LIGHTGRAY),
     AT(LIGHTCYAN, BLUE), AT(LIGHTGRAY, BLACK), AT(BLACK, CYAN), AT(YELLOW, BLACK), AT(LIGHTGRAY, BLACK),
     AT(LIGHTBLUE, BLUE)},
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY),
     AT(LIGHTGRAY, BLACK), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK),
     AT(LIGHTGRAY, BLACK)},
};
const int kNumWD = (int)(sizeof kWD / sizeof kWD[0]);

// ---------------------------------------------------------------- menus
struct WMenu {
    const char* title;
    std::vector<const char*> items;  // the command letter is the first capital
    std::vector<const char*> help;   // message line text for each item
};

enum {
    MN_TOP = 0, MN_FORMAT, MN_DIVISION, MN_JUMP, MN_LIBRARY, MN_PRINT, MN_TRANSFER, MN_WINDOW, MN_CLEAR, MN_TAB,
    MN_SPLIT, MN_PMERGE, MN_TGLOSS, MN_REVMARKS, MN_STYLESHEET, MN_GALLERY, MN_GFORMAT, MN_COUNT
};

const WMenu& menuDef(int id) {
    static const WMenu m[MN_COUNT] = {
        {"COMMAND",
         {"Copy", "Delete", "Format", "Gallery", "Help", "Insert", "Jump", "Library", "Options", "Print", "Quit", "Replace",
          "Search", "Transfer", "Undo", "Window"},
         {"Copies selected text to scrap or a glossary entry", "Deletes selected text to scrap or a glossary entry", "Formats characters, paragraphs, tabs or divisions",
          "Shows and edits the document's styles (style sheet)", "Displays Help information",
          "Inserts text from scrap or a glossary entry",
          "Moves to a specified page", "Sorts, checks spelling, finds synonyms, runs a program",
          "Sets display and other options", "Prints the document, previews it or writes a PDF", "Leaves Word",
          "Replaces specified text with new text", "Searches for specified text",
          "Loads, saves, clears, deletes, merges or renames documents", "Reverses the last action",
          "Closes the window or switches to the next one"}},
        {"FORMAT",
         {"Character", "Paragraph", "Tab", "Border", "Footnote", "Division", "Running-head", "Stylesheet", "revision-Marks",
          "Annotation"},
         {"Sets bold, italic and underline", "Sets alignment and indents", "Sets, clears or resets tab stops",
          "(not available)", "Inserts a footnote reference and opens the footnote window",
          "Sets margins, page numbers, page length and newspaper columns",
          "Makes the selected paragraph(s) the running head at the top or bottom of the page",
          "Applies a style by key code or name, or attaches another document's styles",
          "Revision marking: options, remove marks (accept), undo revisions (reject), search",
          "Inserts an annotation mark and opens the annotation window"}},
        {"FORMAT DIVISION",
         {"Margins", "Page-numbers", "Layout", "line-Numbers"},
         {"Sets the page margins and page length", "Turns page numbers on or off and places them",
          "Sets newspaper columns for the division",
          "(not available)"}},
        {"JUMP", {"Page", "Footnote", "Annotation", "Bookmark"},
         {"Moves to a page number", "Jumps between a footnote reference and its text",
          "Jumps to the next annotation and opens its text",
          "Moves to a bookmark (0-9)"}},
        {"LIBRARY",
         {"Autosort", "Bookmark", "Compare", "Document-retrieval", "Hyphenate", "Index", "Link", "Number", "Run", "Spell",
          "Table", "thEsaurus", "Word-count"},
         {"Sorts the selected paragraphs", "Sets a bookmark (0-9) at the selection",
          "Compares the document with an older version (RetroWrite extra)", "(not available)", "(not available)",
          "(not available)", "(not available)", "Numbers the headings (1. 1.1 ...) or removes the numbers",
          "Runs a DOS (Windows) command", "Checks spelling from the selection on", "Inserts a table (RetroWrite extra)",
          "Finds synonyms for the selected word", "Counts words and sets a word goal (RetroWrite extra)"}},
        {"PRINT", {"Printer", "Direct", "File", "Glossary", "Merge", "Options", "Queue", "preView"},
         {"Prints the document", "(not available)", "Writes the document to a PDF file", "Prints the glossary entries",
          "Merges the document with a data file («DATA file»)", "Chooses the printer", "(not available)",
          "Shows the pages as they will print (PDF)"}},
        {"TRANSFER", {"Load", "Save", "Clear", "Delete", "Glossary", "Merge", "Options", "Rename", "Allsave"},
         {"Loads a document", "Saves the document", "Clears the window", "Deletes a file", "Glossary entries: clear, save, load",
          "Inserts a file at the selection", "Changes the current directory", "Renames the document",
          "Saves all changed documents"}},
        {"WINDOW", {"Split", "Close", "Move", "Options"},
         {"Opens the footnote window (Split Footnote); F1 goes to the next window", "Closes the window",
          "(not available)", "(not available)"}},
        {"TRANSFER CLEAR", {"All", "Window"}, {"Clears all windows", "Clears this window"}},
        {"FORMAT TAB", {"Set", "Clear", "Reset-all"},
         {"Sets tab stops for the selected paragraphs", "Clears tab stops", "Clears all tab stops (default tabs)"}},
        {"WINDOW SPLIT", {"Horizontal", "Vertical", "Footnote"},
         {"(RetroWrite shows one text window)", "(RetroWrite shows one text window)",
          "Opens a window showing the footnote text"}},
        {"PRINT MERGE", {"Printer", "Document", "File", "Options"},
         {"Merges and prints", "Merges into a new document window", "Merges into a PDF file (RetroWrite extra)",
          "Data file and the records to merge"}},
        {"TRANSFER GLOSSARY", {"Load", "Save", "Clear", "Merge"},
         {"RetroWrite loads the glossary at start", "RetroWrite saves each glossary entry as you make it",
          "Deletes all glossary entries", "Adds entries: the paragraphs of a file, name<tab>text"}},
        {"FORMAT REVISION-MARKS", {"Options", "Remove-marks", "Undo-revisions", "Search"},
         {"Turns revision marking on or off and sets how revisions are shown",
          "Accepts the revisions in the selection (or all)", "Rejects the revisions in the selection (or all)",
          "Selects the next revision"}},
        {"FORMAT STYLESHEET", {"Attach", "Character", "Paragraph", "Division"},
         {"Copies the styles of another document into this one", "(RetroWrite has paragraph styles only)",
          "Applies a paragraph style to the selection", "(not available)"}},
        {"GALLERY", {"Copy", "Delete", "Exit", "Format", "Help", "Insert", "Name", "Apply"},
         {"Makes a new style from the selected one", "Removes a style you made from the paragraphs using it",
          "Returns to the document", "Changes the selected style's character or paragraph formatting",
          "Displays Help information", "Makes a new style", "Renames the selected style and changes its key code",
          "Applies the selected style to the document's selection and returns"}},
        {"FORMAT", {"Character", "Paragraph"},
         {"Sets the style's bold, italic and underline", "Sets the style's alignment, indents and outline level"}},
    };
    return m[id];
}

char32_t hotOf(const char* s) {
    for (const char* p = s; *p; ++p)
        if (*p >= 'A' && *p <= 'Z') return (char32_t)*p;
    return (char32_t)toupper((unsigned char)s[0]);
}

// ---------------------------------------------------------------- command fields
struct Field {
    std::string name;
    bool isText = true;
    std::u32string value;
    std::vector<std::string> choices;
    int sel = 0;
    bool files = false;  // F1 lists files
    int width = 0;       // text field width on screen (0 = automatic)
};
struct Form {
    std::string title;
    std::vector<Field> f;
    int focus = 0;
    bool fresh = true;
    int icur = 0;
    std::function<void(Form&)> onOk;
    std::function<void()> onF1;  // F1 in a field that isn't a file name (e.g. FORMAT TAB SET: the ruler)
    std::string help;
};

const char* kHelpText[] = {
    "HELP                               Microsoft Word 5 look (RetroWrite)",
    "",
    "Esc gives the COMMAND menu: press a command's capital letter (or move",
    "with Space/Tab/arrows and press Enter).  Tab moves between the command",
    "fields, Space or a first letter changes a choice, F1 in a file name",
    "field lists files; Enter carries the command out, Esc cancels.",
    "Selecting  Shift+arrows, F6 extend, F7/F8 word, Shift-F7/F8 sentence,",
    "           F9/F10 paragraph, Shift-F9 line, Shift-F10 whole document",
    "Scrap      Del deletes to scrap {..}, Ins inserts it, Alt-F3 copies",
    "Format     Alt-B bold  Alt-I italic  Alt-U underline  Alt-Space plain",
    "           Alt-C/L/R/J centre left right justify, Alt-P plain para,",
    "           Alt-N / Alt-M indent / unindent, Ctrl-F4 change case",
    "Keys       F1 next window, Shift-F1 undo, F5 overtype, Alt-F5 go to",
    "           page, Shift-F4 search again, Alt-F6 spell, Ctrl-F6 thesaurus,",
    "           Ctrl-F7 load, Ctrl-F10 save, Ctrl-F8 print, Ctrl-F9 preview,",
    "           Ctrl-Shift-Enter page break, Shift-F6 column select (CS)",
    "Footnotes  Format Footnote; Jump Footnote / F1 between text and notes",
    "Looks      Ctrl-Shift-T next look.   PgDn: styles, outline, merge ...",
    nullptr};
const char* kHelpText2[] = {
    "HELP: STYLES, OUTLINES, RUNNING HEADS                         page 2",
    "",
    "Styles     Gallery lists the document's styles: key code (H1, NP ..),",
    "           usage and remark.  Insert, Copy, Name, Format, Delete edit",
    "           them; Apply (or Enter) applies one.  In the text Alt-X and",
    "           a key code applies a style (Alt-B, Alt-C .. stay direct",
    "           formatting).  Format Stylesheet: Paragraph by code or name;",
    "           Attach copies another document's styles.",
    "Outline    Shift-F2: only the headings (t = body text below, + =",
    "           collapsed).  Alt-9 raises, Alt-0 lowers a heading, Ctrl-Up/",
    "           Down moves it with its text, keypad - + collapse / expand,",
    "           * shows all, Enter goes back to the text at that heading.",
    "           Library Number numbers the headings 1. 1.1 .. (or removes).",
    "Running    Format Running-head with paragraphs selected makes them the",
    "heads      Top or Bottom running head; with no selection it opens the",
    "           running head in the window below (F1 switches, ^ marks it).",
    "           Type page and press F3 there for the page number (#).",
    "           Format Division Page-numbers prints plain page numbers.",
    nullptr};
const char* kHelpText3[] = {
    "HELP: MERGE, GLOSSARY, REVISIONS, OPTIONS                     page 3",
    "",
    "Merge      \xAB" "DATA file\xBB at the top, \xAB" "name\xBB fields, IF/ELSE/ENDIF,",
    "           NEXT.  Ctrl-[ types \xAB and Ctrl-] types \xBB.  Print Merge:",
    "           Printer, Document (new window), File (PDF), Options.",
    "Glossary   F3 expands the glossary name before the cursor.  Copy or",
    "           Delete to: a name stores the selection; Insert from: a name",
    "           (F1 lists).  Transfer Glossary; Print Glossary.",
    "Macros     Ctrl-F3 records a macro (RM on the status line), Ctrl-F3",
    "           again stops.  name^ F3, or Insert from: name^, runs it.",
    "Revisions  Format revision-Marks Options: add revision marks (MR),",
    "           inserted text, revision bar.  Remove-marks accepts, Undo-",
    "           revisions rejects, Search finds the next revision.  Format",
    "           / Jump Annotation.  Library Compare: against an older file.",
    "Options    autosave minutes, .BAK copies, user name (annotations),",
    "           spell as you type.  Library Word-count: counts and a goal.",
    "Run        Ctrl-Shift-B compiles / runs a program file (RetroWrite).",
    nullptr};
const char* const* kHelpPages[] = {kHelpText, kHelpText2, kHelpText3};
const int kNumHelp = 3;

class WDTheme : public Theme {
public:
    explicit WDTheme(App& a) : A(a) {}
    const wchar_t* name() const override { return L"Microsoft Word 5"; }

    void onActivate() override {
        ui = UI_EDIT;
        galleryOn = outlineOn = false;
        for (auto& x : A.eds) {
            x->autoIndent = false;
            x->enterEndsFormat = false;
        }
    }
    bool idle() const override { return ui == UI_EDIT; }
    ~WDTheme() override {
        if (noteEd && hostAlive()) commitNote();  // switching looks keeps the footnote text
    }

    bool requestClose() override {
        ui = UI_EDIT;
        quitCmd();
        return false;
    }

    void onDiskChanged(int i) override {
        Editor& e = *A.eds[i];
        A.ignoreDiskChange(e);
        askLine(fromW(fileNameOf(e.doc->path)) +
                    U(e.doc->dirty ? " changed on disk. R to reload (losing edits), F to follow, Esc to keep"
                                   : " changed on disk. R to reload, F to follow it, Esc to keep this copy"),
                [this, i](char32_t c) {
                    if (i >= (int)A.eds.size()) return;
                    Editor& e = *A.eds[i];
                    std::wstring err;
                    if (c == U'R' && !A.reload(e, ENC_AUTO, err)) error(err);
                    if (c == U'F') {
                        e.doc->dirty = false;
                        A.setFollow(e, true);
                        say(U("Following the file; Options follow: No turns it off"));
                    }
                });
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        if (!A.notice.empty()) {
            say(A.notice);
            A.notice.clear();
        }
        const WDScheme& C = sch();
        s.clear(C.text);
        s.curOn = false;
        if (galleryOn && ui == UI_EDIT) ui = UI_GALLERY;  // back from a gallery command
        int cmdRows = (showMenu || ui != UI_EDIT) ? 2 : 0;
        if (ui == UI_FORM || ui == UI_FILES) cmdRows = std::clamp(drawForm(nullptr, 0), 2, 4);
        winBottom = H - 3 - cmdRows;  // bottom border row
        if (ui == UI_HELP) drawHelp(s);
        else drawWindow(s);
        int y = winBottom + 1;
        if (cmdRows) {
            s.fill(0, y, W, cmdRows, U' ', C.menu);
            drawCommandArea(s, y);
        }
        drawMessage(s, H - 2);
        drawStatus(s, H - 1);
    }

    // ============================================================ input
    void onKey(const Key& k) override {
        eatChar = false;
        switch (ui) {
            case UI_MENU: menuKey(k); return;
            case UI_FORM: formKey(k); return;
            case UI_FILES: filesKey(k); return;
            case UI_ASK:
                if (k.vk == VK_ESCAPE) {
                    ui = UI_EDIT;
                    msg.clear();
                    eatChar = true;
                    if (askCancel) askCancel();
                } else if (k.vk == VK_RETURN) {
                    eatChar = true;
                    answer(U'\r');
                }
                return;
            case UI_HELP:
                eatChar = true;
                if (k.vk == VK_NEXT || k.vk == VK_DOWN || (k.vk == VK_SPACE && helpPage + 1 < kNumHelp)) {
                    helpPage = std::min(kNumHelp - 1, helpPage + 1);
                    return;
                }
                if (k.vk == VK_PRIOR || k.vk == VK_UP) {
                    helpPage = std::max(0, helpPage - 1);
                    return;
                }
                if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
                ui = galleryOn ? UI_GALLERY : UI_EDIT;
                return;
            case UI_GALLERY: galleryKey(k); return;
            case UI_SPELL: spellKey(k); return;
            case UI_THES: thesKey(k); return;
            case UI_RULER: rulerKey(k); return;
            default: break;
        }
        msg.clear();
        editKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (c < 32) return;
        char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
        switch (ui) {
            case UI_MENU: menuChar(u); return;
            case UI_FORM: formChar(c); return;
            case UI_ASK: answer(u); return;
            case UI_SPELL: spellChar(u); return;
            case UI_RULER: rulerChar(u); return;
            case UI_GALLERY: galleryChar(u); return;
            case UI_EDIT: break;
            default: return;
        }
        if (outlineOn && !inPane) return;  // outline view: headings are moved, not typed
        Editor& e = E();
        lastWasUndo = false;
        extend = false;
        if (e.hasSel()) e.deleteSel();
        if (colMode) setColMode(false);
        e.typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (ui == UI_EDIT && noteEd && ev != ME_MOVE && ev != ME_UP && y >= 1 && y < winBottom) {
            // a click in the other window moves the keyboard there
            if (y == paneTop - 1) return;  // the footnote window's border
            bool want = y >= paneTop;
            if (want != inPane) {
                if (inPane) commitNote();
                if (colMode) setColMode(false);
                inPane = want;
                extend = false;
            }
        }
        Editor& e = E();
        if (ui == UI_EDIT && y > winBottom && y <= winBottom + 2 && ev == ME_DOWN && showMenu) {
            // click a command name
            for (auto& hit : cmdHits)
                if (hit.y == y && x >= hit.x0 && x < hit.x1) {
                    openMenu(MN_TOP);
                    menuSel = hit.idx;
                    runMenuItem();
                    return;
                }
            return;
        }
        if (ui == UI_MENU && ev == ME_DOWN) {
            for (auto& hit : cmdHits)
                if (hit.y == y && x >= hit.x0 && x < hit.x1) {
                    menuSel = hit.idx;
                    runMenuItem();
                    return;
                }
            return;
        }
        if (ui == UI_GALLERY && ev == ME_DOWN && y >= 2 && y < winBottom) {
            int i = galTop + (y - 2) / 2;
            if (i >= 0 && i < (int)galList().size()) galSel = i;
            return;
        }
        if (ui != UI_EDIT) return;
        if (y < 1 || y >= winBottom) return;
        if (outlineOn && !inPane && y < 1 + mainRows()) {
            if (ev == ME_DOWN || ev == ME_DBL) {
                std::vector<Editor::OutlineItem> items;
                std::vector<int> vis;
                olBuild(M(), items, vis);
                int i = olTop + (y - 1);
                if (i >= 0 && i < (int)vis.size()) {
                    olSel = i;
                    M().moveTo(Pos{items[vis[i]].p, 0}, false);
                    if (ev == ME_DBL) outlineOn = false;
                }
            }
            return;
        }
        if (x <= 1 && (ev == ME_DOWN || ev == ME_RDOWN)) {
            // selection bar: click = line, right click = paragraph
            e.ensureLayout();
            Pos p = posAtScreen(e, 2, y);
            if (ev == ME_RDOWN) {
                e.endSel();
                e.moveTo(Pos{p.p, 0}, false);
                e.anchor = e.cur;
                e.selOn = true;
                e.moveTo(Pos{p.p, (int)e.doc->paras[p.p].t.size()}, true);
            } else {
                int li = e.lay.lineOf(p);
                const VLine& v = e.lay.lines[li];
                e.endSel();
                e.moveTo(Pos{v.p, v.s}, false);
                e.anchor = e.cur;
                e.selOn = true;
                e.moveTo(Pos{v.p, v.e}, true);
            }
            return;
        }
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
        } else if (ev == ME_DBL) {
            selectWord(e, e.cur);
        } else if (ev == ME_RDOWN) {
            Pos p = posAtScreen(e, x, y);
            selectWord(e, p);
        }
    }

    void onWheel(int lines) override {
        if (ui != UI_EDIT) return;
        Editor& e = E();
        e.ensureLayout();
        e.top = std::clamp(e.top + lines, 0, std::max(0, (int)e.lay.lines.size() - 1));
        int li = e.lay.lineOf(e.cur);
        int rows = winBottom - 1;
        if (li < e.top) e.moveTo(e.lay.posAt(*e.doc, e.top, e.curCol()), false, true);
        else if (li >= e.top + rows) e.moveTo(e.lay.posAt(*e.doc, e.top + rows - 1, e.curCol()), false, true);
        noScroll = true;
    }

private:
    App& A;
    enum UIState { UI_EDIT, UI_MENU, UI_FORM, UI_FILES, UI_ASK, UI_HELP, UI_SPELL, UI_THES, UI_RULER, UI_GALLERY } ui = UI_EDIT;
    int helpPage = 0;
    // the window under the text: a footnote, a running head or an annotation
    enum PaneKind { PK_NOTE, PK_HEAD, PK_FOOT, PK_COMMENT };
    int paneKind = PK_NOTE;
    // outline view (Shift-F2): headings only
    bool outlineOn = false;
    int olSel = 0, olTop = 0;
    std::set<int> olCollapsed;      // paragraphs of collapsed headings
    // Gallery (the document's styles)
    bool galleryOn = false;
    int galSel = 0, galTop = 0;
    std::map<std::u32string, std::u32string> styleCodes;  // style name (lower case) -> key code
    // F1 lists that are not files (glossary names, styles): Enter copies listValues[i]
    int listMode = 0;
    std::vector<std::u32string> listValues;
    std::u32string listTitle;
    // Print Merge Options
    std::u32string mergeData, mergeRecords;
    bool mergeAll = true;
    // column select (Shift-F6, "CS" on the status line)
    bool colMode = false;
    // footnote window: a scratch editor on the text of one note, under the document text
    std::unique_ptr<Editor> noteEd;
    Editor* hostEd = nullptr;   // the document the note belongs to
    int noteId = 0;
    bool inPane = false;        // the footnote window has the keyboard
    int paneTop = 0;            // first text row of the footnote window
    // FORMAT TAB SET with F1: moving along the ruler
    std::vector<TabStop> rulerStops;
    int rulerCol = 0;
    int rulerKind = TAB_LEFT;
    int W = 80, H = 25, winBottom = 20;
    bool showMenu = true;
    bool extend = false;   // F6
    bool eatChar = false;
    bool dragging = false;
    bool noScroll = false;
    bool lastWasUndo = false;
    std::u32string msg;
    // menus
    int menuId = MN_TOP, menuSel = 0;
    struct Hit {
        int y, x0, x1, idx;
    };
    std::vector<Hit> cmdHits;
    // forms
    Form form;
    // file list
    std::vector<std::wstring> files;
    int fileSel = 0, fileTop = 0;
    // ask (message line Y/N/Esc)
    std::function<void(char32_t)> askDone;
    std::function<void()> askCancel;
    // search / replace
    bool replConfirm = true;
    int replCount = 0;
    // spell
    std::vector<std::u32string> spSugg;
    Pos spA, spB;
    std::u32string spWord;
    // thesaurus
    std::vector<std::vector<std::u32string>> thCols;  // one column per meaning
    std::vector<std::u32string> thTitles;
    int thCol = 0, thRow = 0;
    Pos thA, thB;
    std::u32string thHead;

    Editor& E() { return (inPane && noteEd) ? *noteEd : A.ed(); }
    void errorU(const std::u32string& m) { msg = m; A.beep(); }
    Editor& M() { return A.ed(); }  // the document window (files, printing, divisions)

    // ---------------------------------------------------------------- footnote window
    bool hostAlive() const {
        for (auto& x : A.eds)
            if (x.get() == hostEd) return true;
        return false;
    }
    // put the footnote window's text back into the document
    void commitNote() {
        if (!noteEd || !noteEd->doc->dirty || !hostAlive()) return;
        Frag f = noteEd->doc->paras;
        while (f.size() > 1 && f.back().t.empty()) f.pop_back();
        hostEd->doc->adopt(*noteEd->doc, f);
        switch (paneKind) {
            case PK_NOTE: hostEd->setFootnoteText(noteId, f); break;
            case PK_HEAD:
            case PK_FOOT: {
                bool empty = f.size() == 1 && f[0].t.empty();
                hostEd->setHeader(paneKind == PK_FOOT, empty ? Frag{} : f);
                break;
            }
            case PK_COMMENT:
                if (hostEd->doc->comments.count(noteId)) hostEd->setCommentText(noteId, f);
                break;
        }
        noteEd->doc->dirty = false;
    }
    void closeNote() {
        commitNote();
        noteEd.reset();
        hostEd = nullptr;
        noteId = 0;
        inPane = false;
    }
    // open the footnote window on note id of the current document
    void openNote(int id, bool focus) { openPane(PK_NOTE, id, focus); }
    // the window under the text on a footnote, the top / bottom running head or an annotation
    void openPane(int kind, int id, bool focus) {
        if (noteEd) closeNote();
        Editor& m = M();
        auto d = std::make_shared<Document>();
        d->set = m.doc->set;
        d->tabSets = m.doc->tabSets;
        d->tables = m.doc->tables;
        d->styles = m.doc->styles;
        if (kind == PK_NOTE) {
            auto it = m.doc->notes.find(id);
            if (it == m.doc->notes.end()) { error("Footnote does not exist"); return; }
            d->paras = it->second;
        } else if (kind == PK_COMMENT) {
            auto it = m.doc->comments.find(id);
            if (it == m.doc->comments.end()) { error("Annotation does not exist"); return; }
            d->paras = it->second.text;
        } else {
            d->paras = kind == PK_FOOT ? m.doc->set.footer : m.doc->set.header;
        }
        d->set.header.clear();
        d->set.footer.clear();
        d->set.trackChanges = false;
        paneKind = kind;
        for (Para& P : d->paras) P.ncols = 0;
        if (d->paras.empty()) d->paras.resize(1);
        d->touch();
        d->dirty = false;
        noteEd = std::make_unique<Editor>(d);
        hostEd = &m;
        noteId = id;
        inPane = focus;
        extend = false;
    }
    // footnote reference at or after the cursor (wrapping round); 0 if the document has none
    int nextNoteRef(Editor& m, Pos& at) {
        int n = (int)m.doc->paras.size();
        for (int k = 0; k <= n; ++k) {
            int p = (m.cur.p + k) % n;
            const auto& t = m.doc->paras[p].t;
            int from = k == 0 ? std::max(0, m.cur.o - 1) : 0;
            if (k == n) {  // back round to the cursor's own paragraph, before the cursor
                for (int i = 0; i < std::min((int)t.size(), from); ++i)
                    if (isNoteRef(t[i].c)) { at = Pos{p, i}; return (int)(t[i].c - NOTE_BASE); }
                break;
            }
            for (int i = from; i < (int)t.size(); ++i)
                if (isNoteRef(t[i].c)) { at = Pos{p, i}; return (int)(t[i].c - NOTE_BASE); }
        }
        return 0;
    }
    bool findNoteRef(Editor& m, int id, Pos& at) {
        for (int p = 0; p < (int)m.doc->paras.size(); ++p) {
            const auto& t = m.doc->paras[p].t;
            for (int i = 0; i < (int)t.size(); ++i)
                if (t[i].c == NOTE_BASE + (char32_t)id) { at = Pos{p, i}; return true; }
        }
        return false;
    }
    const WDScheme& sch() const { return kWD[std::clamp(A.set.wdColors, 0, kNumWD - 1)]; }

    void say(const std::u32string& m) { msg = m; }
    void error(const std::wstring& m) { msg = fromW(m); A.beep(); }
    void error(const char* m) { msg = U(m); A.beep(); }

    void askLine(const std::u32string& q, std::function<void(char32_t)> done, std::function<void()> cancel = nullptr) {
        msg = q;
        askDone = std::move(done);
        askCancel = std::move(cancel);
        ui = UI_ASK;
    }
    void answer(char32_t c) {
        auto f = askDone;
        ui = UI_EDIT;
        msg.clear();
        if (f) f(c);
    }

    // ============================================================ layout + drawing
    void setLayout(Editor& e) {
        e.enterEndsFormat = false;
        e.autoIndent = false;
        e.lp.wrap = true;
        e.lp.width = e.doc->set.width();
        e.lp.tab = e.doc->set.tab;
        e.lp.linesPerPage = e.doc->set.linesPerPage;
        e.lp.showPageLines = true;
    }

    uint8_t attrFor(uint8_t a) const {
        const WDScheme& C = sch();
        if (a & A_BOLD) return C.bold;
        if (a & A_ITALIC) return C.ital;
        if (a & A_UNDER) return C.under;
        return C.text;
    }

    // visible text rows -> layout lines (soft page separators are not rows: "»" marks them)
    void visibleLines(Editor& e, int rows, std::vector<int>& out) {
        out.clear();
        for (int li = e.top; li < (int)e.lay.lines.size() && (int)out.size() < rows; ++li) {
            if (e.lay.lines[li].kind == LK_SOFTPAGE) continue;
            out.push_back(li);
        }
    }

    // rows of the document text window, and of the footnote window under it (0 if closed)
    int noteRows() const { return noteEd ? std::max(3, (winBottom - 1) / 3) : 0; }
    int mainRows() const { return noteEd ? std::max(1, winBottom - 1 - noteRows() - 1) : winBottom - 1; }

    Pos posAtScreen(Editor& e, int x, int y) {
        e.ensureLayout();
        bool note = noteEd && &e == noteEd.get();
        int y0 = note ? paneTop : 1, rows = note ? noteRows() : mainRows();
        std::vector<int> vis;
        visibleLines(e, rows, vis);
        int r = y - y0;
        int li = vis.empty() ? 0 : (r < (int)vis.size() ? vis[std::max(0, r)] : vis.back());
        return e.lay.posAt(*e.doc, li, x - 2 + e.leftCol);
    }

    static char32_t tabLetter(int kind) {
        return kind == TAB_CENTER ? U'C' : kind == TAB_RIGHT ? U'R' : kind == TAB_DECIMAL ? U'D' : U'L';
    }

    void drawRulerBorder(Screen& s) {
        const WDScheme& C = sch();
        Editor& e = E();
        s.put(0, 0, 0x250C, C.border);
        for (int x = 1; x < W - 1; ++x) s.put(x, 0, 0x2500, C.border);
        s.put(W - 1, 0, 0x2510, C.border);
        s.put(1, 0, (char32_t)(U'0' + (A.curEd + 1) % 10), C.border);
        if (!A.set.wdRuler && ui != UI_RULER) return;
        const Para& P = e.doc->paras[std::clamp(e.cur.p, 0, (int)e.doc->paras.size() - 1)];
        int L = P.indL, R = std::max(L + 1, e.lp.width - 1 - P.indR);
        if (P.table) {  // a table cell: its own width
            const TableDef* t = e.doc->tableOf(P);
            if (t && P.col < t->widths.size()) R = std::max(L + 1, (int)t->widths[P.col] - 1 - P.indR);
        }
        e.ensureLayout();
        int x0 = 0;  // left edge of the cell or column the cursor is in
        LSeg seg;
        if (e.lay.segOf(e.lay.lineOf(e.cur), e.cur, seg)) x0 = seg.x0;
        const std::vector<TabStop>* ts = e.tabStops();
        std::vector<TabStop> stops = ui == UI_RULER ? rulerStops : ts ? *ts : std::vector<TabStop>();
        for (int c = 0; c <= std::max(R, e.lp.width - 1); ++c) {
            int x = 2 + x0 + c - e.leftCol;
            if (x < 2 || x >= W - 1) continue;
            char32_t ch = U'.';
            if (c % 10 == 0 && c > 0) ch = (char32_t)(U'0' + (c / 10) % 10);
            else if (c % 5 == 0) ch = U':';
            for (const TabStop& t : stops)
                if (t.pos == c) ch = tabLetter(t.kind);
            if (c == L) ch = U'[';
            if (c == R) ch = U']';
            s.put(x, 0, ch, (ui == UI_RULER && c == rulerCol) ? C.sel : C.border);
        }
    }

    void drawWindow(Screen& s) {
        const WDScheme& C = sch();
        Editor& m = M();
        setLayout(m);
        m.colSel = colMode && !inPane;
        if (noteEd) {
            if (!hostAlive() || hostEd != &m) closeNote();  // the document changed under the window
        }
        if (noteEd) {
            setLayout(*noteEd);
            noteEd->colSel = colMode && inPane;
        }
        m.ensureLayout();
        int rows = mainRows();
        int textW = W - 3;
        drawRulerBorder(s);
        for (int y = 1; y < winBottom; ++y) {
            s.put(0, y, 0x2502, C.border);
            s.put(W - 1, y, 0x2502, C.border);
        }
        s.put(0, winBottom, 0x2514, C.border);
        for (int x = 1; x < W - 1; ++x) s.put(x, winBottom, 0x2500, C.border);
        s.put(W - 1, winBottom, 0x2518, C.border);
        // the window with the keyboard follows its cursor unless the wheel just scrolled it
        if (!noScroll || inPane) m.scrollToCursor(rows, textW);
        if (noteEd && (!noScroll || !inPane)) {
            noteEd->ensureLayout();
            noteEd->scrollToCursor(noteRows(), textW);
        }
        noScroll = false;
        // scroll thumb in the right border
        int n = std::max(1, (int)m.lay.lines.size());
        if (rows > 2) {
            int pos = (int)((long long)m.lay.lineOf(m.cur) * (rows - 1) / std::max(1, n - 1));
            s.put(W - 1, 1 + pos, 0x2588, C.border);
        }
        if (galleryOn) drawGallery(s, rows);
        else if (outlineOn) drawOutline(s, m, rows);
        else drawTextArea(s, m, 1, rows, !inPane);
        if (noteEd) {
            // the footnote window: its own top border, like a second Word window
            int sy = 1 + rows;
            s.put(0, sy, 0x251C, C.border);
            for (int x = 1; x < W - 1; ++x) s.put(x, sy, 0x2500, C.border);
            s.put(W - 1, sy, 0x2524, C.border);
            std::u32string t;
            if (paneKind == PK_NOTE) {
                int num = m.lay.noteNumber(noteId);
                t = U(" Footnote ") + itou(num > 0 ? num : noteId) + U(" ");
            } else if (paneKind == PK_COMMENT) {
                auto it = m.doc->comments.find(noteId);
                t = U(" Annotation ") +
                    (it != m.doc->comments.end() ? U("[") + it->second.initials + U("] ") + it->second.author + U(" ") : U("")) ;
            } else {
                t = paneKind == PK_HEAD ? U(" Running head: Top ") : U(" Running head: Bottom ");
                if (m.doc->set.hfSkipFirst) t += U("(not on the first page) ");
            }
            s.text(3, sy, t, inPane ? C.bold : C.border);
            s.put(1, sy, (char32_t)U'2', C.border);
            paneTop = sy + 1;
            drawTextArea(s, *noteEd, paneTop, noteRows(), inPane, paneKind == PK_HEAD || paneKind == PK_FOOT);
        }
    }

    // one window's text: tables, newspaper columns, tab stops and footnote numbers come from
    // Layout::rowCells; the cursor is Word's highlighted character
    void drawTextArea(Screen& s, Editor& e, int y0, int rows, bool active, bool headBar = false) {
        const WDScheme& C = sch();
        e.ensureLayout();
        int revIns = A.opt("wdRevIns", 2), revBar = A.opt("wdRevBar", 1);
        bool live = noteEd.get() != &e;  // spell as you type: the document window
        std::vector<SpellErr> spErr;
        int spPara = -1;
        std::vector<int> vis;
        visibleLines(e, rows, vis);
        Pos a, b;
        bool csel = e.colSel && e.hasSel();
        bool sel = e.hasSel() && !csel;
        if (sel) e.selRange(a, b);
        int vmode = A.set.wdVisible;
        int curLine = e.lay.lineOf(e.cur), curCol = e.lay.colOf(*e.doc, e.cur);
        int curRow = -1, curX = -1;
        std::vector<RowCell> cells;
        std::vector<LSeg> ps;
        for (int r = 0; r < (int)vis.size(); ++r) {
            int li = vis[r];
            const VLine& v = e.lay.lines[li];
            int y = y0 + r;
            if (v.kind == LK_HARDPAGE) {
                for (int x = 2; x < W - 1; ++x) s.put(x, y, U'.', C.mark);
                continue;
            }
            if (li > 0 && e.lay.lines[li - 1].kind == LK_SOFTPAGE) s.put(1, y, 0xBB, C.border);  // »
            auto putc = [&](int c, char32_t ch, uint8_t at, uint8_t fx) {
                int x = 2 + c - e.leftCol;
                if (x >= 2 && x < W - 1) s.put(x, y, ch, at, fx);
            };
            e.lay.rowCells(*e.doc, li, cells);
            bool rowRev = false;
            if (headBar && v.kind == LK_TEXT && v.s == 0) s.put(1, y, U'^', C.border);  // a running-head paragraph
            for (int c = 0; c < (int)cells.size(); ++c) {
                const RowCell& rc = cells[c];
                if (rc.kind == RC_EMPTY) continue;
                if (rc.kind == RC_BORDER) {
                    putc(c, rc.ch, C.text, 0);
                    continue;
                }
                bool in = sel ? (Pos{rc.p, rc.o} >= a && Pos{rc.p, rc.o} < b) : (csel && e.inColRect(rc.p, c));
                uint8_t at = in ? C.sel : rc.kind == RC_NOTE ? C.bold : attrFor(rc.a);
                if (!in && e.lockFrom >= 0 && rc.p >= e.lockFrom) at = quoteDim(at);  // a reply's quoted thread
                uint8_t fx = (!in && (rc.a & A_UNDER) && rc.kind == RC_TEXT && rc.ch != U' ') ? FX_UNDER : 0;
                bool first = c == 0 || cells[c - 1].p != rc.p || cells[c - 1].o != rc.o;
                char32_t g = rc.ch;
                if (rc.kind == RC_TAB) g = (first && vmode >= 1) ? (char32_t)0x2192 : U' ';
                else if (rc.kind == RC_TEXT && g == U' ' && vmode >= 2) g = 0xB7;
                if (rc.kind == RC_TEXT && isField(rc.ch)) {  // (page) in a running head
                    g = U'#';
                    if (!in) at = C.bold;
                }
                if (rc.kind == RC_COMMENT) {  // annotation mark
                    g = COMMENT_GLYPH;
                    if (!in) at = commentAttr(C.text);
                } else if (rc.a & (A_INS | A_DEL)) {
                    rowRev = true;
                    if (!in && (rc.a & A_DEL)) {
                        at = revisionAttr(rc.a, at);
                        fx |= FX_STRIKE;
                    } else if (!in) {
                        switch (revIns) {  // Format revision-Marks Options: inserted text
                            case 0: break;
                            case 1: at = C.bold; break;
                            case 3: at = revisionAttr(rc.a, at); if (g >= U'a' && g <= U'z') g -= 32; break;
                            case 4: at = revisionAttr(rc.a, at, C.bold); fx |= FX_UNDER; break;
                            default: at = revisionAttr(rc.a, at); fx |= FX_UNDER; break;
                        }
                    }
                }
                if (live && !in && rc.kind == RC_TEXT) {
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
                putc(c, g, at, fx);
            }
            if (rowRev && revBar) {  // revision bar: selection bar (left) or the right border
                bool left = revBar == 1 || (revBar == 3 && (v.page % 2) == 0);
                if (left) s.put(1, y, U'|', C.bold);
                else s.put(W - 1, y, 0x2551, C.bold);
            }
            // paragraph marks after the last piece of each paragraph (the end diamond after the last)
            e.lay.pieces(li, ps);
            for (const LSeg& sg : ps) {
                if (!sg.lastOfPara) continue;
                const Para& P = e.doc->paras[sg.p];
                int col = sg.col0 - sg.x0;
                for (int i = sg.s; i < sg.e && i < (int)P.t.size(); ++i) col = e.lay.advanceAt(*e.doc, P, i, col);
                col += sg.x0;
                bool lastPara = sg.p + 1 == (int)e.doc->paras.size();
                char32_t mark = lastPara ? 0x25C6 : (vmode >= 1 ? 0xB6 : 0);  // ◆ end mark, ¶
                if (!mark) continue;
                bool in = sel && Pos{sg.p, sg.e} >= a && Pos{sg.p, sg.e} < b;
                putc(col, mark, in ? C.sel : (lastPara ? C.text : C.mark), 0);
            }
            if (li == curLine && !e.hasSel()) {
                int x = 2 + curCol - e.leftCol;
                if (x >= 2 && x < W - 1) {
                    if (Cell* cc = s.at(x, y)) {
                        cc->at = C.sel;
                        cc->fx = 0;
                    }
                    curRow = y;
                    curX = x;
                }
            }
        }
        // overtype: also show the real cursor for orientation
        if (active && curRow >= 0 && e.overwrite) {
            s.curX = curX;
            s.curY = curRow;
            s.curOn = true;
            s.curBlock = false;
        }
    }

    void drawHelp(Screen& s) {
        const WDScheme& C = sch();
        s.put(0, 0, 0x250C, C.border);
        for (int x = 1; x < W - 1; ++x) s.put(x, 0, 0x2500, C.border);
        s.put(W - 1, 0, 0x2510, C.border);
        for (int y = 1; y < winBottom; ++y) {
            s.put(0, y, 0x2502, C.border);
            s.put(W - 1, y, 0x2502, C.border);
        }
        s.put(0, winBottom, 0x2514, C.border);
        for (int x = 1; x < W - 1; ++x) s.put(x, winBottom, 0x2500, C.border);
        s.put(W - 1, winBottom, 0x2518, C.border);
        const char* const* pg = kHelpPages[std::clamp(helpPage, 0, kNumHelp - 1)];
        for (int i = 0; pg[i] && 1 + i < winBottom; ++i) s.text(2, 1 + i, pg[i], i == 0 ? C.bold : C.text, W - 4);
    }

    // the two command lines: a menu, a form, or the spell/thesaurus controls
    void drawCommandArea(Screen& s, int y) {
        const WDScheme& C = sch();
        cmdHits.clear();
        if (ui == UI_FORM || ui == UI_FILES) {
            drawForm(&s, y);
            return;
        }
        if (ui == UI_SPELL) {
            s.text(0, y, "SPELL: Add Correct Ignore Next Quit", C.menu);
            std::u32string l = U("Word: ") + spWord + U("    ");
            for (size_t i = 0; i < spSugg.size(); ++i) l += itou((long long)i + 1) + U(" ") + spSugg[i] + U("  ");
            if (spSugg.empty()) l += U("(no suggestions)");
            s.text(0, y + 1, l, C.menu, W);
            return;
        }
        if (ui == UI_RULER) {
            static const char* al[] = {"Left", "Center", "Right", "Decimal", "Vertical"};
            int x = s.text(0, y, U("FORMAT TAB SET position: ") + inches(rulerCol) + U("  alignment: "), C.menu);
            for (int i = 0; i < 5; ++i) {
                std::u32string ch = U(al[i]);
                if (i == rulerKind) ch = U("(") + ch + U(")");
                x += s.text(x, y, ch, i == rulerKind ? C.menuSel : C.menu);
                if (i < 4 && i != rulerKind && i + 1 != rulerKind) ++x;
            }
            s.text(0, y + 1, U("tabs: ") + stopList(rulerStops), C.menu, W);
            return;
        }
        if (ui == UI_THES) {
            s.text(0, y, U("THESAURUS: ") + thHead, C.menu);
            s.text(0, y + 1, "Arrows choose, Enter replaces the word, L looks up the choice, Esc cancels", C.menu);
            return;
        }
        int id = (ui == UI_MENU) ? menuId : ui == UI_GALLERY ? MN_GALLERY : MN_TOP;
        const WMenu& m = menuDef(id);
        std::string t = std::string(m.title) + ": ";
        s.text(0, y, t.c_str(), C.menu);
        int x = id == MN_TOP ? 9 : (int)t.size(), row = y;
        for (int i = 0; i < (int)m.items.size(); ++i) {
            int len = (int)strlen(m.items[i]);
            if (x + len >= W) {
                row++;
                x = 9;
                if (row > y + 1) break;
            }
            bool hl = ui == UI_MENU && i == menuSel;
            s.text(x, row, m.items[i], hl ? C.menuSel : C.menu);
            cmdHits.push_back(Hit{row, x, x + len, i});
            x += len + 1;
        }
    }

    // draws the command fields (s == nullptr: only measures); returns the rows used
    int drawForm(Screen* sp, int y) {
        const WDScheme& C = sch();
        struct Txt {
            Screen* s;
            int text(int x, int y, const std::u32string& t, uint8_t a, int maxw = -1) {
                if (s) return s->text(x, y, t, a, maxw);
                return maxw >= 0 ? std::min((int)t.size(), maxw) : (int)t.size();
            }
            int text(int x, int y, const char* t, uint8_t a, int maxw = -1) { return text(x, y, U(t), a, maxw); }
            void fill(int x, int y, int w, int h, char32_t c, uint8_t a) {
                if (s) s->fill(x, y, w, h, c, a);
            }
            int curX = 0, curY = 0;
            bool curOn = false, curBlock = false;
        } tx{sp};
        Txt& s = tx;
        std::string t = form.title + " ";
        int x = s.text(0, y, t.c_str(), C.menu), row = y;
        for (int i = 0; i < (int)form.f.size(); ++i) {
            const Field& f = form.f[i];
            bool foc = i == form.focus;
            std::string lab = f.name + ": ";
            int tw = f.width ? std::max(f.width, (int)f.value.size() + 1) : std::max(12, (int)f.value.size() + 1);
            int need = (int)lab.size() + (f.isText ? tw : 0);
            if (!f.isText) {  // what the loop below draws: (sel) and single spaces between
                for (auto& c : f.choices) need += (int)c.size() + 1;
                need += 1;
            }
            if (x + need >= W && x > 0) {
                ++row;
                x = 0;
                if (row > y + 3) break;
            }
            x += s.text(x, row, lab.c_str(), C.menu);
            if (f.isText) {
                int w = std::max(1, std::min(W - x - 2, tw));
                if (f.name == "filename" || f.name == "with text" || f.name == "text") w = std::max(w, std::min(W - x - 2, 30));
                if (foc) {
                    s.fill(x, row, w, 1, U' ', C.menu);
                    s.text(x, row, f.value, form.fresh ? C.menuSel : C.menu, w);
                    s.curX = x + std::min(form.icur, w - 1);
                    s.curY = row;
                    s.curOn = !form.fresh || f.value.empty();
                    s.curBlock = false;
                } else s.text(x, row, f.value, C.menu, w);
                x += w + 2;
            } else {
                for (int c = 0; c < (int)f.choices.size(); ++c) {
                    std::u32string ch = U(f.choices[c].c_str());
                    if (c == f.sel) ch = U("(") + ch + U(")");
                    uint8_t at = (foc && c == f.sel) ? C.menuSel : C.menu;
                    x += s.text(x, row, ch, at);
                    if (c + 1 < (int)f.choices.size() && c != f.sel && c + 1 != f.sel) x += 1;
                }
                x += 3;
            }
        }
        if (sp && s.curOn) {
            sp->curX = s.curX;
            sp->curY = s.curY;
            sp->curOn = true;
            sp->curBlock = false;
        }
        return row - y + 1;
    }

    void drawMessage(Screen& s, int y) {
        const WDScheme& C = sch();
        s.fill(0, y, W, 1, U' ', C.msg);
        std::u32string m = msg;
        if (m.empty()) {
            switch (ui) {
                case UI_MENU: {
                    const WMenu& mm = menuDef(menuId);
                    if (menuSel >= 0 && menuSel < (int)mm.help.size()) m = U(mm.help[menuSel]);
                    break;
                }
                case UI_FORM:
                    m = form.help.empty() ? U("Enter text or press Tab to go to the next field") : U(form.help.c_str());
                    break;
                case UI_FILES:
                    m = listMode ? U("Choose with the arrow keys and press Enter; Esc returns to the command")
                                 : U("Choose a file with the arrow keys and press Enter");
                    break;
                case UI_HELP:
                    m = U("Help page ") + itou(helpPage + 1) + U(" of ") + itou(kNumHelp) +
                        U(": PgDn next page, PgUp previous, any other key returns");
                    break;
                case UI_GALLERY: m = U("Up/Down choose a style, Enter applies it, or a GALLERY command; Esc returns"); break;
                case UI_RULER: m = U("Arrows move, Ins sets a tab, Del clears it, L C R D alignment, Enter when done"); break;
                case UI_SPELL: m = U("Press 1-9 for a suggestion, or A, C, I, N or Q"); break;
                case UI_THES: break;
                default:
                    m = outlineOn && !inPane ? U("Outline: Alt-9/Alt-0 raise/lower, Ctrl-Up/Down move, - + collapse/expand, Enter goes there")
                                             : U("Edit document or press Esc to use menu");
                    break;
            }
        }
        s.text(0, y, m, C.msg, W);
    }

    std::u32string scrapText() {
        const Frag& f = A.clipFrag;
        std::u32string t;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) t += 0xB6;
            for (const Ch& c : f[i].t) t += c.c == U'\t' ? (char32_t)0x2192 : c.c;
        }
        if (t.size() > 13) t = t.substr(0, 5) + U("...") + t.substr(t.size() - 5);
        return U("{") + t + U("}");
    }

    void drawStatus(Screen& s, int y) {
        const WDScheme& C = sch();
        Editor& e = E();
        s.fill(0, y, W, 1, U' ', C.status);
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        std::u32string st = U("Pg") + itou(v.page) + U(" Li") + itou(v.lineInPage) + U(" Co") +
                            itou(e.lay.colOf(*e.doc, e.cur) + 1);
        s.text(0, y, st, C.status);
        s.text(18, y, scrapText(), C.status, 22);
        s.text(41, y, "?", C.status);
        std::u32string modes;
        if (A.capsLock()) modes += U("CL ");
        if (colMode) modes += U("CS ");
        else if (extend) modes += U("EX ");
        if (e.overwrite) modes += U("OT ");
        if (e.doc->follow) modes += U("FL ");
        if (M().tracking()) modes += U("MR ");
        if (A.macroRecording()) modes += U("RM ");
        if (outlineOn) modes += U("OL ");
        s.text(44, y, modes, C.status);
        Editor& m = M();  // the footnote window shows its document's name
        std::u32string name = m.doc->path.empty() ? U("Microsoft Word") : fromW(fileNameOf(m.doc->path));
        for (auto& c : name)
            if (c >= U'a' && c <= U'z') c -= 32;
        if ((m.doc->dirty || (noteEd && noteEd->doc->dirty)) && !m.doc->path.empty()) name += U("*");
        if (m.doc->fmt == FMT_TXT && !m.doc->path.empty()) {
            std::u32string enc = A.encLabel(m);
            if ((int)(name.size() + enc.size()) < W - 56) name = enc + U("  ") + name;
        }
        int nx = std::max(52, W - (int)name.size() - 1);
        s.text(nx, y, name, C.status);
        if (m.doc->wordGoal > 0) {  // Library Word-count goal: words so far / goal
            std::u32string g = itou(A.wordStats(m).words) + U("/") + itou(m.doc->wordGoal) + U("w");
            int gx = 44 + (int)modes.size();
            if (gx + (int)g.size() < nx) s.text(gx, y, g, C.status);
        }
    }

    // ============================================================ menus
    void openMenu(int id) {
        menuId = id;
        menuSel = 0;
        ui = UI_MENU;
        msg.clear();
    }

    void menuKey(const Key& k) {
        const WMenu& m = menuDef(menuId);
        int n = (int)m.items.size();
        switch (k.vk) {
            case VK_ESCAPE:
                ui = UI_EDIT;
                eatChar = true;
                return;
            case VK_RIGHT: case VK_SPACE: case VK_TAB:
                if (k.vk == VK_TAB && k.shift) menuSel = (menuSel + n - 1) % n;
                else menuSel = (menuSel + 1) % n;
                eatChar = true;
                return;
            case VK_LEFT: case VK_BACK: menuSel = (menuSel + n - 1) % n; return;
            case VK_UP: case VK_DOWN: {
                // jump between the two command lines
                int half = menuId == MN_TOP ? 11 : n;
                if (menuId == MN_TOP) menuSel = menuSel < half ? std::min(n - 1, menuSel + half) : menuSel - half;
                return;
            }
            case VK_HOME: menuSel = 0; return;
            case VK_END: menuSel = n - 1; return;
            case VK_RETURN: eatChar = true; runMenuItem(); return;
            default: break;
        }
        if (k.vk == FK(1) && menuId == MN_TOP) {  // F1 = Help on the menu
            helpPage = 0;
            ui = UI_HELP;
        }
    }

    void menuChar(char32_t u) {
        const WMenu& m = menuDef(menuId);
        for (int i = 0; i < (int)m.items.size(); ++i)
            if (hotOf(m.items[i]) == u) {
                menuSel = i;
                runMenuItem();
                return;
            }
        A.beep();
    }

    void notAvailable() {
        ui = UI_EDIT;
        say(U("That command is not available in RetroWrite"));
    }

    void runMenuItem() {
        const WMenu& m = menuDef(menuId);
        const char* item = m.items[menuSel];
        std::string it = item;
        ui = UI_EDIT;
        switch (menuId) {
            case MN_TOP:
                if (it == "Copy") cmdCopy();
                else if (it == "Delete") cmdDelete();
                else if (it == "Format") openMenu(MN_FORMAT);
                else if (it == "Gallery") openGallery();
                else if (it == "Help") { helpPage = 0; ui = UI_HELP; }
                else if (it == "Insert") cmdInsert();
                else if (it == "Jump") openMenu(MN_JUMP);
                else if (it == "Library") openMenu(MN_LIBRARY);
                else if (it == "Options") cmdOptions();
                else if (it == "Print") openMenu(MN_PRINT);
                else if (it == "Quit") quitCmd();
                else if (it == "Replace") cmdReplace();
                else if (it == "Search") cmdSearch();
                else if (it == "Transfer") openMenu(MN_TRANSFER);
                else if (it == "Undo") cmdUndo();
                else if (it == "Window") openMenu(MN_WINDOW);
                break;
            case MN_FORMAT:
                if (it == "Character") fmtCharacter();
                else if (it == "Paragraph") fmtParagraph();
                else if (it == "Tab") openMenu(MN_TAB);
                else if (it == "Footnote") fmtFootnote();
                else if (it == "Division") openMenu(MN_DIVISION);
                else if (it == "Running-head") fmtRunningHead();
                else if (it == "Stylesheet") openMenu(MN_STYLESHEET);
                else if (it == "revision-Marks") openMenu(MN_REVMARKS);
                else if (it == "Annotation") fmtAnnotation();
                else notAvailable();
                break;
            case MN_DIVISION:
                if (it == "Margins") fmtMargins();
                else if (it == "Layout") fmtLayout();
                else if (it == "Page-numbers") fmtPageNumbers();
                else notAvailable();
                break;
            case MN_JUMP:
                if (it == "Page") jumpPage();
                else if (it == "Footnote") jumpFootnote();
                else if (it == "Bookmark") jumpBookmark();
                else if (it == "Annotation") jumpAnnotation();
                else notAvailable();
                break;
            case MN_LIBRARY:
                if (it == "Autosort") libAutosort();
                else if (it == "Bookmark") libBookmark();
                else if (it == "Compare") libCompare();
                else if (it == "Number") libNumber();
                else if (it == "Run") libRun();
                else if (it == "Spell") spellStart();
                else if (it == "Table") libTable();
                else if (it == "thEsaurus") thesStart();
                else if (it == "Word-count") libWordCount();
                else notAvailable();
                break;
            case MN_PRINT:
                if (it == "Printer") printPrinter();
                else if (it == "File") printFile();
                else if (it == "Glossary") printGlossary();
                else if (it == "Merge") openMenu(MN_PMERGE);
                else if (it == "Options") { A.printerSetup(); }
                else if (it == "preView") printPreview();
                else notAvailable();
                break;
            case MN_PMERGE:
                if (it == "Printer") printMerge(0);
                else if (it == "Document") printMerge(1);
                else if (it == "File") printMerge(2);
                else mergeOptions();
                break;
            case MN_TGLOSS:
                if (it == "Clear") glossClear();
                else if (it == "Merge") glossLoad(false);
                else if (it == "Load") glossLoad(true);
                else glossSave();
                break;
            case MN_REVMARKS:
                if (it == "Options") revOptions();
                else if (it == "Remove-marks") revResolve(true);
                else if (it == "Undo-revisions") revResolve(false);
                else revSearch();
                break;
            case MN_STYLESHEET:
                if (it == "Attach") styleAttach();
                else if (it == "Paragraph") styleApplyForm();
                else { ui = UI_EDIT; say(U("RetroWrite styles are paragraph styles: use Format Stylesheet Paragraph")); }
                break;
            case MN_GALLERY: galleryCmd(it); break;
            case MN_GFORMAT:
                if (it == "Character") galFormatChar();
                else galFormatPara();
                break;
            case MN_TRANSFER:
                if (it == "Load") trLoad();
                else if (it == "Save") trSave(nullptr);
                else if (it == "Clear") openMenu(MN_CLEAR);
                else if (it == "Glossary") openMenu(MN_TGLOSS);
                else if (it == "Delete") trDelete();
                else if (it == "Merge") trMerge();
                else if (it == "Options") trOptions();
                else if (it == "Rename") trRename();
                else if (it == "Allsave") trAllsave();
                else notAvailable();
                break;
            case MN_CLEAR:
                if (it == "Window") clearWindow();
                else clearAll();
                break;
            case MN_WINDOW:
                if (it == "Close") windowClose();
                else if (it == "Split") openMenu(MN_SPLIT);
                else notAvailable();
                break;
            case MN_SPLIT:
                if (it == "Footnote") splitFootnote();
                else notAvailable();
                break;
            case MN_TAB:
                if (it == "Set") tabSetForm();
                else if (it == "Clear") tabClearForm();
                else tabResetAll();
                break;
        }
    }

    // ============================================================ forms
    static Field text(const char* name, const std::u32string& v, bool files = false) {
        Field f;
        f.name = name;
        f.value = v;
        f.files = files;
        return f;
    }
    static Field choice(const char* name, std::vector<std::string> ch, int sel) {
        Field f;
        f.name = name;
        f.isText = false;
        f.choices = std::move(ch);
        f.sel = sel;
        return f;
    }
    void openForm(const std::string& title, std::vector<Field> fields, std::function<void(Form&)> ok,
                  const std::string& help = "") {
        form = Form{};
        form.title = title;
        form.f = std::move(fields);
        form.onOk = std::move(ok);
        form.help = help;
        form.focus = 0;
        form.fresh = true;
        form.icur = form.f.empty() ? 0 : (int)form.f[0].value.size();
        ui = UI_FORM;
        msg.clear();
    }

    void formKey(const Key& k) {
        if (form.f.empty()) return;
        Field& f = form.f[form.focus];
        switch (k.vk) {
            case VK_ESCAPE:
                ui = UI_EDIT;
                eatChar = true;
                return;
            case VK_RETURN: {
                eatChar = true;
                ui = UI_EDIT;
                Form copy = form;
                if (copy.onOk) copy.onOk(copy);
                return;
            }
            case VK_TAB:
                form.focus = (form.focus + (k.shift ? (int)form.f.size() - 1 : 1)) % (int)form.f.size();
                form.fresh = true;
                form.icur = (int)form.f[form.focus].value.size();
                eatChar = true;
                return;
            default: break;
        }
        if (k.vk == FK(1) && f.files) {
            openFiles();
            return;
        }
        if (k.vk == FK(1) && form.onF1) {
            auto g = form.onF1;
            g();
            return;
        }
        if (!f.isText) {
            int n = (int)f.choices.size();
            if (k.vk == VK_SPACE || k.vk == VK_RIGHT || k.vk == VK_DOWN) {
                f.sel = (f.sel + 1) % n;
                eatChar = true;
            } else if (k.vk == VK_LEFT || k.vk == VK_UP || k.vk == VK_BACK) f.sel = (f.sel + n - 1) % n;
            return;
        }
        std::u32string& v = f.value;
        switch (k.vk) {
            case VK_LEFT: if (form.icur > 0) --form.icur; form.fresh = false; break;
            case VK_RIGHT: if (form.icur < (int)v.size()) ++form.icur; form.fresh = false; break;
            case VK_HOME: form.icur = 0; form.fresh = false; break;
            case VK_END: form.icur = (int)v.size(); form.fresh = false; break;
            case VK_BACK:
                if (form.fresh) { v.clear(); form.icur = 0; }
                else if (form.icur > 0) v.erase(--form.icur, 1);
                form.fresh = false;
                break;
            case VK_DELETE:
                if (form.fresh) { v.clear(); form.icur = 0; }
                else if (form.icur < (int)v.size()) v.erase(form.icur, 1);
                form.fresh = false;
                break;
            case VK_UP:
            case VK_DOWN:
                if (f.files && !A.set.recent.empty()) {  // recent files
                    int n = (int)A.set.recent.size(), cur = -1;
                    for (int i = 0; i < n; ++i)
                        if (toW(v) == A.set.recent[i]) cur = i;
                    cur = std::clamp(cur + (k.vk == VK_DOWN ? 1 : -1), 0, n - 1);
                    v = fromW(A.set.recent[cur]);
                    form.icur = (int)v.size();
                    form.fresh = false;
                }
                break;
            default:
                if ((k.shift && k.vk == VK_INSERT) || (k.ctrl && k.vk == 'V')) {
                    std::u32string t = A.clipboardText();
                    size_t nl = t.find_first_of(U"\r\n");
                    if (nl != std::u32string::npos) t.resize(nl);
                    if (form.fresh) { v.clear(); form.icur = 0; form.fresh = false; }
                    v.insert(form.icur, t);
                    form.icur += (int)t.size();
                }
                break;
        }
    }

    void formChar(char32_t c) {
        if (form.f.empty()) return;
        Field& f = form.f[form.focus];
        if (!f.isText) {
            char32_t u = (c >= U'a' && c <= U'z') ? c - 32 : c;
            for (int i = 0; i < (int)f.choices.size(); ++i)
                if ((char32_t)toupper((unsigned char)f.choices[i][0]) == u) {
                    f.sel = i;
                    return;
                }
            return;
        }
        if (form.fresh) {
            f.value.clear();
            form.icur = 0;
            form.fresh = false;
        }
        f.value.insert(f.value.begin() + form.icur, c);
        ++form.icur;
    }

    // F1 in a file name field: list the files in the window
    void openFiles() {
        listMode = 0;
        files.clear();
        std::vector<DirEntry> d = listDir(A.cwd(), L"*.*");
        for (auto& x : d)
            if (!x.dir) files.push_back(x.name);
        for (auto& x : d)
            if (x.dir && x.name != L".") files.push_back(x.name + L"\\");
        fileSel = fileTop = 0;
        ui = UI_FILES;
    }

    void filesKey(const Key& k) {
        int n = (int)files.size();
        int cols = 4, rows = std::max(1, winBottom - 2);
        switch (k.vk) {
            case VK_ESCAPE: ui = UI_FORM; eatChar = true; listMode = 0; return;
            case VK_RIGHT: fileSel = std::min(n - 1, fileSel + 1); break;
            case VK_LEFT: fileSel = std::max(0, fileSel - 1); break;
            case VK_DOWN: fileSel = std::min(n - 1, fileSel + cols); break;
            case VK_UP: fileSel = std::max(0, fileSel - cols); break;
            case VK_RETURN: {
                eatChar = true;
                if (fileSel < 0 || fileSel >= n) { ui = UI_FORM; listMode = 0; return; }
                if (listMode) {  // a list of names (glossary, styles): the value goes into the field
                    std::u32string v = fileSel < (int)listValues.size() ? listValues[fileSel] : fromW(files[fileSel]);
                    form.f[form.focus].value = v;
                    form.icur = (int)v.size();
                    form.fresh = false;
                    listMode = 0;
                    ui = UI_FORM;
                    return;
                }
                std::wstring name = files[fileSel];
                if (!name.empty() && name.back() == L'\\') {
                    A.setCwd(A.fullPath(name));
                    openFiles();
                    return;
                }
                form.f[form.focus].value = fromW(name);
                form.icur = (int)name.size();
                form.fresh = false;
                ui = UI_FORM;
                return;
            }
            default: return;
        }
        if (fileSel < fileTop * cols) fileTop = fileSel / cols;
        if (fileSel >= (fileTop + rows) * cols) fileTop = fileSel / cols - rows + 1;
    }

    // ============================================================ edit keys
    void selectWord(Editor& e, Pos p) {
        auto& t = e.doc->paras[p.p].t;
        int s0 = p.o, s1 = p.o;
        while (s0 > 0 && Editor::isWordChar(t[s0 - 1].c)) --s0;
        while (s1 < (int)t.size() && Editor::isWordChar(t[s1].c)) ++s1;
        while (s1 < (int)t.size() && t[s1].c == U' ') ++s1;  // Word takes the trailing space
        if (s1 == s0 && s1 < (int)t.size()) ++s1;
        e.endSel();
        e.moveTo(Pos{p.p, s0}, false);
        e.anchor = e.cur;
        e.selOn = true;
        e.moveTo(Pos{p.p, s1}, true);
    }

    void selectRange(Editor& e, Pos a, Pos b) {
        e.endSel();
        e.moveTo(a, false);
        e.anchor = a;
        e.selOn = true;
        e.moveTo(b, true);
    }

    void selectSentence(Editor& e, int dir) {
        auto& t = e.doc->paras[e.cur.p].t;
        int n = (int)t.size();
        auto isEnd = [&](int i) { return i >= 0 && i < n && (t[i].c == U'.' || t[i].c == U'!' || t[i].c == U'?'); };
        int start = e.hasSel() ? (dir > 0 ? std::max(e.cur.o, e.anchor.o) : std::min(e.cur.o, e.anchor.o)) : e.cur.o;
        if (dir < 0 && start > 0) --start;
        int s0 = start;
        while (s0 > 0 && !isEnd(s0 - 1)) --s0;
        if (dir < 0 && s0 > 0 && s0 == start) {  // already at a start: go back one more
            --s0;
            while (s0 > 0 && !isEnd(s0 - 1)) --s0;
        }
        while (s0 < n && t[s0].c == U' ') ++s0;
        int s1 = s0;
        while (s1 < n && !isEnd(s1)) ++s1;
        while (s1 < n && (isEnd(s1) || t[s1].c == U'"' || t[s1].c == U')')) ++s1;
        while (s1 < n && t[s1].c == U' ') ++s1;
        if (dir > 0 && e.hasSel() && s1 <= start && start < n) {
            s0 = start;
            while (s0 < n && t[s0].c == U' ') ++s0;
            s1 = s0;
            while (s1 < n && !isEnd(s1)) ++s1;
            while (s1 < n && (isEnd(s1) || t[s1].c == U' ')) ++s1;
        }
        selectRange(e, Pos{e.cur.p, s0}, Pos{e.cur.p, s1});
    }

    void selectPara(Editor& e, int dir) {
        int p = e.cur.p;
        if (e.hasSel()) p = std::clamp(p + dir, 0, (int)e.doc->paras.size() - 1);
        selectRange(e, Pos{p, 0}, p + 1 < (int)e.doc->paras.size() ? Pos{p + 1, 0} : Pos{p, (int)e.doc->paras[p].t.size()});
    }

    void changeCase(Editor& e) {
        Pos a, b;
        if (!e.hasSel()) selectWord(e, e.cur);
        e.selRange(a, b);
        std::u32string t = e.doc->text(a, b);
        bool anyLower = false, anyUpper = false;
        for (char32_t c : t) {
            if (c >= U'a' && c <= U'z') anyLower = true;
            if (c >= U'A' && c <= U'Z') anyUpper = true;
        }
        // lower -> UPPER -> Title -> lower
        bool toUpper = anyLower && !(anyUpper && !anyLower);
        bool title = !anyLower && anyUpper;
        e.beginEdit(0, a.p, b.p);
        bool startWord = true;
        for (int p = a.p; p <= b.p; ++p) {
            auto& tt = e.doc->paras[p].t;
            int s = p == a.p ? a.o : 0, en = p == b.p ? b.o : (int)tt.size();
            for (int i = s; i < en; ++i) {
                char32_t c = tt[i].c;
                bool letter = (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z');
                if (letter) {
                    bool up = toUpper ? true : title ? startWord : false;
                    if (up && c >= U'a' && c <= U'z') c -= 32;
                    if (!up && c >= U'A' && c <= U'Z') c += 32;
                    tt[i].c = c;
                }
                startWord = !letter && c != U'\'';
            }
        }
        e.doc->touchParas(a.p, b.p);
    }

    void plainPara(Editor& e) {
        Pos a = e.cur, b = e.cur;
        e.getBlock(a, b);
        e.beginEdit(0, a.p, b.p);
        for (int p = a.p; p <= b.p; ++p) {
            e.doc->paras[p].align = AL_LEFT;
            e.doc->paras[p].indL = e.doc->paras[p].indR = 0;
        }
        e.doc->touchParas(a.p, b.p);
    }

    void setAlignTo(Editor& e, uint8_t al) {
        Pos a = e.cur, b = e.cur;
        e.getBlock(a, b);
        e.beginEdit(0, a.p, b.p);
        for (int p = a.p; p <= b.p; ++p) e.doc->paras[p].align = al;
        e.doc->touchParas(a.p, b.p);
    }

    // copy to the scrap; a column selection ends there (CS goes off, like Word)
    void copySel(Editor& e) {
        A.copy(e);
        if (colMode) setColMode(false);
    }

    // Shift-F6: column select; arrows then stretch a rectangle
    void setColMode(bool on) {
        Editor& e = E();
        colMode = on;
        e.colSel = on;
        if (on) {
            if (!e.selOn) {
                e.anchor = e.cur;
                e.selOn = true;
            }
            extend = true;
        } else {
            extend = false;
            e.endSel();
            e.colSel = false;
        }
    }

    void scrapDelete(Editor& e, bool toScrap) {
        if (colMode && e.hasSel()) {
            if (toScrap) A.cut(e);
            else e.deleteSel();
            setColMode(false);
            return;
        }
        if (!e.hasSel()) {
            // Word deletes the highlighted character
            if (e.cur.o < (int)e.doc->paras[e.cur.p].t.size() || e.cur.p + 1 < (int)e.doc->paras.size()) {
                e.anchor = e.cur;
                e.selOn = true;
                e.right(true);
            } else return;
        }
        if (toScrap) A.cut(e);
        else e.deleteSel();
    }

    void editKey(const Key& k) {
        if (outlineOn && !inPane && outlineKey(k)) return;
        Editor& e = E();
        bool ext = k.shift || extend;
        bool undoKey = (k.shift && k.vk == FK(1)) || (k.ctrl && k.vk == 'Z') || k.vk == VK_ESCAPE;
        if (!undoKey) lastWasUndo = false;
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            if (colMode) {  // Esc ends column select first
                setColMode(false);
                return;
            }
            extend = false;
            openMenu(MN_TOP);
            return;
        }
        if (k.alt && !k.ctrl) {
            eatChar = true;
            switch (k.vk) {
                case 'B': e.toggleAttr(A_BOLD); return;
                case 'I': e.toggleAttr(A_ITALIC); return;
                case 'U': e.toggleAttr(A_UNDER); return;
                case VK_SPACE: e.setAttr(A_BOLD | A_ITALIC | A_UNDER, false); return;
                case 'C': setAlignTo(e, AL_CENTER); return;
                case 'L': setAlignTo(e, AL_LEFT); return;
                case 'R': setAlignTo(e, AL_RIGHT); return;
                case 'J': setAlignTo(e, AL_JUSTIFY); return;
                case 'P': plainPara(e); return;
                case 'N': e.indent(std::max(1, e.doc->set.tab), 0); return;
                case 'M': {
                    const Para& P = e.doc->paras[e.cur.p];
                    if (P.indL > 0) e.indent(-std::min((int)P.indL, std::max(1, e.doc->set.tab)), 0);
                    return;
                }
                case 'F': e.indent(std::max(1, e.doc->set.tab), 0); return;
                case 'H': helpPage = 0; ui = UI_HELP; return;
                case 'X': styleCodePrompt(); return;   // Alt-X + key code: apply a style
                case '9': headingLevel(-1); return;    // Word 5: Alt-9 raises a heading
                case '0': headingLevel(1); return;     //         Alt-0 lowers it
                default: break;
            }
            if (k.vk == FK(3)) { copySel(e); return; }
            if (k.vk == FK(5)) { jumpPage(); return; }
            if (k.vk == FK(6)) { spellStart(); return; }
            if (k.vk == FK(8)) { fmtCharacter(); return; }
            eatChar = false;
            return;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            int n = k.vk - FK(1) + 1;
            if (k.ctrl) {
                switch (n) {
                    case 3: macroRecordKey(); break;
                    case 4: changeCase(e); break;
                    case 6: thesStart(); break;
                    case 7: trLoad(); break;
                    case 8: printPrinter(); break;
                    case 9: printPreview(); break;
                    case 10: trSave(nullptr); break;
                }
                return;
            }
            if (k.shift) {
                switch (n) {
                    case 1: cmdUndo(); break;
                    case 2: toggleOutline(); break;
                    case 4: searchAgain(); break;
                    case 6: setColMode(!colMode); break;
                    case 7: selectSentence(e, -1); break;
                    case 8: selectSentence(e, 1); break;
                    case 9: {
                        e.ensureLayout();
                        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
                        selectRange(e, Pos{v.p, v.s}, Pos{v.p, v.e});
                        break;
                    }
                    case 10: selectRange(e, Pos{0, 0}, e.doc->end()); break;
                }
                return;
            }
            switch (n) {
                case 1:
                    if (noteEd) {  // next window: the text and the footnote window
                        if (inPane) commitNote();
                        if (colMode) setColMode(false);
                        inPane = !inPane;
                        extend = false;
                    } else if (A.eds.size() > 1) A.selectDoc((A.curEd + 1) % (int)A.eds.size());
                    break;
                case 5: e.overwrite = !e.overwrite; break;
                case 6:
                    if (colMode) setColMode(false);
                    extend = !extend;
                    if (extend && !e.selOn) { e.anchor = e.cur; e.selOn = true; }
                    break;
                case 7: {
                    Pos p = e.hasSel() ? std::min(e.anchor, e.cur) : e.cur;
                    e.endSel();
                    e.moveTo(p, false);
                    e.wordLeft(false);
                    selectWord(e, e.cur);
                    break;
                }
                case 8: {
                    bool had = e.hasSel();
                    Pos p = had ? std::max(e.anchor, e.cur) : e.cur;
                    e.endSel();
                    e.moveTo(p, false);
                    if (!had) e.wordRight(false);
                    selectWord(e, e.cur);
                    break;
                }
                case 9: selectPara(e, -1); break;
                case 10: selectPara(e, 1); break;
                case 4: say(U("Repeat edit (F4) is not available in RetroWrite")); break;
                case 2: say(U("Calculate (F2) is not available in RetroWrite")); break;
                case 3: glossaryKey(); break;
            }
            return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_PRIOR: e.docHome(ext); return;
                case VK_NEXT: e.docEnd(ext); return;
                case VK_HOME: e.docHome(ext); return;
                case VK_END: e.docEnd(ext); return;
                case VK_LEFT: e.wordLeft(ext); return;
                case VK_RIGHT: e.wordRight(ext); return;
                case VK_UP: {  // paragraph up/down
                    int p = e.cur.o > 0 ? e.cur.p : std::max(0, e.cur.p - 1);
                    e.moveTo(Pos{p, 0}, ext);
                    return;
                }
                case VK_DOWN: e.moveTo(Pos{std::min((int)e.doc->paras.size() - 1, e.cur.p + 1), 0}, ext); return;
                case VK_RETURN: e.hardPage(); return;
                case VK_INSERT: copySel(e); return;
                case 'Z': cmdUndo(); eatChar = true; return;
                case 'Y': e.redo(); eatChar = true; return;
                case 'C': copySel(e); eatChar = true; return;
                case 'X': if (e.hasSel()) scrapDelete(e, true); eatChar = true; return;
                case 'V': A.paste(e); eatChar = true; return;
                case 'S': trSave(nullptr); eatChar = true; return;
                case 0xDB: e.typeChar(0xAB); eatChar = true; return;  // Ctrl-[ : the merge character «
                case 0xDD: e.typeChar(0xBB); eatChar = true; return;  // Ctrl-] : »
                default: return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: e.left(ext); break;
            case VK_RIGHT: e.right(ext); break;
            case VK_UP: e.up(ext); break;
            case VK_DOWN: e.down(ext); break;
            case VK_HOME: e.lineHome(ext); break;
            case VK_END: e.lineEnd(ext); break;
            case VK_PRIOR: e.pageUp(std::max(1, winBottom - 2), ext); break;
            case VK_NEXT: e.pageDown(std::max(1, winBottom - 2), ext); break;
            case VK_RETURN:
                if (e.hasSel()) e.deleteSel();
                e.newline();
                eatChar = true;
                break;
            case VK_TAB:
                eatChar = true;
                if (e.inTable() && !e.hasSel()) {
                    e.nextCell(k.shift ? -1 : 1);
                    break;
                }
                if (e.hasSel()) e.deleteSel();
                e.typeChar(U'\t');
                break;
            case VK_BACK:
                if (e.hasSel()) e.deleteSel();
                else e.backspace();
                break;
            case VK_DELETE: scrapDelete(e, !k.shift); break;
            case VK_INSERT:
                if (k.shift) A.paste(e);
                else {
                    if (e.hasSel()) e.deleteSel();
                    A.paste(e);
                }
                break;
            default: return;
        }
    }

    // ============================================================ commands
    // "{}" (or nothing) is the scrap; anything else is a glossary name (name^ = a macro)
    static std::u32string glossName(const std::u32string& v0) {
        std::u32string v = v0;
        while (!v.empty() && v.back() == U' ') v.pop_back();
        while (!v.empty() && v[0] == U' ') v.erase(0, 1);
        if (v == U"{}" || v == U"{ }") return U"";
        return v;
    }
    void cmdCopy() {
        openForm("COPY", {text("to", U("{}"))}, [this](Form& f) {
            Editor& e = E();
            if (!e.hasSel()) { error("Select some text first"); return; }
            std::u32string n = glossName(f.f[0].value);
            if (n.empty()) { copySel(e); return; }
            if (n.back() == U'^') n.pop_back();
            Pos a, b;
            e.selRange(a, b);
            A.glossaryDefine(n, e.doc->extract(a, b));
            say(U("Copied to glossary entry ") + n);
        }, "Enter glossary name or press Enter to copy to scrap");
        form.onF1 = [this]() { listGlossary(false); };
    }
    void cmdDelete() {
        openForm("DELETE", {text("to", U("{}"))}, [this](Form& f) {
            Editor& e = E();
            std::u32string n = glossName(f.f[0].value);
            if (n.empty()) { scrapDelete(e, true); return; }
            if (!e.hasSel()) { error("Select some text first"); return; }
            if (n.back() == U'^') n.pop_back();
            Pos a, b;
            e.selRange(a, b);
            A.glossaryDefine(n, e.doc->extract(a, b));
            e.deleteSel();
            say(U("Deleted to glossary entry ") + n);
        }, "Enter glossary name or press Enter to delete to scrap");
        form.onF1 = [this]() { listGlossary(false); };
    }
    void cmdInsert() {
        openForm("INSERT", {text("from", U("{}"))}, [this](Form& f) {
            Editor& e = E();
            std::u32string n = glossName(f.f[0].value);
            if (n.empty()) {
                if (e.hasSel()) e.deleteSel();
                A.paste(e);
                return;
            }
            insertGlossary(n);
        }, "Enter glossary name (name^ runs a macro) or press F1 to select from list");
        form.onF1 = [this]() { listGlossary(true); };
    }

    void cmdUndo() {
        Editor& e = E();
        if (lastWasUndo) {
            e.redo();
            lastWasUndo = false;
            say(U("Undo undone"));
        } else {
            e.undo();
            lastWasUndo = true;
        }
    }

    void quitCmd() {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        commitNote();
        for (int i = 0; i < (int)A.eds.size(); ++i) {
            if (!A.eds[i]->doc->dirty) continue;
            A.selectDoc(i);
            askLine(U("Enter Y to save changes to document, N to lose changes, or Esc to cancel"), [this](char32_t c) {
                if (c == U'Y') trSave([this]() { quitCmd(); });
                else if (c == U'N') {
                    M().doc->dirty = false;
                    quitCmd();
                }
            });
            return;
        }
        A.quit();
    }

    void cmdOptions() {
        static const std::vector<std::string> looks = {"Word", "WordPerfect", "TurboC", "WordStar"};
        std::vector<std::string> colors;
        for (int i = 0; i < kNumWD; ++i) colors.push_back(kWD[i].name);
        std::u32string tabIn = inches(E().doc->set.tab);
        auto narrow = [](Field f, int w) { f.width = w; return f; };
        openForm("OPTIONS",
                 {choice("visible", {"None", "Partial", "Complete"}, std::clamp(A.set.wdVisible, 0, 2)),
                  choice("show menu", {"Yes", "No"}, showMenu ? 0 : 1), choice("ruler", {"Yes", "No"}, A.set.wdRuler ? 0 : 1),
                  narrow(text("default tab width", tabIn), 5), choice("colors", colors, std::clamp(A.set.wdColors, 0, kNumWD - 1)),
                  choice("follow", {"Yes", "No"}, E().doc->follow ? 0 : 1),
                  narrow(text("autosave", itou(A.set.backupMinutes)), 3), choice("backup (.BAK)", {"Yes", "No"}, A.set.keepBak ? 0 : 1),
                  narrow(text("user name", fromW(A.set.userName)), 16), choice("spell as you type", {"Yes", "No"}, A.set.liveSpell ? 0 : 1),
                  choice("look", looks, 0)},
                 [this](Form& f) {
                     A.set.wdVisible = f.f[0].sel;
                     showMenu = f.f[1].sel == 0;
                     A.set.wdRuler = f.f[2].sel == 0;
                     int tab = parseInches(f.f[3].value);
                     if (tab >= 1 && tab <= 40 && tab != E().doc->set.tab) {
                         E().doc->set.tab = tab;
                         E().doc->touch();
                     }
                     A.set.wdColors = f.f[4].sel;
                     bool fol = f.f[5].sel == 0;
                     if (fol != E().doc->follow) {
                         if (fol && E().doc->path.empty()) error("Save the document first");
                         else A.setFollow(E(), fol);
                     }
                     long as = strtol(toUtf8(f.f[6].value).c_str(), nullptr, 10);
                     if (as >= 0 && as <= 999) A.set.backupMinutes = (int)as;
                     A.set.keepBak = f.f[7].sel == 0;
                     if (!glossName(f.f[8].value).empty()) A.set.userName = toW(glossName(f.f[8].value));
                     A.set.liveSpell = f.f[9].sel == 0;
                     A.saveSettings();
                     int look = f.f[10].sel;
                     if (look == 1) A.switchTheme(TH_WP);
                     else if (look == 2) A.switchTheme(TH_TC);
                     else if (look == 3) A.switchTheme(TH_WS);
                 },
                 "Autosave: minutes between timed backups (0 = off); user name marks annotations and revisions");
    }

    // measurements: columns at 10 characters per inch
    static std::u32string inches(int cols) {
        int whole = cols / 10, frac = cols % 10;
        std::u32string s = itou(whole);
        if (frac) s += U(".") + itou(frac);
        return s + U("\"");
    }
    static int parseInches(const std::u32string& v) {
        std::string s = toUtf8(v);
        double d = strtod(s.c_str(), nullptr);
        bool cm = s.find("cm") != std::string::npos;
        if (cm) d /= 2.54;
        return (int)(d * 10 + 0.5);
    }

    void fmtCharacter() {
        Editor& e = E();
        uint8_t a = e.typingAttr;
        if (e.hasSel()) {
            Pos p, q;
            e.selRange(p, q);
            a = p.o < (int)e.doc->paras[p.p].t.size() ? (uint8_t)e.doc->paras[p.p].t[p.o].a : (uint8_t)0;
        }
        openForm("FORMAT CHARACTER",
                 {choice("bold", {"Yes", "No"}, (a & A_BOLD) ? 0 : 1), choice("italic", {"Yes", "No"}, (a & A_ITALIC) ? 0 : 1),
                  choice("underline", {"Yes", "No"}, (a & A_UNDER) ? 0 : 1)},
                 [this](Form& f) {
                     Editor& e = E();
                     e.setAttr(A_BOLD, f.f[0].sel == 0);
                     e.setAttr(A_ITALIC, f.f[1].sel == 0);
                     e.setAttr(A_UNDER, f.f[2].sel == 0);
                 },
                 "Select Yes or No");
    }

    void fmtParagraph() {
        Editor& e = E();
        const Para& P = e.doc->paras[e.cur.p];
        int al = P.align;
        openForm("FORMAT PARAGRAPH",
                 {choice("alignment", {"Left", "Centered", "Right", "Justified"}, std::clamp(al, 0, 3)),
                  text("left indent", inches(P.indL)), text("right indent", inches(P.indR))},
                 [this](Form& f) {
                     Editor& e = E();
                     Pos a = e.cur, b = e.cur;
                     e.getBlock(a, b);
                     int L = parseInches(f.f[1].value), R = parseInches(f.f[2].value);
                     if (L < 0 || R < 0 || L + R > e.doc->set.width() - 10) { error("Indents are too large"); return; }
                     e.beginEdit(0, a.p, b.p);
                     for (int p = a.p; p <= b.p; ++p) {
                         Para& q = e.doc->paras[p];
                         q.align = (uint8_t)f.f[0].sel;
                         q.indL = (int16_t)L;
                         q.indR = (int16_t)R;
                     }
                     e.doc->touchParas(a.p, b.p);
                 },
                 "Select alignment, enter measurements in inches");
    }

    // ---------------------------------------------------------------- tabs
    std::vector<TabStop> curStops() {
        const std::vector<TabStop>* ts = E().tabStops();
        return ts ? *ts : std::vector<TabStop>();
    }
    static std::u32string stopList(const std::vector<TabStop>& st) {
        std::u32string l;
        for (const TabStop& t : st) l += (l.empty() ? U("") : U(", ")) + inches(t.pos) + U(" ") + std::u32string(1, tabLetter(t.kind));
        return l.empty() ? U("none (default tabs)") : l;
    }
    void applyStops(const std::vector<TabStop>& st) {
        E().setTabStops(st, false);  // the selected paragraphs, or the current one
    }
    void tabSetForm() {
        Editor& e = E();
        e.ensureLayout();
        LSeg seg;
        int col = e.lay.colOf(*e.doc, e.cur);
        if (e.lay.segOf(e.lay.lineOf(e.cur), e.cur, seg)) col -= seg.x0;
        openForm("FORMAT TAB SET",
                 {[] { Field f = text("position", U("")); f.width = 6; return f; }(), choice("alignment", {"Left", "Center", "Right", "Decimal", "Vertical"}, 0),
                  choice("leader char", {"Blank", ".", "-", "_"}, 0)},
                 [this](Form& f) {
                     if (f.f[1].sel == 4) { error("Vertical tabs are not available in RetroWrite"); return; }
                     if (f.f[0].value.empty()) return;
                     int pos = parseInches(f.f[0].value);
                     if (pos < 1 || pos > 240) { error("Enter a position between 0.1\" and 24\""); return; }
                     std::vector<TabStop> st = curStops();
                     st.erase(std::remove_if(st.begin(), st.end(), [pos](const TabStop& t) { return t.pos == pos; }), st.end());
                     st.push_back(TabStop{(int16_t)pos, (uint8_t)f.f[1].sel});
                     applyStops(st);
                     if (f.f[2].sel) say(U("Tab set (RetroWrite does not print leader characters)"));
                 },
                 "Enter measurement or press F1 to use the ruler");
        form.onF1 = [this, col]() {
            rulerStops = curStops();
            rulerKind = std::clamp(form.f[1].sel, 0, 3);
            int pos = parseInches(form.f[0].value);
            rulerCol = pos > 0 ? pos : std::max(0, col);
            ui = UI_RULER;
            msg.clear();
        };
    }
    void tabClearForm() {
        openForm("FORMAT TAB CLEAR", {text("position", U(""))}, [this](Form& f) {
            std::vector<TabStop> st = curStops();
            std::string v = toUtf8(f.f[0].value);
            size_t n0 = st.size();
            // a list of measurements: 1.5" 3" or 1.5, 3
            for (size_t i = 0; i < v.size();) {
                while (i < v.size() && (v[i] == ' ' || v[i] == ',' || v[i] == ';')) ++i;
                size_t j = i;
                while (j < v.size() && v[j] != ',' && v[j] != ';' && v[j] != ' ') ++j;
                if (j > i) {
                    int pos = parseInches(f.f[0].value.substr(i, j - i));
                    st.erase(std::remove_if(st.begin(), st.end(), [pos](const TabStop& t) { return t.pos == pos; }), st.end());
                }
                i = j;
            }
            if (st.size() == n0) { error("No tab stop at that position"); return; }
            applyStops(st);
        }, "Enter the positions to clear; tabs set here: " + toUtf8(stopList(curStops())));
    }
    void tabResetAll() {
        applyStops({});
        say(U("Tab stops cleared: default tabs every ") + inches(E().doc->set.tab));
    }
    // the ruler (FORMAT TAB SET, F1): arrows move, Ins sets, Del clears, L C R D alignment
    void rulerKey(const Key& k) {
        eatChar = true;
        int maxc = std::max(10, E().lp.width + 20);
        switch (k.vk) {
            case VK_ESCAPE: ui = UI_EDIT; say(U("Tab stops not changed")); return;
            case VK_RETURN: ui = UI_EDIT; applyStops(rulerStops); return;
            case VK_LEFT: rulerCol = std::max(0, rulerCol - (k.ctrl ? 10 : 1)); return;
            case VK_RIGHT: rulerCol = std::min(maxc, rulerCol + (k.ctrl ? 10 : 1)); return;
            case VK_HOME: rulerCol = 0; return;
            case VK_END: rulerCol = std::max(0, E().lp.width - 1); return;
            case VK_UP: case VK_DOWN: {  // next / previous tab stop
                int best = -1;
                for (const TabStop& t : rulerStops)
                    if (k.vk == VK_DOWN ? (t.pos > rulerCol && (best < 0 || t.pos < best)) : (t.pos < rulerCol && t.pos > best))
                        best = t.pos;
                if (best >= 0) rulerCol = best;
                return;
            }
            case VK_INSERT: {
                rulerStops.erase(std::remove_if(rulerStops.begin(), rulerStops.end(), [this](const TabStop& t) { return t.pos == rulerCol; }),
                                 rulerStops.end());
                rulerStops.push_back(TabStop{(int16_t)rulerCol, (uint8_t)rulerKind});
                std::sort(rulerStops.begin(), rulerStops.end(), [](const TabStop& a, const TabStop& b) { return a.pos < b.pos; });
                return;
            }
            case VK_DELETE:
                rulerStops.erase(std::remove_if(rulerStops.begin(), rulerStops.end(), [this](const TabStop& t) { return t.pos == rulerCol; }),
                                 rulerStops.end());
                return;
            default: break;
        }
        eatChar = false;
    }
    void rulerChar(char32_t u) {
        int k = u == U'L' ? TAB_LEFT : u == U'C' ? TAB_CENTER : u == U'R' ? TAB_RIGHT : u == U'D' ? TAB_DECIMAL : -1;
        if (k < 0) { A.beep(); return; }
        rulerKind = k;
        for (TabStop& t : rulerStops)
            if (t.pos == rulerCol) t.kind = (uint8_t)k;  // retypes the alignment of a stop under the cursor
    }

    // ---------------------------------------------------------------- divisions, footnotes, tables
    void fmtLayout() {
        Editor& m = M();
        int nc = std::max(1, (int)m.doc->paras[m.cur.p].ncols);
        auto narrow = [](Field f, int w) { f.width = w; return f; };
        openForm("FORMAT DIVISION LAYOUT",
                 {choice("footnotes", {"Same-page", "End"}, 0), narrow(text("number of columns", itou(nc)), 3),
                  narrow(text("space between columns", U("0.3\"")), 5), choice("division break", {"Page", "Continuous", "Column", "Even", "Odd"}, 1)},
                 [this](Form& f) {
                     Editor& m = M();
                     long n = strtol(toUtf8(f.f[1].value).c_str(), nullptr, 10);
                     if (n < 1 || n > 9) { error("Enter a number of columns from 1 to 9"); return; }
                     m.setColumns((int)n, !m.hasSel());  // from here to the end of the document, or the selection
                     if (f.f[0].sel == 1) say(U("RetroWrite prints footnotes on the same page"));
                 },
                 "Newspaper columns run from the selection (or here) to the end; spacing is fixed");
    }

    void fmtFootnote() {
        if (inPane) { error("Footnotes cannot be inserted in the footnote window"); return; }
        openForm("FORMAT FOOTNOTE", {text("reference mark", U(""))}, [this](Form& f) {
            Editor& m = M();
            m.endSel();
            int id = m.insertFootnote(Frag(1));
            if (!f.f[0].value.empty()) say(U("RetroWrite numbers footnotes automatically"));
            openNote(id, true);
        }, "Enter reference mark or leave blank for auto-numbered footnote");
    }

    // Window Split Footnote: the note at or after the cursor
    void splitFootnote() {
        Editor& m = M();
        Pos at;
        int id = m.footnoteAt();
        if (!id) id = nextNoteRef(m, at);
        if (!id) { error("No footnotes in document"); return; }
        openNote(id, false);
    }

    // Jump Footnote: from a reference to its text, and from the text back to the reference
    void jumpFootnote() {
        Editor& m = M();
        if (inPane && noteEd) {
            commitNote();
            Pos at;
            if (findNoteRef(m, noteId, at)) {
                m.endSel();
                m.moveTo(Pos{at.p, at.o + 1}, false);
            }
            inPane = false;
            return;
        }
        Pos at;
        int id = m.footnoteAt();
        if (id) findNoteRef(m, id, at);
        else id = nextNoteRef(m, at);
        if (!id) { error("No footnotes in document"); return; }
        m.endSel();
        m.moveTo(Pos{at.p, at.o + 1}, false);
        openNote(id, true);
    }

    void libTable() {
        openForm("LIBRARY TABLE", {text("rows", U("2")), text("columns", U("3")), choice("border", {"Single", "Double", "None"}, 0)},
                 [this](Form& f) {
                     Editor& e = E();
                     long r = strtol(toUtf8(f.f[0].value).c_str(), nullptr, 10), c = strtol(toUtf8(f.f[1].value).c_str(), nullptr, 10);
                     if (r < 1 || r > 100 || c < 1 || c > 20) { error("Enter 1 to 100 rows and 1 to 20 columns"); return; }
                     e.endSel();
                     e.insertTable((int)r, (int)c);
                     if (f.f[2].sel) e.tableSetBorder(f.f[2].sel == 1 ? 2 : 0);
                 },
                 "RetroWrite extra: Tab moves to the next cell (and adds a row at the end)");
    }

    void fmtMargins() {
        Editor& e = M();
        DocSettings& d = e.doc->set;
        auto tenth = [](int v) {  // value in tenths of an inch -> text
            std::u32string s = itou(v / 10);
            if (v % 10) s += U(".") + itou(v % 10);
            return s + U("\"");
        };
        int left = d.marginL, right = 85 - (d.marginR + 1);
        int bodyLines = d.linesPerPage;  // 6 lines per inch
        int topBottom = std::max(0, (66 - bodyLines) / 2);
        openForm("FORMAT DIVISION MARGINS",
                 {text("top", tenth(topBottom * 10 / 6)), text("bottom", tenth(topBottom * 10 / 6)), text("left", tenth(left)),
                  text("right", tenth(right)), text("page length", U("11\"")), text("width", U("8.5\""))},
                 [this](Form& f) {
                     Editor& e = M();
                     DocSettings& d = e.doc->set;
                     int top = parseInches(f.f[0].value), bot = parseInches(f.f[1].value);
                     int L = parseInches(f.f[2].value), R = parseInches(f.f[3].value);
                     int len = parseInches(f.f[4].value), wid = parseInches(f.f[5].value);
                     if (wid < 30 || len < 30 || L + R > wid - 10 || top + bot > len - 10) { error("Margins are too large"); return; }
                     e.beginEdit(0);
                     d.marginL = L;
                     d.marginR = wid - R - 1;
                     d.linesPerPage = std::max(10, (len - top - bot) * 6 / 10);
                     e.doc->touch();
                 },
                 "Enter measurements in inches");
    }

    void jumpPage() {
        openForm("JUMP PAGE", {text("number", U(""))}, [this](Form& f) {
            long n = strtol(toUtf8(f.f[0].value).c_str(), nullptr, 10);
            Editor& e = E();
            e.ensureLayout();
            if (n < 1 || n > e.lay.pages()) { error("Page number is out of range"); return; }
            e.endSel();
            e.moveTo(e.lay.posAt(*e.doc, e.lay.firstLineOfPage((int)n), 0), false);
        }, "Enter page number");
    }

    void libBookmark() {
        openForm("LIBRARY BOOKMARK", {text("name (0-9)", U(""))}, [this](Form& f) {
            Editor& e = E();
            if (f.f[0].value.empty() || f.f[0].value[0] < U'0' || f.f[0].value[0] > U'9') { error("Bookmarks are 0 to 9"); return; }
            int i = (int)(f.f[0].value[0] - U'0');
            e.marks[i] = e.hasSel() ? std::min(e.anchor, e.cur) : e.cur;
            e.markSet[i] = true;
        });
    }
    void jumpBookmark() {
        openForm("JUMP BOOKMARK", {text("name (0-9)", U(""))}, [this](Form& f) {
            Editor& e = E();
            if (f.f[0].value.empty()) return;
            int i = (int)(f.f[0].value[0] - U'0');
            if (i < 0 || i > 9 || !e.markSet[i]) { error("Bookmark does not exist"); return; }
            e.endSel();
            e.moveTo(e.marks[i], false);
        });
    }

    void libRun() {
        openForm("LIBRARY RUN", {text("command", U(""))}, [this](Form& f) {
            if (!f.f[0].value.empty()) A.runCommand(toW(f.f[0].value));
        }, "Enter a command; it runs in a console window");
    }

    void libAutosort() {
        Editor& e = E();
        if (!e.hasSel()) { error("Select the paragraphs to sort first"); return; }
        openForm("LIBRARY AUTOSORT",
                 {choice("by", {"Alphanumeric", "Numeric"}, 0), choice("sequence", {"Ascending", "Descending"}, 0),
                  choice("case", {"Yes", "No"}, 1)},
                 [this](Form& f) {
                     Editor& e = E();
                     Pos a, b;
                     e.selRange(a, b);
                     int p0 = a.p, p1 = (b.o == 0 && b.p > a.p) ? b.p - 1 : b.p;
                     if (p1 <= p0) return;
                     bool numeric = f.f[0].sel == 1, desc = f.f[1].sel == 1, cs = f.f[2].sel == 0;
                     std::vector<Para> v(e.doc->paras.begin() + p0, e.doc->paras.begin() + p1 + 1);
                     auto key = [&](const Para& P) {
                         std::u32string s;
                         for (const Ch& c : P.t) s += cs ? c.c : ((c.c >= U'A' && c.c <= U'Z') ? c.c + 32 : c.c);
                         return s;
                     };
                     std::stable_sort(v.begin(), v.end(), [&](const Para& x, const Para& y) {
                         bool lt;
                         if (numeric) lt = strtod(toUtf8(key(x)).c_str(), nullptr) < strtod(toUtf8(key(y)).c_str(), nullptr);
                         else lt = key(x) < key(y);
                         if (desc) {
                             bool gt = numeric ? strtod(toUtf8(key(y)).c_str(), nullptr) < strtod(toUtf8(key(x)).c_str(), nullptr)
                                               : key(y) < key(x);
                             return gt;
                         }
                         return lt;
                     });
                     e.beginEdit(0, p0, p1);
                     for (int i = p0; i <= p1; ++i) e.doc->paras[i] = v[i - p0];
                     e.doc->touchParas(p0, p1);
                     e.endSel();
                     e.moveTo(Pos{p0, 0}, false);
                 },
                 "Select sort options");
    }

    // the regex field decides for these searches; the global RetroWrite setting is only its
    // default (each Editor starts with find.regex = the setting)
    bool rxSet = false;  // the user has filled in a regex field
    bool rxDefault() { return rxSet ? E().find.regex : A.set.regexSearch; }
    template <class F>
    int rxFind(F f) { return (int)f(); }
    void findError() {
        const FindOpts& f = E().find;
        if (!f.error.empty()) error(toW(f.error + U(": ") + f.text));
        else error("Search text not found");
    }

    void cmdSearch() {
        Editor& e = E();
        std::u32string def = e.find.text;
        if (e.hasSel()) {
            Pos a, b;
            e.selRange(a, b);
            if (a.p == b.p && b.o - a.o < 60) def = e.doc->text(a, b);
        }
        openForm("SEARCH",
                 {text("text", def), choice("direction", {"Up", "Down"}, 1), choice("case", {"Yes", "No"}, e.find.matchCase ? 0 : 1),
                  choice("whole word", {"Yes", "No"}, e.find.wholeWord ? 0 : 1), choice("regex", {"Yes", "No"}, rxDefault() ? 0 : 1)},
                 [this](Form& f) {
                     Editor& e = E();
                     if (f.f[0].value.empty()) return;
                     e.find.text = f.f[0].value;
                     e.find.backward = f.f[1].sel == 0;
                     e.find.matchCase = f.f[2].sel == 0;
                     e.find.wholeWord = f.f[3].sel == 0;
                     e.find.regex = f.f[4].sel == 0;
                     rxSet = true;
                     searchAgain();
                 },
                 "Enter search text (regex: RetroWrite extra, regular expressions)");
    }

    void searchAgain() {
        Editor& e = E();
        if (e.find.text.empty()) { cmdSearch(); return; }
        if (!rxFind([&e]() { return e.findNext(); })) findError();
    }

    void cmdReplace() {
        Editor& e = E();
        openForm("REPLACE",
                 {text("text", e.find.text), text("with text", e.find.repl), choice("confirm", {"Yes", "No"}, 0),
                  choice("case", {"Yes", "No"}, e.find.matchCase ? 0 : 1), choice("whole word", {"Yes", "No"}, e.find.wholeWord ? 0 : 1),
                  choice("regex", {"Yes", "No"}, rxDefault() ? 0 : 1)},
                 [this](Form& f) {
                     Editor& e = E();
                     if (f.f[0].value.empty()) return;
                     e.find.text = f.f[0].value;
                     e.find.repl = f.f[1].value;
                     replConfirm = f.f[2].sel == 0;
                     e.find.matchCase = f.f[3].sel == 0;
                     e.find.wholeWord = f.f[4].sel == 0;
                     e.find.regex = f.f[5].sel == 0;
                     rxSet = true;
                     e.find.backward = false;
                     replCount = 0;
                     if (!replConfirm) {
                         int n = rxFind([&e]() { return e.replaceAll(); });
                         if (!n && !e.find.error.empty()) findError();
                         else say(itou(n) + U(" replacements"));
                         return;
                     }
                     replaceStep();
                 },
                 "Enter text to replace; the replacing starts at the selection ($1.. in regex replacements)");
    }

    void replaceStep() {
        Editor& e = E();
        if (!rxFind([&e]() { return e.findNext(); })) {
            if (!replCount) findError();
            else say(itou(replCount) + U(" replacements"));
            return;
        }
        askLine(U("Enter Y to replace, N to skip and continue, or press Esc to cancel"), [this](char32_t c) {
            if (c == U'Y') {
                rxFind([this]() { E().replaceCurrent(); return 1; });
                ++replCount;
            }
            if (c == U'Y' || c == U'N') replaceStep();
        }, [this]() { say(itou(replCount) + U(" replacements")); });
    }

    // ---------------------------------------------------------------- transfer
    void saveChangesThen(std::function<void()> then) {
        if (!M().doc->dirty) {
            then();
            return;
        }
        askLine(U("Enter Y to save changes to document, N to lose changes, or Esc to cancel"), [this, then](char32_t c) {
            if (c == U'Y') trSave(then);
            else if (c == U'N') {
                M().doc->dirty = false;
                then();
            }
        });
    }

    void trLoad() {
        openForm("TRANSFER LOAD", {text("filename", U(""), true), choice("read only", {"Yes", "No"}, 1)}, [this](Form& f) {
            if (f.f[0].value.empty()) return;
            std::wstring path = A.fullPath(toW(f.f[0].value));
            if (!fileExists(path) && extOf(path).empty() && fileExists(path + L".docx")) path += L".docx";
            bool exists = fileExists(path);
            auto go = [this, path, exists]() {
                int oldIdx = A.curEd;
                Editor* old = &M();
                bool replace = !old->doc->dirty;
                std::wstring err;
                Editor* ne = A.open(path, 0, err);
                if (!ne) { error(err); return; }
                // Word loads into the same window: drop the old document if it was saved
                if (ne != old && replace && oldIdx < (int)A.eds.size() && A.eds[oldIdx].get() == old) {
                    A.closeDoc(oldIdx);
                    for (int i = 0; i < (int)A.eds.size(); ++i)
                        if (A.eds[i].get() == ne) A.selectDoc(i);
                }
                if (!exists) say(U("New file"));
            };
            if (!exists) {
                askLine(U("File does not exist. Enter Y to create or Esc to cancel"), [go](char32_t c) { if (c == U'Y') go(); });
                return;
            }
            saveChangesThen(go);
        }, "Enter filename or press F1 to select from list (Up/Down: recent files)");
    }

    void trSave(std::function<void()> then) {
        commitNote();
        Editor& e = M();
        std::u32string def = fromW(e.doc->path);
        int fmt = e.doc->fmt == FMT_TXT ? 1 : e.doc->fmt == FMT_RTF ? 2 : 0;
        openForm("TRANSFER SAVE", {text("filename", def, true), choice("format", {"Word", "Text-only", "RTF"}, fmt)},
                 [this, then](Form& f) {
                     if (f.f[0].value.empty()) { error("Enter a filename"); return; }
                     std::wstring path = A.fullPath(toW(f.f[0].value));
                     int fs = f.f[1].sel;
                     if (extOf(path).empty()) path += fs == 0 ? L".docx" : fs == 1 ? L".txt" : L".rtf";
                     FileFmt ff = fs == 0 ? FMT_DOCX : fs == 1 ? FMT_TXT : FMT_RTF;
                     auto go = [this, path, ff, then]() {
                         std::wstring err;
                         if (!A.save(M(), path, err, ff)) { error(err); return; }
                         say(U("Saved ") + fromW(fileNameOf(path)));
                         if (then) then();
                     };
                     if (fileExists(path) && lowerW(path) != lowerW(M().doc->path))
                         askLine(U("File already exists. Enter Y to replace or Esc to cancel"),
                                 [go](char32_t c) { if (c == U'Y') go(); });
                     else go();
                 },
                 "Enter filename or press F1 to select from list; format Word = .DOCX");
        // Ctrl-F10 / Transfer Save on a named document: save straight away like Word did after Enter
    }

    void trDelete() {
        openForm("TRANSFER DELETE", {text("filename", U(""), true)}, [this](Form& f) {
            std::wstring p = A.fullPath(toW(f.f[0].value));
            if (!fileExists(p)) { error("File does not exist"); return; }
            for (auto& e : A.eds)
                if (lowerW(e->doc->path) == lowerW(p)) { error("Cannot delete a file that is loaded"); return; }
            askLine(U("Enter Y to confirm deletion of file"), [this, p](char32_t c) {
                if (c == U'Y' && !deleteFileW(p)) error("Cannot delete file");
            });
        }, "Enter filename or press F1 to select from list");
    }

    void trMerge() {
        openForm("TRANSFER MERGE", {text("filename", U(""), true)}, [this](Form& f) {
            std::wstring err;
            if (f.f[0].value.empty()) return;
            if (!A.insertFile(E(), A.fullPath(toW(f.f[0].value)), err)) error(err);
        }, "Enter filename or press F1 to select from list");
    }

    void trOptions() {
        openForm("TRANSFER OPTIONS", {text("setup", fromW(A.cwd()))}, [this](Form& f) {
            std::wstring d = A.fullPath(toW(f.f[0].value));
            if (!isDir(d)) { error("Directory does not exist"); return; }
            A.setCwd(d);
        }, "Enter the drive and directory for documents");
    }

    void trRename() {
        Editor& e = M();
        openForm("TRANSFER RENAME", {text("filename", fromW(e.doc->path))}, [this](Form& f) {
            Editor& e = M();
            std::wstring to = A.fullPath(toW(f.f[0].value));
            if (to.empty()) return;
            if (!e.doc->path.empty() && fileExists(e.doc->path)) {
                if (fileExists(to)) { error("File already exists"); return; }
                if (!renameFileW(e.doc->path, to)) { error("Cannot rename file"); return; }
            }
            e.doc->path = to;
            e.doc->fmt = fmtFromExt(extOf(to));
        }, "Enter the new filename for this document");
    }

    void trAllsave() {
        commitNote();
        std::wstring err;
        int n = 0;
        for (auto& ed : A.eds)
            if (ed->doc->dirty && !ed->doc->path.empty()) {
                if (!A.save(*ed, ed->doc->path, err)) { error(err); return; }
                ++n;
            }
        say(itou(n) + U(" document(s) saved"));
    }

    void clearWindow() {
        saveChangesThen([this]() {
            int i = A.curEd;
            A.newDoc();
            Editor* ne = &M();
            A.closeDoc(i);
            for (int j = 0; j < (int)A.eds.size(); ++j)
                if (A.eds[j].get() == ne) A.selectDoc(j);
        });
    }

    void clearAll() {
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i]->doc->dirty) {
                A.selectDoc(i);
                saveChangesThen([this]() { clearAll(); });
                return;
            }
        while (A.eds.size() > 1) A.closeDoc(0);
        A.closeDoc(0);
    }

    void windowClose() {
        if (noteEd) {  // closes the footnote window first (the text window stays)
            closeNote();
            return;
        }
        saveChangesThen([this]() { A.closeDoc(A.curEd); });
    }

    // ---------------------------------------------------------------- print
    void printPrinter() {
        commitNote();
        std::wstring err;
        if (!A.print(M(), 0, 0, true, err) && !err.empty()) error(err);
    }
    void printFile() {
        commitNote();
        Editor& e = M();
        std::wstring base = e.doc->path.empty() ? L"" : e.doc->path.substr(0, e.doc->path.size() - extOf(e.doc->path).size()) + L".pdf";
        openForm("PRINT FILE", {text("name", fromW(base))}, [this](Form& f) {
            std::wstring p = A.fullPath(toW(f.f[0].value));
            if (p.empty()) return;
            if (extOf(p).empty()) p += L".pdf";
            std::wstring err;
            if (!A.pdf(M(), p, err)) error(err);
            else say(U("Wrote ") + fromW(fileNameOf(p)));
        }, "Enter the name of the PDF file");
    }
    void printPreview() {
        commitNote();
        wchar_t* t = _wgetenv(L"TEMP");
        std::wstring path = std::wstring(t ? t : L".") + L"\\RetroWrite-preview.pdf";
        std::wstring err;
        if (!A.pdf(M(), path, err)) error(err);
        else A.openWithShell(path);
    }

    // ============================================================ 1.7: glossary and macros
    // F1 in Insert from / Copy to: the glossary names (and the macros, name^)
    void listGlossary(bool withMacros) {
        std::vector<std::u32string> v = A.glossaryNames();
        if (withMacros)
            for (const std::u32string& m : A.macroNames()) v.push_back(m + U("^"));
        if (v.empty()) { error("The glossary is empty: Copy to: a name stores the selection"); return; }
        openList(U("Glossary (name^ = macro)"), v, v);
    }
    void openList(const std::u32string& title, const std::vector<std::u32string>& shown, const std::vector<std::u32string>& values) {
        files.clear();
        for (const std::u32string& x : shown) files.push_back(toW(x));
        listValues = values;
        listTitle = title;
        listMode = 1;
        fileSel = fileTop = 0;
        ui = UI_FILES;
    }
    bool isMacro(const std::u32string& name) {
        std::u32string l = lowerU(name);
        for (const std::u32string& m : A.macroNames())
            if (lowerU(m) == l) return true;
        return false;
    }
    static std::u32string lowerU(std::u32string s) {
        for (auto& c : s)
            if (c >= U'A' && c <= U'Z') c += 32;
        return s;
    }
    void insertGlossary(std::u32string n) {
        Editor& e = E();
        bool macro = !n.empty() && n.back() == U'^';
        if (macro) n.pop_back();
        if (macro || (!A.glossaryNames().empty() && isMacro(n) && !hasGlossary(n))) {
            if (!A.macroPlay(n)) errorU(U("No macro named ") + n);
            return;
        }
        if (e.hasSel()) e.deleteSel();
        if (!A.glossaryInsert(e, n) && !builtinGlossary(e, n)) {
            if (isMacro(n)) A.macroPlay(n);
            else errorU(U("Not a valid glossary name: ") + n);
        }
    }
    bool hasGlossary(const std::u32string& n) {
        for (const std::u32string& g : A.glossaryNames())
            if (lowerU(g) == lowerU(n)) return true;
        return false;
    }
    // Word's own glossary entries: page (in a running head), date, time
    bool builtinGlossary(Editor& e, const std::u32string& n0) {
        std::u32string n = lowerU(n0);
        if (n == U"page" || n == U"nextpage") {
            Frag f(1);
            f[0].t.push_back(Ch(FIELD_PAGE, 0));
            e.insertFrag(f, false);
            if (!(inPane && (paneKind == PK_HEAD || paneKind == PK_FOOT))) say(U("(page) prints the page number in a running head"));
            return true;
        }
        if (n == U"date" || n == U"time" || n == U"dateprint") {
            e.insertText(fromW(A.dateTime(n != U"time", n == U"time")));
            return true;
        }
        return false;
    }
    // F3: the glossary name before the cursor becomes its text (name^ or a macro name runs it)
    void glossaryKey() {
        Editor& e = E();
        if (e.hasSel()) e.endSel();
        const auto& t = e.doc->paras[e.cur.p].t;
        int o = std::min(e.cur.o, (int)t.size()), s0 = o;
        bool caret = s0 > 0 && t[s0 - 1].c == U'^';
        if (caret) --s0;
        while (s0 > 0 && (Editor::isWordChar(t[s0 - 1].c) || t[s0 - 1].c == U'-' || t[s0 - 1].c == U'_')) --s0;
        std::u32string name;
        for (int i = s0; i < o; ++i) name += t[i].c;
        if (caret) name.pop_back();
        if (name.empty()) { error("Type a glossary name, then press F3"); return; }
        auto removeName = [&]() {
            e.anchor = Pos{e.cur.p, s0};
            e.cur = Pos{e.cur.p, o};
            e.selOn = true;
            e.deleteSel();
        };
        if (caret || (isMacro(name) && !hasGlossary(name))) {
            if (!isMacro(name)) { errorU(U("No macro named ") + name); return; }
            removeName();
            A.macroPlay(name);
            return;
        }
        if (hasGlossary(name)) {
            removeName();
            A.glossaryInsert(e, name);
            return;
        }
        std::u32string l = lowerU(name);
        if (l == U"page" || l == U"nextpage" || l == U"date" || l == U"time" || l == U"dateprint") {
            removeName();
            builtinGlossary(e, name);
            return;
        }
        errorU(U("Not a valid glossary name: ") + name);
    }
    // Ctrl-F3: record a macro (Word 5 keeps macros as glossary entries ending in ^)
    void macroRecordKey() {
        if (A.macroRecording()) {
            A.macroStop();
            say(U("Macro recorded; type its name^ and press F3 (or Insert from: name^) to run it"));
            return;
        }
        openForm("RECORD MACRO", {text("name", U(""))}, [this](Form& f) {
            std::u32string n = glossName(f.f[0].value);
            if (!n.empty() && n.back() == U'^') n.pop_back();
            if (n.empty()) { error("Enter a macro name"); return; }
            A.macroRecord(n);
            say(U("Recording macro ") + n + U("^ (RM); Ctrl-F3 stops"));
        }, "Enter macro name; the keys you press are recorded until Ctrl-F3");
    }
    void printGlossary() {
        std::vector<std::u32string> names = A.glossaryNames();
        if (names.empty()) { error("The glossary is empty"); return; }
        auto d = std::make_shared<Document>();
        d->set = M().doc->set;
        d->set.header.clear();
        d->set.footer.clear();
        Editor tmp(d);
        for (const std::u32string& n : names) {
            Frag f(1);
            for (char32_t c : n + U(":")) f[0].t.push_back(Ch(c, A_BOLD));
            f.resize(2);
            tmp.insertFrag(f, false);
            A.glossaryInsert(tmp, n);
            tmp.newline();
            tmp.newline();
        }
        std::wstring err;
        if (!A.print(tmp, 0, 0, true, err) && !err.empty()) error(err);
    }
    void glossClear() {
        askLine(U("Enter Y to delete all glossary entries or Esc to cancel"), [this](char32_t c) {
            if (c != U'Y') return;
            int n = 0;
            for (const std::u32string& g : A.glossaryNames()) n += A.glossaryDelete(g);
            say(itou(n) + U(" glossary entries deleted"));
        });
    }
    // Transfer Glossary Save / Load / Merge: a text file, one entry per line: name<tab>text
    void glossSave() {
        openForm("TRANSFER GLOSSARY SAVE", {text("filename", U("glossary.txt"), true)}, [this](Form& f) {
            if (f.f[0].value.empty()) return;
            std::wstring path = A.fullPath(toW(f.f[0].value));
            Document d;
            d.paras.clear();
            for (const std::u32string& n : A.glossaryNames()) {
                Editor tmp(std::make_shared<Document>());
                A.glossaryInsert(tmp, n);
                Para P;
                for (char32_t c : n) P.t.push_back(Ch(c, 0));
                P.t.push_back(Ch(U'\t', 0));
                std::u32string body = Document::fragText(tmp.doc->paras, U"¶");
                for (char32_t c : body) P.t.push_back(Ch(c, 0));
                d.paras.push_back(P);
            }
            if (d.paras.empty()) d.paras.resize(1);
            std::wstring err;
            if (!saveDocument(path, FMT_TXT, d, err)) error(err);
            else say(itou((long long)A.glossaryNames().size()) + U(" glossary entries saved to ") + fromW(fileNameOf(path)));
        }, "Glossary entries are also kept by RetroWrite itself; this writes them to a text file");
    }
    void glossLoad(bool replace) {
        openForm(replace ? "TRANSFER GLOSSARY LOAD" : "TRANSFER GLOSSARY MERGE", {text("filename", U("glossary.txt"), true)},
                 [this, replace](Form& f) {
                     if (f.f[0].value.empty()) return;
                     Document d;
                     std::wstring err;
                     if (!loadDocument(A.fullPath(toW(f.f[0].value)), d, err)) { error(err); return; }
                     if (replace)
                         for (const std::u32string& g : A.glossaryNames()) A.glossaryDelete(g);
                     int n = 0;
                     for (const Para& P : d.paras) {
                         std::u32string t;
                         for (const Ch& c : P.t) t += c.c;
                         size_t tab = t.find(U'\t');
                         if (tab == std::u32string::npos || tab == 0) continue;
                         std::u32string body = t.substr(tab + 1);
                         for (auto& c : body)
                             if (c == 0xB6) c = U'\n';
                         A.glossaryDefine(t.substr(0, tab), Document::fragFromText(body));
                         ++n;
                     }
                     say(itou(n) + U(" glossary entries loaded"));
                 },
                 "A text file with one entry per line: name, a tab, the text (Transfer Glossary Save writes one)");
    }

    // ============================================================ 1.7: running heads, page numbers
    void fmtRunningHead() {
        Editor& m = M();
        if (inPane && paneKind == PK_NOTE) { error("Select the paragraphs in the document window"); return; }
        int pos = (inPane && paneKind == PK_FOOT) ? 1 : 0;
        openForm("FORMAT RUNNING-HEAD",
                 {choice("position", {"Top", "Bottom", "None"}, pos), choice("odd pages", {"Yes", "No"}, 0),
                  choice("even pages", {"Yes", "No"}, 0), choice("first page", {"Yes", "No"}, m.doc->set.hfSkipFirst ? 1 : 0),
                  choice("alignment", {"Left-margin", "Edge-of-paper"}, 0)},
                 [this](Form& f) { runningHead(f.f[0].sel, f.f[3].sel == 0, f.f[1].sel == 0 && f.f[2].sel == 0); },
                 "Selected paragraphs become the running head; no selection: edit it in the window below");
    }
    void runningHead(int pos, bool firstPage, bool allPages) {
        if (inPane && (paneKind == PK_HEAD || paneKind == PK_FOOT)) {
            commitNote();
            inPane = false;
        }
        Editor& m = M();
        if (firstPage == m.doc->set.hfSkipFirst) m.setSkipFirstPage(!firstPage);
        if (pos == 2) {  // None: the running heads go back into the text, as Word turned them into paragraphs
            Frag back;
            for (const Para& P : m.doc->set.header) back.push_back(P);
            for (const Para& P : m.doc->set.footer) back.push_back(P);
            if (back.empty()) { error("There is no running head"); return; }
            for (Para& P : back) {  // (page) becomes the text "(page)"
                std::vector<Ch> t;
                for (const Ch& c : P.t) {
                    if (isField(c.c)) {
                        for (char32_t x : std::u32string(U"(page)")) t.push_back(Ch(x, (uint8_t)c.a));
                    } else t.push_back(c);
                }
                P.t = t;
            }
            if (noteEd && (paneKind == PK_HEAD || paneKind == PK_FOOT)) {
                noteEd.reset();
                hostEd = nullptr;
                inPane = false;
            }
            m.endSel();
            Pos at{m.cur.p, 0};
            back.push_back(Para{});
            m.beginEdit(0, at.p, at.p);
            m.doc->insert(at, back, false);
            m.setHeader(false, Frag{});
            m.setHeader(true, Frag{});
            say(U("The running heads are ordinary paragraphs again"));
            return;
        }
        bool foot = pos == 1;
        int kind = foot ? PK_FOOT : PK_HEAD;
        if (m.hasSel() && !m.colSel) {
            Pos a, b;
            m.selRange(a, b);
            int n = (int)m.doc->paras.size();
            int p0 = a.p, p1 = (b.o == 0 && b.p > a.p) ? b.p - 1 : b.p;
            Frag f = m.doc->extract(Pos{p0, 0}, Pos{p1, (int)m.doc->paras[p1].t.size()});
            for (Para& P : f) P.pageBefore = false;
            m.endSel();
            m.setHeader(foot, f);
            // take the paragraphs out of the text
            Pos x, y;
            if (p1 + 1 < n) { x = Pos{p0, 0}; y = Pos{p1 + 1, 0}; }
            else if (p0 > 0) { x = Pos{p0 - 1, (int)m.doc->paras[p0 - 1].t.size()}; y = Pos{p1, (int)m.doc->paras[p1].t.size()}; }
            else { x = Pos{p0, 0}; y = Pos{p1, (int)m.doc->paras[p1].t.size()}; }
            m.moveTo(x, false);
            m.anchor = x;
            m.selOn = true;
            m.moveTo(y, true);
            m.deleteSel();
            m.endSel();
            openPane(kind, 0, false);
            say(U("Running head made (") + U(foot ? "bottom" : "top") + U("): it is shown in the window below; F1 goes there"));
        } else {
            openPane(kind, 0, true);
            say(U("Type the running head (page F3 = page number); F1 returns to the text"));
        }
        if (!allPages) say(U("RetroWrite prints running heads on odd and even pages alike"));
    }
    void fmtPageNumbers() {
        Editor& m = M();
        const DocSettings& st = m.doc->set;
        int pos = st.pageNumPos;
        bool on = pos != 0;
        int where = (pos >= 1 && pos <= 4) ? 0 : 1;
        int al = (pos == 1 || pos == 5) ? 0 : (pos == 3 || pos == 7) ? 2 : (pos == 4 || pos == 8) ? 3 : 1;
        openForm("FORMAT DIVISION PAGE-NUMBERS",
                 {choice("page numbers", {"Yes", "No"}, on ? 0 : 1), choice("from", {"Top", "Bottom"}, where),
                  choice("alignment", {"Left", "Centered", "Right", "Alternate"}, al),
                  choice("numbering", {"Arabic", "Lower-roman", "Upper-roman"}, std::clamp((int)st.pageNumFmt, 0, 2)),
                  [] { Field f = text("start at", U("")); f.width = 4; return f; }()},
                 [this](Form& f) {
                     Editor& m = M();
                     int pos = 0;
                     if (f.f[0].sel == 0) {
                         int base = f.f[1].sel == 0 ? 0 : 4;
                         static const int al[] = {1, 2, 3, 4};
                         pos = base + al[f.f[2].sel];
                     }
                     long st = strtol(toUtf8(f.f[4].value).c_str(), nullptr, 10);
                     int start = st >= 1 ? (int)st : m.doc->set.pageNumStart;
                     m.setPageNumbers(pos, start, f.f[3].sel);
                 },
                 "Start at: the first page's number (blank: continue)");
        if (st.pageNumStart != 1) form.f[4].value = itou(st.pageNumStart);
    }

    // ============================================================ 1.7: annotations, revision marks, compare
    void fmtAnnotation() {
        Editor& m = M();
        if (inPane) { error("Annotations are inserted in the document window"); return; }
        int id = m.commentAt();
        if (id && m.doc->comments.count(id)) {  // on a mark: open its text
            openPane(PK_COMMENT, id, true);
            return;
        }
        std::u32string who = fromW(A.set.userName);
        openForm("FORMAT ANNOTATION",
                 {[&] { Field f = text("mark", initialsOf(who)); f.width = 6; return f; }(), choice("insert date", {"Yes", "No"}, 1),
                  choice("insert time", {"Yes", "No"}, 1)},
                 [this](Form& f) {
                     Editor& m = M();
                     m.endSel();
                     std::u32string who = fromW(A.set.userName);
                     std::u32string head;
                     if (f.f[1].sel == 0) head += fromW(A.dateTime(true, false));
                     if (f.f[2].sel == 0) head += (head.empty() ? U("") : U(" ")) + fromW(A.dateTime(false, true));
                     Frag t(1);
                     for (char32_t c : head) t[0].t.push_back(Ch(c, 0));
                     if (!head.empty()) t[0].t.push_back(Ch(U' ', 0));
                     int id = m.insertComment(t, who);
                     auto it = m.doc->comments.find(id);
                     std::u32string mark = glossName(f.f[0].value);
                     if (it != m.doc->comments.end() && !mark.empty()) it->second.initials = mark;
                     openPane(PK_COMMENT, id, true);
                     if (noteEd) noteEd->docEnd(false);
                 },
                 "Mark: your initials (Options user name sets them); type the annotation in the window below");
    }
    // the next annotation mark from the cursor (wrapping round)
    int nextCommentRef(Editor& m, Pos& at) {
        int n = (int)m.doc->paras.size();
        for (int k = 0; k <= n; ++k) {
            int p = (m.cur.p + k) % n;
            const auto& t = m.doc->paras[p].t;
            int from = k == 0 ? m.cur.o : 0, to = (k == n) ? std::min((int)t.size(), m.cur.o) : (int)t.size();
            if (k == n) from = 0;
            for (int i = from; i < to; ++i)
                if (isCommentRef(t[i].c)) { at = Pos{p, i}; return (int)(t[i].c - COMMENT_BASE); }
        }
        return 0;
    }
    void jumpAnnotation() {
        Editor& m = M();
        if (inPane && noteEd && paneKind == PK_COMMENT) {  // from the text back to its mark
            commitNote();
            for (int p = 0; p < (int)m.doc->paras.size(); ++p)
                for (int i = 0; i < (int)m.doc->paras[p].t.size(); ++i)
                    if (m.doc->paras[p].t[i].c == COMMENT_BASE + (char32_t)noteId) {
                        m.endSel();
                        m.moveTo(Pos{p, i + 1}, false);
                    }
            inPane = false;
            return;
        }
        Pos at;
        int id = nextCommentRef(m, at);
        if (!id) { error("No annotations in document"); return; }
        m.endSel();
        m.moveTo(Pos{at.p, at.o + 1}, false);
        openPane(PK_COMMENT, id, true);
    }
    void revOptions() {
        Editor& m = M();
        openForm("FORMAT REVISION-MARKS OPTIONS",
                 {choice("add revision marks", {"Yes", "No"}, m.tracking() ? 0 : 1),
                  choice("inserted text", {"Normal", "Bold", "Underlined", "Uppercase", "Double-underlined"},
                         std::clamp(A.opt("wdRevIns", 2), 0, 4)),
                  choice("revision bar position", {"None", "Left", "Right", "Alternate"}, std::clamp(A.opt("wdRevBar", 1), 0, 3))},
                 [this](Form& f) {
                     Editor& m = M();
                     bool on = f.f[0].sel == 0;
                     if (on != m.tracking()) m.setTracking(on);
                     A.setOpt("wdRevIns", f.f[1].sel);
                     A.setOpt("wdRevBar", f.f[2].sel);
                     A.saveSettings();
                     say(on ? U("Revision marking is on (MR): inserted text is marked, deleted text struck through")
                            : U("Revision marking is off"));
                 },
                 "Deleted text is shown struck through; Remove-marks accepts, Undo-revisions rejects");
    }
    void revResolve(bool accept) {
        Editor& m = M();
        if (!m.revisionCount()) { error("No revision marks in document"); return; }
        if (m.hasSel()) {
            int n = accept ? m.acceptRevisions(false) : m.rejectRevisions(false);
            say(itou(n) + U(accept ? " revision(s) accepted" : " revision(s) undone"));
            return;
        }
        askLine(U(accept ? "Enter Y to remove all revision marks (accept the revisions) or Esc to cancel"
                         : "Enter Y to undo all revisions in the document or Esc to cancel"),
                [this, accept](char32_t c) {
                    if (c != U'Y') return;
                    Editor& m = M();
                    int n = accept ? m.acceptRevisions(true) : m.rejectRevisions(true);
                    say(itou(n) + U(accept ? " revision(s) accepted" : " revision(s) undone"));
                });
    }
    void revSearch() {
        Editor& m = M();
        if (!m.nextRevision(1)) error("No more revision marks");
    }
    void libCompare() {
        commitNote();
        openForm("LIBRARY COMPARE", {text("original", U(""), true)}, [this](Form& f) {
            if (f.f[0].value.empty()) return;
            std::wstring path = A.fullPath(toW(f.f[0].value));
            Document older;
            std::wstring err;
            if (!loadDocument(path, older, err)) { error(err.empty() ? std::wstring(L"File does not exist") : err); return; }
            Document out;
            if (!compareDocuments(older, *M().doc, out)) { say(U("The documents are the same")); return; }
            std::u32string name = fromW(fileNameOf(path));
            Editor* ne = A.newDoc();
            ne->doc->takeContent(std::move(out));
            ne->doc->path.clear();
            ne->doc->fmt = FMT_NONE;
            ne->doc->dirty = true;
            ne->cur = ne->anchor = Pos{0, 0};
            ne->top = 0;
            say(U("Compared with ") + name + U(": ") + itou(ne->revisionCount()) +
                U(" revisions (Format revision-Marks)"));
        }, "RetroWrite extra: the older version of this document (F1 lists files); the result opens in a new window");
    }

    // ============================================================ 1.7: library number, word count, merge
    void libNumber() {
        openForm("LIBRARY NUMBER", {choice("", {"Update", "Remove"}, 0)}, [this](Form& f) {
            int n = M().renumberHeadings(f.f[0].sel == 0);
            if (!n && f.f[0].sel == 0) { error("No headings: give paragraphs a heading style first (Alt-X H1)"); return; }
            say(itou(n) + U(f.f[0].sel == 0 ? " headings numbered" : " heading numbers removed"));
        }, "Numbers the headings 1. 1.1 1.1.1 ... in outline order");
    }
    void libWordCount() {
        Editor& m = M();
        App::WordStats w = A.wordStats(m);
        std::string help = std::to_string(w.words) + " words, " + std::to_string(w.chars) + " characters, " +
                           std::to_string(w.paras) + " paragraphs, " + std::to_string(w.lines) + " lines, " +
                           std::to_string(w.pages) + " pages" + (m.hasSel() ? " (selection)" : "") + "; goal 0 = none";
        openForm("LIBRARY WORD-COUNT", {text("word goal", m.doc->wordGoal ? itou(m.doc->wordGoal) : U("0"))}, [this](Form& f) {
            long g = strtol(toUtf8(f.f[0].value).c_str(), nullptr, 10);
            M().doc->wordGoal = g > 0 ? (int)g : 0;
            if (g > 0) say(U("Word goal ") + itou(g) + U(": the status line shows words/goal"));
        }, help);
    }
    void mergeOptions() {
        Editor& m = M();
        std::u32string def = mergeData.empty() ? fromW(mergeDataFileOf(*m.doc)) : mergeData;
        openForm("PRINT MERGE OPTIONS",
                 {text("data file", def, true), choice("range", {"All", "Records"}, mergeAll ? 0 : 1), text("record numbers", mergeRecords)},
                 [this](Form& f) {
                     mergeData = f.f[0].value;
                     if (mergeData == fromW(mergeDataFileOf(*M().doc))) mergeData.clear();
                     mergeAll = f.f[1].sel == 0;
                     mergeRecords = f.f[2].value;
                 },
                 "Data file: blank uses the document's DATA statement; record numbers like 2-5");
    }
    // dest 0 printer, 1 a new document window, 2 a PDF file
    void printMerge(int dest) {
        commitNote();
        Editor& m = M();
        std::wstring df = mergeData.empty() ? mergeDataFileOf(*m.doc) : A.fullPath(toW(mergeData));
        if (df.empty()) {
            errorU(std::u32string(U"No \u00ABDATA file\u00BB statement: put one at the top or use Print Merge Options"));
            return;
        }
        MergeData md;
        std::wstring err;
        if (!loadMergeDataFor(*m.doc, df, md, err)) { error(err); return; }
        MergeOpts o;
        if (!mergeAll && !mergeRecords.empty()) {
            std::string r = toUtf8(mergeRecords);
            long a = strtol(r.c_str(), nullptr, 10), b = a;
            size_t dash = r.find('-');
            if (dash != std::string::npos) b = strtol(r.c_str() + dash + 1, nullptr, 10);
            if (a >= 1) o.first = (int)a - 1;
            if (b >= a && b >= 1) o.last = (int)b - 1;
        }
        auto out = std::make_shared<Document>();
        MergeResult res;
        if (!mergeDocuments(*m.doc, md, *out, err, o, &res)) { error(err); return; }
        std::u32string done = itou(res.copies) + U(" copies from ") + itou(res.records) + U(" records");
        if (!res.unknown.empty()) done += U("; unknown field ") + res.unknown[0];
        if (dest == 1) {
            Editor* ne = A.newDoc();
            ne->doc->takeContent(std::move(*out));
            ne->doc->path.clear();
            ne->doc->fmt = FMT_NONE;
            ne->doc->dirty = true;
            ne->cur = ne->anchor = Pos{0, 0};
            ne->top = 0;
            say(U("Merged into a new window: ") + done);
            return;
        }
        auto tmp = std::make_shared<Editor>(out);
        if (dest == 0) {
            if (!A.print(*tmp, 0, 0, true, err)) {
                if (!err.empty()) error(err);
            } else say(U("Printed: ") + done);
            return;
        }
        std::wstring base = m.doc->path.empty() ? L"merge" : m.doc->path.substr(0, m.doc->path.size() - extOf(m.doc->path).size()) + L"-merge";
        openForm("PRINT MERGE FILE", {text("name", fromW(base + L".pdf"))}, [this, tmp, done](Form& f) {
            std::wstring p = A.fullPath(toW(f.f[0].value)), err;
            if (p.empty()) return;
            if (extOf(p).empty()) p += L".pdf";
            if (!A.pdf(*tmp, p, err)) error(err);
            else say(U("Wrote ") + fromW(fileNameOf(p)) + U(": ") + done);
        }, "Enter the name of the PDF file");
    }

    // ============================================================ 1.7: styles (key codes, Gallery, Format Stylesheet)
    std::u32string codeOf(int i) {
        const auto& st = M().doc->styles;
        if (i < 0 || i >= (int)st.size()) return U"";
        auto it = styleCodes.find(lowerU(st[i].name));
        if (it != styleCodes.end()) return it->second;
        static const char* builtin[] = {"NP", "TI", "H1", "H2", "H3", "H4", "QU"};
        if (i < 7) return U(builtin[i]);
        if (st[i].level >= 1 && st[i].level <= 9) {  // a further heading level
            std::u32string c = U("H") + itou(st[i].level);
            bool used = false;
            for (int j = 0; j < i; ++j) used |= codeOf(j) == c;
            if (!used) return c;
        }
        std::u32string c;
        for (char32_t ch : st[i].name)
            if ((ch >= U'a' && ch <= U'z') || (ch >= U'A' && ch <= U'Z') || (ch >= U'0' && ch <= U'9')) {
                c += (ch >= U'a' && ch <= U'z') ? ch - 32 : ch;
                if (c.size() == 2) break;
            }
        if (c.size() < 2) c = U("S") + itou(i % 10);
        return c;
    }
    // index of a style by key code or name; -1 if none
    int styleBy(const std::u32string& v0) {
        std::u32string v = glossName(v0);
        if (v.empty()) return -1;
        const auto& st = M().doc->styles;
        std::u32string u = v;
        for (auto& c : u)
            if (c >= U'a' && c <= U'z') c -= 32;
        for (int i = 0; i < (int)st.size(); ++i)
            if (!st[i].name.empty() && codeOf(i) == u) return i;
        int i = M().doc->findStyle(v);
        return (i >= 0 && !st[i].name.empty()) ? i : -1;
    }
    std::vector<int> galList() {
        std::vector<int> v;
        const auto& st = M().doc->styles;
        for (int i = 0; i < (int)st.size(); ++i)
            if (!st[i].name.empty()) v.push_back(i);
        return v;
    }
    std::u32string usageOf(int i) {
        const StyleDef& sd = M().doc->styles[i];
        if (sd.level) return U("Paragraph Heading level ") + itou(sd.level);
        if (i == STY_NORMAL) return U("Paragraph Standard");
        return U("Paragraph ") + itou(i);
    }
    std::u32string describe(const StyleDef& sd) {
        std::u32string d;
        if (sd.attr & A_BOLD) d += U("Bold ");
        if (sd.attr & A_ITALIC) d += U("Italic ");
        if (sd.attr & A_UNDER) d += U("Underlined ");
        if (!d.empty()) d.pop_back();
        d += d.empty() ? U("Plain. ") : U(". ");
        static const char* al[] = {"Flush left", "Centered", "Flush right", "Justified"};
        d += U(al[std::min((int)sd.align, 3)]);
        if (sd.indL) d += U(", Left indent ") + inches(sd.indL);
        if (sd.indR) d += U(", Right indent ") + inches(sd.indR);
        if (sd.spaceBefore) d += U(", space before ") + itou(sd.spaceBefore) + U(" li");
        return d + U(".");
    }
    void openGallery() {
        commitNote();
        galleryOn = true;
        int cur = M().styleAt();
        std::vector<int> v = galList();
        galSel = 0;
        for (int i = 0; i < (int)v.size(); ++i)
            if (v[i] == cur) galSel = i;
        ui = UI_GALLERY;
        msg.clear();
    }
    void drawGallery(Screen& s, int rows) {
        const WDScheme& C = sch();
        std::vector<int> v = galList();
        int per = std::max(1, (rows - 1) / 2);
        galSel = std::clamp(galSel, 0, std::max(0, (int)v.size() - 1));
        if (galSel < galTop) galTop = galSel;
        if (galSel >= galTop + per) galTop = galSel - per + 1;
        s.text(2, 1, U("Style sheet of ") + (M().doc->path.empty() ? U("(untitled)") : fromW(fileNameOf(M().doc->path))) +
                         U("      key code / usage / remark"), C.border, W - 4);
        for (int k = 0; k + galTop < (int)v.size() && 2 + k * 2 < 1 + rows; ++k) {
            int i = v[k + galTop];
            const StyleDef& sd = M().doc->styles[i];
            int y = 2 + k * 2;
            bool hl = k + galTop == galSel;
            std::u32string l = itou(k + galTop + 1);
            while (l.size() < 3) l = U(" ") + l;
            l += U("  ") + codeOf(i) + U("  ") + usageOf(i);
            while (l.size() < 44) l += U' ';
            l += sd.name;
            if (hl) s.fill(2, y, W - 4, 1, U' ', C.sel);
            s.text(2, y, l, hl ? C.sel : attrFor(sd.attr), W - 4);
            if (y + 1 < 1 + rows) s.text(9, y + 1, describe(sd), C.text, W - 11);
        }
    }
    void galleryKey(const Key& k) {
        int n = (int)galList().size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; galleryCmd("Exit"); return;
            case VK_UP: galSel = std::max(0, galSel - 1); return;
            case VK_DOWN: galSel = std::min(n - 1, galSel + 1); return;
            case VK_HOME: galSel = 0; return;
            case VK_END: galSel = n - 1; return;
            case VK_PRIOR: galSel = std::max(0, galSel - 5); return;
            case VK_NEXT: galSel = std::min(n - 1, galSel + 5); return;
            case VK_RETURN: eatChar = true; galleryCmd("Apply"); return;
            case VK_DELETE: galleryCmd("Delete"); return;
            case VK_INSERT: galleryCmd("Insert"); return;
            default: break;
        }
        if (k.alt && k.vk == 'H') { helpPage = 1; ui = UI_HELP; eatChar = true; }
    }
    void galleryChar(char32_t u) {
        const WMenu& mm = menuDef(MN_GALLERY);
        for (const char* it : mm.items)
            if (hotOf(it) == u) {
                galleryCmd(it);
                return;
            }
        A.beep();
    }
    int galStyle() {
        std::vector<int> v = galList();
        return v.empty() ? 0 : v[std::clamp(galSel, 0, (int)v.size() - 1)];
    }
    void styleChanged() {
        Editor& m = M();
        m.doc->touch();
        m.doc->dirty = true;
    }
    void galleryCmd(const std::string& it) {
        ui = UI_GALLERY;
        int i = galStyle();
        Editor& m = M();
        if (it == "Exit") {
            galleryOn = false;
            ui = UI_EDIT;
        } else if (it == "Help") {
            helpPage = 1;
            ui = UI_HELP;
        } else if (it == "Apply") {
            m.setStyle(i);
            galleryOn = false;
            ui = UI_EDIT;
            say(U("Style ") + codeOf(i) + U(" ") + m.doc->styles[i].name + U(" applied"));
        } else if (it == "Format") {
            openMenu(MN_GFORMAT);
        } else if (it == "Insert" || it == "Copy") {
            bool copy = it == "Copy";
            openForm(copy ? "GALLERY COPY" : "GALLERY INSERT",
                     {[] { Field f = text("key code", U("")); f.width = 3; return f; }(),
                      choice("usage", {"Paragraph"}, 0), [] { Field f = text("heading level", U("0")); f.width = 2; return f; }(),
                      text("remark", U(""))},
                     [this, copy, i](Form& f) {
                         Editor& m = M();
                         std::u32string code = glossName(f.f[0].value), name = glossName(f.f[3].value);
                         for (auto& c : code)
                             if (c >= U'a' && c <= U'z') c -= 32;
                         if (code.size() > 2) code.resize(2);
                         if (name.empty()) name = code.empty() ? U("Style") : code;
                         if (m.doc->findStyle(name) >= 0) { errorU(U("A style named ") + name + U(" already exists")); return; }
                         if (!code.empty() && styleBy(code) >= 0) { errorU(U("Key code ") + code + U(" is in use")); return; }
                         StyleDef sd = copy ? m.doc->styles[i] : StyleDef{};
                         sd.name = name;
                         long lv = strtol(toUtf8(f.f[2].value).c_str(), nullptr, 10);
                         if (!copy || lv) sd.level = (uint8_t)std::clamp((int)lv, 0, 9);
                         if (!copy && sd.level) sd.attr = A_BOLD;
                         int idx = m.doc->addStyle(sd);
                         if (!code.empty()) styleCodes[lowerU(name)] = code;
                         styleChanged();
                         std::vector<int> v = galList();
                         for (int k = 0; k < (int)v.size(); ++k)
                             if (v[k] == idx) galSel = k;
                     },
                     copy ? "Enter key code and remark (name) for the copy" : "Enter key code (2 letters), heading level (0 = body text) and remark (name)");
            if (copy) form.f[2].value = itou(m.doc->styles[i].level);
        } else if (it == "Name") {
            openForm("GALLERY NAME",
                     {[&] { Field f = text("key code", codeOf(i)); f.width = 3; return f; }(), text("remark", m.doc->styles[i].name)},
                     [this, i](Form& f) {
                         Editor& m = M();
                         std::u32string code = glossName(f.f[0].value), name = glossName(f.f[1].value);
                         for (auto& c : code)
                             if (c >= U'a' && c <= U'z') c -= 32;
                         if (code.size() > 2) code.resize(2);
                         StyleDef& sd = m.doc->styles[i];
                         if (!name.empty() && lowerU(name) != lowerU(sd.name)) {
                             if (i < STY_BUILTIN) { error("Built-in styles keep their names (change the key code)"); return; }
                             if (m.doc->findStyle(name) >= 0) { error("That name is in use"); return; }
                             styleCodes.erase(lowerU(sd.name));
                             sd.name = name;
                         }
                         int other = code.empty() ? -1 : styleBy(code);
                         if (other >= 0 && other != i) { errorU(U("Key code ") + code + U(" is in use")); return; }
                         if (!code.empty()) styleCodes[lowerU(sd.name)] = code;
                         styleChanged();
                     },
                     "Enter the key code and the remark (name)");
        } else if (it == "Delete") {
            if (i < STY_BUILTIN) { error("Built-in styles cannot be deleted"); return; }
            askLine(U("Enter Y to delete style ") + m.doc->styles[i].name + U(" (its paragraphs become Standard) or Esc"),
                    [this, i](char32_t c) {
                        if (c != U'Y') return;
                        Editor& m = M();
                        m.beginEdit(0);
                        for (Para& P : m.doc->paras)
                            if (P.style == i) P.style = STY_NORMAL;
                        styleCodes.erase(lowerU(m.doc->styles[i].name));
                        m.doc->styles[i].name.clear();  // kept (paragraph styles are indexes) but out of the gallery
                        styleChanged();
                        ui = UI_GALLERY;
                    });
        }
    }
    void galFormatChar() {
        int i = galStyle();
        uint8_t a = M().doc->styles[i].attr;
        openForm("FORMAT CHARACTER",
                 {choice("bold", {"Yes", "No"}, (a & A_BOLD) ? 0 : 1), choice("italic", {"Yes", "No"}, (a & A_ITALIC) ? 0 : 1),
                  choice("underline", {"Yes", "No"}, (a & A_UNDER) ? 0 : 1)},
                 [this, i](Form& f) {
                     uint8_t& a = M().doc->styles[i].attr;
                     a = (uint8_t)((f.f[0].sel == 0 ? A_BOLD : 0) | (f.f[1].sel == 0 ? A_ITALIC : 0) | (f.f[2].sel == 0 ? A_UNDER : 0));
                     styleChanged();
                 },
                 "The style's character formatting");
    }
    void galFormatPara() {
        int i = galStyle();
        const StyleDef& sd = M().doc->styles[i];
        openForm("FORMAT PARAGRAPH",
                 {choice("alignment", {"Left", "Centered", "Right", "Justified"}, std::clamp((int)sd.align, 0, 3)),
                  text("left indent", inches(sd.indL)), text("right indent", inches(sd.indR)),
                  [&] { Field f = text("space before", itou(sd.spaceBefore)); f.width = 3; return f; }(),
                  [&] { Field f = text("outline level", itou(sd.level)); f.width = 2; return f; }()},
                 [this, i](Form& f) {
                     Editor& m = M();
                     StyleDef& sd = m.doc->styles[i];
                     int L = parseInches(f.f[1].value), R = parseInches(f.f[2].value);
                     if (L < 0 || R < 0 || L + R > m.doc->set.width() - 10) { error("Indents are too large"); return; }
                     long sb = strtol(toUtf8(f.f[3].value).c_str(), nullptr, 10), lv = strtol(toUtf8(f.f[4].value).c_str(), nullptr, 10);
                     bool paraChange = sd.align != f.f[0].sel || sd.indL != L || sd.indR != R;
                     sd.align = (uint8_t)f.f[0].sel;
                     sd.indL = (int16_t)L;
                     sd.indR = (int16_t)R;
                     sd.spaceBefore = (uint8_t)std::clamp((int)sb, 0, 9);
                     sd.level = (uint8_t)std::clamp((int)lv, 0, 9);
                     if (paraChange) {  // the paragraphs formatted with the style follow it
                         m.beginEdit(0);
                         for (Para& P : m.doc->paras)
                             if (P.style == i) {
                                 P.align = sd.align;
                                 P.indL = sd.indL;
                                 P.indR = sd.indR;
                             }
                     }
                     styleChanged();
                 },
                 "The style's alignment and indents (inches), blank lines before, outline level (0 = body text)");
    }
    // Alt-X then the two-character key code
    void styleCodePrompt() {
        askLine(U("Enter style key code: "), [this](char32_t c1) {
            if (c1 < 32) return;
            askLine(U("Enter style key code: ") + std::u32string(1, c1), [this, c1](char32_t c2) {
                std::u32string code(1, c1);
                if (c2 >= 32) code += c2;
                int i = styleBy(code);
                if (i < 0) { errorU(U("Not a valid key code: ") + code + U(" (Gallery lists them)")); return; }
                M().setStyle(i);
                say(U("Style ") + codeOf(i) + U(" ") + M().doc->styles[i].name);
            });
        });
    }
    void styleApplyForm() {
        Editor& m = M();
        int cur = m.styleAt();
        openForm("FORMAT STYLESHEET PARAGRAPH", {text("key code or name", codeOf(cur))}, [this](Form& f) {
            int i = styleBy(f.f[0].value);
            if (i < 0) { errorU(U("No such style: ") + f.f[0].value); return; }
            M().setStyle(i);
        }, "Enter the style's key code or name, or press F1 to select from list");
        form.onF1 = [this]() {
            std::vector<std::u32string> shown, vals;
            for (int i : galList()) {
                shown.push_back(codeOf(i) + U("  ") + M().doc->styles[i].name);
                vals.push_back(codeOf(i));
            }
            openList(U("Styles"), shown, vals);
        };
    }
    void styleAttach() {
        openForm("FORMAT STYLESHEET ATTACH", {text("filename", U(""), true)}, [this](Form& f) {
            if (f.f[0].value.empty()) return;
            Document other;
            std::wstring err;
            if (!loadDocument(A.fullPath(toW(f.f[0].value)), other, err)) { error(err); return; }
            Editor& m = M();
            int n = 0;
            for (int i = 0; i < (int)other.styles.size(); ++i) {
                if (other.styles[i].name.empty()) continue;
                if (i < STY_BUILTIN && i < (int)m.doc->styles.size()) m.doc->styles[i] = other.styles[i];
                else m.doc->addStyle(other.styles[i]);
                ++n;
            }
            styleChanged();
            say(itou(n) + U(" styles attached from ") + f.f[0].value);
        }, "RetroWrite extra: copies the styles of another document (.DOCX/.RTF) into this one");
    }
    void headingLevel(int d) {
        Editor& m = M();
        if (!m.headingLevelAt()) { error("Not a heading: Alt-X H1 makes the paragraph a heading"); return; }
        m.outlineLevel(d);
    }

    // ============================================================ 1.7: outline view (Shift-F2)
    void toggleOutline() {
        if (inPane) { commitNote(); inPane = false; }
        Editor& m = M();
        if (outlineOn) {
            outlineOn = false;
            return;
        }
        if (m.outline().empty()) { error("No headings: Alt-X H1 (or Gallery) gives a paragraph a heading style"); return; }
        outlineOn = true;
        std::vector<Editor::OutlineItem> items;
        std::vector<int> vis;
        olBuild(m, items, vis);
        olSel = 0;
        for (int i = 0; i < (int)vis.size(); ++i)
            if (items[vis[i]].p <= m.cur.p) olSel = i;
        m.endSel();
    }
    void olBuild(Editor& m, std::vector<Editor::OutlineItem>& items, std::vector<int>& vis) {
        items = m.outline();
        vis.clear();
        int hide = 0;
        for (int i = 0; i < (int)items.size(); ++i) {
            if (hide && items[i].level > hide) continue;
            hide = 0;
            vis.push_back(i);
            if (olCollapsed.count(items[i].p)) hide = items[i].level;
        }
    }
    void drawOutline(Screen& s, Editor& m, int rows) {
        const WDScheme& C = sch();
        std::vector<Editor::OutlineItem> items;
        std::vector<int> vis;
        olBuild(m, items, vis);
        if (vis.empty()) {
            s.text(2, 1, "(no headings)", C.text);
            return;
        }
        olSel = std::clamp(olSel, 0, (int)vis.size() - 1);
        if (olSel < olTop) olTop = olSel;
        if (olSel >= olTop + rows) olTop = olSel - rows + 1;
        int np = (int)m.doc->paras.size();
        for (int r = 0; r < rows && olTop + r < (int)vis.size(); ++r) {
            int i = vis[olTop + r];
            const auto& it = items[i];
            bool kids = i + 1 < (int)items.size() && items[i + 1].level > it.level;
            int nextP = i + 1 < (int)items.size() ? items[i + 1].p : np;
            bool body = it.p + 1 < nextP;
            int y = 1 + r;
            char32_t bar = (olCollapsed.count(it.p) && kids) ? U'+' : body ? U't' : U' ';
            s.put(1, y, bar, C.border);
            bool hl = olTop + r == olSel;
            if (hl) s.fill(2, y, W - 4, 1, U' ', C.sel);
            int x = 2 + 2 * std::max(0, it.level - 1);
            uint8_t at = hl ? C.sel : attrFor(m.doc->styleOf(m.doc->paras[it.p]).attr);
            s.text(x, y, it.text.empty() ? U("(empty heading)") : it.text, at, std::max(1, W - 2 - x));
        }
    }
    // keys in outline view; false = let the normal key handling have it (Esc: the menu)
    bool outlineKey(const Key& k) {
        Editor& m = M();
        std::vector<Editor::OutlineItem> items;
        std::vector<int> vis;
        olBuild(m, items, vis);
        int n = (int)vis.size();
        if (k.vk == VK_ESCAPE || (k.alt && k.vk == 'H') || (k.ctrl && (k.vk == FK(10) || k.vk == FK(3) || k.vk == 'S'))) return false;
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return true;
        eatChar = true;
        if (!n) {
            outlineOn = false;
            return true;
        }
        olSel = std::clamp(olSel, 0, n - 1);
        auto sync = [&]() {
            olBuild(m, items, vis);
            n = (int)vis.size();
            olSel = std::clamp(olSel, 0, std::max(0, n - 1));
            if (n) m.moveTo(Pos{items[vis[olSel]].p, 0}, false);
        };
        auto reselect = [&]() {  // after a move or a level change: the item at the cursor
            olBuild(m, items, vis);
            n = (int)vis.size();
            for (int i = 0; i < n; ++i)
                if (items[vis[i]].p == m.cur.p) olSel = i;
        };
        int p = items[vis[olSel]].p;
        bool alt9 = k.alt && (k.vk == '9' || k.vk == VK_LEFT), alt0 = k.alt && (k.vk == '0' || k.vk == VK_RIGHT);
        if (alt9 || alt0) {
            m.moveTo(Pos{p, 0}, false);
            m.outlineLevel(alt9 ? -1 : 1);
            reselect();
            return true;
        }
        if (k.ctrl && (k.vk == VK_UP || k.vk == VK_DOWN)) {
            olCollapsed.clear();
            m.moveTo(Pos{p, 0}, false);
            if (!m.outlineMove(k.vk == VK_UP ? -1 : 1)) A.beep();
            reselect();
            return true;
        }
        switch (k.vk) {
            case VK_UP: olSel = std::max(0, olSel - 1); sync(); return true;
            case VK_DOWN: olSel = std::min(n - 1, olSel + 1); sync(); return true;
            case VK_PRIOR: olSel = std::max(0, olSel - std::max(1, mainRows() - 1)); sync(); return true;
            case VK_NEXT: olSel = std::min(n - 1, olSel + std::max(1, mainRows() - 1)); sync(); return true;
            case VK_HOME: olSel = 0; sync(); return true;
            case VK_END: olSel = n - 1; sync(); return true;
            case VK_RETURN:
                outlineOn = false;
                m.moveTo(Pos{p, 0}, false);
                return true;
            case 0x6D: case 0xBD:  // keypad - / -: collapse
                olCollapsed.insert(p);
                return true;
            case 0x6B: case 0xBB:  // keypad + / +: expand
                olCollapsed.erase(p);
                return true;
            case 0x6A:  // keypad *: everything
                olCollapsed.clear();
                return true;
            default: break;
        }
        if (k.shift && k.vk == FK(2)) {
            outlineOn = false;
            m.moveTo(Pos{p, 0}, false);
            return true;
        }
        if (k.vk == FK(1) && noteEd) return false;
        return true;
    }

    // ---------------------------------------------------------------- spelling
    void spellStart() {
        if (!spellAvailable()) { error("The Windows spell checker is not available"); return; }
        Editor& e = E();
        Pos from = e.hasSel() ? std::min(e.anchor, e.cur) : e.cur;
        spellNext(from);
    }

    void spellNext(Pos from) {
        Editor& e = E();
        for (int p = from.p; p < (int)e.doc->paras.size(); ++p) {
            const Para& P = e.doc->paras[p];
            if (P.t.empty()) continue;
            std::u32string t;
            for (const Ch& c : P.t) t += c.c;
            for (const SpellErr& er : spellCheck(t)) {
                if (p == from.p && er.start < from.o) continue;
                spA = Pos{p, er.start};
                spB = Pos{p, er.start + er.len};
                spWord = t.substr(er.start, er.len);
                spSugg = spellSuggest(spWord);
                if (spSugg.size() > 9) spSugg.resize(9);
                selectRange(e, spA, spB);
                ui = UI_SPELL;
                return;
            }
        }
        ui = UI_EDIT;
        e.endSel();
        say(U("No incorrect words found.  Words: ") + itou(A.wordStats(M()).words));
    }

    void spellKey(const Key& k) {
        if (k.vk == VK_ESCAPE) {
            ui = UI_EDIT;
            E().endSel();
            eatChar = true;
        }
    }
    void spellChar(char32_t u) {
        Editor& e = E();
        Pos after = spB;
        if (u >= U'1' && u <= U'9') {
            int i = (int)(u - U'1');
            if (i >= (int)spSugg.size()) return;
            e.replaceWord(spA, spB, spSugg[i]);
            after = Pos{spA.p, spA.o + (int)spSugg[i].size()};
        } else if (u == U'C') {
            openForm("SPELL CORRECT", {text("correction", spSugg.empty() ? spWord : spSugg[0])}, [this](Form& f) {
                if (f.f[0].value.empty()) return;
                E().replaceWord(spA, spB, f.f[0].value);
                spellNext(Pos{spA.p, spA.o + (int)f.f[0].value.size()});
            });
            return;
        } else if (u == U'A') spellAdd(spWord);
        else if (u == U'I') spellIgnore(spWord);
        else if (u == U'N') {
        } else if (u == U'Q') {
            ui = UI_EDIT;
            e.endSel();
            return;
        } else return;
        spellNext(after);
    }

    // ---------------------------------------------------------------- thesaurus
    void thesStart() {
        Editor& e = E();
        if (!thesAvailable()) { error("Thesaurus data not found"); return; }
        if (!e.wordAt(thA, thB)) { error("Select a word first"); return; }
        thesLook(e.doc->text(thA, thB));
    }

    void thesLook(const std::u32string& w) {
        ThesEntry te;
        if (!thesLookup(w, te)) {
            error("Word not found in the thesaurus");
            ui = UI_EDIT;
            return;
        }
        thHead = te.head;
        thCols.clear();
        thTitles.clear();
        for (const ThesGroup& g : te.groups) {
            for (const auto& sense : g.senses) {
                std::vector<std::u32string> col;
                for (const auto& x : sense)
                    if (x != te.head) col.push_back(x);
                if (col.empty()) continue;
                thCols.push_back(col);
                thTitles.push_back(U(posLong(g.pos)));
            }
            if (!g.antonyms.empty()) {
                thCols.push_back(g.antonyms);
                thTitles.push_back(U(posLong(g.pos)) + U(" (opp.)"));
            }
        }
        thCol = thRow = 0;
        ui = thCols.empty() ? UI_EDIT : UI_THES;
    }

    void thesKey(const Key& k) {
        eatChar = true;
        int nc = (int)thCols.size();
        switch (k.vk) {
            case VK_ESCAPE: ui = UI_EDIT; return;
            case VK_LEFT: thCol = std::max(0, thCol - 1); thRow = 0; return;
            case VK_RIGHT: thCol = std::min(nc - 1, thCol + 1); thRow = 0; return;
            case VK_UP: thRow = std::max(0, thRow - 1); return;
            case VK_DOWN: thRow = std::min((int)thCols[thCol].size() - 1, thRow + 1); return;
            case VK_RETURN:
                E().replaceWord(thA, thB, thCols[thCol][thRow]);
                ui = UI_EDIT;
                return;
            case 'L': thesLook(thCols[thCol][thRow]); return;
            default: return;
        }
    }

public:
    // the thesaurus columns are drawn over the lower part of the window
    void drawThes(Screen& s) {
        if (ui != UI_THES) return;
        const WDScheme& C = sch();
        int top = std::max(2, winBottom / 3), h = winBottom - top;
        s.fill(1, top, W - 2, h, U' ', C.text);
        for (int x = 1; x < W - 1; ++x) s.put(x, top, 0x2500, C.border);
        int colW = 19, first = std::max(0, thCol - (W - 4) / colW + 1);
        for (int c = first, x = 2; c < (int)thCols.size() && x + colW <= W - 1; ++c, x += colW) {
            s.text(x, top + 1, thTitles[c], C.bold, colW - 1);
            for (int r = 0; r < (int)thCols[c].size() && top + 2 + r < winBottom; ++r) {
                bool hl = c == thCol && r == thRow;
                s.text(x, top + 2 + r, thCols[c][r], hl ? C.sel : C.text, colW - 1);
            }
        }
    }
    void drawFilesOverlay(Screen& s) {
        if (ui != UI_FILES) return;
        const WDScheme& C = sch();
        s.fill(1, 1, W - 2, winBottom - 1, U' ', C.text);
        int cols = 4, colW = (W - 4) / cols, rows = std::max(1, winBottom - 2);
        s.text(2, 1, listMode ? listTitle : U("Directory ") + fromW(A.cwd()), C.bold, W - 4);
        for (int i = fileTop * cols; i < (int)files.size() && (i / cols - fileTop) < rows - 1; ++i) {
            int r = i / cols - fileTop, c = i % cols;
            s.text(2 + c * colW, 2 + r, fromW(files[i]), i == fileSel ? C.sel : C.text, colW - 1);
        }
    }
};

class WDThemeOuter : public WDTheme {
public:
    using WDTheme::WDTheme;
    void draw(Screen& s) override {
        WDTheme::draw(s);
        drawThes(s);
        drawFilesOverlay(s);
    }
};

}  // namespace

Theme* makeWDTheme(App& a) { return new WDThemeOuter(a); }
