// mm.cpp - MultiMate Advantage II look (Ashton-Tate, 1985-86)
//
// MultiMate was written to make an IBM PC behave like a Wang word-processing station: a
// numbered Main Menu, a Document Summary Screen for every new document, and an edit screen
// with a status line and a "format line" (the ruler, tabs shown as arrows and the right
// margin as the return symbol) at the top.  Text is laid out page by page; PgUp/PgDn move a
// page at a time.  Delete, Move and Copy are Wang style: press the key, highlight with the
// cursor keys ("Delete What?"), press the key again, then for Move/Copy go to the place and
// press it once more ("To Where?").
#include <map>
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

struct MMScheme {
    const char* name;
    uint8_t text, bold, under, ital, boldUnder, sel, status, statusHi, format, title, num, field, dim, msg, frame;
};
const MMScheme kMM[] = {
    {"Color", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTCYAN, BLACK), AT(LIGHTGREEN, BLACK), AT(YELLOW, BLACK),
     AT(BLACK, LIGHTGRAY), AT(BLACK, CYAN), AT(WHITE, CYAN), AT(YELLOW, BLACK), AT(WHITE, BLUE), AT(YELLOW, BLACK),
     AT(BLACK, LIGHTGRAY), AT(DARKGRAY, BLACK), AT(LIGHTRED, BLACK), AT(CYAN, BLACK)},
    {"Blue", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(LIGHTGREEN, BLUE), AT(YELLOW, BLUE),
     AT(BLUE, LIGHTGRAY), AT(BLACK, CYAN), AT(WHITE, CYAN), AT(YELLOW, BLUE), AT(BLUE, LIGHTGRAY), AT(YELLOW, BLUE),
     AT(BLACK, LIGHTGRAY), AT(CYAN, BLUE), AT(LIGHTRED, BLUE), AT(LIGHTCYAN, BLUE)},
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY),
     AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(DARKGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK)},
};
const int kNumMM = (int)(sizeof kMM / sizeof kMM[0]);

struct Summary {
    std::u32string author, addressee, oper, key1, key2, com1, com2, com3;
    std::u32string created, modified;
    long keysTotal = 0, keysSession = 0;
    bool filled = false;
};

struct FField {
    std::u32string label, val;
    int lx, ly, fx, w;
};
struct Form {
    std::u32string title;
    std::vector<FField> f;
    std::vector<std::u32string> notes;
    std::vector<std::pair<int, std::u32string>> extra;  // static text (row, text)
    int cur = 0, icur = 0;
    bool fresh = true;
    bool docPrompt = false;   // field 1 = document: Up/Down recent, S-F1 directory
    int recentIdx = -1;
    std::function<void()> done, cancel;
};

struct Menu {
    std::u32string title;
    std::vector<std::u32string> items;  // "1)  Edit an Old Document"
    std::function<void(int)> pick;      // 1-based item number
    std::function<void()> back;
    std::u32string sel;
};

const char* kHelp[][22] = {
    {"EDITING KEYS  (page 1 of 4)",
     "",
     "  F1      Go To Page                     Ins       Insert / Strikeover",
     "  F2      Undo *       S-F2  Redo *      Del       Delete What? ... Del",
     "  F3      Center line                    C-Enter   Page break",
     "  S-F3    Flush right *   A-F3 Justify * PgUp/PgDn Previous / next page",
     "  F4      Indent to next tab stop        C-Home    Top of document",
     "  S-F4    Remove one tab of indent       C-End     End of document",
     "  F5      Library - read a document in   Home/End  Start / end of line",
     "  S-F5    Document Summary Screen        C-Left/C-Right  Word left / right",
     "  F6      Search          S-F6  Replace (also A-F6)",
     "  F7      Move What? ... To Where?       S-F7  External copy (to a document)",
     "  F8      Copy What? ... To Where?",
     "  F9      Format line: tabs and margin   S-F9  Page length, tab spacing",
     "  F10     Save document, go to Main Menu S-F10 Save and continue",
     "  A-F10   Save under a new name *        C-F10 Close document (abandon)",
     "  Alt-Z   Bold    Alt-U / Alt-minus  Underline    Alt-I  Italic *",
     "  C-F1    Spell check from cursor        C-F2  Thesaurus *",
     "  Alt-P   Print Document / PDF           Alt-N Next document in memory *",
     "  Esc     Cancel a function; at rest, return to the Main Menu",
     "  A-F4    Footnote (F10 when done)       * RetroWrite extra",
     nullptr},
    {"HEADERS, MERGE, KEY PROCEDURES  (page 2 of 4)",
     "",
     "  C-F9    Header / Footer: H header, F footer (typed on a screen of their",
     "          own; # prints the page number, ## the number of pages),",
     "          P page number position and first number, S skip the first page",
     "  Alt-M   Merge field: a name gives \xAB" "Name\xBB, a number n gives ^Fn^ (column n)",
     "          Main Menu 5, Merge Print Utility: document + data file (.CSV",
     "          .TXT .XLSX, a table in a document) to a new document or printer",
     "  Alt-L   Learn a key procedure (name it; Alt-L again ends learning)",
     "  Alt-K   Execute a key procedure (Up/Down at the prompt list them)",
     "  S-F5    Document Summary Screen: also Total Words and a Word Goal",
     "  Alt-W   Word count *          Alt-Y  Paragraph style (title, heading) *",
     "  Alt-O   Outline of the headings *",
     "  Alt-R   Redline *: T on/off, N/P next/previous, A/R accept/reject,",
     "          Y/X accept/reject all, C compare with an older document",
     "  Alt-C   Comment * (new, or revise the one at the cursor); its text",
     "          shows on the bottom line when the cursor is on it",
     "  Main Menu 8, Other Utilities 7: Edit System Defaults - timed backup,",
     "          .BAK copies, spell check as you type, operator name",
     nullptr},
    {"HIGHLIGHTING, DOCUMENTS AND MENUS  (page 3 of 4)",
     "",
     "  Delete, Move, Copy and External copy work the Wang way: press the key and",
     "  MultiMate asks \"Delete What?\".  Highlight the text with the cursor keys,",
     "  or type a character to extend the highlight to it, or press RETURN to",
     "  extend it to the end of the paragraph.  Press the key again to finish.",
     "  Move and Copy then ask \"To Where?\": go there and press the key once more.",
     "  Esc cancels at any point.  Text already highlighted with Shift+arrows is",
     "  used straight away.",
     "",
     "  On screen:  \x1A tab   \xAE end of paragraph   - - - end of page   ===== page break",
     "  The format line under the status line shows tab stops (\x1A, D decimal;",
     "  R right / C centre are RetroWrite extras) and the right margin (\xAE).",
     "  F9 edits it: Tab sets \x1A, D R C, Space clears, M margin; RETURN accepts.",
     "  Documents stay in memory when you return to the Main Menu (F10 or Esc);",
     "  Esc at the Main Menu resumes editing.  Alt-N steps through them.",
     "  A document name without an extension is stored as NAME.RTF so that bold",
     "  and underline are kept; give .TXT to write plain text.",
     nullptr},
    {"RETROWRITE KEYS  (page 4 of 4)",
     "",
     "  Shift+arrows      highlight text (Windows style)",
     "  Shift-Del         cut to the Windows clipboard",
     "  Ctrl-Ins          copy to the Windows clipboard",
     "  Shift-Ins         paste from the Windows clipboard",
     "  Ctrl-Z / Ctrl-Y   undo / redo",
     "  Ctrl-Shift-T      next look        Ctrl-Shift-L  choose a look",
     "  Alt-Enter         full screen",
     "",
     "  Main Menu 8 (Other Utilities) changes the screen colours, the default",
     "  drive and path, and runs DOS commands.",
     "",
     "  Spelling uses the Windows spell checker; the thesaurus is built in.",
     "  Plain text files show their encoding and line ends on the status line.",
     nullptr},
};
const int kHelpPages = (int)(sizeof kHelp / sizeof kHelp[0]);

class MMTheme : public LookBase {
public:
    explicit MMTheme(App& a) : LookBase(a) {}
    const wchar_t* name() const override { return L"MultiMate Advantage II"; }

    void onActivate() override {
        pr = Prompt{};
        panel.clear();
        op = OP_NONE;
        fmtEdit = false;
        note.ed.reset();
        Editor& e = E();
        if (e.doc->empty() && !e.doc->dirty && e.doc->path.empty() && A.eds.size() == 1) mainMenu();
        else scr = S_EDIT;
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        checkMenu();
        const MMScheme& C = sch();
        s.clear(C.text);
        s.curOn = false;
        ox = std::max(0, (W - 80) / 2);
        oy = std::max(0, (H - 25) / 2);
        switch (scr) {
            case S_EDIT: drawEdit(s); break;
            case S_MENU: drawMenu(s); break;
            case S_FORM: drawForm(s); break;
            case S_DIR: drawDir(s); break;
            case S_HELP: drawHelp(s); break;
            case S_QUEUE: drawQueue(s); break;
        }
        if (pr.type != Prompt::NONE && scr != S_EDIT) {
            s.fill(0, H - 1, W, 1, U' ', C.status);
            drawPrompt(s, 1, H - 1, C.status, C.status);
        }
    }

    // ============================================================ input
    void onKey(const Key& k) override {
        checkMenu();
        if (promptKey(k)) return;
        eatChar = false;
        hadMsg = !msg.empty();
        msg.clear();
        if (scr == S_EDIT && note && pr.type == Prompt::NONE) {
            noteKey(k);
            return;
        }
        if (k.alt && !k.ctrl && k.vk == FK(1)) {  // help from anywhere
            showHelp();
            eatChar = true;
            return;
        }
        switch (scr) {
            case S_EDIT: editKey(k); break;
            case S_MENU: menuKey(k); break;
            case S_FORM: formKey(k); break;
            case S_DIR: dirKey(k); break;
            case S_HELP: helpKey(k); break;
            case S_QUEUE:
                scr = queueBack;
                eatChar = true;
                break;
        }
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        switch (scr) {
            case S_EDIT:
                if (note) note.ed->typeChar(c);
                else if (fmtEdit) fmtChar(c);
                else editChar(c);
                break;
            case S_MENU:
                if (c >= U'0' && c <= U'9') menu.sel = std::u32string(1, c);
                break;
            case S_FORM: formChar(c); break;
            default: break;
        }
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (scr != S_EDIT || pr.type != Prompt::NONE || op != OP_NONE || fmtEdit) return;
        Editor& e = note ? *note.ed : E();
        if (y < 2 || y >= 2 + textRows) return;
        Pos p = posAt(e, 0, 2, x, y);
        if (ev == ME_DOWN) {
            e.endSel();
            e.moveTo(p, false);
            dragging = true;
        } else if (ev == ME_MOVE && dragging) {
            e.moveTo(p, true);
        } else if (ev == ME_UP) {
            dragging = false;
        }
    }
    void onWheel(int lines) override {
        if (scr != S_EDIT || fmtEdit) return;
        Editor& e = note ? *note.ed : E();
        e.ensureLayout();
        e.top = std::clamp(e.top + lines, 0, std::max(0, (int)e.lay.lines.size() - 1));
        noScroll = true;
    }

protected:
    bool busy() const override { return scr != S_EDIT || op != OP_NONE || !panel.empty() || fmtEdit || (bool)note; }
    std::u32string saveQuestion(Editor& e) override {
        return U("Document ") + docName(e) + U(" has been changed.  Save it? (Y/N, Esc cancels) ");
    }

private:
    enum Scr { S_EDIT, S_MENU, S_FORM, S_DIR, S_HELP, S_QUEUE } scr = S_MENU;
    enum Op { OP_NONE, OP_DEL, OP_MOVE, OP_COPY, OP_EXT } op = OP_NONE;
    int opPhase = 0;  // 0 = "... What?", 1 = "To Where?"
    Menu menu;
    Form form;
    bool mainShown = false;
    const Document* mDoc = nullptr;
    std::wstring mPath;
    int mVer = 0;
    int ox = 0, oy = 0;
    int textRows = 21;
    bool dragging = false;
    bool hadMsg = false;
    std::vector<std::u32string> panel;  // spell / thesaurus box above the prompt line
    std::map<const Document*, Summary> sums;
    // directory
    std::vector<DirEntry> dir;
    std::wstring dirPath;
    int dirSel = 0, dirTop = 0;
    Scr dirBack = S_FORM;
    std::function<void(const std::wstring&)> dirPick;
    // help
    int helpPage = 0;
    Scr helpBack = S_EDIT, queueBack = S_MENU;
    // format line editing (F9)
    bool fmtEdit = false;
    int fmtCol = 0, fmtRight = 0;      // cursor column, right margin column (from the cell edge)
    std::vector<TabStop> fmtWork;
    NoteEd note;                        // footnote being typed (Alt-F4)

    const MMScheme& sch() const { return kMM[std::clamp(A.opt("mm.color", 0), 0, kNumMM - 1)]; }
    Summary& sum(const Editor& e) { return sums[e.doc.get()]; }

    // ------------------------------------------------------------ helpers
    static std::u32string trim(const std::u32string& s) {
        size_t a = s.find_first_not_of(U' '), b = s.find_last_not_of(U' ');
        return a == std::u32string::npos ? U"" : s.substr(a, b - a + 1);
    }
    static std::u32string pad(std::u32string s, int w) {
        if ((int)s.size() < w) s.append(w - s.size(), U' ');
        return s;
    }
    static std::u32string num(long long v, int w) {
        std::u32string t = itou(v);
        if ((int)t.size() < w) t.insert(0, w - t.size(), U' ');
        return t;
    }
    std::u32string today() { return fromW(A.dateTime(true, false)); }
    std::u32string fileDate(const std::wstring& path) {
        auto v = listDir(dirOf(path), fileNameOf(path));
        if (v.empty()) return U"";
        std::u32string t = fmtFileTime(v[0].mtime, false);
        size_t cut = t.find(U"  ");
        return cut == std::u32string::npos ? t : t.substr(0, cut);
    }
    // directory + name typed on the prompt screens -> full path (no extension: .rtf)
    std::wstring resolveDoc(const std::u32string& path, const std::u32string& name) {
        std::u32string n = trim(name);
        if (n.empty()) return L"";
        std::wstring d = toW(n);
        std::wstring full;
        if (d.find(L':') != std::wstring::npos || d[0] == L'\\' || d[0] == L'/') full = d;
        else {
            std::wstring p = toW(trim(path));
            if (p.empty()) p = A.cwd();
            if (p.back() != L'\\' && p.back() != L'/') p += L'\\';
            full = p + d;
        }
        if (extOf(full).empty() && !fileExists(full)) full += L".rtf";
        return A.fullPath(full);
    }
    int openIndex(const std::wstring& path) {
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (lowerW(A.eds[i]->doc->path) == lowerW(path)) return i;
        return -1;
    }
    void eraseRange(Editor& e, Pos a, Pos b) {
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        e.selSticky = false;
        e.deleteSel();
    }
    int curPage(Editor& e) {
        e.ensureLayout();
        return e.lay.lines[e.lay.lineOf(e.cur)].page;
    }
    void goPage(Editor& e, int n, bool ext = false) {
        e.ensureLayout();
        n = std::clamp(n, 1, e.lay.pages());
        int li = e.lay.firstLineOfPage(n);
        const VLine& v = e.lay.lines[li];
        e.moveTo(Pos{v.p, v.s}, ext);
        e.top = li;
        while (e.top > 0 && e.lay.lines[e.top - 1].kind != LK_TEXT) --e.top;
    }

    // ============================================================ main menu and submenus
    void mainMenu() {
        menu = Menu{};
        menu.title = U("Main Menu");
        menu.items = {U("1)  Edit an Old Document"),        U("2)  Create a New Document"),
                      U("3)  Print Document Utility"),      U("4)  Printer Queue Control"),
                      U("5)  Merge Print Utility"),         U("6)  Spell Check a Document"),
                      U("7)  Document Handling Utilities"), U("8)  Other Utilities"),
                      U("9)  Return to DOS")};
        menu.pick = [this](int n) {
            switch (n) {
                case 1:
                    docPrompt("Edit an Old Document", [this](const std::wstring& p) {
                        if (openIndex(p) < 0 && !fileExists(p)) {
                            error("Document does not exist - use Create a New Document");
                            return;
                        }
                        if (openPath(p)) enterEdit();
                    });
                    break;
                case 2:
                    docPrompt("Create a New Document", [this](const std::wstring& p) {
                        if (openIndex(p) >= 0 || fileExists(p)) {
                            error("Document already exists - use Edit an Old Document");
                            return;
                        }
                        if (!openPath(p)) return;
                        Summary& S = sum(E());
                        S = Summary{};
                        S.created = today();
                        summaryForm(true);
                    });
                    break;
                case 3: printForm(S_MENU); break;
                case 4:
                    queueBack = S_MENU;
                    scr = S_QUEUE;
                    break;
                case 5: mergeForm(); break;
                case 6:
                    docPrompt("Spell Check a Document", [this](const std::wstring& p) {
                        if (openIndex(p) < 0 && !fileExists(p)) {
                            error("Document does not exist");
                            return;
                        }
                        if (!openPath(p)) return;
                        enterEdit();
                        E().moveTo(Pos{0, 0}, false);
                        spellStep(Pos{0, 0});
                    });
                    break;
                case 7: utilMenu(); break;
                case 8: otherMenu(); break;
                case 9: exitCheck(); break;
            }
        };
        menu.back = [this]() {
            if (hasDocs()) enterEdit();
        };
        scr = S_MENU;
        mainShown = true;
        mDoc = E().doc.get();
        mPath = E().doc->path;
        mVer = E().doc->version;
    }
    // a file opened from outside (command line, Explorer, drag and drop) while the Main Menu is up
    void checkMenu() {
        if (scr != S_MENU || !mainShown || menu.title != U("Main Menu")) return;
        const Document* d = E().doc.get();
        if (d != mDoc || d->path != mPath || d->version != mVer) enterEdit();
    }
    bool hasDocs() {
        return A.eds.size() > 1 || !E().doc->empty() || E().doc->dirty || !E().doc->path.empty();
    }

    void utilMenu() {
        menu = Menu{};
        menu.title = U("Document Handling Utilities");
        menu.items = {U("1)  Copy a Document"), U("2)  Move a Document"), U("3)  Delete a Document"),
                      U("4)  Rename a Document"), U("5)  Directory of Documents")};
        menu.pick = [this](int n) {
            if (n == 1 || n == 2 || n == 4) {
                const char* t = n == 1 ? "Copy a Document" : n == 2 ? "Move a Document" : "Rename a Document";
                twoDocForm(t, n == 4 ? "New name" : "Copy to", [this, n](const std::wstring& a, const std::wstring& b) {
                    if (!fileExists(a)) return error("Source document does not exist");
                    if (fileExists(b)) return error("Target document already exists");
                    bool ok = n == 1 ? copyFileW(a, b) : renameFileW(a, b);
                    if (!ok) return error("The operation failed");
                    if (n != 1) {
                        int i = openIndex(a);
                        if (i >= 0) A.eds[i]->doc->path = b;
                    }
                    utilMenu();
                    say(U(n == 1 ? "Document copied" : n == 2 ? "Document moved" : "Document renamed"));
                });
            } else if (n == 3) {
                docPrompt("Delete a Document", [this](const std::wstring& p) {
                    if (!fileExists(p)) return error("Document does not exist");
                    askYN(U("Delete ") + fromW(p) + U("? (Y/N) "), [this, p](bool y) {
                        if (!y) return;
                        if (deleteFileW(p)) {
                            utilMenu();
                            say(U("Document deleted"));
                        } else
                            error("Could not delete the document");
                    });
                });
                form.cancel = [this]() { utilMenu(); };
            } else if (n == 5) {
                showDir(A.cwd(), S_MENU, [this](const std::wstring& p) {
                    if (openPath(p)) enterEdit();
                });
            }
        };
        menu.back = [this]() { mainMenu(); };
        scr = S_MENU;
    }

    void otherMenu() {
        menu = Menu{};
        menu.title = U("Other Utilities");
        menu.items = {U("1)  Change Default Drive and Path"), U("2)  Screen Colors"),
                      U("3)  Save a Document as PDF"),       U("4)  Run a DOS Command"),
                      U("5)  Switch RetroWrite Look"),       U("6)  Printer Setup"),
                      U("7)  Edit System Defaults")};
        menu.pick = [this](int n) {
            switch (n) {
                case 1:
                    ask(U("New default drive and path: "), fromW(A.cwd()), [this](const std::u32string& v) {
                        std::wstring p = A.fullPath(toW(trim(v)));
                        if (!isDir(p)) return error("No such directory");
                        A.setCwd(p);
                        say(U("Default path is now ") + fromW(A.cwd()));
                    });
                    break;
                case 2: {
                    int c = (A.opt("mm.color", 0) + 1) % kNumMM;
                    A.setOpt("mm.color", c);
                    say(U("Screen colors: ") + U(kMM[c].name));
                    break;
                }
                case 3:
                    if (!hasDocs()) return error("No document in memory");
                    askFile(U("PDF file name: "), [this](const std::wstring& p) {
                        std::wstring path = p;
                        if (extOf(path).empty()) path += L".pdf";
                        if (pdfTo(path)) say(U("Saved ") + fromW(path));
                    }, fromW(stemPdf(E())));
                    break;
                case 4:
                    ask(U("DOS command: "), U(""), [this](const std::u32string& v) {
                        if (!trim(v).empty()) A.runCommand(toW(v));
                    });
                    break;
                case 5: nextLook(); break;
                case 6: A.printerSetup(); break;
                case 7: defaultsForm(); break;
            }
        };
        menu.back = [this]() { mainMenu(); };
        scr = S_MENU;
    }
    std::wstring stemPdf(Editor& e) {
        if (e.doc->path.empty()) return L"NONAME.pdf";
        std::wstring p = e.doc->path;
        std::wstring ext = extOf(p);
        return p.substr(0, p.size() - ext.size()) + L".pdf";
    }

    void drawFrame(Screen& s) {
        const MMScheme& C = sch();
        s.box(ox, oy, std::min(W, 80), std::min(H, 24), C.frame, true);
    }

    void drawMenu(Screen& s) {
        const MMScheme& C = sch();
        drawFrame(s);
        std::u32string t = U(" MultiMate Advantage II ");
        s.text(ox + 2, oy, t, C.bold);
        std::u32string dt = U(" ") + fromW(A.dateTime(true, true)) + U(" ");
        s.text(ox + 78 - (int)dt.size(), oy, dt, C.bold);
        std::u32string title = U(" ") + menu.title + U(" ");
        s.text(ox + (80 - (int)title.size()) / 2, oy + 2, title, C.title);
        int y = oy + 5;
        if (menu.items.size() < 7) y += 1;
        for (auto& it : menu.items) {
            s.text(ox + 22, y, it.substr(0, 2), C.num);
            s.text(ox + 24, y, it.substr(2), C.text);
            ++y;
        }
        y += 2;
        std::u32string q = U("Enter Number of Your Selection: ");
        int qx = ox + 18;
        s.text(qx, y, q, C.bold);
        s.text(qx + (int)q.size(), y, pad(menu.sel, 1), C.field);
        if (pr.type == Prompt::NONE) {
            s.curOn = true;
            s.curX = qx + (int)q.size();
            s.curY = y;
            s.curBlock = false;
        }
        y += 2;
        if (menu.title == U("Main Menu") && hasDocs()) {
            std::u32string d = U("Documents in memory: ");
            for (int i = 0; i < (int)A.eds.size(); ++i) {
                d += docName(*A.eds[i]);
                if (A.eds[i]->doc->dirty) d += U("*");
                d += U("  ");
            }
            s.text(ox + 3, y, d, C.dim, 74);
            ++y;
            s.text(ox + 3, y, U("Esc resumes editing ") + docName(E()), C.dim, 74);
        } else if (menu.title != U("Main Menu")) {
            s.text(ox + 3, y, U("Esc returns to the Main Menu"), C.dim, 74);
        }
        if (!msg.empty()) s.text(ox + 3, oy + 21, fitMsg(msg, 74), C.msg, 74);
        s.text(ox + 3, oy + 22, U("Type the number, then RETURN or F10.   Alt-F1 Help"), C.text);
        if (oy + 24 < H) s.text(ox + 2, oy + 24, U("Copyright 1982-1986 Ashton-Tate.  RetroWrite recreation."), C.dim);
    }

    void menuKey(const Key& k) {
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            if (menu.back) {
                auto b = menu.back;
                b();
            }
            return;
        }
        if (k.vk == VK_BACK) {
            menu.sel.clear();
            return;
        }
        if ((k.vk == VK_RETURN || k.vk == FK(10)) && !menu.sel.empty()) {
            eatChar = true;
            int n = (int)(menu.sel[0] - U'0');
            menu.sel.clear();
            if (n >= 1 && n <= (int)menu.items.size()) {
                auto p = menu.pick;
                p(n);
            } else
                error("Invalid selection");
            return;
        }
        if (k.vk == FK(1) && k.shift) showHelp();
    }

    // ============================================================ forms (prompt screens)
    void docPrompt(const char* title, std::function<void(const std::wstring&)> go, const std::u32string& def = U"") {
        Scr back = scr;
        form = Form{};
        form.title = U(title);
        form.f.push_back(FField{U("Drive:\\Path"), fromW(A.cwd()), 12, 7, 28, 48});
        form.f.push_back(FField{U("Document"), def, 12, 9, 28, 40});
        form.cur = 1;
        form.icur = (int)def.size();
        form.docPrompt = true;
        form.notes = {U("Press F10 to continue, ESC to return to the previous menu."),
                      U("S-F1 displays a directory of documents; Up/Down recall recent documents.")};
        form.done = [this, go]() {
            std::wstring p = resolveDoc(form.f[0].val, form.f[1].val);
            if (p.empty()) return error("Please enter a document name");
            go(p);
        };
        form.cancel = [this, back]() {
            if (back == S_EDIT) scr = S_EDIT;
            else mainMenu();
        };
        scr = S_FORM;
    }

    void twoDocForm(const char* title, const char* second, std::function<void(const std::wstring&, const std::wstring&)> go) {
        form = Form{};
        form.title = U(title);
        form.f.push_back(FField{U("Drive:\\Path"), fromW(A.cwd()), 12, 7, 28, 48});
        form.f.push_back(FField{U("Document"), U(""), 12, 9, 28, 40});
        form.f.push_back(FField{U(second), U(""), 12, 11, 28, 48});
        form.cur = 1;
        form.icur = 0;
        form.docPrompt = true;
        form.notes = {U("Press F10 to continue, ESC to return to the previous menu."),
                      U("The target may be a name, or a drive and path ending in \\.")};
        form.done = [this, go]() {
            std::wstring a = resolveDoc(form.f[0].val, form.f[1].val);
            std::u32string t = trim(form.f[2].val);
            if (a.empty() || t.empty()) return error("Please fill in both documents");
            std::wstring b = toW(t);
            if (b.back() == L'\\' || b.back() == L'/' || isDir(A.fullPath(b))) {
                if (b.back() != L'\\' && b.back() != L'/') b += L'\\';
                b += fileNameOf(a);
            }
            b = resolveDoc(form.f[0].val, fromW(b));
            go(a, b);
        };
        form.cancel = [this]() { utilMenu(); };
        scr = S_FORM;
    }

    void summaryForm(bool isNew) {
        Editor& e = E();
        Summary& S = sum(e);
        if (S.created.empty()) S.created = e.doc->path.empty() || !fileExists(e.doc->path) ? today() : fileDate(e.doc->path);
        form = Form{};
        form.title = U("Document Summary Screen");
        int fx = 32;
        form.f.push_back(FField{U("Author"), S.author, 6, 6, fx, 30});
        form.f.push_back(FField{U("Addressee"), S.addressee, 6, 7, fx, 30});
        form.f.push_back(FField{U("Operator"), S.oper, 6, 8, fx, 30});
        form.f.push_back(FField{U("Identification Key Words"), S.key1, 6, 10, fx, 40});
        form.f.push_back(FField{U(""), S.key2, 6, 11, fx, 40});
        form.f.push_back(FField{U("Comments"), S.com1, 6, 13, fx, 44});
        form.f.push_back(FField{U(""), S.com2, 6, 14, fx, 44});
        form.f.push_back(FField{U(""), S.com3, 6, 15, fx, 44});
        form.f.push_back(FField{U("Word Goal"), e.doc->wordGoal ? itou(e.doc->wordGoal) : U(""), 6, 16, fx, 6});
        form.icur = (int)S.author.size();
        e.ensureLayout();
        std::u32string mod = e.doc->path.empty() || !fileExists(e.doc->path) ? S.created : fileDate(e.doc->path);
        form.extra.push_back({4, U("     Document    ") + docName(e, true)});
        form.extra.push_back({17, U("     Creation Date      ") + pad(S.created, 14) + pad(U("Total Pages"), 26) +
                                      itou(e.lay.pages())});
        form.extra.push_back({18, U("     Modification Date  ") + pad(mod, 14) + pad(U("Total Keystrokes"), 26) +
                                      itou(S.keysTotal)});
        {
            App::WordStats ws = A.wordStats(e);
            std::u32string cl = U("     Characters ") + itou(ws.chars) + U("  Lines ") + itou(ws.lines);
            form.extra.push_back({19, pad(cl.size() > 37 ? cl.substr(0, 37) : cl, 38) + pad(U("Keystrokes Last Session"), 26) +
                                          itou(S.keysSession)});
            form.extra.push_back({16, pad(U(""), 45) + pad(U("Total Words"), 19) + itou(ws.words)});
        }
        form.notes = {U("Press F10 to continue editing, ESC to return to the Main Menu.")};
        const Document* d = e.doc.get();
        form.done = [this, d]() {
            Summary& S = sums[d];
            S.author = form.f[0].val;
            S.addressee = form.f[1].val;
            S.oper = form.f[2].val;
            S.key1 = form.f[3].val;
            S.key2 = form.f[4].val;
            S.com1 = form.f[5].val;
            S.com2 = form.f[6].val;
            S.com3 = form.f[7].val;
            S.filled = true;
            if (Document* dd = const_cast<Document*>(d))
                dd->wordGoal = std::max(0, (int)std::wcstol(toW(form.f[8].val).c_str(), nullptr, 10));
            enterEdit();
        };
        form.cancel = [this, isNew]() {
            Editor& e = E();
            if (isNew && e.doc->empty() && !e.doc->dirty && !fileExists(e.doc->path)) A.closeDoc(A.curEd);
            mainMenu();
        };
        scr = S_FORM;
    }

    // ------------------------------------------------------------ 1.7: Merge Print Utility (Main Menu 5)
    void mergeForm() {
        form = Form{};
        form.title = U("Merge Print Utility");
        std::u32string def = hasDocs() ? docName(E(), true) : U("");
        std::u32string data = hasDocs() ? fromW(mergeDataFileOf(*E().doc)) : U("");
        form.f.push_back(FField{U("Document"), def, 6, 6, 44, 33});
        form.f.push_back(FField{U("Data File (.CSV .TXT .XLSX .DOC)"), data, 6, 8, 44, 33});
        form.f.push_back(FField{U("Destination  (D)ocument  (P)rinter"), U("D"), 6, 10, 44, 1});
        form.icur = (int)def.size();
        form.notes = {U("Press F10 to merge, ESC to return to the Main Menu.  Alt-M puts a"),
                      U("merge field (\xABName\xBB, or ^F1^ for column 1) into the document.")};
        form.done = [this]() {
            std::wstring p = resolveDoc(U(""), form.f[0].val);
            if (p.empty()) return error("Please enter a document name");
            std::u32string dv = trim(form.f[1].val);
            bool printer = !form.f[2].val.empty() && upc(form.f[2].val[0]) == U'P';
            if (openIndex(p) < 0 && !fileExists(p)) return error("Document does not exist");
            if (!openPath(p)) return;
            std::wstring err;
            std::u32string m = mergeRun(A, E(), dv.empty() ? L"" : A.fullPath(toW(dv)), printer, err);
            if (!err.empty()) return error(err);
            enterEdit();
            say(m);
        };
        form.cancel = [this]() { mainMenu(); };
        scr = S_FORM;
    }

    // ------------------------------------------------------------ 1.7: Edit System Defaults (Other Utilities 7)
    void defaultsForm() {
        const Settings& t = A.set;
        form = Form{};
        form.title = U("Edit System Defaults");
        form.f.push_back(FField{U("Timed backup every ... minutes (0 = off)"), itou(t.backupMinutes), 6, 6, 50, 3});
        form.f.push_back(FField{U("Keep previous version as .BAK  (Y/N)"), U(t.keepBak ? "Y" : "N"), 6, 8, 50, 1});
        form.f.push_back(FField{U("Spell check as you type  (Y/N)"), U(t.liveSpell ? "Y" : "N"), 6, 10, 50, 1});
        form.f.push_back(FField{U("Operator (revisions and comments)"), fromW(t.userName), 6, 12, 50, 26});
        form.icur = (int)form.f[0].val.size();
        form.notes = {U("Press F10 to save the defaults, ESC to return without changes.")};
        form.done = [this]() {
            Settings& t = A.set;
            t.backupMinutes = std::clamp((int)std::wcstol(toW(form.f[0].val).c_str(), nullptr, 10), 0, 999);
            t.keepBak = !form.f[1].val.empty() && upc(form.f[1].val[0]) == U'Y';
            t.liveSpell = !form.f[2].val.empty() && upc(form.f[2].val[0]) == U'Y';
            std::u32string n = trim(form.f[3].val);
            if (!n.empty()) t.userName = toW(n);
            A.saveSettings();
            otherMenu();
            say(U("System defaults saved"));
        };
        form.cancel = [this]() { otherMenu(); };
        scr = S_FORM;
    }

    void printForm(Scr back) {
        form = Form{};
        form.title = U("Print Document Utility");
        std::u32string def = hasDocs() ? docName(E(), true) : U("");
        E().ensureLayout();
        form.f.push_back(FField{U("Document"), def, 6, 6, 44, 33});
        form.f.push_back(FField{U("Start Print at Page Number"), U("1"), 6, 8, 44, 4});
        form.f.push_back(FField{U("Stop Print after Page Number"), itou(E().lay.pages()), 6, 9, 44, 4});
        form.f.push_back(FField{U("Destination  (P)rinter  (F)ile"), U("P"), 6, 11, 44, 1});
        form.f.push_back(FField{U("Print to File name (PDF)"), fromW(stemPdf(E())), 6, 12, 44, 33});
        form.f.push_back(FField{U("Printer Selection  (D)efault (C)hoose"), U("C"), 6, 14, 44, 1});
        form.icur = (int)def.size();
        form.notes = {U("Press F10 to begin printing, ESC to cancel."),
                      U("Output goes to the Windows print spooler, or to a PDF file.")};
        form.done = [this, back]() {
            std::wstring p = resolveDoc(U(""), form.f[0].val);
            if (p.empty()) return error("Please enter a document name");
            int from = std::max(1, (int)std::wcstol(toW(form.f[1].val).c_str(), nullptr, 10));
            int to = std::max(0, (int)std::wcstol(toW(form.f[2].val).c_str(), nullptr, 10));
            bool file = !form.f[3].val.empty() && upc(form.f[3].val[0]) == U'F';
            bool choose = form.f[5].val.empty() || upc(form.f[5].val[0]) != U'D';
            std::wstring pdf = toW(trim(form.f[4].val));
            if (openIndex(p) < 0 && !fileExists(p)) return error("Document does not exist");
            if (!openPath(p)) return;
            if (back == S_EDIT) scr = S_EDIT;
            else mainMenu();
            if (file) {
                if (pdf.empty()) pdf = stemPdf(E());
                if (extOf(pdf).empty()) pdf += L".pdf";
                if (pdfTo(pdf)) say(U("Document printed to ") + fromW(A.fullPath(pdf)));
            } else {
                std::wstring err;
                if (!A.print(E(), from, to, choose, err)) {
                    if (!err.empty()) error(err);
                } else
                    say(U("Document sent to the printer"));
            }
        };
        form.cancel = [this, back]() {
            if (back == S_EDIT) scr = S_EDIT;
            else mainMenu();
        };
        scr = S_FORM;
    }

    void drawForm(Screen& s) {
        const MMScheme& C = sch();
        drawFrame(s);
        s.text(ox + 2, oy, U(" MultiMate Advantage II "), C.bold);
        std::u32string dt = U(" ") + fromW(A.dateTime(true, true)) + U(" ");
        s.text(ox + 78 - (int)dt.size(), oy, dt, C.bold);
        std::u32string title = U(" ") + form.title + U(" ");
        s.text(ox + (80 - (int)title.size()) / 2, oy + 2, title, C.title);
        for (auto& x : form.extra) s.text(ox + 1, oy + x.first, x.second, C.text, 78);
        for (int i = 0; i < (int)form.f.size(); ++i) {
            const FField& f = form.f[i];
            s.text(ox + f.lx, oy + f.ly, f.label, i == form.cur ? C.bold : C.text);
            int scroll = i == form.cur ? std::max(0, form.icur - f.w + 1) : 0;
            std::u32string v = f.val.substr(std::min((size_t)scroll, f.val.size()));
            s.text(ox + f.fx, oy + f.ly, pad(v, f.w).substr(0, f.w), C.field);
            if (i == form.cur && pr.type == Prompt::NONE) {
                s.curOn = true;
                s.curX = ox + f.fx + form.icur - scroll;
                s.curY = oy + f.ly;
                s.curBlock = false;
            }
        }
        int y = oy + 21;
        if (!msg.empty()) s.text(ox + 3, y - 1, fitMsg(msg, 74), C.msg, 74);
        for (auto& n : form.notes) s.text(ox + 3, y++, n, C.text, 75);
    }

    void formKey(const Key& k) {
        FField& f = form.f[form.cur];
        std::u32string& v = f.val;
        auto go = [this](int d) {
            form.cur = (form.cur + d + (int)form.f.size()) % (int)form.f.size();
            form.icur = (int)form.f[form.cur].val.size();
            form.fresh = true;
        };
        switch (k.vk) {
            case VK_ESCAPE: {
                eatChar = true;
                auto c = form.cancel;
                if (c) c();
                return;
            }
            case VK_RETURN:
                eatChar = true;
                if (form.cur + 1 < (int)form.f.size()) go(1);
                else if (form.done) {
                    auto d = form.done;
                    d();
                }
                return;
            case VK_TAB: go(k.shift ? -1 : 1); return;
            case VK_UP:
            case VK_DOWN:
                if (form.docPrompt && form.cur == 1 && !A.set.recent.empty()) {
                    int n = (int)A.set.recent.size();
                    form.recentIdx = std::clamp(form.recentIdx + (k.vk == VK_UP ? 1 : -1), -1, n - 1);
                    v = form.recentIdx < 0 ? U"" : fromW(A.set.recent[form.recentIdx]);
                    form.icur = (int)v.size();
                    form.fresh = false;
                } else
                    go(k.vk == VK_UP ? -1 : 1);
                return;
            case VK_LEFT: if (form.icur > 0) --form.icur; form.fresh = false; return;
            case VK_RIGHT: if (form.icur < (int)v.size()) ++form.icur; form.fresh = false; return;
            case VK_HOME: form.icur = 0; form.fresh = false; return;
            case VK_END: form.icur = (int)v.size(); form.fresh = false; return;
            case VK_BACK:
                if (form.icur > 0) v.erase(--form.icur, 1);
                form.fresh = false;
                return;
            case VK_DELETE:
                if (form.icur < (int)v.size()) v.erase(form.icur, 1);
                form.fresh = false;
                return;
            default: break;
        }
        if (k.vk == FK(10)) {
            eatChar = true;
            if (form.done) {
                auto d = form.done;
                d();
            }
            return;
        }
        if (k.vk == FK(1) && k.shift && form.docPrompt) {
            std::wstring p = toW(trim(form.f[0].val));
            showDir(p.empty() ? A.cwd() : A.fullPath(p), S_FORM, [this](const std::wstring& path) {
                form.f[1].val = fromW(path);
                form.cur = 1;
                form.icur = (int)form.f[1].val.size();
                scr = S_FORM;
            });
            return;
        }
        if (k.shift && k.vk == VK_INSERT) {
            std::u32string t = A.clipboardText();
            size_t nl = t.find_first_of(U"\r\n");
            if (nl != std::u32string::npos) t.resize(nl);
            v.insert(form.icur, t);
            form.icur += (int)t.size();
            eatChar = true;
        }
    }
    void formChar(char32_t c) {
        FField& f = form.f[form.cur];
        if (form.fresh && f.w <= 4) {  // short fields (page numbers, letters): typing replaces
            f.val.clear();
            form.icur = 0;
        }
        form.fresh = false;
        if ((int)f.val.size() >= 250) return;
        f.val.insert(f.val.begin() + form.icur, c);
        ++form.icur;
        if (f.w == 1 && f.val.size() > 1) {
            f.val = std::u32string(1, upc(c));
            form.icur = 1;
        }
    }

    // ============================================================ directory
    void showDir(const std::wstring& path, Scr back, std::function<void(const std::wstring&)> pick) {
        dirPath = path;
        dir = listDir(path, L"*.*");
        dir.erase(std::remove_if(dir.begin(), dir.end(), [](const DirEntry& d) { return d.name == L"." || (d.dir && d.name != L".."); }),
                  dir.end());
        std::stable_sort(dir.begin(), dir.end(), [](const DirEntry& a, const DirEntry& b) {
            if (a.dir != b.dir) return a.dir;
            return lowerW(a.name) < lowerW(b.name);
        });
        dirSel = 0;
        dirTop = 0;
        dirBack = back;
        dirPick = std::move(pick);
        scr = S_DIR;
    }
    void drawDir(Screen& s) {
        const MMScheme& C = sch();
        s.fill(0, 0, W, 1, U' ', C.status);
        s.text(1, 0, U("Directory of ") + upper(fromW(dirPath)), C.status, W - 2);
        int cols = std::max(1, W / 26), rows = H - 4;
        dirTop = std::clamp(dirTop, 0, std::max(0, (int)dir.size() - 1));
        if (dirSel < dirTop) dirTop = dirSel / cols * cols;
        while (dirSel >= dirTop + rows * cols) dirTop += cols;
        for (int i = dirTop; i < (int)dir.size() && i < dirTop + rows * cols; ++i) {
            int r = (i - dirTop) / cols, c = (i - dirTop) % cols;
            const DirEntry& d = dir[i];
            std::u32string n = d.dir ? U("<parent dir>") : fromW(d.name);
            std::u32string line = pad(n.size() > 14 ? n.substr(0, 13) + U("~") : n, 15) +
                                  (d.dir ? U("        ") : num((long long)((d.size + 1023) / 1024), 6) + U("K "));
            s.text(c * 26 + 1, 2 + r, line, i == dirSel ? C.sel : C.text);
        }
        if (dir.empty()) s.text(2, 2, U("No documents found."), C.text);
        s.fill(0, H - 1, W, 1, U' ', C.status);
        s.text(1, H - 1, U("Arrows select a document, RETURN chooses it, ESC returns"), C.status);
    }
    void dirKey(const Key& k) {
        int cols = std::max(1, W / 26), n = (int)dir.size();
        switch (k.vk) {
            case VK_ESCAPE: scr = dirBack; eatChar = true; return;
            case VK_LEFT: dirSel--; break;
            case VK_RIGHT: dirSel++; break;
            case VK_UP: dirSel -= cols; break;
            case VK_DOWN: dirSel += cols; break;
            case VK_PRIOR: dirSel -= cols * (H - 4); break;
            case VK_NEXT: dirSel += cols * (H - 4); break;
            case VK_HOME: dirSel = 0; break;
            case VK_END: dirSel = n - 1; break;
            case VK_RETURN:
            case FK(10): {
                eatChar = true;
                if (dirSel < 0 || dirSel >= n) return;
                std::wstring base = dirPath;
                if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base += L'\\';
                if (dir[dirSel].dir) {
                    std::wstring up = dirOf(dirPath.back() == L'\\' ? dirPath.substr(0, dirPath.size() - 1) : dirPath);
                    showDir(up.empty() ? dirPath : up, dirBack, dirPick);
                    return;
                }
                auto p = dirPick;
                p(base + dir[dirSel].name);
                return;
            }
            default: return;
        }
        dirSel = std::clamp(dirSel, 0, std::max(0, n - 1));
    }

    // ============================================================ help / queue
    void showHelp() {
        if (scr != S_HELP) helpBack = scr;
        helpPage = 0;
        scr = S_HELP;
    }
    void drawHelp(Screen& s) {
        const MMScheme& C = sch();
        drawFrame(s);
        s.text(ox + 2, oy, U(" MultiMate Advantage II  -  Help "), C.bold);
        const char* const* pg = kHelp[std::clamp(helpPage, 0, kHelpPages - 1)];
        std::u32string t = U(" ") + U(pg[0]) + U(" ");
        s.text(ox + (80 - (int)t.size()) / 2, oy + 1, t, C.title);
        for (int i = 1; pg[i] && i < 22; ++i) {
            std::u32string line;
            for (const char* p = pg[i]; *p; ++p) {
                unsigned char ch = (unsigned char)*p;
                line += ch == 0x1A ? (char32_t)0x2192 : ch == 0xAE ? (char32_t)0xAB : (char32_t)ch;
            }
            s.text(ox + 1, oy + 1 + i, line, C.text, 78);
        }
        s.text(ox + 3, oy + 23, U(" PgDn/PgUp next/previous page    any other key returns "), C.bold);
    }
    void helpKey(const Key& k) {
        eatChar = true;
        if (k.vk == VK_NEXT || k.vk == VK_DOWN || k.vk == VK_SPACE) {
            if (helpPage + 1 < kHelpPages) { ++helpPage; return; }
        } else if (k.vk == VK_PRIOR || k.vk == VK_UP) {
            if (helpPage > 0) --helpPage;
            return;
        }
        if (k.vk >= 0x10 && k.vk <= 0x12) return;  // Shift/Ctrl/Alt alone
        scr = helpBack;
    }

    void drawQueue(Screen& s) {
        const MMScheme& C = sch();
        drawFrame(s);
        s.text(ox + 2, oy, U(" MultiMate Advantage II "), C.bold);
        std::u32string t = U(" Printer Queue Control ");
        s.text(ox + (80 - (int)t.size()) / 2, oy + 2, t, C.title);
        s.text(ox + 4, oy + 5, U("Document                Pages     Printer             Status"), C.bold);
        s.text(ox + 4, oy + 6, U("--------------------    -----     ----------------    ----------"), C.text);
        s.text(ox + 4, oy + 8, U("The print queue is empty."), C.text);
        s.text(ox + 4, oy + 11, U("RetroWrite hands documents straight to the Windows print spooler, so"), C.text);
        s.text(ox + 4, oy + 12, U("there is nothing to hold, reorder or cancel here.  Printer: ") + fromW(A.printerName()),
               C.text, 74);
        s.text(ox + 3, oy + 22, U("Press any key to return."), C.text);
    }

    // ============================================================ edit screen
    void enterEdit() {
        scr = S_EDIT;
        op = OP_NONE;
        panel.clear();
        fmtEdit = false;
    }

    TextStyle textStyle() const {
        const MMScheme& C = sch();
        TextStyle st;
        st.text = C.text;
        st.bold = C.bold;
        st.under = C.under;
        st.ital = C.ital;
        st.boldUnder = C.boldUnder;
        st.sel = C.sel;
        st.realUnder = true;
        st.softPage = U'-';
        st.hardPage = 0x2550;
        st.pageAttr = C.dim;
        st.tabGlyph = 0x2192;
        return st;
    }

    void layoutFor(Editor& e) {
        std::wstring x = extOf(e.doc->path);
        bool code = e.doc->fmt == FMT_TXT && isCodeFile(e) && x != L".txt" && x != L".md" && x != L".log";
        setLayout(e, !code, e.doc->set.width(), code ? 8 : e.doc->set.tab, code ? 0 : e.doc->set.linesPerPage, !code);
    }

    void drawNote(Screen& s) {
        const MMScheme& C = sch();
        Editor& e = *note.ed;
        textRows = std::max(1, H - 3);
        bool showCur = pr.type == Prompt::NONE;
        drawText(s, e, 0, 2, W, textRows, textStyle(), showCur, [&](int row, int li) {
            if (li < 0) return;
            const VLine& v = e.lay.lines[li];
            if (v.kind != LK_TEXT || !v.lastOfPara) return;
            int x = e.lay.colOf(*e.doc, Pos{v.p, v.e}) - e.leftCol;
            if (x >= 0 && x < W) s.put(x, 2 + row, 0xAB, C.dim);
        });
        if (showCur) s.curBlock = e.overwrite;
        s.fill(0, 0, W, 1, U' ', C.status);
        s.text(1, 0, upper(scratchTitle(note)), C.statusHi, 22);
        s.text(24, 0, U("Line ") + num(e.cur.p + 1, 3) + U("   Col ") + num(e.lay.colOf(*e.doc, e.cur) + 1, 3), C.status);
        std::u32string modes = docName(E()) + U("  ") + (e.overwrite ? U("STRIKEOVER") : U("INSERT"));
        s.text(std::max(52, W - 1 - (int)modes.size()), 0, modes, C.status, W - 52);
        drawFormatLine(s, e, 1);
        int by = H - 1;
        s.fill(0, by, W, 1, U' ', C.text);
        if (pr.type != Prompt::NONE) drawPrompt(s, 0, by, C.bold, C.bold);
        else if (note.kind == SK_HEADER || note.kind == SK_FOOTER)
            s.text(0, by, U("Type the ") + U(note.kind == SK_HEADER ? "header" : "footer") +
                              U(".  # = page number, ## = number of pages.  F10 (or Esc) returns."), C.msg, W);
        else if (note.kind == SK_COMMENT)
            s.text(0, by, U("Type the comment (it does not print).  F10 (or Esc) returns to the document."), C.msg, W);
        else s.text(0, by, U("Type the footnote text.  F10 (or Esc) returns to the document."), C.msg, W);
    }

    // the format line: -> tab stops (D decimal, R right, C centre), << the right margin
    void drawFormatLine(Screen& s, Editor& e, int y) {
        const MMScheme& C = sch();
        e.ensureLayout();
        const Para& P = e.doc->paras[e.cur.p];
        int x0 = pieceLeft(e);
        int width = e.lp.wrap ? pieceWidth(e) : W + e.leftCol;
        int L = x0 + (e.lp.wrap ? P.indL : 0);
        int R = x0 + width - 1 - (e.lp.wrap ? P.indR : 0);
        if (fmtEdit) R = x0 + fmtRight;
        int tab = std::max(1, e.lp.tab);
        const std::vector<TabStop>* own = fmtEdit ? &fmtWork : ownStops(*e.doc, P) ? e.doc->tabsOf(P) : nullptr;
        for (int x = 0; x < W; ++x) {
            int c = x + e.leftCol;
            char32_t ch = U' ';
            if (c >= L && c < R) {
                ch = U'-';
                if (own) {
                    int k = stopKindAt(*own, c - x0);
                    if (k >= 0) ch = k == TAB_DECIMAL ? U'D' : k == TAB_RIGHT ? U'R' : k == TAB_CENTER ? U'C' : (char32_t)0x2192;
                } else if (c > L && (c - x0) % tab == 0) {
                    ch = 0x2192;
                }
            } else if (c == R && (e.lp.wrap || fmtEdit)) {
                ch = 0xAB;
            }
            bool here = fmtEdit && c == fmtCol;
            s.put(x, y, ch, here ? C.sel : C.format);
        }
        if (fmtEdit) {
            int x = fmtCol - e.leftCol;
            if (x >= 0 && x < W) {
                s.curOn = true;
                s.curX = x;
                s.curY = y;
                s.curBlock = false;
            }
        }
    }

    void drawEdit(Screen& s) {
        if (note) {
            drawNote(s);
            return;
        }
        const MMScheme& C = sch();
        Editor& e = E();
        layoutFor(e);
        e.ensureLayout();
        textRows = std::max(1, H - 3);
        const TextStyle st = textStyle();
        bool showCur = pr.type == Prompt::NONE && panel.empty() && !fmtEdit;
        std::vector<LSeg> segs;
        drawText(s, e, 0, 2, W, textRows, st, showCur, [&](int row, int li) {
            if (li < 0) return;
            const VLine& v = e.lay.lines[li];
            int y = 2 + row;
            if (v.kind == LK_HARDPAGE) {
                std::u32string t = U(" Page Break ");
                s.text((W - (int)t.size()) / 2, y, t, C.dim);
                return;
            }
            if (v.kind != LK_TEXT) return;
            e.lay.pieces(li, segs);  // table cells and newspaper columns: every piece that ends a paragraph
            for (const LSeg& sg : segs) {
                if (!sg.lastOfPara || sg.p + 1 >= (int)e.doc->paras.size()) continue;
                int x = e.lay.colOf(*e.doc, Pos{sg.p, sg.e}) - e.leftCol;
                if (x >= 0 && x < W && s.at(x, y) && s.at(x, y)->ch == U' ') s.put(x, y, 0xAB, C.dim);
            }
        });
        if (showCur) s.curBlock = e.overwrite;
        // status line
        int li = e.lay.lineOf(e.cur);
        const VLine& v = e.lay.lines[li];
        int col = e.lay.colOf(*e.doc, e.cur) + 1;
        s.fill(0, 0, W, 1, U' ', C.status);
        std::u32string nm = docName(e);
        if (e.doc->dirty) nm += U("*");
        if (A.eds.size() > 1) nm = itou(A.curEd + 1) + U(":") + nm;
        s.text(1, 0, nm, C.statusHi, 22);
        std::u32string pos = U("Page ") + num(v.page, 3) + U("   Line ") + num(v.lineInPage, 3) + U("   Col ") + num(col, 3);
        s.text(24, 0, pos, C.status);
        std::u32string modes;
        uint8_t ta = e.typingAttr;
        if (e.hasSel() && op == OP_NONE) modes += U("HIGHLIGHT  ");
        if (ta & A_BOLD) modes += U("BOLD ");
        if (ta & A_UNDER) modes += U("UNDL ");
        if (ta & A_ITALIC) modes += U("ITAL ");
        const Para& P = e.doc->paras[e.cur.p];
        if (P.align == AL_JUSTIFY) modes += U("JUST ");
        if (A.macroRecording()) modes += U("LEARN ");
        if (e.tracking()) modes += U("REDLINE ");
        modes += e.overwrite ? U("STRIKEOVER") : U("INSERT");
        if (A.capsLock()) modes += U(" CAPS");
        bool plain = e.doc->fmt == FMT_TXT;
        if (plain && W - 1 - (int)modes.size() - 2 - (int)A.encLabel(e).size() >= 54) modes = A.encLabel(e) + U("  ") + modes;
        s.text(std::max(52, W - 1 - (int)modes.size()), 0, modes, C.status, W - 52);
        // format line
        drawFormatLine(s, e, 1);
        // panel (spelling / thesaurus)
        if (!panel.empty()) {
            int n = (int)panel.size();
            int y0 = std::max(2, H - 2 - n - 1);
            s.fill(0, y0, W, n + 2, U' ', C.text);
            s.box(0, y0, W, n + 2, C.frame, true);
            for (int i = 0; i < n; ++i) s.text(2, y0 + 1 + i, panel[i], i == 0 ? C.bold : C.text, W - 4);
        }
        // bottom line: prompt / message / pending function
        int by = H - 1;
        s.fill(0, by, W, 1, U' ', C.text);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, by, C.bold, C.bold);
        } else if (fmtEdit) {
            s.text(0, by, U("Format Line:"), C.msg);
            s.text(13, by, U("Tab=") + std::u32string(1, (char32_t)0x2192) + U(" D=decimal R=right C=centre Space=clear M=margin RETURN=accept"),
                   C.dim, W - 13);
        } else if (op != OP_NONE) {
            const char* w = op == OP_DEL ? "Delete What?" : op == OP_MOVE ? "Move What?" : op == OP_COPY ? "Copy What?" : "External Copy What?";
            s.text(0, by, opPhase ? U("To Where?") : U(w), C.statusHi == C.status ? C.bold : C.msg);
            s.text(20, by, U(opPhase ? "Move the cursor, then press the key again.  Esc cancels."
                                     : "Highlight, then press the key again.  Esc cancels."),
                   C.dim);
        } else if (!msg.empty()) {
            s.text(0, by, fitMsg(msg, W), C.msg, W);
        } else {
            std::u32string cm = commentLine(e);
            if (!cm.empty()) s.text(0, by, U("Comment ") + cm, C.msg, W - 31);
            s.text(W - 30, by, U("Alt-F1 Help   F10 Save & Menu"), C.dim);
        }
    }

    // ---------------------------------------------------------------- movement
    bool moveKey(Editor& e, const Key& k, bool ext) {
        bool c = k.ctrl;
        switch (k.vk) {
            case VK_LEFT: c ? e.wordLeft(ext) : e.left(ext); return true;
            case VK_RIGHT: c ? e.wordRight(ext) : e.right(ext); return true;
            case VK_UP: e.up(ext); return true;
            case VK_DOWN: e.down(ext); return true;
            case VK_HOME: c ? e.docHome(ext) : e.lineHome(ext); return true;
            case VK_END: c ? e.docEnd(ext) : e.lineEnd(ext); return true;
            case VK_PRIOR:
                if (c) e.pageUp(textRows - 1, ext);
                else {
                    int pg = curPage(e);
                    int li = e.lay.lineOf(e.cur);
                    if (li != e.lay.firstLineOfPage(pg)) goPage(e, pg, ext);
                    else if (pg > 1) goPage(e, pg - 1, ext);
                }
                return true;
            case VK_NEXT:
                if (c) e.pageDown(textRows - 1, ext);
                else {
                    int pg = curPage(e);
                    if (pg < e.lay.pages()) goPage(e, pg + 1, ext);
                    else e.docEnd(ext);
                }
                return true;
            default: return false;
        }
    }

    // ---------------------------------------------------------------- Delete/Move/Copy What?
    int opKeyCode(Op o) const { return o == OP_DEL ? VK_DELETE : o == OP_MOVE ? FK(7) : o == OP_COPY ? FK(8) : FK(7); }
    bool isOpKey(const Key& k) const {
        if (op == OP_EXT) return k.vk == FK(7) && k.shift;
        return k.vk == opKeyCode(op) && !k.shift && !k.alt && !k.ctrl;
    }
    void startOp(Op o) {
        Editor& e = E();
        op = o;
        opPhase = 0;
        if (e.hasSel()) {  // already highlighted
            finishHighlight();
            return;
        }
        e.startSel(true);
        e.right(false);  // the character at the cursor is highlighted at once
    }
    void finishHighlight() {
        Editor& e = E();
        Pos a, b;
        e.selRange(a, b);
        if (a == b) {
            cancelOp();
            return;
        }
        if (op == OP_DEL) {
            eraseRange(e, a, b);
            op = OP_NONE;
            return;
        }
        e.endSel();
        e.cur = a;
        e.bb = a;
        e.bk = b;
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
        if (op == OP_EXT) {
            askFile(U("Copy to document: "), [this](const std::wstring& p) {
                Editor& e = E();
                std::wstring path = p;
                if (extOf(path).empty()) path += L".rtf";
                Document d;
                d.paras = e.doc->extract(e.bb, e.bk);
                if (d.paras.empty()) d.paras.resize(1);
                d.path = path;
                std::wstring err;
                if (!saveDocument(path, fmtFromExt(extOf(path)), d, err)) error(err);
                else say(U("Text copied to ") + fromW(path));
                endBlock();
            });
            pr.onCancel = [this]() { endBlock(); };
            op = OP_NONE;
            return;
        }
        opPhase = 1;
    }
    void endBlock() {
        Editor& e = E();
        e.bbSet = e.bkSet = false;
        op = OP_NONE;
    }
    void cancelOp() {
        Editor& e = E();
        if (opPhase == 0) {
            Pos a, b;
            e.selRange(a, b);
            e.endSel();
            e.cur = a;
        }
        endBlock();
    }
    void finishMove() {
        Editor& e = E();
        Pos a = e.bb, b = e.bk, dest = e.cur;
        if (op == OP_MOVE && dest > a && dest < b) {
            error("Cannot move text into itself");
            return;
        }
        Frag f = e.doc->extract(a, b);
        if (op == OP_MOVE) {
            eraseRange(e, a, b);
            if (dest >= b) {
                if (dest.p == b.p) dest = Pos{a.p, a.o + (dest.o - b.o)};
                else dest.p -= (b.p - a.p);
            }
            e.cur = e.doc->clamp(dest);
        }
        e.endSel();
        e.insertFrag(f, false);
        endBlock();
    }
    bool opKey(const Key& k) {
        Editor& e = E();
        eatChar = true;
        if (k.vk == VK_ESCAPE) {
            cancelOp();
            return true;
        }
        if (isOpKey(k)) {
            if (opPhase == 0) finishHighlight();
            else finishMove();
            return true;
        }
        if (opPhase == 0 && k.vk == VK_RETURN) {  // to the end of the paragraph
            Pos p = e.cur;
            if (p.o < (int)e.doc->paras[p.p].t.size()) p.o = (int)e.doc->paras[p.p].t.size();
            else if (p.p + 1 < (int)e.doc->paras.size()) p = Pos{p.p + 1, (int)e.doc->paras[p.p + 1].t.size()};
            e.moveTo(p, false);
            return true;
        }
        if (moveKey(e, k, false)) return true;
        eatChar = opPhase != 0;  // in phase 0 a character extends the highlight (onChar)
        if (k.vk != 0x10 && k.vk != 0x11 && k.vk != 0x12 && opPhase) A.beep();
        return true;
    }
    void opChar(char32_t c) {
        if (opPhase != 0) return;
        Editor& e = E();
        // extend the highlight to the next occurrence of the character
        Pos p = e.cur;
        for (int pi = p.p; pi < (int)e.doc->paras.size(); ++pi) {
            const auto& t = e.doc->paras[pi].t;
            for (int i = pi == p.p ? p.o : 0; i < (int)t.size(); ++i)
                if (upc(t[i].c) == upc(c) && !(pi == p.p && i < p.o)) {
                    e.moveTo(Pos{pi, i + 1}, false);
                    return;
                }
        }
        A.beep();
    }

    // ---------------------------------------------------------------- edit keys
    void editKey(const Key& k) {
        Editor& e = E();
        if (fmtEdit) {
            fmtKey(k);
            return;
        }
        if (op != OP_NONE) {
            opKey(k);
            return;
        }
        if (!panel.empty()) return;
        const bool sh = k.shift, c = k.ctrl && !k.alt, al = k.alt && !k.ctrl;
        Summary& S = sum(e);
        // Windows clipboard extras
        if (sh && !c && k.vk == VK_DELETE) { A.cut(e); eatChar = true; return; }
        if (c && k.vk == VK_INSERT) { A.copy(e); eatChar = true; return; }
        if (sh && !c && k.vk == VK_INSERT) { A.paste(e); eatChar = true; return; }
        if (moveKey(e, k, sh)) return;
        if (k.vk >= FK(1) && k.vk <= FK(10)) {
            eatChar = true;
            fkey(e, k.vk - FK(1) + 1, sh && !k.ctrl && !k.alt, c, al);
            return;
        }
        if (c) {
            switch (k.vk) {
                case 'Z': e.undo(); return;
                case 'Y': e.redo(); return;
                case VK_RETURN: e.hardPage(); ++S.keysTotal; ++S.keysSession; eatChar = true; return;
                default: return;
            }
        }
        if (al) {
            eatChar = true;
            switch (k.vk) {
                case 'Z': case 'B': e.toggleAttr(A_BOLD); return;
                case 'U': case 0xBD: e.toggleAttr(A_UNDER); return;
                case 'I': e.toggleAttr(A_ITALIC); return;
                case 'P': printForm(S_EDIT); return;
                case 'N':
                    if (A.eds.size() > 1) A.selectDoc((A.curEd + 1) % (int)A.eds.size());
                    else say(U("Only one document in memory"));
                    return;
                case 'S': spellStep(e.cur); return;
                case 'T': thesaurus(); return;
                case 'F': startNote(); return;
                case 'H': headerMenu(); return;
                case 'M':
                    ask(U("Merge field (name, or the column number of the data file): "), U(""),
                        [this](const std::u32string& v) {
                            std::u32string t = trim(v);
                            if (t.empty()) return;
                            bool num = t.find_first_not_of(U"0123456789") == std::u32string::npos;
                            E().insertFrag(num ? mergeFieldFrag(t, MSYN_WP, std::atoi(toUtf8(t).c_str()))
                                               : mergeFieldFrag(t, MSYN_WORD),
                                           false);
                        });
                    return;
                case 'L': learnKey(); return;
                case 'K': runProcedure(); return;
                case 'C': startComment(); return;
                case 'R': revisionKey(); return;
                case 'O': A.openOutline(e); return;
                case 'Y': styleKey(); return;
                case 'W': say(countLine(A, e)); return;
                default: eatChar = false; return;
            }
        }
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                if (e.hasSel()) { e.endSel(); return; }
                if (hadMsg) return;  // Esc first just clears a message
                mainMenu();
                return;
            case VK_RETURN: e.newline(); ++S.keysTotal; ++S.keysSession; eatChar = true; return;
            case VK_TAB: e.typeChar(U'\t'); ++S.keysTotal; ++S.keysSession; eatChar = true; return;
            case VK_BACK: e.backspace(); ++S.keysTotal; ++S.keysSession; return;
            case VK_DELETE:
                if (e.hasSel()) e.deleteSel();
                else startOp(OP_DEL);
                return;
            case VK_INSERT: e.overwrite = !e.overwrite; return;
            default: break;
        }
    }

    void fkey(Editor& e, int n, bool sh, bool c, bool al) {
        switch (n) {
            case 1:
                if (sh) showHelp();
                else if (c) spellStep(e.cur);
                else if (!al) ask(U("Go To Page: "), U(""), [this](const std::u32string& v) {
                    int p = (int)std::wcstol(toW(v).c_str(), nullptr, 10);
                    if (p <= 0) return error("Page number required");
                    goPage(E(), p);
                });
                return;
            case 2:
                if (c) thesaurus();
                else if (sh) E().redo();
                else E().undo();
                return;
            case 3: e.setAlign(sh ? AL_RIGHT : al ? AL_JUSTIFY : AL_CENTER); return;
            case 4:
                if (al) startNote();
                else e.indent(sh ? -e.lp.tab : e.lp.tab, 0);
                return;
            case 5:
                if (sh) summaryForm(false);
                else askFile(U("Library - read in document: "), [this](const std::wstring& p) {
                    std::wstring err;
                    if (!A.insertFile(E(), p, err)) error(err);
                });
                return;
            case 6:
                if (sh || al) replaceCmd();
                else searchCmd();
                return;
            case 7: startOp(sh ? OP_EXT : OP_MOVE); return;
            case 8: startOp(OP_COPY); return;
            case 9:
                if (sh) formatLine();
                else if (c) headerMenu();
                else startFormat();
                return;
            case 10:
                if (c) {
                    closeCurrent([this]() {
                        if (hasDocs()) say(U("Document closed"));
                        mainMenu();
                    });
                } else if (al) {
                    askFile(U("Save document as: "), [this](const std::wstring& p) {
                        std::wstring path = p;
                        if (extOf(path).empty()) path += L".rtf";
                        if (saveTo(path)) say(U("Document saved as ") + fromW(path));
                    }, docName(e, true));
                } else if (sh) {
                    saveCurrent([this]() { say(U("Document saved")); }, "Save document as: ");
                } else {
                    saveCurrent([this]() {
                        mainMenu();
                        say(U("Document ") + docName(E()) + U(" saved"));
                    }, "Save document as: ");
                }
                return;
        }
    }

    void editChar(char32_t c) {
        if (op != OP_NONE) {
            opChar(c);
            return;
        }
        if (!panel.empty()) return;
        Editor& e = E();
        e.typeChar(c);
        Summary& S = sum(e);
        ++S.keysTotal;
        ++S.keysSession;
    }

    // ---------------------------------------------------------------- search / replace
    void searchCmd() {
        Editor& e = E();
        ask(U("Search for: "), e.find.text, [this](const std::u32string& t) {
            if (t.empty()) return;
            if (!findText(t, false, false, false)) {
                if (!E().find.error.empty()) {
                    msg = U("Invalid search pattern: ") + E().find.error;
                    A.beep();
                } else say(U("Search string \"") + t + U("\" not found"));
            }
        });
    }
    void replaceCmd() {
        Editor& e = E();
        ask(U("Replace: "), e.find.text, [this](const std::u32string& t) {
            if (t.empty()) return;
            E().find.text = t;
            ask(U("With: "), E().find.repl, [this](const std::u32string& r) {
                Editor& e = E();
                e.find.repl = r;
                e.find.matchCase = false;
                e.find.wholeWord = false;
                e.find.backward = false;
                askKey(U("Replace automatically from here to the end of the document? (Y/N) "), [this](char32_t c) {
                    Editor& e = E();
                    if (c == U'Y') {
                        int n = e.replaceAll();
                        if (!e.find.error.empty()) {
                            msg = U("Invalid search pattern: ") + e.find.error;
                            A.beep();
                        } else say(itou(n) + U(" replacement(s) made"));
                    } else if (c == U'N') {
                        replaceLoop([this](int n) { say(itou(n) + U(" replacement(s) made")); },
                                    "Replace this one? (Y)es (N)o (A)ll  Esc ends ");
                    }
                });
            });
        });
    }

    // ---------------------------------------------------------------- format line (F9)
    void startFormat() {
        Editor& e = E();
        layoutFor(e);
        e.ensureLayout();
        const Para& P = e.doc->paras[e.cur.p];
        int w = e.lp.wrap ? pieceWidth(e) : 160;
        fmtWork = stopsOf(*e.doc, P, e.lp.tab, w);
        fmtRight = w - 1 - (e.lp.wrap ? P.indR : 0);
        fmtCol = e.lay.colOf(*e.doc, e.cur);
        fmtEdit = true;
    }
    void fmtKey(const Key& k) {
        Editor& e = E();
        int x0 = pieceLeft(e);
        eatChar = true;
        switch (k.vk) {
            case VK_LEFT:
                if (k.ctrl) {
                    for (auto it = fmtWork.rbegin(); it != fmtWork.rend(); ++it)
                        if (x0 + it->pos < fmtCol) {
                            fmtCol = x0 + it->pos;
                            break;
                        }
                } else fmtCol = std::max(x0, fmtCol - 1);
                break;
            case VK_RIGHT:
                if (k.ctrl) {
                    for (const TabStop& t : fmtWork)
                        if (x0 + t.pos > fmtCol) {
                            fmtCol = x0 + t.pos;
                            break;
                        }
                } else fmtCol = std::min(x0 + 250, fmtCol + 1);
                break;
            case VK_HOME: fmtCol = x0; break;
            case VK_END: fmtCol = x0 + fmtRight; break;
            case VK_TAB: fmtSet(TAB_LEFT); break;
            case VK_DELETE: setStopAt(fmtWork, fmtCol - x0, -1); break;
            case VK_BACK:
                fmtCol = std::max(x0, fmtCol - 1);
                setStopAt(fmtWork, fmtCol - x0, -1);
                break;
            case VK_RETURN:
            case FK(10): {
                fmtEdit = false;
                const Para& P = e.doc->paras[e.cur.p];
                int w = e.lp.wrap ? pieceWidth(e) : 0;
                int indR = std::max(0, w - 1 - fmtRight);
                if (e.lp.wrap && !P.table && indR != P.indR) {  // the margin: the whole document's, like F9 did
                    e.doc->set.marginR = e.doc->set.marginL + fmtRight + (int)P.indR;
                    e.doc->touch();
                }
                e.setTabStops(fmtWork, true);
                say(U("Format line changed from this paragraph on"));
                break;
            }
            case VK_ESCAPE:
                fmtEdit = false;
                say(U("Format line not changed"));
                break;
            default: eatChar = false; break;
        }
        if (fmtCol - e.leftCol >= W) e.leftCol = fmtCol - W + 8;
        if (fmtCol < e.leftCol) e.leftCol = std::max(0, fmtCol - 8);
    }
    void fmtSet(int kind) {
        Editor& e = E();
        int pos = fmtCol - pieceLeft(e);
        if (pos < 1 || pos >= fmtRight) {
            A.beep();
            return;
        }
        setStopAt(fmtWork, pos, kind);
        ++fmtCol;
    }
    void fmtChar(char32_t c) {
        Editor& e = E();
        int x0 = pieceLeft(e);
        char32_t u = upc(c);
        if (u == U'D') fmtSet(TAB_DECIMAL);
        else if (u == U'R') fmtSet(TAB_RIGHT);
        else if (u == U'C') fmtSet(TAB_CENTER);
        else if (u == U' ') {
            setStopAt(fmtWork, fmtCol - x0, -1);
            ++fmtCol;
        } else if (u == U'M') {
            int pos = fmtCol - x0;
            if (pos < 10) return A.beep();
            fmtRight = pos;
        } else A.beep();
    }

    // ---------------------------------------------------------------- 1.7: header, footer, page numbers (Ctrl-F9)
    void headerMenu() {
        Editor& e = E();
        const DocSettings& d = e.doc->set;
        askKey(U("Header/Footer: H=Header F=Footer P=Page numbers (") + itou(d.pageNumPos) + U(") S=Skip first page (") +
                   U(d.hfSkipFirst ? "Y" : "N") + U(") "),
               [this](char32_t c) {
                   Editor& e = E();
                   if (c == U'H' || c == U'F') {
                       scratchOpen(note, e, c == U'H' ? SK_HEADER : SK_FOOTER, 0, U'#');
                       say(U(c == U'H' ? "Header" : "Footer") + U(" - # prints the page number"));
                   } else if (c == U'P') {
                       askKey(U("Page number: 0 none  1 2 3 top left/centre/right  5 6 7 bottom  4 8 alternating "),
                              [this](char32_t c) {
                                  if (c < U'0' || c > U'8') return;
                                  int pos = (int)(c - U'0');
                                  Editor& e = E();
                                  if (!pos) {
                                      e.setPageNumbers(0, e.doc->set.pageNumStart, e.doc->set.pageNumFmt);
                                      say(U("No page numbers"));
                                      return;
                                  }
                                  ask(U("Starting page number: "), itou(e.doc->set.pageNumStart),
                                      [this, pos](const std::u32string& v) {
                                          Editor& e = E();
                                          int st = std::max(1, (int)std::wcstol(toW(v).c_str(), nullptr, 10));
                                          e.setPageNumbers(pos, st, e.doc->set.pageNumFmt);
                                          say(U("Page numbers set"));
                                      });
                              });
                   } else if (c == U'S') {
                       e.setSkipFirstPage(!e.doc->set.hfSkipFirst);
                       say(e.doc->set.hfSkipFirst ? U("First page: no header, footer or page number")
                                                  : U("First page: header, footer and page number print"));
                   }
               });
    }

    // ---------------------------------------------------------------- 1.7: key procedures (Alt-L learn, Alt-K run)
    std::u32string lastProc = U"A";
    void learnKey() {
        if (A.macroRecording()) {
            A.macroStop();
            say(U("Key procedure ") + lastProc + U(" saved.  Alt-K runs it"));
            return;
        }
        ask(U("Learn key procedure - name (a letter, digit or word): "), lastProc, [this](const std::u32string& v) {
            std::u32string n = upper(trim(v));
            if (n.empty()) return;
            lastProc = n;
            A.macroRecord(n);
            say(U("Learning ") + n + U(" - type the keystrokes, then Alt-L"));
        });
    }
    void runProcedure() {
        if (A.macroRecording()) return error("Finish learning first (Alt-L)");
        ask(U("Execute key procedure (Up/Down lists them): "), lastProc, [this](const std::u32string& v) {
            std::u32string n = upper(trim(v));
            if (n.empty()) return;
            lastProc = n;
            if (!A.macroPlay(n)) error(toW(U("Key procedure ") + n + U(" does not exist")));
        });
        auto names = std::make_shared<std::vector<std::u32string>>(A.macroNames());
        auto idx = std::make_shared<int>(-1);
        pr.onArrow = [this, names, idx](int d) {
            int n = (int)names->size();
            if (!n) return;
            *idx = *idx < 0 ? (d > 0 ? 0 : n - 1) : (*idx + (d > 0 ? 1 : n - 1)) % n;
            pr.input = (*names)[*idx];
            pr.icur = (int)pr.input.size();
            pr.fresh = false;
        };
    }

    // ---------------------------------------------------------------- 1.7: comments and revisions (Alt-C, Alt-R)
    void startComment() {
        Editor& e = E();
        int id = e.commentAt();
        scratchOpen(note, e, SK_COMMENT, id, U'#');
        say(U(id ? "Revise comment" : "Comment"));
    }
    void revisionKey() {
        Editor& e = E();
        askKey(U("Redline ") + U(e.tracking() ? "(on)" : "(off)") +
                   U(": T toggle  N next  P prev  A accept  R reject  Y/X all  C compare  L list "),
               [this](char32_t c) {
                   Editor& e = E();
                   switch (c) {
                       case U'T':
                           e.setTracking(!e.tracking());
                           say(e.tracking() ? U("Redline on - changes are marked") : U("Redline off"));
                           break;
                       case U'N':
                       case U'P':
                           if (!e.nextRevision(c == U'N' ? 1 : -1)) say(U("No more revisions"));
                           break;
                       case U'A':
                       case U'R':
                       case U'Y':
                       case U'X': {
                           bool all = c == U'Y' || c == U'X', acc = c == U'A' || c == U'Y';
                           int n = acc ? e.acceptRevisions(all) : e.rejectRevisions(all);
                           say(n ? itou(n) + U(acc ? " revision(s) accepted" : " revision(s) rejected")
                                 : U("No revision here - N goes to the next one"));
                           break;
                       }
                       case U'C':
                           askFile(U("Compare with (older) document: "), [this](const std::wstring& p) {
                               std::wstring err;
                               std::u32string m = compareRun(A, E(), p, err);
                               if (!err.empty()) error(err);
                               else say(m);
                           });
                           break;
                       case U'L': A.openRevisions(e); break;
                   }
               });
    }
    void styleKey() {
        askKey(U("Paragraph style: N normal  T title  1-4 heading  Q quotation  O outline "), [this](char32_t c) {
            Editor& e = E();
            if (c == U'O') return A.openOutline(e);
            int st = styleByKey(c);
            if (st < 0) return;
            e.setStyle(st);
            say(U("Style ") + e.doc->styles[st].name);
        });
    }

    // ---------------------------------------------------------------- footnotes (Alt-F4)
    void startNote() {
        Editor& e = E();
        int id = e.footnoteAt();
        noteOpen(note, e, id);
        say(U(id ? "Revise footnote " : "Footnote ") + itou(note.number));
    }
    void noteKey(const Key& k) {
        Editor& n = *note.ed;
        msg.clear();
        eatChar = false;
        if (k.vk == FK(10) || k.vk == VK_ESCAPE) {
            eatChar = true;
            if (note.kind != SK_NOTE) {
                std::u32string what = scratchTitle(note);
                bool had = note.id != 0 || (note.kind == SK_HEADER ? !E().doc->set.header.empty()
                                            : note.kind == SK_FOOTER ? !E().doc->set.footer.empty() : false);
                bool full = scratchClose(note, E(), U'#', fromW(A.set.userName));
                say(full ? what + U(" stored") : had ? what + U(" removed") : what + U(" empty - not added"));
                return;
            }
            int num = note.number;
            bool rev = note.id != 0;
            int id = noteClose(note, E());
            say(id ? U("Footnote ") + itou(num) + (rev ? U(" revised") : U(" added")) : U("Footnote empty - not added"));
            return;
        }
        if (k.alt && !k.ctrl) {
            eatChar = true;
            switch (k.vk) {
                case 'Z': case 'B': n.toggleAttr(A_BOLD); return;
                case 'U': case 0xBD: n.toggleAttr(A_UNDER); return;
                case 'I': n.toggleAttr(A_ITALIC); return;
                default: return;
            }
        }
        if (k.vk == FK(2)) {
            k.shift ? n.redo() : n.undo();
            return;
        }
        if (k.vk == VK_TAB || k.vk == VK_RETURN) eatChar = true;
        noteEditKey(n, k, textRows);
    }

    // page length and tab spacing (Shift-F9)
    void formatLine() {
        Editor& e = E();
        DocSettings& d = e.doc->set;
        ask(U("Right margin (now ") + itou(d.width()) + U("): "), itou(d.width()), [this](const std::u32string& v) {
            Editor& e = E();
            DocSettings& d = e.doc->set;
            int w = (int)std::wcstol(toW(v).c_str(), nullptr, 10);
            if (w >= 10 && w <= 250) d.marginR = d.marginL + w - 1;
            ask(U("Tab stop every (now ") + itou(d.tab) + U("): "), itou(d.tab), [this](const std::u32string& v) {
                Editor& e = E();
                DocSettings& d = e.doc->set;
                int t = (int)std::wcstol(toW(v).c_str(), nullptr, 10);
                if (t >= 1 && t <= 40 && t != d.tab) {
                    d.tab = t;
                    e.setTabStops({}, true);  // evenly spaced from here on
                }
                ask(U("Lines per page (now ") + itou(d.linesPerPage) + U("): "), itou(d.linesPerPage),
                    [this](const std::u32string& v) {
                        Editor& e = E();
                        int n = (int)std::wcstol(toW(v).c_str(), nullptr, 10);
                        if (n >= 5 && n <= 200) e.doc->set.linesPerPage = n;
                        e.doc->touch();
                    });
                e.doc->touch();
            });
            e.doc->touch();
        });
    }

    // ---------------------------------------------------------------- spelling / thesaurus
    void spellStep(Pos from) {
        Editor& e = E();
        panel.clear();
        if (!spellAvailable()) {
            error("Spell check is not available (the Windows spell checker is missing)");
            return;
        }
        Pos a, b;
        std::u32string word;
        std::vector<std::u32string> sugg;
        if (!nextMisspelling(from, a, b, word, sugg)) {
            e.endSel();
            say(U("Spell check complete"));
            return;
        }
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        e.selSticky = false;
        panel.push_back(U("Spell Check:  \"") + word + U("\" is not in the dictionary"));
        std::u32string line;
        for (size_t i = 0; i < sugg.size(); ++i) {
            std::u32string item = itou((long long)i + 1) + U(" ") + sugg[i] + U("   ");
            if ((int)(line.size() + item.size()) > W - 6) {
                panel.push_back(line);
                line.clear();
            }
            line += item;
        }
        if (sugg.empty()) line = U("No suggestions.");
        panel.push_back(line);
        panel.push_back(U("1-9 replace   S skip   I ignore all   A add to dictionary   E edit   Esc stop"));
        askKey(U("Spell check: "), [this, a, b, word, sugg](char32_t c) {
            Editor& e = E();
            if (c >= U'1' && c <= U'9' && (size_t)(c - U'1') < sugg.size()) {
                const std::u32string& w = sugg[c - U'1'];
                e.replaceWord(a, b, w);
                spellStep(Pos{a.p, a.o + (int)w.size()});
            } else if (c == U'I') {
                spellIgnore(word);
                spellStep(b);
            } else if (c == U'A') {
                spellAdd(word);
                spellStep(b);
            } else if (c == U'E') {
                ask(U("Correct spelling: "), word, [this, a, b](const std::u32string& w) {
                    if (!w.empty()) E().replaceWord(a, b, w);
                    spellStep(Pos{a.p, a.o + (int)w.size()});
                });
                pr.onCancel = [this]() { panel.clear(); E().endSel(); };
            } else {
                spellStep(b);
            }
        });
        pr.onCancel = [this]() {
            panel.clear();
            E().endSel();
            say(U("Spell check stopped"));
        };
    }

    void thesaurus() {
        Pos a, b;
        std::u32string head;
        std::vector<std::u32string> words;
        if (!thesAvailable()) return error("Thesaurus not available");
        if (!synonyms(a, b, head, words)) return error("No synonyms found for this word");
        panel.clear();
        panel.push_back(U("Thesaurus:  ") + head);
        if (words.size() > 35) words.resize(35);
        std::u32string line;
        for (size_t i = 0; i < words.size(); ++i) {
            char32_t key = i < 9 ? (char32_t)(U'1' + i) : (char32_t)(U'A' + (i - 9));
            std::u32string item = std::u32string(1, key) + U(" ") + words[i] + U("   ");
            if ((int)(line.size() + item.size()) > W - 6) {
                panel.push_back(line);
                line.clear();
            }
            line += item;
        }
        panel.push_back(line);
        askKey(U("Replace with (1-9, A-Z), Esc cancels: "), [this, a, b, words](char32_t c) {
            panel.clear();
            int i = -1;
            if (c >= U'1' && c <= U'9') i = (int)(c - U'1');
            else if (c >= U'A' && c <= U'Z') i = 9 + (int)(c - U'A');
            if (i >= 0 && i < (int)words.size()) E().replaceWord(a, b, words[i]);
        });
        pr.onCancel = [this]() { panel.clear(); };
    }
};

}  // namespace

Theme* makeMMTheme(App& a) { return new MMTheme(a); }
