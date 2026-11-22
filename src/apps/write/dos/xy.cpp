// xy.cpp - XyWrite III Plus look (XyQuest, 1986)
//
// XyWrite is the newsroom editor: an almost bare screen, a command line on the top row
// (F5 clears it and puts the cursor there, F9 executes what is on it, and the command stays
// there so F9 repeats it), a prompt/status line under it and a ruler.  Formatting lives in
// embedded commands between guillemets: «MDBO» bold, «MDUL» underline, «MDNM» back to normal,
// «FC» flush centre, «LM10» left margin.  Here those codes are derived from the character
// and paragraph attributes and drawn as display-only markers (Ctrl-F9 switches between the
// expanded view, which spells them out, and the normal view, which shows a single triangle),
// so the document still opens in every other look.  F1 defines a block (press at each end),
// F3 copies it to the cursor, F4 moves it, F6 deletes it; typing MDBO, MDUL, MDIT or MDNM on
// the command line applies that mode to the defined block.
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

struct XYScheme {
    const char* name;
    uint8_t text, bold, under, ital, boldUnder, block, found, cmd, status, statusHi, ruler, delim, code, page, help;
};
const XYScheme kXY[] = {
    {"Blue", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(LIGHTGREEN, BLUE), AT(YELLOW, BLUE),
     AT(BLUE, LIGHTGRAY), AT(BLACK, CYAN), AT(WHITE, BLUE), AT(BLACK, CYAN), AT(BLUE, CYAN), AT(CYAN, BLUE),
     AT(LIGHTMAGENTA, BLUE), AT(LIGHTRED, BLUE), AT(CYAN, BLUE), AT(BLACK, LIGHTGRAY)},
    {"Black", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTCYAN, BLACK), AT(LIGHTGREEN, BLACK), AT(YELLOW, BLACK),
     AT(BLACK, LIGHTGRAY), AT(BLACK, CYAN), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(BLUE, LIGHTGRAY),
     AT(DARKGRAY, BLACK), AT(LIGHTMAGENTA, BLACK), AT(LIGHTRED, BLACK), AT(DARKGRAY, BLACK), AT(BLACK, LIGHTGRAY)},
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK),
     AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY),
     AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(WHITE, BLACK), AT(DARKGRAY, BLACK), AT(BLACK, LIGHTGRAY)},
    {"Amber", AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK), AT(BROWN, BLACK), AT(YELLOW, BLACK),
     AT(BLACK, BROWN), AT(BLACK, BROWN), AT(YELLOW, BLACK), AT(BLACK, BROWN), AT(BLACK, BROWN), AT(BROWN, BLACK),
     AT(YELLOW, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK), AT(BLACK, BROWN)},
};
const int kNumXY = (int)(sizeof kXY / sizeof kXY[0]);

const char* kHelp[][24] = {
    {"COMMANDS",
     " Type a command on the command line (F5 clears it and goes there), then F9.",
     " CA name    Call (open) a file          NE [name]  New file",
     " SA [name]  Save, keep editing          ST [name]  Store (save) and close",
     " AB         Abort (close, no save)      EX / QUIT  Exit to DOS",
     " SE /text/  Search forward              SEB /text/ Search backward",
     " SEC / SER  ... matching case / regular expression (CHR, CVR: change by regex)",
     " CH /a/b/   Change all from the cursor  CV /a/b/   Change with verify (also CHV)",
     " CI /a/b/   Change invisibly (no count) PG n / LINE n  Go to page / line",
     " PRINT      Print the file  (TYPE too)  PDF name   Print to a PDF file",
     " DIR [spec] Directory (RETURN calls)    CD dir     Change directory",
     " COPY a b   ERASE f   RENAME a b        DOS [cmd]  Run a DOS command",
     " MDBO MDUL MDIT MDBU MDNM   modes for the defined block (or what you type next)",
     " FC FR FL   Flush centre / right / left JU / NJ    Justify on / off",
     " LM n RM n  Left / right margin         PG         Insert a page break",
     " TS 10,30R,45D,60C  Tab stops (R right, D decimal, C centre; TS alone: even)",
     " FN [text]  Footnote here, or revise the one at the cursor (F9 or Esc stores)",
     " SPELL      Check spelling from cursor  TH         Thesaurus (word at cursor)",
     " UD / REDO  Undo / redo                 WC         Word count",
     " WI n / NX  Window (file) n / next      VIEW       Expanded / normal codes",
     " COLOR      Next screen colours         HELP       This screen",
     "",
     " The command stays on the command line after it runs: F9 runs it again.",
     nullptr},
    {"KEYS",
     "",
     " F1   Define block (press at each end)   F2   Define the current paragraph",
     " F3   Copy defined block to cursor       F4   Move defined block to cursor",
     " F5   Clear command line, go to it       F6   Delete defined block",
     " F7   Remove define                      F8   Delete line",
     " F9   Execute the command line           F10  Cursor to/from the command line",
     " Ctrl-F9    Expanded / normal view       Shift-F1..F9  Window (file) 1-9",
     " Ins  Insert / overwrite      Ctrl-Enter  Page break      Alt-F1  Help",
     " Home/End   Line start / end             Ctrl-Home/End  Top / bottom of file",
     " Ctrl-Left/Right  Word                   Ctrl-Up/Down   Paragraph",
     " PgUp/PgDn  Screen up / down             Esc  Back to the text, cancel define",
     "",
     " RetroWrite extras:",
     " Alt-B / Alt-U / Alt-I   bold / underline / italic for the block or typing",
     " Shift+arrows select   Shift-Del cut   Ctrl-Ins copy   Shift-Ins paste",
     "   (the clipboard keys use the defined block when nothing is selected)",
     " Ctrl-Z / Ctrl-Y undo / redo     Up/Down on the command line: command history",
     " Ctrl-Shift-T next look   Ctrl-Shift-L choose a look   Alt-Enter full screen",
     nullptr},
    {"PAGES, MERGE, SAVE/GET, PROGRAMS, REDLINE",
     " HE text / FO text  Header / footer (# page number, ## pages); HE or FO alone",
     "            edits it in a window (F9 stores), HE OFF removes it",
     " PN n[,s]   Page numbers: 1-3 top L/C/R, 5-7 bottom, 4/8 alternating, start s",
     "            (PN6,1R roman, PN6,1RU upper roman)   NN  no page numbers",
     " FP         First page without header, footer and number (on / off)",
     "            Expanded view shows these as codes before the first line",
     " MF name    Merge field \xAB" "name\xBB      MERGE [data]  Merge into a new window",
     " MERGEP [data] Merge and print (data: .CSV .TXT .XLSX, or \xAB" "DATA file\xBB)",
     " SV x       Save the define to save/get key x    GT x / Alt-digit  Get it",
     " GT         List the save/get keys               SVD x  Remove one",
     " RECORD x   Record a keyboard program (Ctrl-F10 or RECORD stops)",
     " PLAY x[,n] Play program x (n times)             PLAY   List them",
     " RL [OFF]   Redline: mark insertions and deletions (RL in the status line)",
     " RN / RP    Next / previous revision   ACCEPT [ALL] / REJECT [ALL]",
     " COMPARE f  Compare with older file f (new window)   REVISIONS  Overview",
     " CM [text]  Comment here (alone: edit the one at the cursor)   CMD  delete",
     " WC         Word count (block if defined)   GOAL n   Word goal",
     " H1-H4 TI QU BT  Heading / title / quote / body style   OUTLINE  Headings",
     " DEFAULT BK=10 BAK=Y SP=Y USER=name   Backup minutes, .BAK, live spell, name",
     nullptr},
};
const int kHelpPages = (int)(sizeof kHelp / sizeof kHelp[0]);

struct XCell {
    char32_t ch;
    uint8_t at, fx;
    int p, off;   // document position of a character (p < 0: a blank, a border or a code)
    int lcol;     // layout column (codes: the column of the character they precede)
    bool code;    // an embedded-code marker («MDBO», or the triangle in normal view)
};

class XYTheme : public LookBase {
public:
    explicit XYTheme(App& a) : LookBase(a) {}
    const wchar_t* name() const override { return L"XyWrite III Plus"; }

    void onActivate() override {
        pr = Prompt{};
        mode = M_TEXT;
        note.ed.reset();
        Editor& e = E();
        inCmd = e.doc->empty() && !e.doc->dirty && e.doc->path.empty() && A.eds.size() == 1;
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        const XYScheme& C = sch();
        s.clear(C.text);
        s.curOn = false;
        if (mode == M_HELP) {
            drawHelp(s);
            return;
        }
        if (mode == M_DIR) {
            drawDir(s);
            return;
        }
        drawEdit(s);
    }

    // ============================================================ input
    void onKey(const Key& k) override {
        if (promptKey(k)) return;
        eatChar = false;
        if (note && mode == M_TEXT) { noteKey(k); return; }
        if (mode == M_HELP) { helpKey(k); return; }
        if (mode == M_DIR) { dirKey(k); return; }
        bool hadMsg = !msg.empty();
        msg.clear();
        found = false;
        const bool sh = k.shift && !k.ctrl && !k.alt, c = k.ctrl && !k.alt, al = k.alt && !k.ctrl;
        // keys that work from the text and from the command line
        if (k.vk >= FK(1) && k.vk <= FK(10)) {
            eatChar = true;
            int n = k.vk - FK(1) + 1;
            if (al && n == 1) { showHelp(); return; }
            if (sh && n <= 9) { window(n); return; }
            if (c && n == 9) { toggleView(); return; }
            if (c && n == 10) {
                if (A.macroStop()) say(U("Recorded ") + lastMacro + U(" - PLAY ") + lastMacro + U(" runs it"));
                else say(U("Not recording"));
                return;
            }
            if (c || al || k.shift) return;
            fkey(n);
            return;
        }
        if (al) {
            Editor& e = E();
            eatChar = true;
            switch (k.vk) {
                case 'B': e.toggleAttr(A_BOLD); return;
                case 'U': e.toggleAttr(A_UNDER); return;
                case 'I': e.toggleAttr(A_ITALIC); return;
                case 'H': showHelp(); return;
                default:
                    if (k.vk >= '0' && k.vk <= '9') {  // Get: the save/get key
                        getKey(std::u32string(1, (char32_t)k.vk));
                        return;
                    }
                    eatChar = false;
                    return;
            }
        }
        if (inCmd) {
            cmdKey(k);
            return;
        }
        textKey(k, hadMsg);
    }

    void onChar(char32_t ch) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(ch)) return;
        if (ch < 32 || mode != M_TEXT) return;
        if (note) {
            note.ed->typeChar(ch);
            return;
        }
        if (inCmd) {
            cmd.insert(cmd.begin() + std::min((int)cmd.size(), ccur), ch);
            ++ccur;
            histIdx = -1;
            return;
        }
        E().typeChar(ch);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (mode != M_TEXT || pr.type != Prompt::NONE) return;
        if (note) {
            if (y >= textY && y < textY + textRows && (ev == ME_DOWN || ev == ME_MOVE)) {
                note.ed->moveTo(posAt(*note.ed, 0, textY, x, y), ev == ME_MOVE);
                noScroll = true;
            }
            return;
        }
        Editor& e = E();
        if (ev == ME_DOWN && y == 0) {
            inCmd = true;
            ccur = std::clamp(x, 0, (int)cmd.size());
            return;
        }
        if (y < textY || y >= textY + textRows) return;
        Pos p = posAtScreen(e, x, y);
        if (ev == ME_DOWN) {
            inCmd = false;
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
        if (mode != M_TEXT) return;
        Editor& e = note ? *note.ed : E();
        e.ensureLayout();
        e.top = std::clamp(e.top + lines, 0, std::max(0, (int)e.lay.lines.size() - 1));
        noScroll = true;
    }

protected:
    bool busy() const override { return mode != M_TEXT || (bool)note; }
    std::u32string saveQuestion(Editor& e) override {
        return U("File ") + docName(e) + U(" has been modified. Save it? (Y/N, Esc cancels) ");
    }

private:
    enum Mode { M_TEXT, M_HELP, M_DIR } mode = M_TEXT;
    bool inCmd = false;
    std::u32string cmd;
    int ccur = 0;
    std::vector<std::u32string> hist;
    int histIdx = -1;
    int hcol = 0;
    int textY = 3, textRows = 22;
    bool dragging = false;
    bool found = false;  // highlight the last search hit until the next key
    Pos foundA, foundB;
    int helpPage = 0;
    std::vector<DirEntry> dir;
    std::wstring dirPath;
    int dirSel = 0, dirTop = 0;
    NoteEd note;                     // footnote being typed (FN)
    std::vector<RowCell> rcBuf;

    const XYScheme& sch() const { return kXY[std::clamp(A.opt("xy.color", 0), 0, kNumXY - 1)]; }
    bool expanded() const { return A.opt("xy.expand", 1) != 0; }
    void toggleView() {
        A.setOpt("xy.expand", expanded() ? 0 : 1);
        say(U(expanded() ? "Expanded display" : "Normal display"));
    }

    // ------------------------------------------------------------ helpers
    static std::u32string trim(const std::u32string& s) {
        size_t a = s.find_first_not_of(U' '), b = s.find_last_not_of(U' ');
        return a == std::u32string::npos ? U"" : s.substr(a, b - a + 1);
    }
    static std::u32string pad(std::u32string s, int w) {
        if ((int)s.size() < w) s.append(w - s.size(), U' ');
        return s;
    }
    static int toInt(const std::u32string& s, int def = -1) {
        std::u32string t = trim(s);
        if (t.empty() || !(t[0] >= U'0' && t[0] <= U'9')) return def;
        return (int)std::wcstol(toW(t).c_str(), nullptr, 10);
    }
    void eraseRange(Editor& e, Pos a, Pos b) {
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        e.selSticky = false;
        e.deleteSel();
    }
    // the defined block, or the one being defined (from the first F1 to the cursor)
    bool defRange(Editor& e, Pos& a, Pos& b) const {
        if (e.bbSet && e.bkSet && !e.blockHidden && e.bb < e.bk) {
            a = e.bb;
            b = e.bk;
            return true;
        }
        if (e.bbSet && !e.bkSet) {
            a = std::min(e.bb, e.cur);
            b = std::max(e.bb, e.cur);
            return a != b;
        }
        return false;
    }
    bool haveBlock(Editor& e, Pos& a, Pos& b) {
        if (e.hasSel()) {
            e.selRange(a, b);
            return true;
        }
        return e.blockValid() && !e.blockHidden && (a = e.bb, b = e.bk, true);
    }
    void clearDefine(Editor& e) {
        e.bbSet = e.bkSet = false;
    }
    // run f with the paragraphs of the block (or the current paragraph) selected
    void withParas(const std::function<void(Editor&)>& f) {
        Editor& e = E();
        if (!e.hasSel() && e.blockValid() && !e.blockHidden) {
            Pos keep = e.cur;
            e.anchor = e.bb;
            e.cur = e.bk;
            e.selOn = true;
            f(e);
            e.selOn = false;
            e.cur = e.doc->clamp(keep);
            return;
        }
        f(e);
    }

    // ============================================================ embedded codes
    static const char* modeName(uint8_t a) {
        switch (a & 7) {
            case 0: return "MDNM";
            case A_BOLD: return "MDBO";
            case A_UNDER: return "MDUL";
            case A_BOLD | A_UNDER: return "MDBU";
            case A_ITALIC: return "MDIT";
            case A_BOLD | A_ITALIC: return "MDBI";
            case A_UNDER | A_ITALIC: return "MDUI";
            default: return "MDBUI";
        }
    }
    std::vector<std::u32string> paraCodes(Editor& e, int p) {
        std::vector<std::u32string> out;
        const Para& P = e.doc->paras[p];
        const Para* Q = p > 0 ? &e.doc->paras[p - 1] : nullptr;
        int ql = Q ? Q->indL : 0, qr = Q ? Q->indR : 0;
        if (P.indL != ql) out.push_back(U("LM") + itou(P.indL));
        if (P.indR != qr) out.push_back(U("RM") + itou(e.doc->set.width() - P.indR));
        bool j = P.align == AL_JUSTIFY, qj = Q && Q->align == AL_JUSTIFY;
        if (j != qj) out.push_back(U(j ? "JU" : "NJ"));
        if (P.align == AL_CENTER) out.push_back(U("FC"));
        if (P.align == AL_RIGHT) out.push_back(U("FR"));
        if (P.style) {
            static const char* sn[] = {"", "TI", "H1", "H2", "H3", "H4", "QU"};
            out.push_back(P.style < STY_BUILTIN ? U(sn[P.style]) : U("SS ") + e.doc->styleOf(P).name);
        }
        static const std::vector<TabStop> none;
        const std::vector<TabStop>* ts = e.doc->tabsOf(P);
        const std::vector<TabStop>* qs = Q ? e.doc->tabsOf(*Q) : nullptr;
        if (!(ts ? *ts : none).empty() || (Q && !(qs ? *qs : none).empty()))
            if ((ts ? *ts : none) != (qs ? *qs : none)) out.push_back(tsCode(ts ? *ts : none));
        return out;
    }
    // the document's page codes, shown before its first line in the expanded view
    std::vector<std::u32string> docCodes(Editor& e) {
        std::vector<std::u32string> out;
        const DocSettings& d = e.doc->set;
        if (!d.header.empty()) out.push_back(U("HE ") + fragLine(d.header, U'#'));
        if (!d.footer.empty()) out.push_back(U("FO ") + fragLine(d.footer, U'#'));
        if (d.pageNumPos) out.push_back(U("PN") + itou(d.pageNumPos) + (d.pageNumStart != 1 ? U(",") + itou(d.pageNumStart) : U("")));
        if (d.hfSkipFirst) out.push_back(U("FP"));
        return out;
    }
    int firstTextLine(Editor& e) {
        for (int i = 0; i < (int)e.lay.lines.size(); ++i)
            if (e.lay.lines[i].kind == LK_TEXT) return i;
        return 0;
    }
    static std::u32string tsCode(const std::vector<TabStop>& v) {
        std::u32string s = U("TS");
        for (size_t i = 0; i < v.size(); ++i) {
            s += (i ? U(",") : U("")) + itou(v[i].pos);
            if (v[i].kind != TAB_LEFT) s += U"?CRD"[v[i].kind];
        }
        return s;
    }
    uint8_t attrFor(const XYScheme& C, uint8_t a) const {
        if ((a & A_BOLD) && (a & A_UNDER)) return C.boldUnder;
        if (a & A_BOLD) return C.bold;
        if (a & A_UNDER) return C.under;
        if (a & A_ITALIC) return C.ital;
        return C.text;
    }
    // the screen cells of a display line: the layout's cells (tab stops, table borders, newspaper
    // columns, footnote numbers) with the embedded-code markers put in front of the characters
    // they belong to.  Lines with several pieces side by side (tables, columns) show no codes,
    // so that their borders and columns stay lined up.
    void lineCells(Editor& e, int li, std::vector<XCell>& out) {
        out.clear();
        const XYScheme& C = sch();
        const VLine& v = e.lay.lines[li];
        std::vector<RowCell>& rc = rcBuf;
        e.lay.rowCells(*e.doc, li, rc);
        int n = (int)rc.size();
        while (n > 0 && rc[n - 1].kind == RC_EMPTY) --n;
        const Para& P = e.doc->paras[v.p];
        const LExtra* ex = e.lay.extraOf(v);
        bool codes = v.kind == LK_TEXT && !ex && !P.table && P.ncols < 2;
        bool exp = expanded();
        auto code = [&](const std::u32string& name, int lcol) {
            if (exp) {
                out.push_back(XCell{0xAB, C.delim, 0, -1, 0, lcol, true});
                for (char32_t ch : name) out.push_back(XCell{ch, C.code, 0, -1, 0, lcol, true});
                out.push_back(XCell{0xBB, C.delim, 0, -1, 0, lcol, true});
            } else {
                out.push_back(XCell{0x25BA, C.delim, 0, -1, 0, lcol, true});
            }
        };
        if (codes && v.s == 0 && v.p == 0 && li == firstTextLine(e))
            for (auto& c : docCodes(e)) code(c, 0);
        if (codes && v.s == 0)
            for (auto& c : paraCodes(e, v.p)) code(c, 0);
        // 1.7: misspellings of this paragraph (spell as you type)
        std::vector<SpellErr> spErr;
        if (const std::vector<SpellErr>* se = A.spellLive(*e.doc, v.p)) spErr = *se;
        for (int c = 0; c < n; ++c) {
            const RowCell& r = rc[c];
            bool border = r.kind == RC_BORDER || (ex && c < (int)ex->deco.size() && ex->deco[c]);
            if (border) {  // (a border wins over a character the layout let spill onto it)
                out.push_back(XCell{ex && c < (int)ex->deco.size() && ex->deco[c] ? ex->deco[c] : r.ch, C.ruler, 0, -1, 0, c,
                                    false});
                continue;
            }
            if (r.kind == RC_EMPTY) {
                out.push_back(XCell{U' ', C.text, 0, -1, 0, c, false});
                continue;
            }
            bool first = !(r.kind == RC_TAB && c > 0 && rc[c - 1].kind == RC_TAB && rc[c - 1].p == r.p && rc[c - 1].o == r.o);
            if (codes && first) {
                // (the paragraph style's own formatting is not a mode change: «H1» etc. carry it)
                uint8_t sa = (uint8_t)(e.doc->styleOf(e.doc->paras[r.p]).attr & 7);
                uint8_t prev = r.o > 0 ? (uint8_t)e.doc->paras[r.p].t[r.o - 1].a : 0;
                if (((prev | sa) & 7) != (r.a & 7)) code(U(modeName(r.a)), c);
            }
            uint8_t at = r.kind == RC_NOTE ? C.boldUnder : attrFor(C, r.a);
            uint8_t fx = (r.a & A_UNDER) && r.kind == RC_TEXT && r.ch != U' ' ? FX_UNDER : 0;
            char32_t ch = r.kind == RC_TAB ? U' ' : r.ch;
            if (r.kind == RC_COMMENT) {  // comment anchor
                at = commentAttr(C.text);
                ch = COMMENT_GLYPH;
            } else if (r.a & (A_INS | A_DEL)) {  // redline / strikeout
                at = revisionAttr(r.a, at);
                fx |= revisionFx(r.a);
            }
            if (r.kind == RC_TEXT && r.p == v.p)
                for (const SpellErr& er : spErr)
                    if (r.o >= er.start && r.o < er.start + er.len) {
                        fx |= FX_WAVY;
                        break;
                    }
            out.push_back(XCell{ch, at, fx, r.p, r.o, c, false});
        }
        if (codes && v.lastOfPara && v.e > 0 && v.e == (int)P.t.size() && (P.t[v.e - 1].a & 7)) {
            int ec = e.lay.colOf(*e.doc, Pos{v.p, v.e});
            for (int c = n; c < ec; ++c) out.push_back(XCell{U' ', C.text, 0, -1, 0, c, false});
            code(U("MDNM"), std::max(n, ec));
        }
    }
    // screen column (before horizontal scrolling) of a document position
    int displayCol(Editor& e, Pos p) {
        int li = e.lay.lineOf(p);
        const VLine& v = e.lay.lines[li];
        if (v.kind != LK_TEXT) return 0;
        std::vector<XCell> cells;
        lineCells(e, li, cells);
        int col = e.lay.colOf(*e.doc, p);
        for (int i = 0; i < (int)cells.size(); ++i)
            if (!cells[i].code && cells[i].lcol >= col) return i;
        int last = cells.empty() ? 0 : cells.back().lcol + (cells.back().code ? 0 : 1);
        return (int)cells.size() + std::max(0, col - last);
    }
    Pos posAtScreen(Editor& e, int x, int y) {
        e.ensureLayout();
        int li = std::clamp(e.top + (y - textY), 0, (int)e.lay.lines.size() - 1);
        if (e.lay.lines[li].kind != LK_TEXT) {
            int n = e.lay.nextText(li, 1);
            if (n < 0) n = e.lay.nextText(li, -1);
            if (n < 0) return Pos{0, 0};
            li = n;
        }
        std::vector<XCell> cells;
        lineCells(e, li, cells);
        int cx = x + hcol, lcol;
        if (cx >= 0 && cx < (int)cells.size()) lcol = cells[cx].lcol;
        else {
            int last = cells.empty() ? 0 : cells.back().lcol + (cells.back().code ? 0 : 1);
            lcol = last + std::max(0, cx - (int)cells.size());
        }
        return e.lay.posAt(*e.doc, li, lcol);
    }

    // ============================================================ edit screen
    void layoutFor(Editor& e) {
        std::wstring x = extOf(e.doc->path);
        bool code = e.doc->fmt == FMT_TXT && isCodeFile(e) && x != L".txt" && x != L".md" && x != L".log";
        setLayout(e, !code, e.doc->set.width(), code ? 8 : e.doc->set.tab, code ? 0 : e.doc->set.linesPerPage, !code);
    }

    void drawEdit(Screen& s) {
        if (note) {
            drawNote(s);
            return;
        }
        const XYScheme& C = sch();
        Editor& e = E();
        layoutFor(e);
        e.ensureLayout();
        textY = 3;
        textRows = std::max(1, H - textY);
        if (!noScroll) e.scrollToCursor(textRows, 0);
        noScroll = false;
        // horizontal scroll by display column (codes take room)
        int dc = displayCol(e, e.cur);
        if (dc < hcol) hcol = std::max(0, dc - 8);
        if (dc >= hcol + W) hcol = dc - W + 8;
        if (dc < W - 1) hcol = 0;
        // ---- row 0: command line
        s.fill(0, 0, W, 1, U' ', C.cmd);
        int scroll = std::max(0, ccur - (W - 2));
        s.text(0, 0, cmd.substr(std::min((size_t)scroll, cmd.size())), C.cmd, W);
        // ---- row 1: prompt / status line
        s.fill(0, 1, W, 1, U' ', C.status);
        int li = e.lay.lineOf(e.cur);
        const VLine& v = e.lay.lines[li];
        std::u32string right;
        if (e.bbSet && !e.bkSet) right += U("DEFINING  ");
        else if (e.blockValid() && !e.blockHidden) right += U("DEFINED  ");
        if (!expanded()) right += U("NORMAL  ");
        if (A.macroRecording()) right += U("REC  ");
        if (e.tracking()) right += U("RL  ");
        right += U("Pg ") + itou(v.page) + U(" Ln ") + itou(v.lineInPage) + U(" Col ") +
                 itou(e.lay.colOf(*e.doc, e.cur) + 1) + U("  ");
        right += e.overwrite ? U("Ovr") : U("Ins");
        if (A.eds.size() > 1) right += U("  W") + itou(A.curEd + 1);
        std::u32string star = e.doc->dirty ? U("*") : U("");
        std::u32string nm = docName(e, true) + star;
        int room = W - 2 - (int)right.size() - 2 - W / 3;
        if ((int)nm.size() > room) nm = docName(e) + star;
        if (e.doc->fmt == FMT_TXT && (int)(nm.size() + A.encLabel(e).size()) + 2 <= room) nm = A.encLabel(e) + U("  ") + nm;
        right += U("  ") + nm;
        int rx = std::max(W / 3, W - 1 - (int)right.size());
        if (pr.type != Prompt::NONE) {
            s.fill(0, 1, W, 1, U' ', C.status);
            drawPrompt(s, 0, 1, C.statusHi, C.status);
        } else {
            s.text(rx, 1, right, C.status, W - rx);
            if (!msg.empty()) s.text(0, 1, fitMsg(msg, std::max(1, rx - 1)), C.statusHi, std::max(1, rx - 1));
            else {
                std::u32string cm = commentLine(e);
                if (!cm.empty()) s.text(0, 1, U("\xAB" "CM ") + cm + U("\xBB"), C.statusHi, std::max(1, rx - 1));
            }
        }
        // ---- row 2: ruler
        drawRuler(s, e, 2, hcol);
        // ---- text
        Pos da, db;
        bool def = defRange(e, da, db);
        Pos sa, sb;
        bool sel = e.hasSel();
        if (sel) e.selRange(sa, sb);
        std::vector<XCell> cells;
        for (int r = 0; r < textRows; ++r) {
            int lix = e.top + r;
            int sy = textY + r;
            if (lix >= (int)e.lay.lines.size()) break;
            const VLine& vl = e.lay.lines[lix];
            if (vl.kind == LK_SOFTPAGE || vl.kind == LK_HARDPAGE) {
                bool hard = vl.kind == LK_HARDPAGE;
                s.fill(0, sy, W, 1, hard ? 0x2550 : U'-', C.page);
                std::u32string t = hard ? U(" \xABPG\xBB ") : U(" page ") + itou(vl.page) + U(" ");
                if (hard) t = std::u32string(U" ") + (char32_t)0xAB + U"PG" + (char32_t)0xBB + U" page " + itou(vl.page) + U" ";
                s.text(W / 2 - (int)t.size() / 2, sy, t, C.page);
                continue;
            }
            lineCells(e, lix, cells);
            for (int i = 0; i < (int)cells.size(); ++i) {
                int x = i - hcol;
                if (x < 0 || x >= W) continue;
                const XCell& c = cells[i];
                Pos cp{c.p, c.off};
                bool real = c.p >= 0;
                bool inSel = real && sel && (e.colSel ? e.inColRect(c.p, c.lcol) : (cp >= sa && cp < sb));
                bool inDef = real && def && cp >= da && cp < db;
                bool inFound = real && found && cp >= foundA && cp < foundB;
                uint8_t at = (inSel || inDef) ? C.block : inFound ? C.found : c.at;
                s.put(x, sy, c.ch, at, (inSel || inDef) ? 0 : c.fx);
            }
        }
        // ---- thesaurus list over the bottom of the text
        if (pr.type == Prompt::NONE) thesLines.clear();
        if (!thesLines.empty()) {
            int n = (int)thesLines.size();
            int y0 = std::max(textY, H - n - 2);
            s.fill(0, y0, W, n + 2, U' ', C.text);
            s.box(0, y0, W, n + 2, C.ruler, false);
            for (int i = 0; i < n; ++i) s.text(1, y0 + 1 + i, thesLines[i], C.text, W - 2);
        }
        // ---- cursor
        if (pr.type == Prompt::NONE) {
            s.curOn = true;
            s.curBlock = false;
            if (inCmd) {
                s.curX = std::min(W - 1, ccur - scroll);
                s.curY = 0;
            } else {
                s.curX = dc - hcol;
                s.curY = textY + li - e.top;
                s.curOn = s.curY >= textY && s.curY < textY + textRows && s.curX >= 0 && s.curX < W;
                s.curBlock = e.overwrite;
            }
        }
    }

    // the ruler: [ ] the margins, digits every ten columns, + the tab interval; tab stops set
    // with TS show as T (left), R (right), C (centre) and D (decimal)
    void drawRuler(Screen& s, Editor& e, int y, int scroll) {
        const XYScheme& C = sch();
        e.ensureLayout();
        const Para& P = e.doc->paras[e.cur.p];
        int x0 = pieceLeft(e);
        int width = e.lp.wrap ? pieceWidth(e) : 100000;
        int L = x0 + (e.lp.wrap ? P.indL : 0), R = x0 + width - 1 - (e.lp.wrap ? P.indR : 0);
        int tab = std::max(1, e.lp.tab);
        const std::vector<TabStop>* own = ownStops(*e.doc, P) ? e.doc->tabsOf(P) : nullptr;
        for (int x = 0; x < W; ++x) {
            int c = x + scroll, rc = c - x0;
            char32_t ch = U' ';
            if (c == L) ch = U'[';
            else if (c == R) ch = U']';
            else if (c > L && c < R) {
                int k = own ? stopKindAt(*own, rc) : -1;
                if (k >= 0) ch = U"TCRD"[k];
                else if (rc % 10 == 0) ch = (char32_t)(U'0' + (rc / 10) % 10);
                else if (!own && rc % tab == 0) ch = U'+';
                else ch = U'.';
            }
            s.put(x, y, ch, C.ruler);
        }
    }

    void drawNote(Screen& s) {
        const XYScheme& C = sch();
        Editor& n = *note.ed;
        textY = 3;
        textRows = std::max(1, H - textY);
        n.ensureLayout();
        s.fill(0, 0, W, 1, U' ', C.cmd);
        s.text(0, 0, U(note.kind == SK_HEADER ? "HE" : note.kind == SK_FOOTER ? "FO" : note.kind == SK_COMMENT ? "CM" : "FN"),
               C.cmd, W);
        s.fill(0, 1, W, 1, U' ', C.status);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, 1, C.statusHi, C.status);
        } else {
            std::u32string r = scratchTitle(note) + U("  Ln ") + itou(n.cur.p + 1) + U(" Col ") +
                               itou(n.lay.colOf(*n.doc, n.cur) + 1) + U("  ") + (n.overwrite ? U("Ovr") : U("Ins")) +
                               U("  ") + docName(E());
            int rx = std::max(W / 3, W - 1 - (int)r.size());
            s.text(0, 1,
                   note.kind == SK_HEADER || note.kind == SK_FOOTER ? U("# = page number, ## = pages - F9 or Esc stores it")
                   : note.kind == SK_COMMENT                       ? U("Comment text - F9 or Esc stores it")
                                                                   : U("Footnote text - F9 or Esc stores it"),
                   C.statusHi, std::max(1, rx - 1));
            s.text(rx, 1, r, C.status, W - rx);
        }
        TextStyle st;
        st.text = C.text;
        st.bold = C.bold;
        st.under = C.under;
        st.ital = C.ital;
        st.boldUnder = C.boldUnder;
        st.sel = C.block;
        st.border = C.ruler;
        n.ensureLayout();
        drawText(s, n, 0, textY, W, textRows, st, pr.type == Prompt::NONE);
        drawRuler(s, n, 2, n.leftCol);
        s.curBlock = n.overwrite;
    }

    // ============================================================ footnotes (FN)
    void startNote(const std::u32string& text) {
        Editor& e = E();
        int id = e.footnoteAt();
        if (!text.empty() && !id) {  // FN text: the note in one go
            id = e.insertFootnote(Document::fragFromText(text));
            e.ensureLayout();
            say(U("Footnote ") + itou(e.lay.noteNumber(id)));
            return;
        }
        noteOpen(note, e, id);
        inCmd = false;
        say(U(id ? "Footnote " : "New footnote ") + itou(note.number));
    }
    void noteKey(const Key& k) {
        Editor& n = *note.ed;
        msg.clear();
        if (k.vk == FK(9) || k.vk == VK_ESCAPE) {
            eatChar = true;
            if (note.kind != SK_NOTE) {
                std::u32string what = scratchTitle(note);
                bool had = note.id != 0 || (note.kind == SK_HEADER ? !E().doc->set.header.empty()
                                            : note.kind == SK_FOOTER ? !E().doc->set.footer.empty() : false);
                bool full = scratchClose(note, E(), U'#', fromW(A.set.userName));
                say(full ? what + U(" stored") : had ? what + U(" removed") : U("Empty - not stored"));
                return;
            }
            int num = note.number;
            int id = noteClose(note, E());
            say(id ? U("Footnote ") + itou(num) + U(" stored") : U("Empty footnote - not stored"));
            return;
        }
        if (k.alt && !k.ctrl) {
            eatChar = true;
            if (k.vk == 'B') n.toggleAttr(A_BOLD);
            else if (k.vk == 'U') n.toggleAttr(A_UNDER);
            else if (k.vk == 'I') n.toggleAttr(A_ITALIC);
            return;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) return;
        if (k.vk == VK_TAB || k.vk == VK_RETURN) eatChar = true;
        noteEditKey(n, k, textRows);
    }

    // ============================================================ keys
    void fkey(int n) {
        Editor& e = E();
        Pos a, b;
        switch (n) {
            case 1:  // define: first press marks one end, second the other
                if (e.bbSet && !e.bkSet) {
                    Pos x = e.bb, y = e.cur;
                    if (y < x) std::swap(x, y);
                    if (x == y) {
                        clearDefine(e);
                        return;
                    }
                    e.bb = x;
                    e.bk = y;
                    e.bkSet = true;
                    e.blockHidden = false;
                } else {
                    e.endSel();
                    e.bb = e.cur;
                    e.bbSet = true;
                    e.bkSet = false;
                    e.blockHidden = false;
                }
                return;
            case 2: {  // define the paragraph the cursor is in
                int p = e.cur.p;
                e.endSel();
                e.bb = Pos{p, 0};
                e.bk = p + 1 < (int)e.doc->paras.size() ? Pos{p + 1, 0} : Pos{p, (int)e.doc->paras[p].t.size()};
                e.bbSet = e.bkSet = e.bb < e.bk;
                e.blockHidden = false;
                return;
            }
            case 3:
            case 4:
                if (!haveBlock(e, a, b)) return error("No define");
                {
                    Pos dest = e.cur;
                    if (n == 4 && dest > a && dest < b) return error("Can't move a define into itself");
                    Frag f = e.doc->extract(a, b);
                    if (n == 4) {
                        eraseRange(e, a, b);
                        if (dest >= b) {
                            if (dest.p == b.p) dest = Pos{a.p, a.o + (dest.o - b.o)};
                            else dest.p -= (b.p - a.p);
                        }
                        e.cur = e.doc->clamp(dest);
                        clearDefine(e);
                    }
                    e.endSel();
                    Pos at = e.cur;
                    e.insertFrag(f, false);
                    if (n == 3) {  // XyWrite keeps the copy defined
                        e.bb = at;
                        e.bk = e.cur;
                        e.bbSet = e.bkSet = at < e.cur;
                        e.cur = at;
                    }
                }
                return;
            case 5:
                cmd.clear();
                ccur = 0;
                histIdx = -1;
                inCmd = true;
                return;
            case 6:
                if (!haveBlock(e, a, b)) return error("No define");
                eraseRange(e, a, b);
                clearDefine(e);
                return;
            case 7:
                clearDefine(e);
                e.endSel();
                return;
            case 8: e.delLine(); return;
            case 9: execute(); return;
            case 10: inCmd = !inCmd; ccur = (int)cmd.size(); return;
        }
    }

    void cmdKey(const Key& k) {
        const bool c = k.ctrl && !k.alt;
        switch (k.vk) {
            case VK_RETURN: eatChar = true; execute(); return;
            case VK_ESCAPE: eatChar = true; inCmd = false; return;
            case VK_LEFT:
                if (c) {
                    while (ccur > 0 && cmd[ccur - 1] == U' ') --ccur;
                    while (ccur > 0 && cmd[ccur - 1] != U' ') --ccur;
                } else if (ccur > 0) --ccur;
                return;
            case VK_RIGHT:
                if (c) {
                    while (ccur < (int)cmd.size() && cmd[ccur] != U' ') ++ccur;
                    while (ccur < (int)cmd.size() && cmd[ccur] == U' ') ++ccur;
                } else if (ccur < (int)cmd.size()) ++ccur;
                return;
            case VK_HOME: ccur = 0; return;
            case VK_END: ccur = (int)cmd.size(); return;
            case VK_BACK: if (ccur > 0) cmd.erase(--ccur, 1); return;
            case VK_DELETE:
                if (k.shift) { cmd.clear(); ccur = 0; return; }
                if (ccur < (int)cmd.size()) cmd.erase(ccur, 1);
                return;
            case VK_INSERT:
                if (k.shift) {
                    std::u32string t = A.clipboardText();
                    size_t nl = t.find_first_of(U"\r\n");
                    if (nl != std::u32string::npos) t.resize(nl);
                    cmd.insert(ccur, t);
                    ccur += (int)t.size();
                    eatChar = true;
                }
                return;
            case VK_UP:
            case VK_DOWN: {
                int n = (int)hist.size();
                if (!n) return;
                histIdx = std::clamp(histIdx + (k.vk == VK_UP ? 1 : -1), -1, n - 1);
                cmd = histIdx < 0 ? U"" : hist[n - 1 - histIdx];
                ccur = (int)cmd.size();
                return;
            }
            case VK_PRIOR:
            case VK_NEXT: inCmd = false; textKey(k, false); return;
            default: return;
        }
    }

    void textKey(const Key& k, bool hadMsg) {
        Editor& e = E();
        const bool sh = k.shift, c = k.ctrl && !k.alt;
        if (sh && !k.ctrl && k.vk == VK_DELETE) { A.cut(e); clearDefine(e); eatChar = true; return; }
        if (c && k.vk == VK_INSERT) { A.copy(e); eatChar = true; return; }
        if (sh && !k.ctrl && k.vk == VK_INSERT) { A.paste(e); eatChar = true; return; }
        switch (k.vk) {
            case VK_LEFT: c ? e.wordLeft(sh) : e.left(sh); return;
            case VK_RIGHT: c ? e.wordRight(sh) : e.right(sh); return;
            case VK_UP:
                if (c) paraMove(e, -1, sh);
                else e.up(sh);
                return;
            case VK_DOWN:
                if (c) paraMove(e, 1, sh);
                else e.down(sh);
                return;
            case VK_HOME: c ? e.docHome(sh) : e.lineHome(sh); return;
            case VK_END: c ? e.docEnd(sh) : e.lineEnd(sh); return;
            case VK_PRIOR: e.pageUp(std::max(1, textRows - 1), sh); return;
            case VK_NEXT: e.pageDown(std::max(1, textRows - 1), sh); return;
            case VK_RETURN:
                eatChar = true;
                if (c) e.hardPage();
                else e.newline();
                return;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); return;
            case VK_BACK: e.backspace(); return;
            case VK_DELETE: e.del(); return;
            case VK_INSERT: e.overwrite = !e.overwrite; return;
            case VK_ESCAPE:
                eatChar = true;
                if (hadMsg) return;
                if (e.hasSel()) e.endSel();
                else if (e.bbSet) clearDefine(e);
                return;
            default: break;
        }
        if (c) {
            switch (k.vk) {
                case 'Z': e.undo(); return;
                case 'Y': e.redo(); return;
                default: return;
            }
        }
    }
    void paraMove(Editor& e, int d, bool ext) {
        Pos p = e.cur;
        if (d < 0) p = p.o > 0 ? Pos{p.p, 0} : Pos{std::max(0, p.p - 1), 0};
        else p = p.p + 1 < (int)e.doc->paras.size() ? Pos{p.p + 1, 0} : Pos{p.p, (int)e.doc->paras[p.p].t.size()};
        e.moveTo(p, ext);
    }
    void window(int n) {
        if (n - 1 < (int)A.eds.size()) {
            A.selectDoc(n - 1);
            say(U("Window ") + itou(n) + U(": ") + docName(E()));
        } else
            error("No such window");
    }

    // ============================================================ commands
    // /a/b/ style arguments (any punctuation delimits)
    static bool delimited(const std::u32string& rest, std::vector<std::u32string>& parts) {
        parts.clear();
        std::u32string r = trim(rest);
        if (r.empty()) return false;
        char32_t d = r[0];
        if ((d >= U'0' && d <= U'9') || (d >= U'A' && d <= U'Z') || (d >= U'a' && d <= U'z')) return false;
        size_t i = 1;
        while (i <= r.size()) {
            size_t j = r.find(d, i);
            if (j == std::u32string::npos) {
                if (i < r.size()) parts.push_back(r.substr(i));
                break;
            }
            parts.push_back(r.substr(i, j - i));
            i = j + 1;
        }
        return true;
    }

    void execute() {
        std::u32string line = trim(cmd);
        inCmd = false;
        if (line.empty()) return;
        if (hist.empty() || hist.back() != line) hist.push_back(line);
        if (hist.size() > 50) hist.erase(hist.begin());
        histIdx = -1;
        size_t n = 0;
        while (n < line.size() && ((line[n] >= U'A' && line[n] <= U'Z') || (line[n] >= U'a' && line[n] <= U'z'))) ++n;
        std::u32string word = upper(line.substr(0, n));
        std::u32string rest = trim(line.substr(n));
        run(word, rest);
    }

    std::wstring argPath(const std::u32string& a) { return A.fullPath(toW(trim(a))); }

    void run(const std::u32string& w, const std::u32string& rest) {
        Editor& e = E();
        auto is = [&](const char* a) { return w == U(a); };
        std::vector<std::u32string> parts;

        // ---- files
        if (is("CA") || is("CALL") || is("ED") || is("EDIT") || is("OP")) {
            if (rest.empty()) return error("Missing file name");
            std::wstring p = argPath(rest);
            if (!fileExists(p)) {
                bool open = false;
                for (auto& x : A.eds) open = open || lowerW(x->doc->path) == lowerW(p);
                if (!open) return error("File not found");
            }
            if (openPath(p)) say(U("Done"));
            return;
        }
        if (is("NE") || is("NEW")) {
            if (rest.empty()) {
                A.newDoc();
                say(U("New file"));
                return;
            }
            std::wstring p = argPath(rest);
            if (fileExists(p)) return error("File exists");
            Editor& cur = E();
            if (!(cur.doc->empty() && !cur.doc->dirty && cur.doc->path.empty())) A.newDoc();
            if (openPath(p)) say(U("New file ") + fromW(fileNameOf(p)));
            return;
        }
        if (is("SA") || is("SAVE") || is("ST") || is("STORE") || is("STS")) {
            bool store = w[1] == U'T';
            std::wstring p = rest.empty() ? e.doc->path : argPath(rest);
            if (p.empty()) return error("Missing file name");
            if (extOf(p).empty() && !fileExists(p) && rest.size()) p += L".txt";
            if (!saveTo(p)) return;
            if (store) {
                A.closeDoc(A.curEd);
                say(U("Done"));
            } else
                say(U("Saved ") + fromW(fileNameOf(p)));
            return;
        }
        if (is("AB") || is("ABORT")) {
            auto go = [this]() {
                A.closeDoc(A.curEd);
                say(U("Aborted"));
            };
            if (!e.doc->dirty) return go();
            askYN(U("File has been modified - abort anyway? (Y/N) "), [this, go](bool y) {
                if (y) {
                    E().doc->dirty = false;
                    go();
                }
            });
            return;
        }
        if (is("EX") || is("EXIT") || is("QUIT") || is("QU") || is("Q")) {
            exitCheck();
            return;
        }
        if (is("PRINT") || is("TYPE") || is("PR")) {
            if (!rest.empty()) {
                std::wstring p = argPath(rest);
                if (extOf(p) == L".pdf") {
                    if (pdfTo(p)) say(U("Printed to ") + fromW(p));
                    return;
                }
                if (!openPath(p)) return;
            }
            printDoc(true);
            return;
        }
        if (is("PDF")) {
            std::wstring p;
            if (rest.empty()) {
                p = e.doc->path.empty() ? L"NONAME" : e.doc->path;
                std::wstring x = extOf(p);
                p = p.substr(0, p.size() - x.size()) + L".pdf";
            } else
                p = argPath(rest);
            if (extOf(p).empty()) p += L".pdf";
            if (pdfTo(p)) say(U("Printed to ") + fromW(p));
            return;
        }
        if (is("DIR") || is("DI")) {
            showDir(rest);
            return;
        }
        if (is("CD") || is("CHDIR")) {
            if (rest.empty()) return say(fromW(A.cwd()));
            std::wstring p = argPath(rest);
            if (!isDir(p)) return error("Invalid path");
            A.setCwd(p);
            say(fromW(A.cwd()));
            return;
        }
        if (is("COPY") || is("RENAME") || is("REN")) {
            size_t sp = rest.find(U' ');
            if (sp == std::u32string::npos) return error("Need two file names");
            std::wstring a = argPath(rest.substr(0, sp)), b = argPath(rest.substr(sp + 1));
            if (isDir(b)) b += (b.back() == L'\\' ? L"" : L"\\") + fileNameOf(a);
            bool ok = is("COPY") ? copyFileW(a, b) : renameFileW(a, b);
            if (!ok) return error("Can't do it");
            say(U("Done"));
            return;
        }
        if (is("ERASE") || is("DEL") || is("ER")) {
            if (rest.empty()) return error("Missing file name");
            std::wstring p = argPath(rest);
            askYN(U("Erase ") + fromW(p) + U("? (Y/N) "), [this, p](bool y) {
                if (!y) return;
                if (deleteFileW(p)) say(U("Done"));
                else error("File not found");
            });
            return;
        }
        if (is("DOS")) {
            A.runCommand(toW(rest));
            return;
        }
        // ---- search / change
        // SE with any of A (forward), B (backward), C (match case), R (regular expression)
        if (w.size() >= 2 && w.size() <= 6 && w.substr(0, 2) == U("SE") &&
            w.find_first_not_of(U"ABCR", 2) == std::u32string::npos) {
            std::u32string t;
            if (delimited(rest, parts)) t = parts.empty() ? U"" : parts[0];
            else t = rest;
            if (t.empty()) return error("Missing search string");
            bool fl[4] = {};
            for (size_t i = 2; i < w.size(); ++i) fl[std::u32string(U"ABCR").find(w[i])] = true;
            e.find.regex = fl[3] || A.set.regexSearch;
            if (!findText(t, fl[2], false, fl[1])) {
                e.endSel();
                if (!e.find.error.empty()) return error(toW(U("Invalid pattern: ") + e.find.error));
                return say(U("Not found"));
            }
            foundA = e.anchor < e.cur ? e.anchor : e.cur;
            foundB = e.anchor < e.cur ? e.cur : e.anchor;
            e.endSel();
            found = true;
            return;
        }
        // CH / CI / CV / CHV / CHA / CIV, with R at the end: regular expression
        bool rx = w.size() >= 3 && w.back() == U'R';
        std::u32string cw = rx ? w.substr(0, w.size() - 1) : w;
        if (cw == U("CH") || cw == U("CI") || cw == U("CV") || cw == U("CHV") || cw == U("CHA") || cw == U("CIV")) {
            if (!delimited(rest, parts) || parts.empty()) return error("Delimiter missing - use CH /old/new/");
            e.find.text = parts[0];
            e.find.repl = parts.size() > 1 ? parts[1] : U"";
            e.find.matchCase = false;
            e.find.wholeWord = false;
            e.find.backward = false;
            e.find.regex = rx || A.set.regexSearch;
            if (e.find.text.empty()) return error("Missing search string");
            e.endSel();
            if (cw == U("CV") || cw == U("CHV") || cw == U("CIV")) {
                replaceLoop([this](int n) {
                    E().endSel();
                    if (!E().find.error.empty()) return error(toW(U("Invalid pattern: ") + E().find.error));
                    say(itou(n) + U(" change") + (n == 1 ? U("") : U("s")));
                },
                            "Change? (Y)es (N)o (A)ll, Esc stops ");
                return;
            }
            int cnt = e.replaceAll();
            if (!e.find.error.empty()) return error(toW(U("Invalid pattern: ") + e.find.error));
            if (cw == U("CI")) say(U("Done"));
            else say(itou(cnt) + U(" change") + (cnt == 1 ? U("") : U("s")));
            return;
        }
        // ---- go to
        if (is("PG") || is("PAGE") || is("LINE") || is("LN") || is("GO")) {
            int num = toInt(rest);
            if (is("PG") && rest.empty()) {
                e.hardPage();
                return;
            }
            if (num <= 0) return error("Missing number");
            e.ensureLayout();
            if (is("LINE") || is("LN")) {
                e.moveTo(Pos{std::min(num, (int)e.doc->paras.size()) - 1, 0}, false);
            } else {
                int li = e.lay.firstLineOfPage(std::min(num, e.lay.pages()));
                const VLine& v = e.lay.lines[li];
                e.moveTo(Pos{v.p, v.s}, false);
            }
            return;
        }
        // ---- modes and format
        if (w.size() >= 4 && w.substr(0, 2) == U("MD")) {
            std::u32string m = w.substr(2);
            uint8_t a = 0;
            if (m == U("BO")) a = A_BOLD;
            else if (m == U("UL")) a = A_UNDER;
            else if (m == U("IT")) a = A_ITALIC;
            else if (m == U("BU")) a = A_BOLD | A_UNDER;
            else if (m == U("BI")) a = A_BOLD | A_ITALIC;
            else if (m == U("NM") || m == U("RV")) a = 0;
            else return error("Invalid mode");
            Pos x, y;
            if (haveBlock(e, x, y)) {
                withParas([a](Editor& ed) {
                    ed.setAttr(A_BOLD | A_UNDER | A_ITALIC, false);
                    if (a) ed.setAttr(a, true);
                });
            } else
                e.typingAttr = a;
            say(U("Done"));
            return;
        }
        if (is("FC") || is("FR") || is("FL") || is("JU") || is("NJ") || is("CE")) {
            uint8_t al = (is("FC") || is("CE")) ? AL_CENTER : is("FR") ? AL_RIGHT : is("JU") ? AL_JUSTIFY : AL_LEFT;
            withParas([al](Editor& ed) {
                Pos a = ed.cur, b = ed.cur;
                if (ed.hasSel()) ed.selRange(a, b);
                bool all = true;
                for (int p = a.p; p <= b.p; ++p) all = all && ed.doc->paras[p].align == al;
                if (!all) ed.setAlign(al);
            });
            return;
        }
        if (is("LM") || is("RM") || is("IP")) {
            int num = toInt(rest);
            if (num < 0) return error("Missing number");
            bool left = !is("RM");
            withParas([this, num, left](Editor& ed) {
                const Para& P = ed.doc->paras[ed.hasSel() ? std::min(ed.anchor, ed.cur).p : ed.cur.p];
                if (left) ed.indent(num - P.indL, 0);
                else ed.indent(0, std::max(0, ed.doc->set.width() - num) - P.indR);
            });
            return;
        }
        if (is("TS")) {  // TS 10,20,30R,45D: tab stops from here on (or for the defined block)
            std::vector<TabStop> v;
            std::u32string tok;
            bool bad = false;
            auto flush = [&]() {
                if (tok.empty()) return;
                uint8_t kind = TAB_LEFT;
                std::u32string num;
                for (char32_t ch : upper(tok)) {
                    if (ch >= U'0' && ch <= U'9') num += ch;
                    else if (ch == U'R') kind = TAB_RIGHT;
                    else if (ch == U'C') kind = TAB_CENTER;
                    else if (ch == U'D' || ch == U'.') kind = TAB_DECIMAL;
                    else if (ch != U'L') bad = true;
                }
                int pos = toInt(num, 0);
                if (pos <= 0 || pos > 250) bad = true;
                else setStopAt(v, pos, kind);
                tok.clear();
            };
            for (char32_t ch : rest) {
                if (ch == U',' || ch == U' ') flush();
                else tok += ch;
            }
            flush();
            if (bad) return error("Invalid tab setting - use TS 10,20,30R,45D");
            withParas([&v](Editor& ed) { ed.setTabStops(v, true); });
            say(v.empty() ? U("Tabs every ") + itou(e.doc->set.tab) : U("Done"));
            return;
        }
        if (is("FN") || is("FOOTNOTE")) {
            startNote(rest);
            return;
        }
        // ---- spelling, thesaurus, misc
        if (is("SPELL") || is("SP") || is("SPELLX")) {
            spellStep(is("SPELL") && rest == U("ALL") ? Pos{0, 0} : e.cur);
            return;
        }
        if (is("TH") || is("THES") || is("THESAURUS")) {
            thesaurus();
            return;
        }
        if (is("UD") || is("UNDO") || is("UNDELETE")) {
            e.undo();
            return;
        }
        if (is("REDO")) {
            e.redo();
            return;
        }
        if (is("WC") || is("COUNT")) {
            say(countLine(A, e));
            return;
        }
        if (is("WI") || is("WINDOW") || is("NX") || is("NEXT")) {
            int num = toInt(rest, 0);
            if (num > 0) return window(num);
            if (A.eds.size() < 2 && !is("WI")) return say(U("Only one window"));
            if (is("NX") || is("NEXT")) return window((A.curEd + 1) % (int)A.eds.size() + 1);
            std::u32string l;
            for (int i = 0; i < (int)A.eds.size(); ++i)
                l += itou(i + 1) + (i == A.curEd ? U("*") : U("")) + U(" ") + docName(*A.eds[i]) + U("  ");
            say(l);
            return;
        }
        if (is("VIEW") || is("VE") || is("VN")) {
            if (is("VE")) A.setOpt("xy.expand", 1);
            else if (is("VN")) A.setOpt("xy.expand", 0);
            else toggleView();
            return;
        }
        if (is("COLOR") || is("COLOUR")) {
            int c = (A.opt("xy.color", 0) + 1) % kNumXY;
            A.setOpt("xy.color", c);
            say(U("Colours: ") + U(kXY[c].name));
            return;
        }
        if (is("HELP")) {
            showHelp();
            return;
        }
        if (is("LOOK")) {
            nextLook();
            return;
        }
        if (run17(w, rest)) return;
        error("Invalid command");
    }

    // ============================================================ 1.7 commands
    std::u32string lastMacro = U"A";
    void getKey(const std::u32string& key) {
        Editor& e = E();
        if (!A.glossaryInsert(e, key)) error(toW(U("Save/get ") + key + U(" is empty - SV ") + key + U(" saves the define")));
    }
    bool run17(const std::u32string& w, const std::u32string& rest) {
        Editor& e = E();
        auto is = [&](const char* a) { return w == U(a); };
        // ---- headers, footers, page numbers
        if (is("HE") || is("FO") || is("RH") || is("RF")) {
            bool foot = w[0] == U'F' || w == U("RF");
            if (rest.empty()) {
                scratchOpen(note, e, foot ? SK_FOOTER : SK_HEADER, 0, U'#');
                inCmd = false;
                say(U(foot ? "Footer" : "Header") + U(" text: # = page number - F9 stores it, empty removes it"));
                return true;
            }
            if (upper(rest) == U("OFF") || rest == U("-")) {
                e.setHeader(foot, Frag{});
                say(U(foot ? "Footer removed" : "Header removed"));
                return true;
            }
            e.setHeader(foot, tokensToFields(Document::fragFromText(rest), U'#'));
            say(U("Done"));
            return true;
        }
        if (is("PN") || is("NN") || is("FP")) {
            const DocSettings& d = e.doc->set;
            if (is("NN")) {
                e.setPageNumbers(0, d.pageNumStart, d.pageNumFmt);
                say(U("No page numbers"));
                return true;
            }
            if (is("FP")) {
                e.setSkipFirstPage(!d.hfSkipFirst);
                say(d.hfSkipFirst ? U("First page: no header, footer or number") : U("First page: like the others"));
                return true;
            }
            if (rest.empty()) {
                say(U("PN position (1-3 top L/C/R, 5-7 bottom, 4/8 alternating), start: PN6,1 - now ") +
                    itou(d.pageNumPos) + U(",") + itou(d.pageNumStart));
                return true;
            }
            size_t cm = rest.find(U',');
            int pos = toInt(rest.substr(0, cm), -1);
            int st = cm == std::u32string::npos ? d.pageNumStart : toInt(rest.substr(cm + 1), d.pageNumStart);
            int fmt = d.pageNumFmt;
            std::u32string tail = upper(rest);
            if (tail.find(U'R') != std::u32string::npos) fmt = tail.find(U"RU") != std::u32string::npos ? 2 : 1;
            if (pos < 0 || pos > 8) {
                error("Invalid page number position (0-8)");
                return true;
            }
            e.setPageNumbers(pos, std::max(1, st), fmt);
            say(U("Done"));
            return true;
        }
        // ---- mail merge
        if (is("MERGE") || is("MERGEP") || is("MG")) {
            std::wstring err;
            std::u32string m = mergeRun(A, e, rest.empty() ? L"" : argPath(rest), is("MERGEP"), err);
            if (!err.empty()) error(err);
            else say(m);
            return true;
        }
        if (is("MF")) {
            if (rest.empty()) {
                error("Missing field name - MF Name");
                return true;
            }
            e.insertFrag(mergeFieldFrag(rest, MSYN_WORD), false);
            return true;
        }
        // ---- save/get keys (glossary)
        if (is("SV") || is("SG")) {
            std::u32string key = upper(trim(rest));
            Pos a, b;
            if (key.empty()) {
                error("Missing save/get key - SV x");
                return true;
            }
            if (!haveBlock(e, a, b)) {
                error("No define");
                return true;
            }
            A.glossaryDefine(key, e.doc->extract(a, b));
            say(U("Saved to ") + key + (key.size() == 1 && key[0] >= U'0' && key[0] <= U'9' ? U(" - Alt-") + key + U(" gets it")
                                                                                              : U(" - GT ") + key + U(" gets it")));
            return true;
        }
        if (is("GT") || is("GET")) {
            std::u32string key = upper(trim(rest));
            if (key.empty()) {
                std::vector<std::u32string> n = A.glossaryNames();
                std::u32string l = U("Save/get keys: ");
                for (auto& x : n) l += x + U(" ");
                say(n.empty() ? U("No save/get keys - SV x saves the define") : l);
                return true;
            }
            getKey(key);
            return true;
        }
        if (is("SVD") || is("UNSAVE")) {
            std::u32string key = upper(trim(rest));
            if (A.glossaryDelete(key)) say(U("Done"));
            else error("No such save/get key");
            return true;
        }
        // ---- keyboard programs
        if (is("RECORD") || is("REC") || is("LEARN")) {
            if (A.macroPlaying()) {  // the RECORD that ended a recording was recorded too: ignore it
                cmd.clear();
                ccur = 0;
                return true;
            }
            if (A.macroRecording()) {
                A.macroStop();
                cmd.clear();
                ccur = 0;
                say(U("Recorded ") + lastMacro + U(" (Ctrl-F10 stops recording without this command)"));
                return true;
            }
            std::u32string n = upper(trim(rest));
            if (n.empty()) n = lastMacro;
            lastMacro = n;
            A.macroRecord(n);
            cmd.clear();
            ccur = 0;
            say(U("Recording ") + n + U(" - Ctrl-F10 stops"));
            return true;
        }
        if (is("PLAY") || is("RUN") || is("RUNM")) {
            if (A.macroRecording() && !A.macroPlaying()) {
                error("Recording - Ctrl-F10 stops it first");
                return true;
            }
            std::u32string n = upper(trim(rest));
            int times = 1;
            size_t sp = n.find_first_of(U", ");
            if (sp != std::u32string::npos) {
                times = std::max(1, toInt(n.substr(sp + 1), 1));
                n.resize(sp);
            }
            if (n.empty()) {
                std::vector<std::u32string> names = A.macroNames();
                std::u32string l = U("Programs: ");
                for (auto& x : names) l += x + U(" ");
                say(names.empty() ? U("No recorded programs - RECORD x") : l);
                return true;
            }
            lastMacro = n;
            if (!A.macroPlay(n, times)) error(toW(U("No program ") + n));
            return true;
        }
        // ---- redline (revisions), compare, comments
        if (is("RL") || is("REDLINE")) {
            bool on = rest.empty() ? !e.tracking() : upper(rest) != U("OFF");
            e.setTracking(on);
            say(on ? U("Redline on: insertions underlined, deletions struck out") : U("Redline off"));
            return true;
        }
        if (is("RN") || is("RP")) {
            if (!e.nextRevision(is("RN") ? 1 : -1)) say(U("No more revisions"));
            return true;
        }
        if (is("ACCEPT") || is("REJECT") || is("AC") || is("RJ")) {
            bool acc = is("ACCEPT") || is("AC");
            bool all = upper(rest) == U("ALL");
            int n = acc ? e.acceptRevisions(all) : e.rejectRevisions(all);
            say(n ? itou(n) + U(acc ? " accepted" : " rejected") : U("No revision here - RN finds the next"));
            return true;
        }
        if (is("COMPARE") || is("CMP")) {
            if (rest.empty()) {
                error("Missing file name - COMPARE oldfile");
                return true;
            }
            std::wstring err;
            std::u32string m = compareRun(A, e, argPath(rest), err);
            if (!err.empty()) error(err);
            else say(m);
            return true;
        }
        if (is("REVISIONS") || is("REV")) {
            A.openRevisions(e);
            return true;
        }
        if (is("CM") || is("NO") || is("COMMENT")) {
            int id = e.commentAt();
            if (!rest.empty() && !id) {
                e.insertComment(Document::fragFromText(rest), fromW(A.set.userName));
                say(U("Done"));
                return true;
            }
            scratchOpen(note, e, SK_COMMENT, id, U'#');
            inCmd = false;
            say(U(id ? "Comment" : "New comment") + U(" - F9 stores it, empty deletes it"));
            return true;
        }
        if (is("CMD") || is("DELCM")) {
            int id = e.commentAt();
            if (!id) error("No comment here");
            else {
                e.deleteComment(id);
                say(U("Done"));
            }
            return true;
        }
        // ---- counts, outline, styles
        if (is("GOAL")) {
            e.doc->wordGoal = std::max(0, toInt(rest, 0));
            say(countLine(A, e));
            return true;
        }
        if (is("OUTLINE") || is("OL")) {
            A.openOutline(e);
            return true;
        }
        if (is("STYLE") || is("SS") || (is("H") && rest.size() == 1) || is("TI") || is("QU") || is("BT")) {
            int st = -1;
            if (is("H")) st = rest[0] >= U'1' && rest[0] <= U'4' ? styleByKey(rest[0]) : -1;
            else if (is("TI")) st = STY_TITLE;
            else if (is("QU")) st = STY_QUOTE;
            else if (is("BT")) st = STY_NORMAL;
            else if (!rest.empty()) {
                std::u32string r = upper(trim(rest));
                st = r.size() == 1 ? styleByKey(r[0]) : r.size() == 2 && r[0] == U'H' ? styleByKey(r[1]) : e.doc->findStyle(trim(rest));
            }
            if (st < 0) {
                error("Invalid style - STYLE N, T, H1-H4, Q or a style name");
                return true;
            }
            withParas([st](Editor& ed) { ed.setStyle(st); });
            say(U("Style ") + e.doc->styles[st].name);
            return true;
        }
        // ---- defaults (settings)
        if (is("DEFAULT") || is("DF")) {
            Settings& t = A.set;
            std::u32string r = upper(trim(rest));
            if (r.empty()) {
                say(U("DEFAULT BK=") + itou(t.backupMinutes) + U(" BAK=") + U(t.keepBak ? "Y" : "N") + U(" SP=") +
                    U(t.liveSpell ? "Y" : "N") + U(" USER=") + fromW(t.userName));
                return true;
            }
            size_t eq = r.find(U'=');
            if (eq == std::u32string::npos) {
                error("Use DEFAULT BK=n, BAK=Y/N, SP=Y/N or USER=name");
                return true;
            }
            std::u32string k = trim(r.substr(0, eq)), v = trim(trim(rest).substr(eq + 1));
            bool yes = !v.empty() && (upc(v[0]) == U'Y' || v[0] == U'1' || upper(v) == U("ON"));
            if (k == U("BK") || k == U("BACKUP")) t.backupMinutes = std::clamp(toInt(v, 0), 0, 999);
            else if (k == U("BAK")) t.keepBak = yes;
            else if (k == U("SP") || k == U("SPELL")) t.liveSpell = yes;
            else if (k == U("USER") || k == U("UN")) {
                if (v.empty()) {
                    error("Missing name");
                    return true;
                }
                t.userName = toW(v);
            } else {
                error("Unknown default - BK, BAK, SP or USER");
                return true;
            }
            A.saveSettings();
            say(U("Done"));
            return true;
        }
        return false;
    }

    // ============================================================ spelling / thesaurus
    void spellStep(Pos from) {
        Editor& e = E();
        if (!spellAvailable()) return error("Spelling checker not available");
        Pos a, b;
        std::u32string word;
        std::vector<std::u32string> sugg;
        if (!nextMisspelling(from, a, b, word, sugg)) {
            e.endSel();
            say(U("Spelling check done"));
            return;
        }
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        std::u32string l = U("Not found: ") + word + U("  ");
        for (size_t i = 0; i < sugg.size(); ++i) l += itou((long long)i + 1) + U("=") + sugg[i] + U(" ");
        l += U(" S skip I ignore A add E edit: ");
        askKey(l, [this, a, b, word, sugg](char32_t c) {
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
                ask(U("Correction: "), word, [this, a, b](const std::u32string& w) {
                    if (!w.empty()) E().replaceWord(a, b, w);
                    spellStep(Pos{a.p, a.o + (int)w.size()});
                });
            } else
                spellStep(b);
        });
        pr.onCancel = [this]() { E().endSel(); };
    }
    void thesaurus() {
        Pos a, b;
        std::u32string head;
        std::vector<std::u32string> words;
        if (!thesAvailable()) return error("Thesaurus not available");
        if (!synonyms(a, b, head, words)) return error("Not in thesaurus");
        if (words.size() > 35) words.resize(35);
        std::u32string l = head + U(": ");
        for (size_t i = 0; i < words.size(); ++i) {
            char32_t key = i < 9 ? (char32_t)(U'1' + i) : (char32_t)(U'A' + (i - 9));
            l += std::u32string(1, key) + U("=") + words[i] + U(" ");
        }
        askKey(l, [this, a, b, words](char32_t c) {
            int i = -1;
            if (c >= U'1' && c <= U'9') i = (int)(c - U'1');
            else if (c >= U'A' && c <= U'Z') i = 9 + (int)(c - U'A');
            if (i >= 0 && i < (int)words.size()) E().replaceWord(a, b, words[i]);
        });
        // the list can be long: show it on the text area too
        thesLines.clear();
        std::u32string line;
        for (size_t i = 0; i < words.size(); ++i) {
            char32_t key = i < 9 ? (char32_t)(U'1' + i) : (char32_t)(U'A' + (i - 9));
            std::u32string item = std::u32string(1, key) + U("=") + words[i] + U("  ");
            if ((int)(line.size() + item.size()) > W - 2) {
                thesLines.push_back(line);
                line.clear();
            }
            line += item;
        }
        thesLines.push_back(line);
        pr.label = U("Thesaurus: ") + head + U(" - replace with which (Esc cancels)? ");
    }
    std::vector<std::u32string> thesLines;

    // ============================================================ directory
    void showDir(const std::u32string& spec) {
        std::wstring p = spec.empty() ? A.cwd() : argPath(spec);
        std::wstring pat = L"*.*";
        if (!isDir(p)) {
            pat = fileNameOf(p);
            p = dirOf(p);
        }
        dirPath = p;
        dir = listDir(p, pat);
        dir.erase(std::remove_if(dir.begin(), dir.end(), [](const DirEntry& d) { return d.name == L"."; }), dir.end());
        std::stable_sort(dir.begin(), dir.end(), [](const DirEntry& a, const DirEntry& b) {
            if (a.dir != b.dir) return a.dir;
            return lowerW(a.name) < lowerW(b.name);
        });
        dirSel = 0;
        dirTop = 0;
        mode = M_DIR;
    }
    void drawDir(Screen& s) {
        const XYScheme& C = sch();
        s.fill(0, 0, W, 1, U' ', C.cmd);
        s.text(0, 0, U("DIR ") + fromW(dirPath), C.cmd, W);
        s.fill(0, 1, W, 1, U' ', C.status);
        unsigned long long total = 0;
        for (auto& d : dir) total += d.size;
        s.text(0, 1, U("Directory of ") + upper(fromW(dirPath)) + U("   ") + itou((long long)dir.size()) + U(" files  ") +
                         itou((long long)(freeSpace(dirPath) / 1024)) + U("K free"),
               C.status, W);
        s.text(0, 2, U("RETURN calls the file, Esc returns"), C.ruler, W);
        int rows = H - 3;
        if (dirSel < dirTop) dirTop = dirSel;
        if (dirSel >= dirTop + rows) dirTop = dirSel - rows + 1;
        for (int i = dirTop; i < (int)dir.size() && i - dirTop < rows; ++i) {
            const DirEntry& d = dir[i];
            std::u32string n = fromW(d.name);
            std::u32string line = pad(n.size() > 30 ? n.substr(0, 29) + U("~") : n, 32);
            line += d.dir ? pad(U("<DIR>"), 12) : pad(itou((long long)d.size), 12);
            line += fmtFileTime(d.mtime, false);
            s.text(1, 3 + i - dirTop, line, i == dirSel ? C.block : C.text, W - 2);
        }
    }
    void dirKey(const Key& k) {
        int n = (int)dir.size();
        eatChar = true;
        switch (k.vk) {
            case VK_ESCAPE: mode = M_TEXT; return;
            case VK_UP: dirSel--; break;
            case VK_DOWN: dirSel++; break;
            case VK_PRIOR: dirSel -= H - 4; break;
            case VK_NEXT: dirSel += H - 4; break;
            case VK_HOME: dirSel = 0; break;
            case VK_END: dirSel = n - 1; break;
            case VK_RETURN:
            case FK(9): {
                if (dirSel < 0 || dirSel >= n) return;
                std::wstring base = dirPath;
                if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base += L'\\';
                if (dir[dirSel].dir) {
                    std::wstring p = A.fullPath(base + dir[dirSel].name);
                    showDir(fromW(p));
                    return;
                }
                mode = M_TEXT;
                if (openPath(base + dir[dirSel].name)) say(U("Done"));
                return;
            }
            default: eatChar = false; return;
        }
        dirSel = std::clamp(dirSel, 0, std::max(0, n - 1));
    }

    // ============================================================ help
    void showHelp() {
        helpPage = 0;
        mode = M_HELP;
    }
    void drawHelp(Screen& s) {
        const XYScheme& C = sch();
        const char* const* pg = kHelp[std::clamp(helpPage, 0, kHelpPages - 1)];
        s.fill(0, 0, W, 1, U' ', C.help);
        s.text(1, 0, U("XyWrite III Plus Help  -  ") + U(pg[0]), C.help, W - 2);
        for (int i = 1; pg[i] && i < 24; ++i) s.text(0, 1 + i, U(pg[i]), C.text, W);
        s.fill(0, H - 1, W, 1, U' ', C.status);
        s.text(1, H - 1, U("PgDn/PgUp more   any other key returns to the file"), C.status, W - 2);
    }
    void helpKey(const Key& k) {
        eatChar = true;
        if (k.vk >= 0x10 && k.vk <= 0x12) return;
        if (k.vk == VK_NEXT || k.vk == VK_DOWN || k.vk == VK_SPACE) {
            if (helpPage + 1 < kHelpPages) { ++helpPage; return; }
        } else if (k.vk == VK_PRIOR || k.vk == VK_UP) {
            if (helpPage > 0) --helpPage;
            return;
        }
        mode = M_TEXT;
    }
};

}  // namespace

Theme* makeXYTheme(App& a) { return new XYTheme(a); }
