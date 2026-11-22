// dw.cpp - IBM DisplayWrite 4 look (1986)
//
// IBM's corporate word processor: full-screen numbered menus ("Type option number; press
// Enter."), a typing screen with a status line and a scale line at the top, a prompt/message
// line and a function key line at the bottom.  The Displaywriter heritage shows in the
// "Delete what?  Press Enter." / "Copy what?" / "Move what?" / "To where?" way of working on
// text: press the key, move the cursor to highlight, press Enter.
//   F1 Help  F2 Spell  F3 End  F4 Get  F5 Format  F6 Search  F7 Go To  F8 Copy  F9 Move
//   F10 Delete,  Ctrl+B bold, Ctrl+U underline, Ctrl+C center, Ctrl+Enter Required Page End.
#include <map>
#include <set>
#include "look.h"
#include "merge.h"
#include "revise.h"

namespace {
using namespace look;

// ---------------------------------------------------------------- tab stops on the ruler
// left edge (text column) of the table cell / newspaper column the cursor is in, and its width
int pieceLeft(Editor& e) {
    e.ensureLayout();
    LSeg sg;
    if (e.lay.segOf(e.lay.lineOf(e.cur), e.cur, sg)) return sg.x0;
    return 0;
}
int pieceWidth(Editor& e) {
    const Para& P = e.doc->paras[e.cur.p];
    if (const TableDef* t = e.doc->tableOf(P))
        if (P.col < t->widths.size()) return std::max(2, (int)t->widths[P.col]);
    if (P.ncols >= 2) return std::max(8, (e.lp.width - 3 * (P.ncols - 1)) / P.ncols);  // 3 = layout's column gap
    return e.lp.width;
}
// the stops of paragraph P as an explicit list (evenly spaced tabs made explicit up to width)
std::vector<TabStop> stopsOf(const Document& d, const Para& P, int tab, int width) {
    if (const std::vector<TabStop>* ts = d.tabsOf(P))
        if (!ts->empty()) return *ts;
    std::vector<TabStop> v;
    tab = std::max(1, tab);
    for (int c = tab; c < width; c += tab) v.push_back(TabStop{(int16_t)c, TAB_LEFT});
    return v;
}
bool ownStops(const Document& d, const Para& P) {
    const std::vector<TabStop>* ts = d.tabsOf(P);
    return ts && !ts->empty();
}
int stopKindAt(const std::vector<TabStop>& v, int pos) {
    for (const TabStop& t : v)
        if (t.pos == pos) return t.kind;
    return -1;
}
void setStopAt(std::vector<TabStop>& v, int pos, int kind) {  // kind < 0 removes the stop
    v.erase(std::remove_if(v.begin(), v.end(), [pos](const TabStop& t) { return t.pos == pos; }), v.end());
    if (kind >= 0 && pos > 0) v.push_back(TabStop{(int16_t)pos, (uint8_t)kind});
    std::sort(v.begin(), v.end(), [](const TabStop& a, const TabStop& b) { return a.pos < b.pos; });
}

// ---------------------------------------------------------------- footnote editing
// The note's paragraphs are edited in a scratch editor of their own, drawn in the look's
// text style; on leaving, they go back as a new note (insertFootnote) or a revised one.
struct NoteEd {
    std::unique_ptr<Editor> ed;
    int id = 0;       // the note being revised (0 = a new one)
    int number = 1;   // the number its reference shows
    int kind = 0;     // SK_NOTE, SK_HEADER, SK_FOOTER, SK_COMMENT
    explicit operator bool() const { return (bool)ed; }
};
void noteOpen(NoteEd& ne, Editor& host, int id) {
    auto d = std::make_shared<Document>();
    d->set = host.doc->set;
    auto it = id ? host.doc->notes.find(id) : host.doc->notes.end();
    if (it != host.doc->notes.end() && !it->second.empty()) {
        std::vector<Para> ps = it->second;
        d->adopt(*host.doc, ps);
        d->paras = ps;
    }
    d->dirty = false;
    ne.ed = std::make_unique<Editor>(d);
    Editor& n = *ne.ed;
    n.lp.wrap = true;
    n.lp.width = std::max(10, host.lp.wrap ? host.lp.width : host.doc->set.width());
    n.lp.tab = std::max(1, host.lp.tab);
    n.lp.linesPerPage = 0;
    n.lp.showPageLines = false;
    n.overwrite = host.overwrite;
    ne.id = id;
    ne.kind = 0;  // SK_NOTE
    host.ensureLayout();
    if (id) ne.number = host.lay.noteNumber(id);
    else {  // a new note: the references before the cursor, plus one
        int k = 1;
        for (int p = 0; p <= host.cur.p; ++p) {
            const auto& t = host.doc->paras[p].t;
            int end = p == host.cur.p ? std::min((int)t.size(), host.cur.o) : (int)t.size();
            for (int i = 0; i < end; ++i)
                if (isNoteRef(t[i].c)) ++k;
        }
        ne.number = k;
    }
}
// store the note; returns its id (0 if a new note was left empty)
int noteClose(NoteEd& ne, Editor& host) {
    if (!ne.ed) return 0;
    std::vector<Para> ps = ne.ed->doc->paras;
    while (ps.size() > 1 && ps.back().t.empty()) ps.pop_back();
    for (Para& P : ps)  // no notes inside notes
        P.t.erase(std::remove_if(P.t.begin(), P.t.end(), [](const Ch& c) { return isNoteRef(c.c); }), P.t.end());
    host.doc->adopt(*ne.ed->doc, ps);
    bool empty = ps.size() == 1 && ps[0].t.empty();
    bool changed = ne.ed->doc->dirty;
    int id = ne.id;
    if (id) {
        if (changed) host.setFootnoteText(id, ps);
    } else if (!empty) {
        id = host.insertFootnote(ps);
    }
    ne.ed.reset();
    return id;
}
// the editing keys inside a note (true if the key was used)
bool noteEditKey(Editor& n, const Key& k, int rows) {
    bool sh = k.shift, ct = k.ctrl && !k.alt;
    switch (k.vk) {
        case VK_LEFT: ct ? n.wordLeft(sh) : n.left(sh); return true;
        case VK_RIGHT: ct ? n.wordRight(sh) : n.right(sh); return true;
        case VK_UP: n.up(sh); return true;
        case VK_DOWN: n.down(sh); return true;
        case VK_HOME: ct ? n.docHome(sh) : n.lineHome(sh); return true;
        case VK_END: ct ? n.docEnd(sh) : n.lineEnd(sh); return true;
        case VK_PRIOR: n.pageUp(std::max(1, rows - 1), sh); return true;
        case VK_NEXT: n.pageDown(std::max(1, rows - 1), sh); return true;
        case VK_BACK: n.backspace(); return true;
        case VK_DELETE: n.del(); return true;
        case VK_RETURN: n.newline(); return true;
        case VK_TAB: n.typeChar(U'\t'); return true;
        case VK_INSERT: n.overwrite = !n.overwrite; return true;
        default: break;
    }
    if (ct) {
        switch (k.vk) {
            case 'Z': n.undo(); return true;
            case 'Y': n.redo(); return true;
            case 'B': n.toggleAttr(A_BOLD); return true;
            case 'U': n.toggleAttr(A_UNDER); return true;
            default: break;
        }
    }
    return false;
}

// ---------------------------------------------------------------- 1.7: headers, footers, comments
// Headers, footers and comments are edited in the same kind of scratch editor as footnotes.
// While a header or footer is edited the page number field shows as the look's token character
// (one token = the page number, two = the number of pages).
enum { SK_NOTE = 0, SK_HEADER, SK_FOOTER, SK_COMMENT };
Frag fieldsToTokens(const Frag& f, char32_t tok) {
    Frag out = f;
    for (Para& P : out) {
        std::vector<Ch> t;
        for (const Ch& c : P.t) {
            if (c.c == FIELD_PAGE) t.push_back(Ch(tok, c.a));
            else if (c.c == FIELD_PAGES) {
                t.push_back(Ch(tok, c.a));
                t.push_back(Ch(tok, c.a));
            } else t.push_back(c);
        }
        P.t = t;
    }
    return out;
}
Frag tokensToFields(const Frag& f, char32_t tok) {
    Frag out = f;
    for (Para& P : out) {
        std::vector<Ch> t;
        for (size_t i = 0; i < P.t.size(); ++i) {
            const Ch& c = P.t[i];
            if (c.c != tok) {
                t.push_back(c);
            } else if (i + 1 < P.t.size() && P.t[i + 1].c == tok) {
                t.push_back(Ch(FIELD_PAGES, c.a));
                ++i;
            } else t.push_back(Ch(FIELD_PAGE, c.a));
        }
        P.t = t;
    }
    return out;
}
// one line of text for a header / footer / comment (fields as tokens)
std::u32string fragLine(const Frag& f, char32_t tok = U'#') {
    std::u32string s = Document::fragText(fieldsToTokens(f, tok), U" / ");
    for (char32_t& c : s)
        if (c == U'\t') c = U' ';
    return s;
}
// open a header, footer or comment (id 0 = a new one) in the scratch editor
void scratchOpen(NoteEd& ne, Editor& host, int kind, int id, char32_t tok) {
    auto d = std::make_shared<Document>();
    d->set = host.doc->set;
    d->set.header.clear();
    d->set.footer.clear();
    d->set.trackChanges = false;
    std::vector<Para> ps;
    if (kind == SK_HEADER) ps = fieldsToTokens(host.doc->set.header, tok);
    else if (kind == SK_FOOTER) ps = fieldsToTokens(host.doc->set.footer, tok);
    else if (kind == SK_COMMENT && id) {
        auto it = host.doc->comments.find(id);
        if (it != host.doc->comments.end()) ps = it->second.text;
    }
    if (!ps.empty()) {
        d->adopt(*host.doc, ps);
        d->paras = ps;
    }
    d->dirty = false;
    ne.ed = std::make_unique<Editor>(d);
    Editor& n = *ne.ed;
    n.lp.wrap = true;
    n.lp.width = std::max(10, host.lp.wrap ? host.lp.width : host.doc->set.width());
    n.lp.tab = std::max(1, host.lp.tab);
    n.lp.linesPerPage = 0;
    n.lp.showPageLines = false;
    n.overwrite = host.overwrite;
    n.moveTo(d->end(), false);
    ne.id = id;
    ne.kind = kind;
    ne.number = 0;
}
// store what the scratch editor holds; returns false if it was left empty (a header or footer
// left empty is removed, a comment left empty is deleted / not added)
bool scratchClose(NoteEd& ne, Editor& host, char32_t tok, const std::u32string& author) {
    if (!ne.ed) return false;
    std::vector<Para> ps = ne.ed->doc->paras;
    while (ps.size() > 1 && ps.back().t.empty()) ps.pop_back();
    for (Para& P : ps)
        P.t.erase(std::remove_if(P.t.begin(), P.t.end(),
                                 [](const Ch& c) { return isNoteRef(c.c) || isCommentRef(c.c) || isField(c.c); }),
                  P.t.end());
    host.doc->adopt(*ne.ed->doc, ps);
    bool empty = ps.size() == 1 && ps[0].t.empty();
    bool changed = ne.ed->doc->dirty;
    if (ne.kind == SK_HEADER || ne.kind == SK_FOOTER) {
        if (changed) host.setHeader(ne.kind == SK_FOOTER, empty ? Frag{} : tokensToFields(ps, tok));
    } else if (ne.kind == SK_COMMENT) {
        if (ne.id) {
            if (empty) host.deleteComment(ne.id);
            else if (changed) host.setCommentText(ne.id, ps);
        } else if (!empty) {
            ne.id = host.insertComment(ps, author);
        }
    }
    ne.ed.reset();
    return !empty;
}
std::u32string scratchTitle(const NoteEd& ne) {
    switch (ne.kind) {
        case SK_HEADER: return U("Header");
        case SK_FOOTER: return U("Footer");
        case SK_COMMENT: return U("Comment");
        default: return U("Footnote ") + itou(ne.number);
    }
}

// ---------------------------------------------------------------- 1.7: merge, compare, counts
// merge the document with a data file (empty: the one it names) into a new document or the
// printer; returns the message to show (err set on failure)
std::u32string mergeRun(App& A, Editor& e, const std::wstring& data0, bool toPrinter, std::wstring& err) {
    err.clear();
    std::wstring data = data0.empty() ? mergeDataFileOf(*e.doc) : data0;
    if (data.empty()) {
        err = L"No data file: give one, or name it in the document";
        return U"";
    }
    MergeData md;
    if (!loadMergeDataFor(*e.doc, data, md, err)) return U"";
    auto out = std::make_shared<Document>();
    MergeResult res;
    if (!mergeDocuments(*e.doc, md, *out, err, MergeOpts{}, &res)) return U"";
    std::u32string s = itou(res.copies) + U(res.copies == 1 ? " copy from " : " copies from ") + itou(res.records) +
                       U(res.records == 1 ? " record" : " records");
    if (!res.unknown.empty()) {
        s += U("; unknown: ");
        for (size_t i = 0; i < res.unknown.size() && i < 3; ++i) s += (i ? U(", ") : U("")) + res.unknown[i];
    }
    if (toPrinter) {
        Editor tmp(out);
        if (!A.print(tmp, 0, 0, true, err)) return U"";
        return U("Merged and printed: ") + s;
    }
    Editor* ne = A.newDoc();
    ne->doc->takeContent(std::move(*out));
    ne->doc->path.clear();
    ne->doc->fmt = FMT_NONE;
    ne->doc->dirty = true;
    ne->cur = Pos{0, 0};
    ne->anchor = ne->cur;
    ne->top = 0;
    return U("Merged into a new document: ") + s;
}
// compare an older version on disk with the current document; the result opens as a new one
std::u32string compareRun(App& A, Editor& e, const std::wstring& older, std::wstring& err) {
    err.clear();
    Document old;
    if (!loadDocument(older, old, err)) return U"";
    std::shared_ptr<Document> cur = e.doc;
    Document res;
    if (!compareDocuments(old, *cur, res)) return U("No differences from ") + fromW(fileNameOf(older));
    Editor* ne = A.newDoc();
    ne->doc->takeContent(std::move(res));
    ne->doc->dirty = true;
    ne->moveTo(Pos{0, 0}, false);
    return U("Compared with ") + fromW(fileNameOf(older)) + U(": ") + itou(ne->revisionCount()) +
           U(" revisions (new document)");
}
std::u32string withSep(long long v) {
    std::u32string s = itou(v), o;
    int n = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        o.insert(o.begin(), s[i]);
        if (++n % 3 == 0 && i > 0 && s[i - 1] != U'-') o.insert(o.begin(), U',');
    }
    return o;
}
std::u32string countLine(App& A, Editor& e) {
    App::WordStats w = A.wordStats(e);
    Pos a, b;
    std::u32string s = U(e.getBlock(a, b) ? "Marked text: " : "") + withSep(w.words) + U(" words");
    if (e.doc->wordGoal > 0) s += U(" (goal ") + withSep(e.doc->wordGoal) + U(")");
    s += U(", ") + withSep(w.chars) + U(" characters, ") + withSep(w.paras) + U(" paragraphs, ") + withSep(w.lines) +
         U(" lines, ") + withSep(w.pages) + U(w.pages == 1 ? " page" : " pages");
    return s;
}
// the text of the comment at the cursor ("" if none)
std::u32string commentLine(const Editor& e) {
    int id = e.commentAt();
    if (!id) return U"";
    auto it = e.doc->comments.find(id);
    if (it == e.doc->comments.end()) return U"";
    std::u32string who = it->second.initials.empty() ? it->second.author : it->second.initials;
    return U("[") + who + U("] ") + fragLine(it->second.text);
}
// a built-in style by a short name: N normal, T title, 1-4 headings, Q quote (-1 if unknown)
int styleByKey(char32_t c) {
    switch (c) {
        case U'N': case U'0': return STY_NORMAL;
        case U'T': return STY_TITLE;
        case U'1': return STY_HEADING1;
        case U'2': return STY_HEADING2;
        case U'3': return STY_HEADING3;
        case U'4': return STY_HEADING4;
        case U'Q': return STY_QUOTE;
        default: return -1;
    }
}

struct DWScheme {
    const char* name;
    uint8_t text, bold, under, ital, sel, status, statusHi, scale, scaleCur, page, msg, keys, keysHi;
    uint8_t panel, title, heading, item, num, bar, instr, err, box, boxTitle;
};
const DWScheme kDW[] = {
    {"IBM Blue", AT(WHITE, BLUE), AT(YELLOW, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(BLUE, LIGHTGRAY),
     AT(LIGHTCYAN, BLUE), AT(WHITE, BLUE), AT(LIGHTGREEN, BLUE), AT(BLUE, LIGHTGREEN), AT(LIGHTBLUE, BLUE),
     AT(YELLOW, BLUE), AT(LIGHTCYAN, BLUE), AT(WHITE, BLUE),
     AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(YELLOW, BLUE), AT(LIGHTCYAN, BLUE), AT(WHITE, BLUE),
     AT(BLUE, LIGHTGRAY), AT(LIGHTGRAY, BLUE), AT(LIGHTRED, BLUE), AT(BLACK, CYAN), AT(WHITE, CYAN)},
    {"Black and White", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY),
     AT(DARKGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY)},
    {"Green on Black", AT(LIGHTGREEN, BLACK), AT(WHITE, BLACK), AT(LIGHTGREEN, BLACK), AT(LIGHTCYAN, BLACK),
     AT(BLACK, LIGHTGREEN), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(GREEN, BLACK), AT(BLACK, GREEN),
     AT(DARKGRAY, BLACK), AT(YELLOW, BLACK), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(YELLOW, BLACK), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(BLACK, GREEN), AT(GREEN, BLACK), AT(LIGHTRED, BLACK), AT(BLACK, GREEN), AT(BLACK, GREEN)},
    {"White on Cyan", AT(WHITE, CYAN), AT(YELLOW, CYAN), AT(WHITE, CYAN), AT(LIGHTBLUE, CYAN), AT(CYAN, WHITE),
     AT(BLACK, CYAN), AT(WHITE, CYAN), AT(BLUE, CYAN), AT(CYAN, BLUE), AT(LIGHTCYAN, CYAN),
     AT(YELLOW, CYAN), AT(BLACK, CYAN), AT(WHITE, CYAN),
     AT(BLACK, CYAN), AT(WHITE, CYAN), AT(YELLOW, CYAN), AT(BLUE, CYAN), AT(WHITE, CYAN),
     AT(BLUE, WHITE), AT(BLACK, CYAN), AT(LIGHTRED, CYAN), AT(WHITE, BLUE), AT(YELLOW, BLUE)},
};
const int kNumDW = (int)(sizeof kDW / sizeof kDW[0]);

// help panels: first line is the title; ~x~ highlighted
const char* kHelp[][20] = {
    {"Typing Keys",
     "",
     "  ~Arrows~           Move the cursor           ~Ctrl+Left/Right~  Word left/right",
     "  ~Home~ / ~End~       Beginning / end of line   ~Ctrl+Home/End~    Top / end",
     "  ~PgUp~ / ~PgDn~      Previous / next screen    ~Ctrl+PgUp/PgDn~   Other document",
     "  ~Ins~              Insert / Typeover         ~Bksp~, ~Del~        Erase character",
     "  ~Enter~            Carrier return (ends the paragraph)",
     "  ~Ctrl+Enter~       Required Page End",
     "  ~Tab~              Tab to the next tab stop on the scale line (L R C D)",
     "",
     "  ~Ctrl+B~  Bold        ~Ctrl+U~  Underline     ~Ctrl+I~  Italic (font change)",
     "  ~Ctrl+N~  Normal      ~Ctrl+C~  Center        ~Ctrl+R~  Flush right",
     "  ~Ctrl+J~  Justify     ~Ctrl+L~  Flush left    ~Ctrl+T~  Indent",
     "",
     "  ~Ctrl+Z~ Undo   ~Ctrl+Y~ Redo   (RetroWrite additions)",
     nullptr},
    {"Function Keys",
     "",
     "  ~F1~   Help                  ~F6~        Search (~Shift+F6~ search again)",
     "  ~F2~   Spell                 ~Ctrl+F6~   Search and Replace",
     "  ~F3~   End (save, quit...)   ~F7~        Go To page (or L and a line)",
     "  ~F4~   Get a document        ~F8~        Copy",
     "  ~F5~   Format                ~F9~        Move",
     "  ~Shift+F2~  Thesaurus        ~F10~       Delete     ~Ctrl+F5~  Revisions",
     "  ~Esc~  Cancel",
     "  Format, Tab Settings: the cursor goes to the scale line; type L, R, C",
     "  or D (left, right, center, decimal) to set a tab, Space to clear one,",
     "  Enter to use them from this paragraph on.  Format, Footnote: type the",
     "  note (or revise the one at the cursor) and press F3 when done.",
     "  Delete, Copy and Move ask \"Delete what?  Press Enter.\": move the cursor",
     "  to highlight the text (it starts where the cursor is) and press Enter.",
     "  Copy and Move then ask \"To where?  Press Enter.\": move the cursor to",
     "  the place for the text and press Enter.  Esc cancels at any time.",
     "  Text already highlighted with Shift+arrows is used straight away.",
     nullptr},
    {"Headers, Notes, Revisions, Merge",
     "",
     "  ~F5~ Format, Header Footer Page Numbering: the header or footer is typed",
     "       on a screen of its own (~&~ = page number, ~&&~ = number of pages);",
     "       Page Numbering sets the position, first number and style.",
     "  ~F5~ Format, Note: a note that does not print (shown as \xA4 in the text;",
     "       its words appear on the message line when the cursor is there).",
     "  ~F5~ Format, Paragraph Style: Title, Heading 1-4, Quotation; Outline.",
     "  ~Ctrl+F5~   Revisions and Notes: revision marking on/off, next, accept,",
     "             reject, compare with an older document, notes.",
     "  ~Shift+F5~  Insert a merge variable (&Name&).  Main menu 5 Merge fills",
     "             the variables from a .CSV/.TXT/.XLSX file or a document table.",
     "  ~Ctrl+F3~   Begin / end a keystroke program    ~Ctrl+F4~  Run one",
     "  ~Ctrl+F2~   Count words, lines and pages (of highlighted text if any)",
     "  Utilities 6, Document Defaults: timed backup, .BAK copies, spell as",
     "  you type, operator name, word goal.",
     nullptr},
    {"Documents, Menus and RetroWrite",
     "",
     "  On a menu, type the option number and press Enter (or use the arrow",
     "  keys).  At a document name, ~F4~ shows a list of documents and ~Up~/~Down~",
     "  bring back recently used ones.  ~Esc~ returns to the previous menu.",
     "",
     "  Documents are ordinary Windows files.  .DOC and .TXT are plain text",
     "  (the status line shows the encoding), .RTF and .DOCX keep bold,",
     "  underline and italic.",
     "",
     "  Windows clipboard:  ~Shift+Del~ cut   ~Ctrl+Ins~ copy   ~Shift+Ins~ paste",
     "  ~Ctrl+Shift+T~  next look      ~Ctrl+Shift+L~  choose a look",
     "  ~Alt+Enter~     full screen    Utilities, option 1: colors",
     nullptr},
};
const int kNumHelp = (int)(sizeof kHelp / sizeof kHelp[0]);

struct Panel {
    std::u32string title;                  // top line
    std::u32string heading;                // e.g. "Options"
    std::vector<std::u32string> info;      // text above the options
    std::vector<std::u32string> items;     // numbered options
    std::u32string instr = U"Type option number; press Enter.";
    std::u32string footer = U"Esc=Cancel   F1=Help";
    std::function<void(int)> pick;         // option chosen (0-based)
    std::function<void()> esc;
    int sel = 0;
    std::u32string num;                    // the ===> field
    bool popup = false;                    // a box over the typing screen
    bool fileField = false;                // the prompt is a document name (F4 = list)
};

class DWTheme : public LookBase {
public:
    explicit DWTheme(App& a) : LookBase(a) {}
    const wchar_t* name() const override { return L"IBM DisplayWrite 4"; }

    void onActivate() override {
        pr = Prompt{};
        op = 0;
        helpPage = -1;
        listOn = false;
        spellOn = thesOn = false;
        tabEdit = false;
        note.ed.reset();
        Editor& e = E();
        if (e.doc->empty() && !e.doc->dirty && e.doc->path.empty() && A.eds.size() == 1) mainMenu();
        else typing();
    }

protected:
    bool busy() const override { return ui != UI_TYPE || op != 0 || helpPage >= 0 || listOn || tabEdit || (bool)note; }
    std::u32string saveQuestion(Editor& e) override {
        return U("Document ") + upper(docName(e)) + U(" has changed.  Save it?  Y=Yes  N=No  Esc=Cancel ");
    }

private:
    enum Ui { UI_TYPE, UI_PANEL };
    Ui ui = UI_TYPE;
    Panel panel;                // full-screen menu, or popup over the typing screen
    int helpPage = -1;
    bool firstDraw = true;
    // Delete / Copy / Move: 'D','C','M'; phase 1 = "what?", 2 = "to where?"
    int op = 0, phase = 0;
    bool spellOn = false, thesOn = false;
    std::u32string spellWord, thesHead;
    std::vector<std::u32string> spellSugg, thesWords, thesLines;
    std::set<const Document*> viewOnly;
    // document list (F4 at a name field)
    bool listOn = false;
    std::vector<DirEntry> list;
    int listSel = 0, listTop = 0;
    // Tab Settings on the scale line
    bool tabEdit = false;
    int tabCol = 0;                  // scale column (text column)
    std::vector<TabStop> tabWork;    // the stops being set (positions from the cell/margin edge)
    NoteEd note;                     // footnote being typed

    const DWScheme& C() const { return kDW[std::clamp(A.opt("dw.colors", 0), 0, kNumDW - 1)]; }
    bool isView(const Editor& e) const { return viewOnly.count(e.doc.get()) != 0; }
    bool wrapOn(const Editor& e) const { return !isCodeFile(e); }
    void layoutFor(Editor& e) {
        bool w = wrapOn(e);
        setLayout(e, w, e.doc->set.width(), e.doc->set.tab, w ? e.doc->set.linesPerPage : 0, true);
    }
    int textTop() const { return 2; }
    int textRows() const { return std::max(1, H - 4); }

    void typing() {
        ui = UI_TYPE;
        panel = Panel{};
    }
    void showPanel(Panel p) {
        panel = std::move(p);
        ui = UI_PANEL;
    }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.curOn = false;
        Editor& e = E();
        if (firstDraw) {  // files named on the command line arrive after onActivate
            firstDraw = false;
            if (ui == UI_PANEL && pr.type == Prompt::NONE && (!e.doc->empty() || !e.doc->path.empty())) typing();
        }
        layoutFor(e);
        if (helpPage >= 0) {
            drawHelp(s);
            return;
        }
        if (ui == UI_PANEL && !panel.popup) {
            drawPanel(s);
        } else {
            drawTyping(s);
            if (ui == UI_PANEL && panel.popup) drawPopup(s);
            if (spellOn) drawSpell(s);
            if (thesOn) drawThes(s);
        }
        if (listOn) drawList(s);
    }

private:
    void drawTyping(Screen& s) {
        const DWScheme& c = C();
        Editor& e = note ? *note.ed : E();
        s.clear(c.text);
        TextStyle st;
        st.text = c.text;
        st.bold = c.bold;
        st.under = c.under;
        st.ital = c.ital;
        st.boldUnder = c.bold;
        st.sel = c.sel;
        st.realUnder = true;
        st.softPage = U'-';
        st.hardPage = 0x2550;
        st.pageAttr = c.page;
        bool cur = ui == UI_TYPE && pr.type == Prompt::NONE && !spellOn && !thesOn && !listOn && !tabEdit;
        drawText(s, e, 0, textTop(), W, textRows(), st, cur, [&](int row, int li) {
            if (li < 0) return;
            const VLine& v = e.lay.lines[li];
            if (v.kind != LK_SOFTPAGE && v.kind != LK_HARDPAGE) return;
            std::u32string lab = v.kind == LK_HARDPAGE ? U(" Required Page End ") : U(" Page End ");
            int ww = std::min(W, e.lp.wrap ? e.lp.width : W);
            s.text(std::max(0, (ww - (int)lab.size()) / 2), textTop() + row, lab, c.page);
        });
        drawStatus(s, e);
        drawScale(s, e);
        // message / prompt line
        int my = H - 2;
        s.fill(0, my, W, 1, U' ', c.text);
        if (pr.type != Prompt::NONE && !(ui == UI_PANEL && panel.popup)) {
            drawPrompt(s, 1, my, c.msg, c.text, W - 2);
        } else if (!msg.empty()) {
            s.text(1, my, fitMsg(msg, W - 2), c.msg, W - 2);
        } else if (op) {
            s.text(1, my, opQuestion(), c.msg, W - 2);
        } else if (tabEdit) {
            s.text(1, my, U("Tab Settings: type L, R, C or D to set a tab; Space clears.  Press Enter."), c.msg, W - 2);
        } else if (note) {
            s.text(1, my,
                   note.kind == SK_NOTE      ? U("Type the footnote.  Press F3 when done.")
                   : note.kind == SK_COMMENT ? U("Type the note.  It does not print.  Press F3 when done.")
                                             : U("Type the ") + U(note.kind == SK_HEADER ? "header" : "footer") +
                                                   U(".  & = page number, && = number of pages.  Press F3 when done."),
                   c.msg, W - 2);
        } else if (A.macroRecording()) {
            s.text(1, my, U("Keystroke program being recorded.  Ctrl+F3 ends it."), c.msg, W - 2);
        } else {
            std::u32string cm = commentLine(e);
            if (!cm.empty()) s.text(1, my, U("Note: ") + cm, c.msg, W - 2);
        }
        // function key line
        int ky = H - 1;
        s.fill(0, ky, W, 1, U' ', c.keys);
        const char* keys = op ? (phase == 1 ? "Enter=Do it   Esc=Cancel   F1=Help   (move the cursor to highlight)"
                                            : "Enter=Do it   Esc=Cancel   F1=Help   (move the cursor to the new place)")
                           : tabEdit ? "Enter=Done   Esc=Cancel   L=Left R=Right C=Center D=Decimal   Space=Clear"
                           : note ? (note.kind == SK_NOTE ? "F3=End note   F1=Help   Ctrl+B=Bold   Ctrl+U=Underline   Esc=End note"
                                                          : "F3=End   Esc=End   F1=Help   Ctrl+B=Bold   Ctrl+U=Underline")
                                  : "F1=Help F2=Spell F3=End F5=Format F6=Search F7=GoTo F8=Copy F9=Move F10=Delete";
        int x = 1;
        for (const char* p = keys; *p && x < W; ++p) s.put(x++, ky, (char32_t)(unsigned char)*p, c.keys);
        // key names brighter: everything before '='
        for (int i = 1; i < W; ++i) {
            Cell* cl = s.at(i, ky);
            if (!cl || cl->ch == U' ') continue;
            int j = i;
            while (j < W && s.at(j, ky)->ch != U' ' && s.at(j, ky)->ch != U'=') ++j;
            if (j < W && s.at(j, ky)->ch == U'=')
                for (int k = i; k < j; ++k) s.attr(k, ky, c.keysHi);
            while (j < W && s.at(j, ky)->ch != U' ') ++j;
            i = j;
        }
    }

    void drawStatus(Screen& s, Editor& e) {
        const DWScheme& c = C();
        s.fill(0, 0, W, 1, U' ', c.status);
        int li = e.lay.lineOf(e.cur);
        const VLine& v = e.lay.lines[li];
        int col = e.lay.colOf(*e.doc, e.cur);
        if (note) {
            s.text(1, 0, scratchTitle(note), c.statusHi);
            s.text(std::max(31, W / 2 - 9), 0, U("Ln ") + itou(e.cur.p + 1) + U("   Pos ") + itou(col + 1), c.statusHi);
            s.text(std::max(0, W - 1 - (int)docName(E()).size()), 0, upper(docName(E())), c.status);
            return;
        }
        s.text(1, 0, U("Doc: "), c.status);
        s.text(6, 0, upper(docName(e)), c.statusHi, 24);
        std::u32string mid;
        if (wrapOn(e))
            mid = U("Pg ") + itou(v.page) + U("   Ln ") + itou(v.lineInPage) + U("   Pos ") +
                  itou(e.doc->set.marginL + col);
        else
            mid = U("Ln ") + itou(e.cur.p + 1) + U("   Pos ") + itou(col + 1);
        s.text(std::max(31, W / 2 - 9), 0, mid, c.statusHi);
        std::u32string r;
        if (isView(e)) r = U("View");
        else if (e.overwrite) r = U("Typeover");
        if (e.tracking()) r = (r.empty() ? U("") : r + U("  ")) + U("Rev");
        if (A.macroRecording()) r = (r.empty() ? U("") : r + U("  ")) + U("Prog");
        if (e.doc->dirty) r = (r.empty() ? U("") : r + U("  ")) + U("Changed");
        std::u32string enc;
        if (!e.doc->path.empty() || e.doc->fmt != FMT_NONE) enc = A.encLabel(e);
        if (!enc.empty()) r = (r.empty() ? U("") : r + U("  ")) + enc;
        if (A.eds.size() > 1) r += U("  ") + itou(A.curEd + 1) + U("/") + itou((long long)A.eds.size());
        s.text(std::max(0, W - 1 - (int)r.size()), 0, r, c.status);
    }

    // the scale line: [ and ] the margins, L R C D the tab stops (left, right, center, decimal)
    void drawScale(Screen& s, Editor& e) {
        const DWScheme& c = C();
        bool w = wrapOn(e);
        e.ensureLayout();
        const Para& P = e.doc->paras[e.cur.p];
        int x0 = pieceLeft(e);
        int L = x0 + (w ? P.indL : 0);
        int R = w ? std::max(L + 1, x0 + pieceWidth(e) - 1 - P.indR) : -1;
        int tab = std::max(1, e.lp.tab);
        int base = w ? e.doc->set.marginL : 1;
        int cc = tabEdit ? tabCol : e.lay.colOf(*e.doc, e.cur);
        const std::vector<TabStop>* own = tabEdit ? &tabWork : ownStops(*e.doc, P) ? e.doc->tabsOf(P) : nullptr;
        s.fill(0, 1, W, 1, U' ', c.scale);
        for (int x = 0; x < W; ++x) {
            int col = x + e.leftCol;
            if (w && col > R && !(tabEdit && col == cc)) break;
            int pos = base + col - x0;
            char32_t ch = U'.';
            if (col < x0) ch = U' ';
            else if (pos % 10 == 0) ch = U'0' + (pos / 10) % 10;
            else if (pos % 5 == 0) ch = U'+';
            if (own) {
                int k = stopKindAt(*own, col - x0);
                if (k >= 0) ch = U"LCRD"[k];
            } else if (col > L && col < R && (col - x0) % tab == 0 && pos % 10 != 0) {
                ch = U'L';
            }
            if (col == L) ch = U'[';
            if (col == R) ch = U']';
            s.put(x, 1, ch, col == cc ? c.scaleCur : c.scale);
        }
        if (tabEdit) {
            int x = tabCol - e.leftCol;
            if (x >= 0 && x < W) {
                s.curX = x;
                s.curY = 1;
                s.curOn = true;
                s.curBlock = false;
            }
        }
    }

    void drawPanel(Screen& s) {
        const DWScheme& c = C();
        const Panel& p = panel;
        s.clear(c.panel);
        s.fill(0, 0, W, 1, U' ', c.panel);
        s.text(1, 0, p.title, c.title);
        std::u32string dt = fromW(A.dateTime(true, true));
        s.text(std::max(0, W - 1 - (int)dt.size()), 0, dt, c.panel);
        int y = 2;
        if (!p.instr.empty()) {
            s.text(3, y, p.instr, c.instr, W - 4);
            y += 2;
        }
        if (!p.heading.empty()) {
            s.text(3, y, p.heading, c.heading);
            y += 2;
        }
        for (const auto& l : p.info) s.text(3, y++, l, c.panel, W - 4);
        if (!p.info.empty()) ++y;
        for (int i = 0; i < (int)p.items.size() && y < H - 6; ++i, ++y) {
            std::u32string n = itou(i + 1) + U(".");
            if (n.size() < 3) n = U(" ") + n;
            bool on = i == p.sel && pr.type == Prompt::NONE;
            s.text(5, y, n, on ? c.bar : c.num);
            s.text(9, y, p.items[i], on ? c.bar : c.item);
        }
        int fy = std::min(H - 5, p.items.empty() ? y : y + 1);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 3, fy, c.heading, c.title, W - 4);
        } else if (!p.items.empty()) {
            s.text(3, fy, U("===> "), c.heading);
            s.text(8, fy, p.num, c.title);
            s.curX = 8 + (int)p.num.size();
            s.curY = fy;
            s.curOn = !listOn;
            s.curBlock = false;
        }
        if (!msg.empty()) s.text(3, H - 3, fitMsg(msg, W - 4), c.err, W - 4);
        s.text(1, H - 1, p.footer, c.heading, W - 2);
    }

    void drawBox(Screen& s, int x, int y, int w, int h, const std::u32string& title) {
        const DWScheme& c = C();
        s.fill(x, y, w, h, U' ', c.box);
        s.box(x, y, w, h, c.box, false);
        if (!title.empty()) s.text(x + 2, y, U(" ") + title + U(" "), c.boxTitle);
        s.shadow(x, y, w, h);
    }

    void drawPopup(Screen& s) {
        const DWScheme& c = C();
        const Panel& p = panel;
        int n = (int)p.items.size();
        int w = std::min(W - 4, 54), h = n + 8;
        int x = (W - w) / 2, y = std::max(2, (H - h) / 2 - 1);
        drawBox(s, x, y, w, h, p.title);
        for (int i = 0; i < n; ++i) {
            std::u32string t = itou(i + 1) + U(". ") + p.items[i];
            bool on = i == p.sel && pr.type == Prompt::NONE;
            s.text(x + 3, y + 2 + i, t, c.box, w - 6);
            if (on)
                for (int k = 0; k < w - 6; ++k) s.attr(x + 3 + k, y + 2 + i, c.bar);
        }
        int fy = y + h - 4;
        s.text(x + 3, fy, p.instr, c.box, w - 6);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, x + 3, fy + 1, c.box, c.boxTitle, w - 6);
        } else {
            s.text(x + 3, fy + 1, U("===> ") + p.num, c.box);
            s.curX = x + 8 + (int)p.num.size();
            s.curY = fy + 1;
            s.curOn = true;
            s.curBlock = false;
        }
        s.text(x + 3, fy + 2, p.footer, c.boxTitle, w - 6);
    }

    void drawHelp(Screen& s) {
        const DWScheme& c = C();
        s.clear(c.panel);
        s.text(1, 0, U("Help - ") + U(kHelp[helpPage][0]), c.title);
        std::u32string pg = U("Page ") + itou(helpPage + 1) + U(" of ") + itou(kNumHelp);
        s.text(W - 1 - (int)pg.size(), 0, pg, c.panel);
        for (int i = 1; kHelp[helpPage][i] && i + 1 < H - 2; ++i) s.hot(1, i + 1, kHelp[helpPage][i], c.panel, c.title);
        s.text(1, H - 1, U("Esc=Return   PgDn=Next page   PgUp=Previous page"), c.heading);
    }

    void drawSpell(Screen& s) {
        const DWScheme& c = C();
        int n = (int)spellSugg.size();
        int w = std::min(W - 4, 60), h = std::max(5, (n + 1) / 2 + 5);
        int x = (W - w) / 2, y = std::max(2, H - 3 - h);
        drawBox(s, x, y, w, h, U("Spell Aid"));
        s.text(x + 2, y + 1, U("Word not found: ") + spellWord, c.boxTitle, w - 4);
        if (!n) s.text(x + 2, y + 3, U("No suggested spellings."), c.box);
        for (int i = 0; i < n; ++i)
            s.text(x + 2 + (i % 2) * ((w - 4) / 2), y + 3 + i / 2, itou(i + 1) + U(". ") + spellSugg[i], c.box,
                   (w - 4) / 2 - 1);
    }

    void drawThes(Screen& s) {
        const DWScheme& c = C();
        int n = std::min((int)thesWords.size(), 35);
        int wr = (n + 2) / 3;
        int avail = H - 6;
        int lines = std::min((int)thesLines.size(), std::max(1, avail - 4 - wr));
        int w = std::min(W - 4, 76), h = std::min(avail, lines + wr + 4);
        int x = (W - w) / 2, y = 3;
        drawBox(s, x, y, w, h, U("Thesaurus: ") + thesHead);
        int yy = y + 1;
        for (int i = 0; i < lines; ++i) s.text(x + 2, yy++, thesLines[i], c.box, w - 4);
        ++yy;
        int colw = (w - 4) / 3;
        for (int i = 0; i < n; ++i) {
            int ry = yy + i / 3;
            if (ry >= y + h - 1) break;
            char32_t k = i < 9 ? U'1' + i : U'A' + (i - 9);
            s.put(x + 2 + (i % 3) * colw, ry, k, c.boxTitle);
            s.text(x + 4 + (i % 3) * colw, ry, thesWords[i], c.box, colw - 3);
        }
    }

    void drawList(Screen& s) {
        const DWScheme& c = C();
        int w = std::min(W - 4, 70), h = std::max(8, H - 6);
        int x = (W - w) / 2, y = 2;
        drawBox(s, x, y, w, h, U("Document List - ") + fromW(A.cwd()));
        int rows = h - 4, cols = 3, colw = (w - 4) / cols;
        int per = rows * cols;
        if (listSel < listTop) listTop = listSel / cols * cols;
        if (listSel >= listTop + per) listTop = (listSel / cols - rows + 1) * cols;
        for (int i = listTop; i < (int)list.size() && i < listTop + per; ++i) {
            int k = i - listTop;
            int xx = x + 2 + (k % cols) * colw, yy = y + 1 + k / cols;
            std::u32string n = fromW(list[i].name);
            if (list[i].dir) n += U("\\");
            uint8_t at = i == listSel ? c.bar : c.box;
            s.fill(xx, yy, colw - 1, 1, U' ', at);
            s.text(xx + 1, yy, n, at, colw - 2);
        }
        if (list.empty()) s.text(x + 2, y + 1, U("No documents."), c.box);
        s.text(x + 2, y + h - 2, U("Select a document; press Enter.   Esc=Cancel"), c.boxTitle, w - 4);
    }

    // ============================================================ input
public:
    void onKey(const Key& k) override {
        eatChar = false;
        Editor& e = E();
        layoutFor(e);
        if (helpPage >= 0) {
            if (k.vk == VK_NEXT || k.vk == VK_DOWN || k.vk == FK(1) || k.vk == VK_RETURN) {
                if (helpPage + 1 < kNumHelp) ++helpPage;
            } else if (k.vk == VK_PRIOR || k.vk == VK_UP) {
                if (helpPage > 0) --helpPage;
            } else if (k.vk == VK_ESCAPE) {
                helpPage = -1;
            }
            eatChar = true;
            return;
        }
        if (listOn) {
            listKey(k);
            return;
        }
        if (pr.type == Prompt::TEXT && panel.fileField && k.vk == FK(4)) {
            openList();
            return;
        }
        if (pr.type != Prompt::NONE && k.vk == FK(1) && pr.type == Prompt::TEXT) {
            helpPage = 0;
            return;
        }
        if (promptKey(k)) {
            if (pr.type == Prompt::NONE) {
                spellOn = false;
                thesOn = false;
            }
            return;
        }
        msg.clear();
        if (ui == UI_PANEL) {
            panelKey(k);
            return;
        }
        if (tabEdit) {
            tabKey(k);
            return;
        }
        if (note) {
            noteKey(k);
            return;
        }
        typeKey(k);
        updateOp();
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (helpPage >= 0 || listOn) return;
        if (promptChar(c)) {
            if (pr.type == Prompt::NONE) {
                spellOn = false;
                thesOn = false;
            }
            return;
        }
        if (c < 32) return;
        if (ui == UI_PANEL) {
            if (c >= U'0' && c <= U'9' && panel.num.size() < 2) {
                panel.num += c;
                int n = std::atoi(toUtf8(panel.num).c_str());
                if (n >= 1 && n <= (int)panel.items.size()) panel.sel = n - 1;
            } else {
                A.beep();
            }
            return;
        }
        if (tabEdit) {
            tabChar(c);
            return;
        }
        if (note) {
            note.ed->typeChar(c);
            return;
        }
        Editor& e = E();
        if (op) {
            A.beep();
            return;
        }
        if (isView(e)) {
            viewMsg();
            return;
        }
        layoutFor(e);
        e.typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (ui != UI_TYPE || helpPage >= 0 || pr.type != Prompt::NONE || listOn || tabEdit) return;
        if (note) {
            if (y >= textTop() && y < textTop() + textRows() && (ev == ME_DOWN || ev == ME_MOVE)) {
                note.ed->moveTo(posAt(*note.ed, 0, textTop(), x, y), ev == ME_MOVE);
                noScroll = true;
            }
            return;
        }
        Editor& e = E();
        layoutFor(e);
        if (y < textTop() || y >= textTop() + textRows()) return;
        if (ev == ME_DOWN || ev == ME_DBL) e.moveTo(posAt(e, 0, textTop(), x, y), false);
        else if (ev == ME_MOVE) e.moveTo(posAt(e, 0, textTop(), x, y), true);
        else return;
        noScroll = true;
        updateOp();
    }
    void onWheel(int lines) override {
        if (ui != UI_TYPE || helpPage >= 0 || tabEdit) return;
        Editor& e = note ? *note.ed : E();
        layoutFor(e);
        e.ensureLayout();
        e.top = std::clamp(e.top + lines, 0, std::max(0, (int)e.lay.lines.size() - 1));
        noScroll = true;
    }

private:
    void viewMsg() { error("Viewing only: the document cannot be changed.  Press F3 to end."); }

    // ------------------------------------------------------------ panels
    void panelKey(const Key& k) {
        Panel& p = panel;
        int n = (int)p.items.size();
        switch (k.vk) {
            case VK_UP:
                if (n) p.sel = (p.sel + n - 1) % n;
                p.num = itou(p.sel + 1);
                break;
            case VK_DOWN:
                if (n) p.sel = (p.sel + 1) % n;
                p.num = itou(p.sel + 1);
                break;
            case VK_BACK: p.num.clear(); break;
            case VK_RETURN: {
                if (!n) break;
                int i = p.num.empty() ? p.sel : std::atoi(toUtf8(p.num).c_str()) - 1;
                if (i < 0 || i >= n) {
                    p.num.clear();
                    msg = U("Option number not valid.  Type a number from 1 to ") + itou(n) + U(".");
                    A.beep();
                    break;
                }
                p.sel = i;
                auto f = p.pick;
                if (f) f(i);
                break;
            }
            case VK_ESCAPE: {
                auto f = p.esc;
                if (f) f();
                break;
            }
            default:
                if (k.vk == FK(1)) helpPage = p.popup ? 1 : 3;
                break;
        }
    }

    // a panel with a name field
    void namePanel(const std::u32string& title, const std::vector<std::u32string>& info, const std::u32string& label,
                   const std::u32string& def, std::function<void(const std::wstring&)> done, std::function<void()> back,
                   bool file = true) {
        Panel p;
        p.title = title;
        p.info = info;
        p.instr = file ? U("Type document name; press Enter.") : U("Type the information; press Enter.");
        p.footer = file ? U("Esc=Cancel   F1=Help   F4=List   Up/Down=Recent documents") : U("Esc=Cancel   F1=Help");
        p.fileField = file;
        p.esc = back;
        showPanel(p);
        if (file) askFile(label, done, def);
        else
            ask(label, def, [done](const std::u32string& v) {
                if (!v.empty()) done(toW(v));
            });
        // Enter on an empty field asks again (instead of leaving a panel without a prompt)
        auto f = pr.onText;
        pr.onText = [this, f, title, info, label, def, done, back, file](const std::u32string& v) {
            if (v.find_first_not_of(U' ') == std::u32string::npos) {
                namePanel(title, info, label, def, done, back, file);
                return;
            }
            if (f) f(v);
        };
        pr.onCancel = back;
    }

    void mainMenu() {
        Panel p;
        p.title = U("DisplayWrite 4");
        p.heading = U("Options");
        p.items = {U("Create Document"), U("Revise Document"), U("View Document"),  U("Print"),
                   U("Merge"),           U("Spell"),           U("Utilities"),      U("Open Documents"),
                   U("DOS Command")};
        p.footer = U("Esc=Quit   F1=Help");
        p.pick = [this](int i) {
            switch (i) {
                case 0: createPanel(); break;
                case 1: revisePanel(false); break;
                case 2: revisePanel(true); break;
                case 3: printPanel(); break;
                case 4: mergePanel(); break;
                case 5: spellPanel(); break;
                case 6: utilPanel(); break;
                case 7: openDocsPanel(); break;
                case 8:
                    namePanel(U("DOS Command"), {U("Type a DOS command.  It runs in a window of its own.")},
                              U("Command ===> "), U(""), [this](const std::wstring& v) {
                                  A.runCommand(v);
                                  mainMenu();
                              },
                              [this]() { mainMenu(); }, false);
                    break;
            }
        };
        p.esc = [this]() {
            askYN(U("Quit DisplayWrite?  Y=Yes  N=No "), [this](bool y) {
                if (y) exitCheck();
            });
        };
        showPanel(p);
    }

    std::u32string curName() {
        Editor& e = E();
        return e.doc->path.empty() ? U("") : fromW(fileNameOf(e.doc->path));
    }

    void createPanel() {
        namePanel(U("Create Document"), {U("Directory: ") + fromW(A.cwd())}, U("Document ===> "), U(""),
                  [this](const std::wstring& p0) {
                      std::wstring path = p0;
                      if (extOf(path).empty()) path += L".doc";
                      if (fileExists(path)) {
                          createPanel();
                          msg = U("Document ") + upper(fromW(fileNameOf(path))) +
                                U(" already exists.  Use option 2 to revise it.");
                          A.beep();
                          return;
                      }
                      Editor& cur = E();
                      Editor* e = (cur.doc->empty() && !cur.doc->dirty && cur.doc->path.empty()) ? &cur : A.newDoc();
                      e->doc->path = path;
                      e->cur = Pos{};
                      A.selectDoc(A.curEd);
                      typing();
                      say(U("Create Document ") + upper(fromW(fileNameOf(path))) + U(".  Type your text."));
                  },
                  [this]() { mainMenu(); });
    }

    bool openDoc(const std::wstring& p0, std::function<void()> again) {
        std::wstring path = p0;
        if (!fileExists(path) && extOf(path).empty() && fileExists(path + L".doc")) path += L".doc";
        if (!fileExists(path)) {
            again();
            msg = U("Document ") + upper(fromW(fileNameOf(path))) + U(" not found.");
            A.beep();
            return false;
        }
        if (!openPath(path)) {
            std::u32string m = msg;
            again();
            msg = m;
            return false;
        }
        return true;
    }

    void revisePanel(bool view) {
        namePanel(view ? U("View Document") : U("Revise Document"), {U("Directory: ") + fromW(A.cwd())},
                  U("Document ===> "), curName(),
                  [this, view](const std::wstring& p) {
                      if (!openDoc(p, [this, view]() { revisePanel(view); })) return;
                      Editor& e = E();
                      if (view) viewOnly.insert(e.doc.get());
                      else viewOnly.erase(e.doc.get());
                      typing();
                      say(view ? U("Viewing ") + upper(docName(e)) + U(".  Press F3 to end.")
                               : U("Revise Document ") + upper(docName(e)));
                  },
                  [this]() { mainMenu(); });
    }

    void printPanel() {
        namePanel(U("Print"), {U("Directory: ") + fromW(A.cwd())}, U("Document ===> "), curName(),
                  [this](const std::wstring& p) {
                      if (!openDoc(p, [this]() { printPanel(); })) return;
                      printOptions([this]() { mainMenu(); });
                  },
                  [this]() { mainMenu(); });
    }

    void printOptions(std::function<void()> after) {
        Panel p;
        p.title = U("Print Options - ") + upper(docName(E()));
        p.heading = U("Print to");
        p.items = {U("Printer"), U("PDF file"), U("Screen (view a PDF copy)")};
        p.pick = [this, after](int i) {
            if (i == 0) {
                after();
                printDoc(true);
                if (msg.empty()) say(U("Document sent to the printer."));
            } else if (i == 1) {
                std::u32string def = pdfName();
                namePanel(U("Print to PDF File"), {}, U("PDF file ===> "), def,
                          [this, after](const std::wstring& path) {
                              after();
                              if (pdfTo(path)) say(U("Printed to ") + fromW(fileNameOf(path)));
                          },
                          after, true);
            } else {
                after();
                preview();
            }
        };
        p.esc = after;
        showPanel(p);
    }

    std::u32string pdfName() {
        Editor& e = E();
        std::u32string def = e.doc->path.empty() ? U("NONAME") : fromW(e.doc->path);
        size_t dot = def.rfind(U'.'), sl = def.find_last_of(U"\\/");
        if (dot != std::u32string::npos && (sl == std::u32string::npos || dot > sl)) def.resize(dot);
        return def + U(".pdf");
    }

    // ------------------------------------------------------------ 1.7: Merge (main menu 5)
    void mergePanel() {
        namePanel(U("Merge"), {U("Merge a document holding variables (&Name&, typed with Shift+F5)"),
                               U("with a file of values: .CSV, .TXT, .XLSX, or a table in a document.")},
                  U("Document ===> "), curName(),
                  [this](const std::wstring& p) {
                      if (!openDoc(p, [this]() { mergePanel(); })) return;
                      std::wstring def = mergeDataFileOf(*E().doc);
                      namePanel(U("Merge - Variables File"), {U("Document: ") + upper(docName(E()))},
                                U("File of values ===> "), fromW(def),
                                [this](const std::wstring& data) {
                                    Panel p;
                                    p.title = U("Merge Options - ") + upper(docName(E()));
                                    p.heading = U("Merge to");
                                    p.items = {U("New document (revise it, then print)"), U("Printer")};
                                    p.pick = [this, data](int i) {
                                        std::wstring err;
                                        std::u32string m = mergeRun(A, E(), data, i == 1, err);
                                        if (!err.empty()) {
                                            mergePanel();
                                            msg = fromW(err);
                                            A.beep();
                                            return;
                                        }
                                        typing();
                                        say(m);
                                    };
                                    p.esc = [this]() { mainMenu(); };
                                    showPanel(p);
                                },
                                [this]() { mainMenu(); });
                  },
                  [this]() { mainMenu(); });
    }

    // ------------------------------------------------------------ 1.7: Document Defaults (Utilities 6)
    void defaultsPanel() {
        const Settings& t = A.set;
        Panel p;
        p.title = U("Document Defaults");
        p.heading = U("Options");
        p.info = {U("Select an option to change it.")};
        p.items = {U("Timed backup:  ") + (t.backupMinutes ? U("every ") + itou(t.backupMinutes) + U(" minutes") : U("Off")),
                   U("Keep the previous version as .BAK:  ") + U(t.keepBak ? "Yes" : "No"),
                   U("Spell as you type:  ") + U(t.liveSpell ? "Yes" : "No"),
                   U("Operator name (notes, revisions):  ") + fromW(t.userName),
                   U("Word goal for ") + upper(docName(E())) + U(":  ") +
                       (E().doc->wordGoal ? itou(E().doc->wordGoal) : U("None"))};
        p.pick = [this](int i) {
            Settings& t = A.set;
            auto again = [this, i]() {
                defaultsPanel();
                panel.sel = i;
                panel.num = itou(i + 1);
            };
            switch (i) {
                case 0:
                    ask(U("Minutes between backups (0 = off): "), itou(t.backupMinutes), [this, again](const std::u32string& v) {
                        A.set.backupMinutes = std::clamp(std::atoi(toUtf8(v).c_str()), 0, 999);
                        A.saveSettings();
                        again();
                    });
                    pr.onCancel = again;
                    break;
                case 1: t.keepBak = !t.keepBak; A.saveSettings(); again(); break;
                case 2: t.liveSpell = !t.liveSpell; A.saveSettings(); again(); break;
                case 3:
                    ask(U("Operator name: "), fromW(t.userName), [this, again](const std::u32string& v) {
                        if (!v.empty()) {
                            A.set.userName = toW(v);
                            A.saveSettings();
                        }
                        again();
                    });
                    pr.onCancel = again;
                    break;
                case 4:
                    ask(U("Word goal (0 = none): "), itou(E().doc->wordGoal), [this, again](const std::u32string& v) {
                        E().doc->wordGoal = std::max(0, std::atoi(toUtf8(v).c_str()));
                        again();
                    });
                    pr.onCancel = again;
                    break;
            }
        };
        p.esc = [this]() { utilPanel(); };
        showPanel(p);
    }

    void spellPanel() {
        namePanel(U("Spell"), {U("Checks the spelling of a document, starting at the top.")}, U("Document ===> "),
                  curName(),
                  [this](const std::wstring& p) {
                      if (!openDoc(p, [this]() { spellPanel(); })) return;
                      typing();
                      E().moveTo(Pos{}, false);
                      spellFrom(Pos{});
                  },
                  [this]() { mainMenu(); });
    }

    void utilPanel() {
        Panel p;
        p.title = U("Utilities");
        p.heading = U("Options");
        p.items = {U("Change Colors"), U("Change Directory"), U("Erase Document"), U("Rename Document"),
                   U("Copy Document"), U("Document Defaults (backup, spelling, name)")};
        p.pick = [this](int i) {
            auto back = [this]() { utilPanel(); };
            switch (i) {
                case 0: {
                    int n = (A.opt("dw.colors", 0) + 1) % kNumDW;
                    A.setOpt("dw.colors", n);
                    utilPanel();
                    panel.sel = 0;
                    panel.num = U("1");
                    msg = U("Colors: ") + U(kDW[n].name) + U(".  Press Enter again for the next set.");
                    break;
                }
                case 1:
                    namePanel(U("Change Directory"), {U("Current directory: ") + fromW(A.cwd())},
                              U("Directory ===> "), fromW(A.cwd()),
                              [this](const std::wstring& d) {
                                  std::wstring full = A.fullPath(d);
                                  if (!isDir(full)) {
                                      utilPanel();
                                      msg = U("Directory not found.");
                                      A.beep();
                                      return;
                                  }
                                  A.setCwd(full);
                                  utilPanel();
                                  msg = U("Directory is now ") + fromW(A.cwd());
                              },
                              back, false);
                    break;
                case 2:
                    namePanel(U("Erase Document"), {U("The document is erased from the disk.")}, U("Document ===> "),
                              U(""),
                              [this](const std::wstring& path) {
                                  if (!fileExists(path)) {
                                      utilPanel();
                                      msg = U("Document not found.");
                                      A.beep();
                                      return;
                                  }
                                  askYN(U("Erase ") + upper(fromW(fileNameOf(path))) + U("?  Y=Yes  N=No "),
                                        [this, path](bool y) {
                                            utilPanel();
                                            if (!y) return;
                                            msg = deleteFileW(path) ? U("Document erased.") : U("Could not erase the document.");
                                        });
                                  pr.onCancel = [this]() { utilPanel(); };
                              },
                              back);
                    break;
                case 3:
                case 4: {
                    bool copy = i == 4;
                    namePanel(copy ? U("Copy Document") : U("Rename Document"), {}, U("From document ===> "), U(""),
                              [this, copy, back](const std::wstring& from) {
                                  if (!fileExists(from)) {
                                      utilPanel();
                                      msg = U("Document not found.");
                                      A.beep();
                                      return;
                                  }
                                  askFile(U("To document ===> "), [this, from, copy](const std::wstring& to) {
                                      bool ok = copy ? copyFileW(from, to) : renameFileW(from, to);
                                      utilPanel();
                                      msg = ok ? (copy ? U("Document copied.") : U("Document renamed."))
                                               : (copy ? U("Could not copy the document.") : U("Could not rename the document."));
                                  });
                                  pr.onCancel = back;
                              },
                              back);
                    break;
                }
                case 5: defaultsPanel(); break;
            }
        };
        p.esc = [this]() { mainMenu(); };
        showPanel(p);
    }

    void openDocsPanel() {
        Panel p;
        p.title = U("Open Documents");
        p.heading = U("Documents being worked on");
        for (auto& x : A.eds)
            p.items.push_back(upper(docName(*x)) + (x->doc->dirty ? U("   (changed)") : U("")) +
                              (isView(*x) ? U("   (view)") : U("")));
        p.sel = A.curEd;
        p.pick = [this](int i) {
            A.selectDoc(i);
            typing();
        };
        p.esc = [this]() { mainMenu(); };
        showPanel(p);
    }

    // ------------------------------------------------------------ document list (F4)
    void openList() {
        list.clear();
        std::vector<DirEntry> d = listDir(A.cwd(), L"*.*");
        for (auto& x : d)
            if (x.dir) list.push_back(x);
        for (auto& x : d)
            if (!x.dir) list.push_back(x);
        listSel = listTop = 0;
        listOn = true;
    }
    void listKey(const Key& k) {
        int n = (int)list.size(), cols = 3;
        eatChar = true;
        switch (k.vk) {
            case VK_LEFT: listSel = std::max(0, listSel - 1); break;
            case VK_RIGHT: listSel = std::min(n - 1, listSel + 1); break;
            case VK_UP: if (listSel >= cols) listSel -= cols; break;
            case VK_DOWN: if (listSel + cols < n) listSel += cols; break;
            case VK_HOME: listSel = 0; break;
            case VK_END: listSel = std::max(0, n - 1); break;
            case VK_ESCAPE: listOn = false; break;
            case VK_RETURN: {
                if (!n) {
                    listOn = false;
                    break;
                }
                const DirEntry& d = list[listSel];
                std::wstring path = A.fullPath(d.name);
                if (d.dir) {
                    A.setCwd(path);
                    openList();
                    break;
                }
                listOn = false;
                auto f = pr.onText;
                pr = Prompt{};
                if (f) f(fromW(path));
                break;
            }
            default: break;
        }
        if (listSel < 0) listSel = 0;
    }

    // ------------------------------------------------------------ typing screen
    std::u32string opQuestion() const {
        const char* w = op == 'D' ? "Delete" : op == 'C' ? "Copy" : "Move";
        if (phase == 1) return U(w) + U(" what?  Press Enter.");
        return U("To where?  Press Enter.");
    }
    void updateOp() {
        if (!op || phase != 1) return;
        Editor& e = E();
        Pos a = e.marks[9], b = e.cur;
        if (b < a) std::swap(a, b);
        if (a == b) {  // nothing yet: the character at the cursor
            if (b.o < (int)e.doc->paras[b.p].t.size()) ++b.o;
            else if (b.p + 1 < (int)e.doc->paras.size()) b = Pos{b.p + 1, 0};
        }
        e.bb = a;
        e.bk = b;
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
    }
    void startOp(int which) {
        Editor& e = E();
        if (which != 'C' && isView(e)) {
            viewMsg();
            return;
        }
        if (e.hasSel()) {  // already highlighted
            Pos a, b;
            e.selRange(a, b);
            e.endSel();
            e.bb = a;
            e.bk = b;
            e.bbSet = e.bkSet = true;
            e.blockHidden = false;
            op = which;
            if (which == 'D') {
                finishOp();
                return;
            }
            phase = 2;
            return;
        }
        e.endSel();
        op = which;
        phase = 1;
        e.marks[9] = e.cur;
        updateOp();
    }
    void cancelOp() {
        Editor& e = E();
        op = phase = 0;
        e.bbSet = e.bkSet = false;
        say(U("Cancelled."));
    }
    void finishOp() {
        Editor& e = E();
        if (phase == 1 && op != 'D') {
            phase = 2;
            return;
        }
        Pos a = e.bb, b = e.bk;
        if (!e.blockValid()) {
            cancelOp();
            return;
        }
        int which = op;
        op = phase = 0;
        if (which == 'D') {
            e.cut();
            e.bbSet = e.bkSet = false;
            say(U("Text deleted."));
            return;
        }
        if (which == 'M' && e.cur > a && e.cur < b) {
            e.bbSet = e.bkSet = false;
            error("Cannot move text into itself.  Function cancelled.");
            return;
        }
        if (isView(e)) {
            e.bbSet = e.bkSet = false;
            viewMsg();
            return;
        }
        Frag f = e.doc->extract(a, b);
        e.marks[8] = e.cur;
        if (which == 'M') {
            e.cut();
            e.moveTo(e.marks[8], false);
        }
        e.bbSet = e.bkSet = false;
        Pos at = e.cur;
        e.insertFrag(f, false);
        e.moveTo(at, false);
        say(which == 'M' ? U("Text moved.") : U("Text copied."));
    }

    bool navKey(const Key& k) {
        Editor& e = E();
        bool sh = k.shift && !op, ct = k.ctrl;
        int rows = textRows();
        switch (k.vk) {
            case VK_LEFT: ct ? e.wordLeft(sh) : e.left(sh); return true;
            case VK_RIGHT: ct ? e.wordRight(sh) : e.right(sh); return true;
            case VK_UP: e.up(sh); return true;
            case VK_DOWN: e.down(sh); return true;
            case VK_HOME: ct ? e.docHome(sh) : e.lineHome(sh); return true;
            case VK_END: ct ? e.docEnd(sh) : e.lineEnd(sh); return true;
            case VK_PRIOR:
                if (ct) {
                    if (!op) switchDoc(-1);
                } else e.pageUp(rows - 1, sh);
                return true;
            case VK_NEXT:
                if (ct) {
                    if (!op) switchDoc(1);
                } else e.pageDown(rows - 1, sh);
                return true;
            default: return false;
        }
    }

    void switchDoc(int d) {
        int n = (int)A.eds.size();
        if (n < 2) {
            say(U("Only one document is open."));
            return;
        }
        A.selectDoc((A.curEd + d + n) % n);
        say(U("Document ") + upper(docName(E())));
    }

    void typeKey(const Key& k) {
        Editor& e = E();
        if (navKey(k)) return;
        if (op) {
            if (k.vk == VK_RETURN) finishOp();
            else if (k.vk == VK_ESCAPE) cancelOp();
            else if (k.vk == FK(1)) helpPage = 1;
            else if ((k.vk == FK(10) && op == 'D') || (k.vk == FK(8) && op == 'C') || (k.vk == FK(9) && op == 'M'))
                finishOp();
            else A.beep();
            eatChar = true;
            return;
        }
        bool view = isView(e);
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            fkey(k.vk - FK(1) + 1, k.shift, k.ctrl, k.alt);
            return;
        }
        auto edit = [&]() {
            if (view) viewMsg();
            return !view;
        };
        switch (k.vk) {
            case VK_ESCAPE: say(U("Press F3 to end the document, F1 for help.")); return;
            case VK_INSERT:
                if (k.shift) {
                    if (edit()) A.paste(e);
                } else if (k.ctrl) {
                    Pos a, b;
                    if (e.getBlock(a, b)) {
                        A.copy(e);
                        say(U("Copied to the clipboard."));
                    } else error("Highlight the text first (Shift+arrows).");
                } else {
                    e.overwrite = !e.overwrite;
                }
                return;
            case VK_DELETE:
                if (!edit()) return;
                if (k.shift) {
                    Pos a, b;
                    if (e.getBlock(a, b)) A.cut(e);
                    else error("Highlight the text first (Shift+arrows).");
                } else if (k.ctrl) e.delWordRight();
                else e.del();
                return;
            case VK_BACK:
                if (edit()) e.backspace();
                return;
            case VK_RETURN:
                if (!edit()) return;
                if (k.ctrl) e.hardPage();
                else e.newline();
                return;
            case VK_TAB:
                if (edit()) e.typeChar(U'\t');
                eatChar = true;
                return;
            default: break;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'B': if (edit()) e.toggleAttr(A_BOLD); return;
                case 'U': if (edit()) e.toggleAttr(A_UNDER); return;
                case 'I': if (edit()) e.toggleAttr(A_ITALIC); return;
                case 'N': if (edit()) e.setAttr(A_BOLD | A_UNDER | A_ITALIC, false); return;
                case 'C': if (edit()) e.setAlign(AL_CENTER); return;
                case 'R': if (edit()) e.setAlign(AL_RIGHT); return;
                case 'J': if (edit()) e.setAlign(AL_JUSTIFY); return;
                case 'L': if (edit()) e.setAlign(AL_LEFT); return;
                case 'T': if (edit()) e.indent(std::max(1, e.doc->set.tab), 0); return;
                case 'Z': if (edit()) e.undo(); return;
                case 'Y': if (edit()) e.redo(); return;
                default: return;
            }
        }
    }

    void fkey(int n, bool sh, bool ct, bool al) {
        Editor& e = E();
        switch (n) {
            case 1: helpPage = 0; return;
            case 2:
                if (ct) say(U("Count: ") + countLine(A, e));
                else if (sh || al) thesaurus();
                else spellFrom(e.cur);
                return;
            case 3:
                if (ct) keystrokeProgram();
                else endMenu();
                return;
            case 4:
                if (ct) {
                    runProgram();
                    return;
                }
                if (isView(e)) {
                    viewMsg();
                    return;
                }
                askFile(U("Get document: "), [this](const std::wstring& p) {
                    std::wstring err;
                    if (!fileExists(p)) error("Document not found.");
                    else if (!A.insertFile(E(), p, err)) error(err);
                    else say(U("Document ") + upper(fromW(fileNameOf(p))) + U(" inserted."));
                });
                return;
            case 5:
                if (isView(e)) viewMsg();
                else if (ct) revisionsMenu();
                else if (sh) {
                    ask(U("Merge variable name: "), U(""), [this](const std::u32string& v) {
                        if (v.empty()) return;
                        E().insertFrag(mergeFieldFrag(v, MSYN_WORDSTAR), false);
                        say(U("Variable &") + v + U("& inserted.  Main menu option 5 merges."));
                    });
                } else formatMenu();
                return;
            case 6:
                if (ct) replacePrompt();
                else if (sh) {
                    if (!findText(e.find.text, false, false, false)) notFound(e.find.text);
                } else searchPrompt();
                return;
            case 7: gotoPrompt(); return;
            case 8: startOp('C'); return;
            case 9: startOp('M'); return;
            case 10: startOp('D'); return;
            default: return;
        }
    }

    void popup(Panel p) {
        p.popup = true;
        if (p.instr == U"Type option number; press Enter.") p.instr = U("Type number; press Enter.");
        if (p.footer == U"Esc=Cancel   F1=Help") p.footer = U("Esc=Cancel  F1=Help");
        if (!p.esc) p.esc = [this]() { typing(); };
        showPanel(p);
    }

    void endMenu() {
        Panel p;
        p.title = U("End - ") + upper(docName(E()));
        p.items = {U("Save and end"), U("Save and continue typing"), U("Save under a new name"),
                   U("Quit (do not save changes)"), U("Print"), U("Print to PDF file")};
        p.pick = [this](int i) {
            typing();
            Editor& e = E();
            switch (i) {
                case 0:
                    if (isView(e) || !e.doc->dirty) {
                        if (isView(e) && e.doc->dirty) e.doc->dirty = false;
                        endDoc();
                        break;
                    }
                    saveCurrent([this]() { endDoc(); }, "Save as document: ");
                    break;
                case 1:
                    if (isView(e)) {
                        viewMsg();
                        break;
                    }
                    saveCurrent([this]() { say(U("Document ") + upper(docName(E())) + U(" saved.")); },
                                "Save as document: ");
                    break;
                case 2:
                    askFile(U("Save as document: "),
                            [this](const std::wstring& p) {
                                std::wstring path = p;
                                if (extOf(path).empty()) path += L".doc";
                                if (saveTo(path)) {
                                    viewOnly.erase(E().doc.get());
                                    say(U("Document saved as ") + upper(docName(E())) + U("."));
                                }
                            },
                            e.doc->path.empty() ? U("") : fromW(e.doc->path));
                    break;
                case 3:
                    if (!e.doc->dirty) {
                        endDoc();
                        break;
                    }
                    askYN(U("Quit without saving the changes?  Y=Yes  N=No "), [this](bool y) {
                        if (!y) return;
                        E().doc->dirty = false;
                        endDoc();
                    });
                    break;
                case 4: printDoc(true); break;
                case 5:
                    askFile(U("Print to PDF file: "), [this](const std::wstring& path) {
                        if (pdfTo(path)) say(U("Printed to ") + fromW(fileNameOf(path)) + U("."));
                    }, pdfName());
                    break;
            }
        };
        popup(p);
    }

    void endDoc() {
        viewOnly.erase(E().doc.get());
        A.closeDoc(A.curEd);
        mainMenu();
    }

    void formatMenu() {
        Panel p;
        p.title = U("Format");
        p.items = {U("Line Format (margins)"), U("Tab Settings"), U("Evenly Spaced Tabs"), U("Center"),
                   U("Flush Right"), U("Justify"), U("Flush Left"), U("Indent"), U("Remove Indent"),
                   U("Page Format (lines per page)"), U("Required Page End"), U("Footnote"),
                   U("Header, Footer, Page Numbering"), U("Note (does not print)"), U("Paragraph Style / Outline")};
        p.pick = [this](int i) {
            typing();
            Editor& e = E();
            Document& d = *e.doc;
            switch (i) {
                case 0:
                    ask(U("Left margin (Pos): "), itou(d.set.marginL), [this](const std::u32string& v) {
                        int l = std::atoi(toUtf8(v).c_str());
                        Document& d = *E().doc;
                        if (l < 1 || l > d.set.marginR - 10) {
                            error("Left margin not valid.");
                            return;
                        }
                        ask(U("Right margin (Pos): "), itou(d.set.marginR), [this, l](const std::u32string& v) {
                            int r = std::atoi(toUtf8(v).c_str());
                            if (r < l + 10 || r > 250) {
                                error("Right margin not valid.");
                                return;
                            }
                            Document& d = *E().doc;
                            d.set.marginL = l;
                            d.set.marginR = r;
                            d.touch();
                            say(U("Line format changed."));
                        });
                    });
                    break;
                case 1: startTabs(); break;
                case 2:
                    ask(U("Tab stops every: "), itou(d.set.tab), [this](const std::u32string& v) {
                        int t = std::atoi(toUtf8(v).c_str());
                        if (t < 1 || t > 40) {
                            error("Tab setting not valid.");
                            return;
                        }
                        Editor& e = E();
                        e.doc->set.tab = t;
                        e.setTabStops({}, true);
                        e.doc->touch();
                        say(U("Tabs every ") + itou(t) + U(" positions from this paragraph on."));
                    });
                    break;
                case 3: e.setAlign(AL_CENTER); break;
                case 4: e.setAlign(AL_RIGHT); break;
                case 5: e.setAlign(AL_JUSTIFY); break;
                case 6: e.setAlign(AL_LEFT); break;
                case 7: e.indent(std::max(1, d.set.tab), 0); break;
                case 8: e.indent(-1000, 0); break;
                case 9:
                    ask(U("Lines per page: "), itou(d.set.linesPerPage), [this](const std::u32string& v) {
                        int n = std::atoi(toUtf8(v).c_str());
                        if (n < 10 || n > 200) {
                            error("Lines per page not valid.");
                            return;
                        }
                        E().doc->set.linesPerPage = n;
                        E().doc->touch();
                        say(U("Page format changed."));
                    });
                    break;
                case 10: e.hardPage(); break;
                case 11: startNote(); break;
                case 12: headerMenu(); break;
                case 13: startComment(); break;
                case 14: styleMenu(); break;
            }
        };
        popup(p);
    }

    // ------------------------------------------------------------ 1.7: header, footer, page numbers
    void headerMenu() {
        Editor& e = E();
        const DocSettings& d = e.doc->set;
        auto show = [](const Frag& f) {
            std::u32string t = fragLine(f, U'&');
            if (t.size() > 22) t = t.substr(0, 21) + U("~");
            return f.empty() ? U("") : U("  (") + t + U(")");
        };
        static const char* posName[] = {"None", "Top left", "Top center", "Top right", "Alternating top",
                                        "Bottom left", "Bottom center", "Bottom right", "Alternating bottom"};
        Panel p;
        p.title = U("Header and Footer");
        p.items = {U("Header") + show(d.header), U("Footer") + show(d.footer),
                   U("Page Numbering (") + U(posName[std::min<int>(8, d.pageNumPos)]) + U(")"),
                   U("First Page: ") + U(d.hfSkipFirst ? "no header/footer" : "same as the others"),
                   U("Delete Header"), U("Delete Footer")};
        p.pick = [this](int i) {
            typing();
            Editor& e = E();
            switch (i) {
                case 0:
                case 1:
                    scratchOpen(note, e, i == 0 ? SK_HEADER : SK_FOOTER, 0, U'&');
                    say(U(i == 0 ? "Header" : "Footer") + U(": & is the page number.  Press F3 when done."));
                    break;
                case 2: pageNumMenu(); break;
                case 3:
                    e.setSkipFirstPage(!e.doc->set.hfSkipFirst);
                    headerMenu();
                    panel.sel = 3;
                    break;
                case 4:
                case 5:
                    e.setHeader(i == 5, Frag{});
                    say(U(i == 4 ? "Header deleted." : "Footer deleted."));
                    break;
            }
        };
        popup(p);
    }
    void pageNumMenu() {
        Panel p;
        p.title = U("Page Numbering");
        p.items = {U("None"),        U("Top left"),     U("Top center"),   U("Top right"),         U("Alternating top"),
                   U("Bottom left"), U("Bottom center"), U("Bottom right"), U("Alternating bottom")};
        p.sel = E().doc->set.pageNumPos;
        p.pick = [this](int i) {
            typing();
            Editor& e = E();
            if (i == 0) {
                e.setPageNumbers(0, e.doc->set.pageNumStart, e.doc->set.pageNumFmt);
                say(U("Page numbering off."));
                return;
            }
            ask(U("Begin with page number: "), itou(e.doc->set.pageNumStart), [this, i](const std::u32string& v) {
                int st = std::max(1, std::atoi(toUtf8(v).c_str()));
                askKey(U("Page number style:  1=1 2 3   2=i ii iii   3=I II III "), [this, i, st](char32_t c) {
                    Editor& e = E();
                    int fmt = c == U'2' ? 1 : c == U'3' ? 2 : 0;
                    e.setPageNumbers(i, st, fmt);
                    say(U("Page numbering changed."));
                });
            });
        };
        popup(p);
    }
    void styleMenu() {
        Panel p;
        p.title = U("Paragraph Style");
        p.items = {U("Normal"), U("Title"), U("Heading 1"), U("Heading 2"), U("Heading 3"), U("Heading 4"), U("Quotation"),
                   U("Show Outline (headings)")};
        int st = E().styleAt();
        p.sel = st <= STY_QUOTE ? st : 0;
        p.pick = [this](int i) {
            typing();
            Editor& e = E();
            if (i == 7) {
                A.openOutline(e);
                return;
            }
            e.setStyle(i);
            say(U("Paragraph style: ") + e.doc->styles[i].name + U("."));
        };
        popup(p);
    }

    // ------------------------------------------------------------ 1.7: notes and revisions (Ctrl+F5)
    void startComment() {
        Editor& e = E();
        int id = e.commentAt();
        scratchOpen(note, e, SK_COMMENT, id, U'&');
        say(U(id ? "Revise note." : "Create note.") + U("  It does not print.  Press F3 when done."));
    }
    void revisionsMenu() {
        Editor& e = E();
        Panel p;
        p.title = U("Revisions and Notes");
        p.items = {U("Revision Marking: ") + U(e.tracking() ? "On" : "Off"), U("Next Revision"), U("Previous Revision"),
                   U("Accept Revision"), U("Reject Revision"), U("Accept All Revisions"), U("Reject All Revisions"),
                   U("Compare with Document"), U("Create or Revise Note"), U("Delete Note"),
                   U("List Revisions and Notes")};
        p.pick = [this](int i) {
            typing();
            Editor& e = E();
            switch (i) {
                case 0:
                    e.setTracking(!e.tracking());
                    say(e.tracking() ? U("Revision marking is on.") : U("Revision marking is off."));
                    break;
                case 1:
                case 2:
                    if (!e.nextRevision(i == 1 ? 1 : -1)) say(U("No more revisions."));
                    break;
                case 3:
                case 4:
                case 5:
                case 6: {
                    bool all = i >= 5, acc = i == 3 || i == 5;
                    int n = acc ? e.acceptRevisions(all) : e.rejectRevisions(all);
                    if (!n) say(U("No revision at the cursor.  Use Next Revision first."));
                    else say(itou(n) + U(acc ? " accepted." : " rejected."));
                    break;
                }
                case 7:
                    namePanel(U("Compare with Document"), {U("The older version of ") + upper(docName(e)) + U(".")},
                              U("Document ===> "), U(""),
                              [this](const std::wstring& path) {
                                  typing();
                                  std::wstring err;
                                  std::u32string m = compareRun(A, E(), path, err);
                                  if (!err.empty()) error(err);
                                  else say(m);
                              },
                              [this]() { typing(); });
                    break;
                case 8: startComment(); break;
                case 9: {
                    int id = e.commentAt();
                    if (!id) error("No note at the cursor.");
                    else {
                        e.deleteComment(id);
                        say(U("Note deleted."));
                    }
                    break;
                }
                case 10: A.openRevisions(e); break;
            }
        };
        popup(p);
    }

    // ------------------------------------------------------------ 1.7: keystroke programs (Ctrl+F3 / Ctrl+F4)
    std::u32string lastProg = U"PROG1";
    void keystrokeProgram() {
        if (A.macroRecording()) {
            A.macroStop();
            say(U("Keystroke program ") + lastProg + U(" ended.  Ctrl+F4 runs it."));
            return;
        }
        ask(U("Begin keystroke program.  Program name: "), lastProg, [this](const std::u32string& v) {
            std::u32string n = upper(v);
            if (n.empty()) return;
            lastProg = n;
            A.macroRecord(n);
            say(U("Recording ") + n + U(".  Press Ctrl+F3 to end the program."));
        });
    }
    void runProgram() {
        if (A.macroRecording()) {
            error("End the keystroke program first (Ctrl+F3).");
            return;
        }
        Panel p;
        p.title = U("Run Keystroke Program");
        std::vector<std::u32string> names = A.macroNames();
        if (names.empty()) {
            error("No keystroke programs.  Ctrl+F3 records one.");
            return;
        }
        p.items = names;
        for (int i = 0; i < (int)names.size(); ++i)
            if (names[i] == lastProg) p.sel = i;
        if (p.items.size() > 14) p.items.resize(14);
        p.pick = [this, names](int i) {
            typing();
            lastProg = names[i];
            if (!A.macroPlay(names[i])) error("The keystroke program could not be run.");
        };
        popup(p);
    }

    // ------------------------------------------------------------ Tab Settings (on the scale line)
    void startTabs() {
        Editor& e = E();
        e.ensureLayout();
        const Para& P = e.doc->paras[e.cur.p];
        tabWork = stopsOf(*e.doc, P, e.lp.tab, e.lp.wrap ? pieceWidth(e) : 160);
        tabCol = e.lay.colOf(*e.doc, e.cur);
        tabEdit = true;
    }
    void tabKey(const Key& k) {
        Editor& e = E();
        int x0 = pieceLeft(e);
        int maxc = x0 + (e.lp.wrap ? pieceWidth(e) - 1 : 249);
        eatChar = k.vk == VK_RETURN || k.vk == VK_ESCAPE || k.vk == VK_TAB;
        switch (k.vk) {
            case VK_LEFT: tabCol = std::max(x0, tabCol - 1); break;
            case VK_RIGHT: tabCol = std::min(maxc, tabCol + 1); break;
            case VK_HOME: tabCol = x0; break;
            case VK_END: tabCol = maxc; break;
            case VK_TAB:
                if (k.shift) {
                    for (auto it = tabWork.rbegin(); it != tabWork.rend(); ++it)
                        if (x0 + it->pos < tabCol) {
                            tabCol = x0 + it->pos;
                            break;
                        }
                } else {
                    for (const TabStop& t : tabWork)
                        if (x0 + t.pos > tabCol) {
                            tabCol = std::min(maxc, x0 + t.pos);
                            break;
                        }
                }
                break;
            case VK_DELETE: setStopAt(tabWork, tabCol - x0, -1); break;
            case VK_BACK:
                if (tabCol > x0) --tabCol;
                setStopAt(tabWork, tabCol - x0, -1);
                break;
            case VK_RETURN:
                tabEdit = false;
                e.setTabStops(tabWork, true);
                say(U("Tab settings changed from this paragraph on."));
                break;
            case VK_ESCAPE:
                tabEdit = false;
                say(U("Cancelled."));
                break;
            default:
                if (k.vk == FK(1)) helpPage = 1;
                break;
        }
        if (tabCol - e.leftCol >= W) e.leftCol = tabCol - W + 8;
        if (tabCol < e.leftCol) e.leftCol = std::max(0, tabCol - 8);
    }
    void tabChar(char32_t ch) {
        Editor& e = E();
        int x0 = pieceLeft(e);
        int maxc = x0 + (e.lp.wrap ? pieceWidth(e) - 1 : 249);
        char32_t u = upc(ch);
        int pos = tabCol - x0;
        if (u == U' ') {
            setStopAt(tabWork, pos, -1);
        } else if (u == U'L' || u == U'R' || u == U'C' || u == U'D') {
            if (pos < 1) {
                A.beep();
                return;
            }
            setStopAt(tabWork, pos, u == U'L' ? TAB_LEFT : u == U'R' ? TAB_RIGHT : u == U'C' ? TAB_CENTER : TAB_DECIMAL);
        } else {
            A.beep();
            return;
        }
        tabCol = std::min(maxc, tabCol + 1);
    }

    // ------------------------------------------------------------ footnotes
    void startNote() {
        Editor& e = E();
        if (isView(e)) {
            viewMsg();
            return;
        }
        int id = e.footnoteAt();
        noteOpen(note, e, id);
        say(U(id ? "Revise footnote " : "Create footnote ") + itou(note.number) + U("."));
    }
    void noteKey(const Key& k) {
        Editor& n = *note.ed;
        if (k.vk == FK(3) || k.vk == VK_ESCAPE) {
            eatChar = true;
            if (note.kind != SK_NOTE) {
                std::u32string what = note.kind == SK_COMMENT ? U("Note") : scratchTitle(note);
                bool had = note.id != 0 || (note.kind == SK_HEADER ? !E().doc->set.header.empty()
                                            : note.kind == SK_FOOTER ? !E().doc->set.footer.empty() : false);
                bool full = scratchClose(note, E(), U'&', fromW(A.set.userName));
                say(full ? what + U(" stored.") : had ? what + U(" removed.") : what + U(" is empty; not created."));
                return;
            }
            int num = note.number;
            bool rev = note.id != 0;
            int id = noteClose(note, E());
            say(id ? U("Footnote ") + itou(num) + (rev ? U(" revised.") : U(" created.")) : U("Footnote is empty; not created."));
            return;
        }
        if (k.vk == FK(1)) {
            helpPage = 1;
            return;
        }
        if (k.ctrl && !k.alt) {
            if (k.vk == 'I') { n.toggleAttr(A_ITALIC); return; }
            if (k.vk == 'N') { n.setAttr(A_BOLD | A_UNDER | A_ITALIC, false); return; }
        }
        if (k.vk == VK_TAB || k.vk == VK_RETURN) eatChar = true;
        noteEditKey(n, k, textRows());
    }

    // ------------------------------------------------------------ search / go to
    void notFound(const std::u32string& v) {
        Editor& e = E();
        if (!e.find.error.empty()) {
            msg = U("Search pattern not valid: ") + e.find.error;
            A.beep();
        } else say(U("Search ended.  \"") + v + U("\" not found."));
    }
    void searchPrompt() {
        ask(U("Search for: "), E().find.text, [this](const std::u32string& v) {
            if (v.empty()) return;
            if (!findText(v, false, false, false)) notFound(v);
            else say(U("Found.  Shift+F6 searches again."));
        });
    }
    void replacePrompt() {
        if (isView(E())) {
            viewMsg();
            return;
        }
        ask(U("Search for: "), E().find.text, [this](const std::u32string& v) {
            if (v.empty()) return;
            ask(U("Replace with: "), E().find.repl, [this, v](const std::u32string& r) {
                Editor& e = E();
                e.find.text = v;
                e.find.repl = r;
                e.find.matchCase = e.find.wholeWord = e.find.backward = false;
                replaceLoop([this](int n) {
                                if (!E().find.error.empty()) notFound(U(""));
                                else say(U("Search ended.  ") + itou(n) + U(" replaced."));
                            },
                            "Replace?  Y=Yes  N=No (search again)  A=All  Esc=Cancel ");
            });
        });
    }
    void gotoPrompt() {
        ask(U("Go to page: "), U(""), [this](const std::u32string& v0) {
            Editor& e = E();
            std::u32string v;
            for (char32_t c : v0)
                if (c != U' ') v += c;
            if (v.empty()) return;
            bool line = upc(v[0]) == U'L' || !wrapOn(e);
            if (upc(v[0]) == U'L' || upc(v[0]) == U'P') v.erase(0, 1);
            long n = std::strtol(toUtf8(v).c_str(), nullptr, 10);
            if (n < 1) {
                error("Page number not valid.");
                return;
            }
            e.ensureLayout();
            if (!line) {
                if (n > e.lay.pages()) {
                    error("The document does not have that many pages.");
                    n = e.lay.pages();
                }
                e.moveTo(e.lay.posAt(*e.doc, e.lay.firstLineOfPage((int)n), 0), false);
            } else if (!wrapOn(e)) {
                e.moveTo(Pos{std::min((int)n - 1, (int)e.doc->paras.size() - 1), 0}, false);
            } else {
                int cnt = 0, li = 0;
                for (int i = 0; i < (int)e.lay.lines.size(); ++i)
                    if (e.lay.lines[i].kind == LK_TEXT) {
                        li = i;
                        if (++cnt == n) break;
                    }
                e.moveTo(e.lay.posAt(*e.doc, li, 0), false);
            }
        });
    }

    // ------------------------------------------------------------ spell / thesaurus
    void spellFrom(Pos from) {
        if (!spellAvailable()) {
            error("Spell is not available: the Windows spelling checker could not be started.");
            return;
        }
        Pos a, b;
        if (!nextMisspelling(from, a, b, spellWord, spellSugg)) {
            spellOn = false;
            E().endSel();
            say(U("Spell complete.  No more words not found."));
            return;
        }
        Editor& e = E();
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        spellOn = true;
        std::u32string word = spellWord;
        std::vector<std::u32string> sugg = spellSugg;
        askKey(U("Type number to replace; I=Ignore  A=Add  Enter=Next  Esc=End spell "),
               [this, a, b, word, sugg](char32_t c) {
                   Editor& e = E();
                   e.endSel();
                   spellOn = false;
                   bool view = isView(e);
                   if (c >= U'1' && c <= U'9' && (size_t)(c - U'1') < sugg.size()) {
                       if (view) {
                           viewMsg();
                           return;
                       }
                       const std::u32string& w = sugg[c - U'1'];
                       e.replaceWord(a, b, w);
                       spellFrom(Pos{a.p, a.o + (int)w.size()});
                   } else if (c == U'I') {
                       spellIgnore(word);
                       spellFrom(b);
                   } else if (c == U'A') {
                       spellAdd(word);
                       spellFrom(b);
                   } else if (c == U'\r' || c == U'N' || c == U' ') {
                       spellFrom(b);
                   } else {
                       e.moveTo(a, false);
                   }
               });
        pr.onCancel = [this, a]() {
            spellOn = false;
            E().endSel();
            E().moveTo(a, false);
            say(U("Spell ended."));
        };
    }

    void thesaurus() {
        Pos a, b;
        thesLines.clear();
        if (!thesAvailable()) {
            error("The thesaurus is not available.");
            return;
        }
        if (!synonyms(a, b, thesHead, thesWords, &thesLines)) {
            error("No synonyms found for the word at the cursor.");
            return;
        }
        if (thesWords.size() > 35) thesWords.resize(35);
        thesOn = true;
        askKey(U("Type the number or letter of a synonym to replace the word; Esc=Cancel "), [this, a, b](char32_t c) {
            thesOn = false;
            int i = -1;
            if (c >= U'1' && c <= U'9') i = c - U'1';
            else if (c >= U'A' && c <= U'Z') i = 9 + (c - U'A');
            if (i >= 0 && i < (int)thesWords.size()) {
                if (isView(E())) {
                    viewMsg();
                    return;
                }
                E().replaceWord(a, b, thesWords[i]);
                say(U("Word replaced with \"") + thesWords[i] + U("\"."));
            }
        });
        pr.onCancel = [this]() { thesOn = false; };
    }
};

}  // namespace

Theme* makeDWTheme(App& a) { return new DWTheme(a); }
