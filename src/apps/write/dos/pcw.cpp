// pcw.cpp - PC-Write 3.0 look (Quicksoft, Bob Wallace, 1987)
//
// The status line across the top (it also carries every prompt and message), the ruler line
// under it (L/R margins, T tab stops; F2 edits it), the text below.  The function keys follow
// the PC-Write keyboard template: F1 help screens, F2 ruler, F3 copy / F4 move marked text,
// F5 find / F6 replace, F7 mark characters / F8 mark lines (press once to start, move, press
// again to stop), F9 the file menu (save, load, print, exit), F10 line format, Esc the command
// line.  Grey- deletes (pushes) the marked text or the line, Grey+ pops the last deletion back.
// Alt-B / Alt-U / Alt-I are the font keys.  Program and plain text files are edited with wrap
// off ("Nowrap"), documents with word wrap between the ruler margins.
#include <map>
#include "look.h"
#include "merge.h"
#include "revise.h"

#ifndef VK_ADD
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#endif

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

struct PCScheme {
    const char* name;
    uint8_t text, bold, under, ital, mark, status, statusHi, ruler, rulerCur, page, help, helpKey, helpTitle;
};
const PCScheme kPC[] = {
    {"Blue (color)", AT(LIGHTGRAY, BLUE), AT(WHITE, BLUE), AT(LIGHTCYAN, BLUE), AT(LIGHTGREEN, BLUE), AT(BLUE, LIGHTGRAY),
     AT(BLACK, CYAN), AT(WHITE, CYAN), AT(YELLOW, BLUE), AT(BLUE, YELLOW), AT(LIGHTBLUE, BLUE), AT(LIGHTGRAY, BLUE),
     AT(YELLOW, BLUE), AT(BLACK, CYAN)},
    {"Black (color)", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTCYAN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(BLACK, CYAN), AT(BLACK, LIGHTGRAY), AT(BLUE, LIGHTGRAY), AT(BROWN, BLACK), AT(BLACK, BROWN),
     AT(DARKGRAY, BLACK), AT(LIGHTGRAY, BLACK), AT(LIGHTCYAN, BLACK), AT(BLACK, LIGHTGRAY)},
    {"Monochrome", AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY),
     AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(DARKGRAY, BLACK),
     AT(LIGHTGRAY, BLACK), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY)},
    {"Amber", AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BROWN, BLACK), AT(YELLOW, BLACK), AT(BLACK, BROWN),
     AT(BLACK, BROWN), AT(BLACK, BROWN), AT(BROWN, BLACK), AT(BLACK, YELLOW), AT(BROWN, BLACK), AT(BROWN, BLACK),
     AT(YELLOW, BLACK), AT(BLACK, BROWN)},
    {"Green screen", AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK),
     AT(BLACK, GREEN), AT(BLACK, GREEN), AT(BLACK, GREEN), AT(GREEN, BLACK), AT(BLACK, LIGHTGREEN), AT(GREEN, BLACK),
     AT(GREEN, BLACK), AT(LIGHTGREEN, BLACK), AT(BLACK, GREEN)},
};
const int kNumPC = (int)(sizeof kPC / sizeof kPC[0]);

// help screens: first line is the title; ~x~ = key highlight
const char* kHelp[][22] = {
    {"Cursor movement and editing",
     "",
     "  ~Arrows~        char / line      ~Ctrl-Left/Right~  word left/right",
     "  ~Home~ / ~End~    start/end line   ~Ctrl-Home/End~    top / end of file",
     "  ~PgUp~ / ~PgDn~   prev / next      ~Ctrl-PgUp/PgDn~   previous / next file",
     "",
     "  ~Ins~           Push (insert) / Over (overtype), shown on the status line",
     "  ~Del~           delete the character at the cursor",
     "  ~Backspace~     delete the character to the left",
     "  ~Ctrl-T~        delete word right           ~Ctrl-Bksp~   delete word left",
     "  ~Ctrl-End~      (with Shift) delete to end of line",
     "  ~Enter~         end the paragraph           ~Ctrl-Enter~  hard page break",
     "  ~Tab~           tab to the next tab stop (T # > ^) on the ruler",
     "",
     "  ~Alt-Bksp~      undo the last change        ~Alt-Shift-Bksp~  redo",
     "                (Ctrl-Z / Ctrl-Y also work - RetroWrite extras)",
     "",
     "  Typing goes in where the cursor is.  In Push mode the text to the right",
     "  is pushed over; in Over mode it is typed over.",
     nullptr},
    {"Marking, copying and moving text",
     "",
     "  ~F7~            mark characters: press F7 at the start, move the cursor,",
     "                press F7 again to stop.  The marked text is highlighted.",
     "  ~F8~            mark whole lines the same way",
     "  ~Alt-F7~        unmark",
     "",
     "  ~F3~            copy the marked text to the cursor",
     "  ~F4~            move the marked text to the cursor",
     "  ~Grey -~        delete (push) the marked text; with nothing marked,",
     "                delete (push) the line the cursor is on",
     "  ~Grey +~        pop: put the last deleted text back at the cursor",
     "                (deletions stack up; pop again for the one before)",
     "",
     "  RetroWrite extras (Windows clipboard):",
     "  ~Shift-Del~     cut marked text     ~Ctrl-Ins~  copy     ~Shift-Ins~  paste",
     "  ~Shift-arrows~  mark as you move",
     nullptr},
    {"Find, replace, files",
     "",
     "  ~F5~            find text (forward)          ~Shift-F5~   find backward",
     "  ~Ctrl-F5~       find the same text again",
     "  ~F6~            replace: asks for the text, the replacement, then each",
     "                time Y=replace  N=skip  A=all the rest  Esc=stop",
     "  ~Alt-G~         go to a page (12) or a line (L120)",
     "",
     "  ~F9~            file menu:  F9 or S save   N save under a new name",
     "                L load a file   C clear (new file)   W next file",
     "                Q quit this file   P print   F print to a PDF file",
     "                X exit PC-Write (asks to save changed files)",
     "  At a file name prompt, Up/Down bring back recently used files.",
     "",
     "  ~Esc~           command line: G go to, S spelling, T thesaurus, U undo,",
     "                R redo, W wrap on/off, C colors, D DOS command, X exit",
     nullptr},
    {"Ruler, margins, fonts and format",
     "",
     "  The ruler line under the status line holds the margins and tab stops:",
     "    L left margin  R right margin  T tab  # decimal tab  - filler",
     "    (RetroWrite extras: > right-aligned tab, ^ centred tab)",
     "  ~F2~            edit the ruler: move with the arrows, type L R T # > ^",
     "                where you want it, - or Space removes a tab, E makes tabs",
     "                evenly spaced every so many columns; F2/Esc when done.",
     "                Tabs apply from this paragraph on, like a PC-Write ruler.",
     "  ~Alt-F2~        Wrap / Nowrap (program files start in Nowrap)",
     "",
     "  ~Alt-B~ bold    ~Alt-U~ underline    ~Alt-I~ italic    ~Alt-N~ normal",
     "                (on the marked text, or for what you type next)",
     "",
     "  ~F10~           line format: C center  R right  J justify  L left",
     "                I indent  O outdent  P page break  N footnote (new, or",
     "                revise the one at the cursor; F10 or Esc stores it)",
     "                H header/footer/page numbers  S style (heading 1-4 ...)",
     "  ~Alt-F9~        check spelling from the cursor",
     "  ~Alt-F10~       thesaurus for the word at the cursor",
     nullptr},
    {"Headers, merge, macros, revisions",
     "",
     "  ~F10 H~         H header lines, B bottom (footer) lines: typed in a window",
     "                of their own; # is the page number, ## the number of pages.",
     "                # sets where page numbers go, F skips the first page.",
     "  ~F9 M~ / ~Alt-M~  merge: F puts a \xAB" "field\xBB at the cursor, D merges with a",
     "                data file (.CSV .TXT .XLSX) into a new file, P prints it",
     "  ~Alt-R~         record a keyboard macro on a key or name (Alt-R stops)",
     "  ~Alt-P~         play a macro (\"A,5\" plays macro A five times)",
     "  ~Alt-K~         count words, lines, pages (of the marked text, if any)",
     "  ~Alt-V~         revisions: T track changes, N/B next/back, A accept,",
     "                R reject, Y/Z all, C compare with an older file, L list",
     "  ~Alt-C~         comment: new, or revise the one at the cursor (\xA4);",
     "                its text shows on the status line when the cursor is there",
     "  ~Alt-O~         outline of the headings      ~Alt-E~  setup (ED.DEF):",
     "                timed backup, .BAK files, spell as you type, your name",
     "  ~Esc M~         all of these from the command line menu",
     nullptr},
    {"About PC-Write and RetroWrite",
     "",
     "  PC-Write 3.0, by Bob Wallace, Quicksoft, Seattle (1987).  Shareware:",
     "  copy it, share it, and if you use it, register (it was $89 back then).",
     "",
     "  This is RetroWrite showing the PC-Write look.  Files are ordinary",
     "  Windows files: .DOC/.TXT plain text, .RTF and .DOCX keep bold,",
     "  underline and italic.  The status line shows the text encoding of",
     "  plain text files.",
     "",
     "  ~Ctrl-Shift-T~  next look           ~Ctrl-Shift-L~  pick a look",
     "  ~Alt-Enter~     full screen         ~Esc C~         change colors",
     "  ~Alt-X~         exit",
     "",
     "  Press F1 or PgDn for the next help screen, PgUp for the previous,",
     "  Esc to go back to your text.",
     nullptr},
};
const int kNumHelp = (int)(sizeof kHelp / sizeof kHelp[0]);

class PCWTheme : public LookBase {
public:
    explicit PCWTheme(App& a) : LookBase(a) {}
    const wchar_t* name() const override { return L"PC-Write 3"; }

    void onActivate() override {
        helpPage = -1;
        rulerMode = false;
        note.ed.reset();
        markMode = 0;
        thesOn = false;
        pr = Prompt{};
        say(U("PC-Write 3.0 (C) 1987 Quicksoft. Shareware: copy it, share it! F1=Help"));
    }

protected:
    bool busy() const override { return helpPage >= 0 || rulerMode || thesOn || (bool)note; }

private:
    int helpPage = -1;
    bool rulerMode = false;
    int rulerCol = 0;
    int markMode = 0;  // 0 none, 1 characters (F7), 2 lines (F8)
    bool thesOn = false;
    std::u32string thesHead;
    std::vector<std::u32string> thesWords, thesLines;
    std::vector<Frag> pushed;  // Grey- stack, Grey+ pops
    std::map<const Document*, bool> wrapOv;
    int textTop = 2;
    NoteEd note;  // footnote being written (F10 N)

    const PCScheme& C() const { return kPC[std::clamp(A.opt("pcw.colors", 0), 0, kNumPC - 1)]; }

    bool wrapOn(const Editor& e) const {
        auto it = wrapOv.find(e.doc.get());
        if (it != wrapOv.end()) return it->second;
        return !isCodeFile(e);
    }
    void layoutFor(Editor& e) {
        bool w = wrapOn(e);
        setLayout(e, w, e.doc->set.width(), e.doc->set.tab, w ? e.doc->set.linesPerPage : 0, true);
    }
    TextStyle style() const {
        const PCScheme& c = C();
        TextStyle st;
        st.text = c.text;
        st.bold = c.bold;
        st.under = c.under;
        st.ital = c.ital;
        st.boldUnder = c.bold;
        st.sel = c.mark;
        st.realUnder = true;
        st.softPage = U'-';
        st.hardPage = U'=';
        st.pageAttr = c.page;
        return st;
    }
    int textRows() const { return std::max(1, H - textTop); }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        const PCScheme& c = C();
        Editor& e = E();
        layoutFor(e);
        s.clear(c.text);
        s.curOn = false;
        if (helpPage >= 0) {
            drawHelp(s);
            return;
        }
        if (note) {
            drawNote(s);
            return;
        }
        TextStyle st = style();
        bool cursorInText = pr.type == Prompt::NONE && !rulerMode;
        drawText(s, e, 0, textTop, W, textRows(), st, cursorInText, [&](int row, int li) {
            if (li < 0) return;
            const VLine& v = e.lay.lines[li];
            if (v.kind == LK_SOFTPAGE || v.kind == LK_HARDPAGE) {
                int pg = v.page + (v.kind == LK_SOFTPAGE ? 1 : 0);
                if (v.kind == LK_HARDPAGE) s.put(0, textTop + row, 0x2640, c.page);  // the form feed
                std::u32string lab = U(" page ") + itou(pg) + U(" ");
                s.text(std::max(1, std::min(W, e.lp.wrap ? e.lp.width : W) - (int)lab.size() - 2), textTop + row,
                       lab, c.page);
            }
        });
        drawRuler(s, e, 1);
        drawStatus(s, e, 0);
        if (thesOn) drawThes(s);
    }

private:
    void drawStatus(Screen& s, Editor& e, int y) {
        const PCScheme& c = C();
        s.fill(0, y, W, 1, U' ', c.status);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, y, c.status, c.statusHi);
            return;
        }
        if (!msg.empty()) {
            s.text(1, y, fitMsg(msg, W - 2), c.statusHi, W - 2);
            return;
        }
        int li = e.lay.lineOf(e.cur);
        const VLine& v = e.lay.lines[li];
        bool w = wrapOn(e);
        std::u32string l = U(" ");
        l += e.overwrite ? U("Over") : U("Push");
        l += w ? U(" Wrap") : U(" Nowrap");
        if (markMode) l += U(" Mark");
        if (A.macroRecording()) l += U(" Rec");
        if (e.tracking()) l += U(" Track");
        if (w) {
            l += U("  Page ") + itou(v.page) + U("  Line ") + itou(v.lineInPage);
        } else {
            l += U("  Line ") + itou(e.cur.p + 1);
        }
        l += U("  Col ") + itou(e.lay.colOf(*e.doc, e.cur) + 1);
        int x = s.text(0, y, l, c.status);
        std::u32string r;
        if (e.doc->fmt == FMT_TXT || e.doc->fmt == FMT_NONE) {
            if (!e.doc->path.empty()) r += A.encLabel(e) + U("  ");
        } else {
            r += A.encLabel(e) + U("  ");
        }
        if (A.eds.size() > 1) r += U("[") + itou(A.curEd + 1) + U("/") + itou((long long)A.eds.size()) + U("] ");
        r += upper(docName(e)) + (e.doc->dirty ? U("*") : U(" "));
        int rx = W - (int)r.size();
        if (rx < x + 1) rx = x + 1;
        std::u32string mid = U("F1=Help  Esc=Cmd  F9=File");
        std::u32string cm = commentLine(e);
        if (!cm.empty()) {  // the comment at the cursor
            std::u32string nm = upper(docName(e)) + (e.doc->dirty ? U("*") : U(" "));
            int nx = std::max(x + 1, W - (int)nm.size());
            cm = U("Comment ") + cm;
            if ((int)cm.size() > nx - x - 3) cm = cm.substr(0, std::max(0, nx - x - 4)) + U("~");
            s.text(x + 1, y, cm, c.statusHi);
            s.text(nx, y, nm, c.status, W - nx);
            return;
        }
        if (rx - x < (int)mid.size() + 4) mid = U("F1=Help  Esc=Cmd");
        if (rx - x < (int)mid.size() + 4) mid = U("F1=Help");
        int mx = x + std::max(1, (rx - x - (int)mid.size()) / 2);
        if (mx + (int)mid.size() < rx) s.text(mx, y, mid, c.statusHi);
        s.text(rx, y, r, c.status, W - rx);
    }

    void drawNote(Screen& s) {
        const PCScheme& c = C();
        Editor& n = *note.ed;
        drawText(s, n, 0, textTop, W, textRows(), style(), pr.type == Prompt::NONE);
        drawRuler(s, n, 1);
        s.fill(0, 0, W, 1, U' ', c.status);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, 0, c.status, c.statusHi);
            return;
        }
        int x = s.text(0, 0, U(" ") + (n.overwrite ? U("Over") : U("Push")) + U(" ") + scratchTitle(note) +
                                 U("  Line ") + itou(n.cur.p + 1) + U("  Col ") + itou(n.lay.colOf(*n.doc, n.cur) + 1),
                       c.status);
        std::u32string r = (note.kind == SK_HEADER || note.kind == SK_FOOTER ? U("#=page no. ##=pages  ") : U("")) +
                           U("F10 or Esc = done, back to ") + upper(docName(E())) + U(" ");
        if (x + 2 + (int)r.size() > W) r = U("F10/Esc = done ");
        s.text(std::max(x + 2, W - (int)r.size()), 0, r, c.statusHi);
    }

    // ruler character for a tab stop kind
    static char32_t stopGlyph(int kind) {
        return kind == TAB_DECIMAL ? U'#' : kind == TAB_RIGHT ? U'>' : kind == TAB_CENTER ? U'^' : U'T';
    }

    void drawRuler(Screen& s, Editor& e, int y) {
        const PCScheme& c = C();
        bool w = wrapOn(e);
        e.ensureLayout();
        const Para& P = e.doc->paras[e.cur.p];
        int x0 = pieceLeft(e);  // table cell / newspaper column the cursor is in
        int L = x0 + (w ? P.indL : 0);
        int R = w ? std::max(L + 1, x0 + pieceWidth(e) - 1 - P.indR) : -1;
        int tab = std::max(1, e.lp.tab);
        bool own = ownStops(*e.doc, P);
        int curCol = rulerMode ? rulerCol : e.lay.colOf(*e.doc, e.cur);
        for (int x = 0; x < W; ++x) {
            int col = x + e.leftCol;
            char32_t ch = U'-';
            int k = own ? stopKindAt(*e.doc->tabsOf(P), col - x0) : -1;
            if ((w && col > R) || col < x0) ch = U' ';
            else if (col == L) ch = U'L';
            else if (col == R) ch = U'R';
            else if (k >= 0) ch = stopGlyph(k);
            else if (!own && col > x0 && (col - x0) % tab == 0) ch = U'T';
            uint8_t at = c.ruler;
            if (col == curCol) at = c.rulerCur;
            s.put(x, y, ch, at);
        }
        if (rulerMode) {
            int x = rulerCol - e.leftCol;
            if (x >= 0 && x < W) {
                s.curX = x;
                s.curY = y;
                s.curOn = true;
                s.curBlock = false;
            }
        }
    }

    void drawHelp(Screen& s) {
        const PCScheme& c = C();
        s.fill(0, 0, W, 1, U' ', c.status);
        s.text(1, 0, U("PC-Write Help screen ") + itou(helpPage + 1) + U(" of ") + itou(kNumHelp), c.status, W - 33);
        std::u32string r = U("F1=More  PgUp=Back  Esc=Resume ");
        s.text(W - (int)r.size(), 0, r, c.statusHi);
        int bw = std::min(W, 80), bx = (W - bw) / 2;
        int bh = std::min(H - 1, 22);
        s.fill(bx, 1, bw, bh, U' ', c.help);
        s.box(bx, 1, bw, bh, c.help, true);
        std::u32string t = U(" ") + U(kHelp[helpPage][0]) + U(" ");
        s.text(bx + (bw - (int)t.size()) / 2, 1, t, c.helpTitle);
        for (int i = 1; kHelp[helpPage][i] && 1 + i < bh - 1; ++i)
            s.hot(bx + 1, 1 + i, kHelp[helpPage][i], c.help, c.helpKey);
    }

    void drawThes(Screen& s) {
        const PCScheme& c = C();
        int n = (int)thesWords.size();
        int rows = std::min(n, 35);
        int avail = H - textTop - 2;
        int lines = std::min((int)thesLines.size(), std::max(1, avail - 3 - (rows + 2) / 3));
        int bw = std::min(W - 4, 76), bh = std::min(H - textTop - 1, 4 + lines + (rows + 2) / 3);
        int bx = (W - bw) / 2, by = textTop + 1;
        s.fill(bx, by, bw, bh, U' ', c.help);
        s.box(bx, by, bw, bh, c.help, false);
        s.text(bx + 2, by, U(" Thesaurus: ") + thesHead + U(" "), c.helpTitle);
        int y = by + 1;
        for (int i = 0; i < lines && y < by + bh - 1; ++i) s.text(bx + 2, y++, thesLines[i], c.help, bw - 4);
        ++y;
        int colw = (bw - 4) / 3;
        for (int i = 0; i < rows; ++i) {
            int yy = y + i / 3, xx = bx + 2 + (i % 3) * colw;
            if (yy >= by + bh - 1) break;
            char32_t k = i < 9 ? U'1' + i : U'A' + (i - 9);
            s.put(xx, yy, k, c.helpKey);
            s.text(xx + 2, yy, thesWords[i], c.help, colw - 3);
        }
    }

    // ============================================================ input
public:
    void onKey(const Key& k) override {
        eatChar = false;
        Editor& e = E();
        layoutFor(e);
        if (helpPage >= 0) {
            helpKey(k);
            return;
        }
        if (rulerMode) {
            rulerKey(k);
            return;
        }
        if (note && pr.type == Prompt::NONE) {
            noteKey(k);
            return;
        }
        if (promptKey(k)) {
            if (pr.type == Prompt::NONE) thesOn = false;
            return;
        }
        thesOn = false;
        msg.clear();
        editKey(k);
        updateMark(E());
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (helpPage >= 0) return;
        if (rulerMode) {
            rulerChar(c);
            return;
        }
        if (note && pr.type == Prompt::NONE) {
            if (c >= 32) note.ed->typeChar(c);
            return;
        }
        if (promptChar(c)) {
            if (pr.type == Prompt::NONE) thesOn = false;
            return;
        }
        if (c < 32) return;
        msg.clear();
        Editor& e = E();
        layoutFor(e);
        e.typeChar(c);
        updateMark(e);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (helpPage >= 0 || rulerMode || pr.type != Prompt::NONE) return;
        if (note) {
            if (y >= textTop && (ev == ME_DOWN || ev == ME_MOVE)) {
                note.ed->moveTo(posAt(*note.ed, 0, textTop, x, y), ev == ME_MOVE);
                noScroll = true;
            }
            return;
        }
        Editor& e = E();
        layoutFor(e);
        if (y < textTop) return;
        if (ev == ME_DOWN || ev == ME_DBL) {
            e.moveTo(posAt(e, 0, textTop, x, y), false);
            noScroll = true;
        } else if (ev == ME_MOVE) {
            e.moveTo(posAt(e, 0, textTop, x, y), true);
            noScroll = true;
        }
        updateMark(e);
    }
    void onWheel(int lines) override {
        if (helpPage >= 0) {
            helpPage = std::clamp(helpPage + (lines > 0 ? 1 : -1), 0, kNumHelp - 1);
            return;
        }
        Editor& e = E();
        layoutFor(e);
        e.ensureLayout();
        e.top = std::clamp(e.top + lines, 0, std::max(0, (int)e.lay.lines.size() - 1));
        noScroll = true;
    }

private:
    void helpKey(const Key& k) {
        if (k.vk == FK(1) || k.vk == VK_NEXT || k.vk == VK_DOWN || k.vk == VK_RETURN || k.vk == VK_SPACE) {
            if (++helpPage >= kNumHelp) helpPage = -1;
        } else if (k.vk == VK_PRIOR || k.vk == VK_UP) {
            if (helpPage > 0) --helpPage;
        } else if (k.vk == VK_ESCAPE) {
            helpPage = -1;
        }
        eatChar = true;
    }

    // ------------------------------------------------------------ footnotes (F10 N)
    void startNote() {
        Editor& e = E();
        markMode = 0;
        int id = e.footnoteAt();
        noteOpen(note, e, id);
        say(U(id ? "Revising footnote " : "New footnote ") + itou(note.number));
    }
    void noteKey(const Key& k) {
        Editor& n = *note.ed;
        msg.clear();
        if (k.vk == FK(10) || k.vk == VK_ESCAPE) {
            eatChar = true;
            if (note.kind != SK_NOTE) {
                std::u32string what = scratchTitle(note);
                bool had = note.id != 0 || (note.kind == SK_HEADER ? !E().doc->set.header.empty()
                                            : note.kind == SK_FOOTER ? !E().doc->set.footer.empty() : false);
                bool full = scratchClose(note, E(), U'#', fromW(A.set.userName));
                say(full ? what + U(" stored") : had ? what + U(" removed") : what + U(" empty: not added"));
                return;
            }
            int num = note.number;
            bool rev = note.id != 0;
            int id = noteClose(note, E());
            say(id ? U("Footnote ") + itou(num) + (rev ? U(" revised") : U(" added")) : U("Empty footnote not added"));
            return;
        }
        if (k.alt && !k.ctrl) {
            eatChar = true;
            if (k.vk == 'B') n.toggleAttr(A_BOLD);
            else if (k.vk == 'U') n.toggleAttr(A_UNDER);
            else if (k.vk == 'I') n.toggleAttr(A_ITALIC);
            else if (k.vk == 'N') n.setAttr(A_BOLD | A_UNDER | A_ITALIC, false);
            else if (k.vk == VK_BACK) k.shift ? n.redo() : n.undo();
            return;
        }
        if (k.vk == VK_TAB || k.vk == VK_RETURN) eatChar = true;
        noteEditKey(n, k, textRows());
    }

    // ------------------------------------------------------------ ruler (F2)
    void rulerKey(const Key& k) {
        Editor& e = E();
        switch (k.vk) {
            case VK_LEFT: rulerCol = std::max(0, rulerCol - 1); break;
            case VK_RIGHT: rulerCol = std::min(250, rulerCol + 1); break;
            case VK_HOME: rulerCol = 0; break;
            case VK_END: rulerCol = std::max(0, e.lp.wrap ? e.lp.width - 1 : W - 1); break;
            case VK_TAB: {  // to the next stop on the ruler
                int x0 = pieceLeft(e);
                std::vector<TabStop> v = stopsOf(*e.doc, e.doc->paras[e.cur.p], e.lp.tab, 250);
                int to = -1;
                for (const TabStop& t : v)
                    if (x0 + t.pos > rulerCol) {
                        to = x0 + t.pos;
                        break;
                    }
                if (to >= 0) rulerCol = std::min(250, to);
                break;
            }
            case VK_DELETE: rulerChar(U'-'); rulerCol = std::max(0, rulerCol - 1); break;
            case VK_ESCAPE:
            case VK_RETURN:
                rulerMode = false;
                msg.clear();
                break;
            default:
                if (k.vk == FK(2)) {
                    rulerMode = false;
                    msg.clear();
                }
                break;
        }
        if (rulerCol - e.leftCol >= W) e.leftCol = rulerCol - W + 8;
        if (rulerCol < e.leftCol) e.leftCol = std::max(0, rulerCol - 8);
    }
    void rulerChar(char32_t ch) {
        Editor& e = E();
        Document& d = *e.doc;
        char32_t u = upc(ch);
        Para& P = d.paras[e.cur.p];
        int x0 = pieceLeft(e);
        if (u == U'L') {
            int R = e.lp.wrap ? pieceWidth(e) - 1 - P.indR : 1000;
            if (rulerCol - x0 >= R - 5 || rulerCol < x0) {
                error("Left margin must be left of the right margin");
                return;
            }
            e.indent(rulerCol - x0 - P.indL, 0);
            say(U("Ruler: left margin of this paragraph set to column ") + itou(rulerCol + 1));
        } else if (u == U'R') {
            if (!e.lp.wrap) {
                error("Nowrap: the right margin applies only with Wrap on (Alt-F2)");
                return;
            }
            if (rulerCol < P.indL + 10) {
                error("Right margin too close to the left margin");
                return;
            }
            d.set.marginR = d.set.marginL + rulerCol;
            d.touch();
            say(U("Ruler: right margin set to column ") + itou(rulerCol + 1));
        } else if (u == U'T' || u == U'#' || u == U'>' || u == U'^' || u == U'D') {
            int pos = rulerCol - x0;
            if (pos < 1) {
                error("Tab stops must be right of the left edge");
                return;
            }
            int kind = u == U'T' ? TAB_LEFT : (u == U'#' || u == U'D') ? TAB_DECIMAL : u == U'>' ? TAB_RIGHT : TAB_CENTER;
            std::vector<TabStop> v = stopsOf(d, P, e.lp.tab, std::max(e.lp.wrap ? pieceWidth(e) : 160, pos + 1));
            setStopAt(v, pos, kind);
            e.setTabStops(v, true);
            static const char* kn[] = {"Tab", "Centred tab", "Right-aligned tab", "Decimal tab"};
            say(U("Ruler: ") + U(kn[kind]) + U(" at column ") + itou(rulerCol + 1) + U(" from this paragraph on"));
            ++rulerCol;
        } else if (u == U'-' || u == U' ') {
            int pos = rulerCol - x0;
            std::vector<TabStop> v = stopsOf(d, P, e.lp.tab, std::max(e.lp.wrap ? pieceWidth(e) : 160, pos + 1));
            if (stopKindAt(v, pos) >= 0) {
                setStopAt(v, pos, -1);
                e.setTabStops(v, true);
                say(U("Ruler: tab at column ") + itou(rulerCol + 1) + U(" removed"));
            }
            ++rulerCol;
        } else if (u == U'E') {
            int every = rulerCol - x0;
            if (every < 1) {
                error("Put the cursor where the first tab stop should be, then E");
                return;
            }
            d.set.tab = every;
            e.setTabStops({}, true);
            d.touch();
            say(U("Ruler: tab stops every ") + itou(every) + U(" columns"));
        } else {
            A.beep();
        }
    }

    // ------------------------------------------------------------ marking
    Pos nextLineStart(Editor& e, Pos p) {
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(p)];
        if (!v.lastOfPara) return Pos{v.p, v.e};
        if (v.p + 1 < (int)e.doc->paras.size()) return Pos{v.p + 1, 0};
        return Pos{v.p, (int)e.doc->paras[v.p].t.size()};
    }
    Pos lineStart(Editor& e, Pos p) {
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(p)];
        return Pos{v.p, v.s};
    }
    void updateMark(Editor& e) {
        if (!markMode) return;
        Pos a = e.marks[9], b = e.cur;
        if (b < a) std::swap(a, b);
        if (markMode == 2) {
            a = lineStart(e, a);
            b = nextLineStart(e, b);
        } else if (b.o < (int)e.doc->paras[b.p].t.size()) {
            ++b.o;  // the character under the cursor is marked too
        }
        e.bb = a;
        e.bk = b;
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
    }
    void startMark(int mode) {
        Editor& e = E();
        if (markMode == mode) {
            markMode = 0;
            Pos a, b;
            say(e.getBlock(a, b) ? U("Marked.  F3=Copy  F4=Move  Grey-=Delete  Alt-F7=Unmark") : U("Nothing marked"));
            return;
        }
        e.endSel();
        e.marks[9] = e.cur;
        markMode = mode;
        updateMark(e);
        say(mode == 1 ? U("Marking characters: move the cursor, then F7 again")
                      : U("Marking lines: move the cursor, then F8 again"));
    }
    void unmark() {
        Editor& e = E();
        markMode = 0;
        e.bbSet = e.bkSet = false;
        e.endSel();
    }
    bool marked(Pos& a, Pos& b) {
        Editor& e = E();
        if (!e.getBlock(a, b)) {
            error("Nothing is marked: use F7 or F8 to mark text first");
            return false;
        }
        return true;
    }
    void copyMarked(bool move) {
        Editor& e = E();
        Pos a, b;
        if (!marked(a, b)) return;
        markMode = 0;
        if (move && e.cur > a && e.cur < b) {
            error("Can't move marked text inside itself");
            return;
        }
        Frag f = e.doc->extract(a, b);
        e.marks[8] = e.cur;
        if (move) {
            e.cut();
            e.moveTo(e.marks[8], false);
        }
        e.endSel();
        Pos at = e.cur;
        e.insertFrag(f, false);
        // the copy becomes the marked text
        e.bb = at;
        e.bk = e.cur;
        e.bbSet = e.bkSet = true;
        e.blockHidden = false;
        e.moveTo(at, false);
        say(move ? U("Moved") : U("Copied"));
    }
    void pushDelete() {
        Editor& e = E();
        Pos a, b;
        markMode = 0;
        if (!e.getBlock(a, b)) {
            a = lineStart(e, e.cur);
            b = nextLineStart(e, e.cur);
            if (a == b) {
                A.beep();
                return;
            }
            e.endSel();
            e.bb = a;
            e.bk = b;
            e.bbSet = e.bkSet = true;
            e.blockHidden = false;
        }
        pushed.push_back(e.doc->extract(a, b));
        if (pushed.size() > 50) pushed.erase(pushed.begin());
        e.cut();
        e.bbSet = e.bkSet = false;
        say(U("Pushed (") + itou((long long)pushed.size()) + U(" on the stack).  Grey+ pops it back"));
    }
    void popDelete() {
        Editor& e = E();
        if (pushed.empty()) {
            error("Nothing to pop: the delete stack is empty");
            return;
        }
        Frag f = pushed.back();
        pushed.pop_back();
        e.endSel();
        Pos at = e.cur;
        e.insertFrag(f, false);
        e.moveTo(at, false);
        say(U("Popped (") + itou((long long)pushed.size()) + U(" left on the stack)"));
    }

    // ------------------------------------------------------------ editing keys
    void editKey(const Key& k) {
        Editor& e = E();
        int rows = textRows();
        bool sh = k.shift, ct = k.ctrl, al = k.alt;
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            fkey(k.vk - FK(1) + 1, sh, ct, al);
            return;
        }
        if (al && !ct) {
            altKey(k);
            return;
        }
        switch (k.vk) {
            case VK_LEFT: ct ? e.wordLeft(sh) : e.left(sh); return;
            case VK_RIGHT: ct ? e.wordRight(sh) : e.right(sh); return;
            case VK_UP: e.up(sh); return;
            case VK_DOWN: e.down(sh); return;
            case VK_HOME: ct ? e.docHome(sh) : e.lineHome(sh); return;
            case VK_END:
                if (ct && sh) e.delToLineEnd();
                else if (ct) e.docEnd(false);
                else e.lineEnd(sh);
                return;
            case VK_PRIOR:
                if (ct) switchDoc(-1);
                else e.pageUp(rows - 1, sh);
                return;
            case VK_NEXT:
                if (ct) switchDoc(1);
                else e.pageDown(rows - 1, sh);
                return;
            case VK_INSERT:
                if (sh) A.paste(e);
                else if (ct) {
                    Pos a, b;
                    if (e.getBlock(a, b)) {
                        A.copy(e);
                        say(U("Copied to the Windows clipboard"));
                    } else error("Nothing is marked");
                } else {
                    e.overwrite = !e.overwrite;
                }
                return;
            case VK_DELETE:
                if (sh) {
                    Pos a, b;
                    if (e.getBlock(a, b)) {
                        markMode = 0;
                        A.cut(e);
                    } else error("Nothing is marked");
                } else if (ct) e.delWordRight();
                else e.del();
                return;
            case VK_BACK:
                if (ct) {
                    Pos p = e.cur;
                    e.wordLeft(false);
                    Pos q = e.cur;
                    if (q < p) {
                        e.anchor = q;
                        e.cur = p;
                        e.selOn = true;
                        e.deleteSel();
                    }
                } else e.backspace();
                return;
            case VK_RETURN:
                if (ct) e.hardPage();
                else e.newline();
                return;
            case VK_TAB:
                e.typeChar(U'\t');
                eatChar = true;
                return;
            case VK_ESCAPE: escMenu(); return;
            case VK_SUBTRACT:
                if (!ct) pushDelete();
                eatChar = true;
                return;
            case VK_ADD:
                popDelete();
                eatChar = true;
                return;
            default: break;
        }
        if (ct && !al) {
            switch (k.vk) {
                case 'Z': e.undo(); return;
                case 'Y': e.redo(); return;
                case 'T': e.delWordRight(); return;
                case 'G': gotoPrompt(); return;
                default: return;
            }
        }
    }

    void altKey(const Key& k) {
        Editor& e = E();
        eatChar = true;
        switch (k.vk) {
            case 'B': e.toggleAttr(A_BOLD); say(U("Bold font")); return;
            case 'U': e.toggleAttr(A_UNDER); say(U("Underline font")); return;
            case 'I': e.toggleAttr(A_ITALIC); say(U("Italic font")); return;
            case 'N':
                e.setAttr(A_BOLD | A_UNDER | A_ITALIC, false);
                say(U("Normal font"));
                return;
            case 'G': gotoPrompt(); return;
            case 'X': exitCheck(); return;
            case 'R': macroRecordKey(); return;
            case 'P': macroPlayKey(); return;
            case 'K': say(countLine(A, e)); return;
            case 'V': reviseMenu(); return;
            case 'C': startComment(); return;
            case 'O': A.openOutline(e); return;
            case 'M': mergeMenu(); return;
            case 'E': setupMenu(); return;
            case VK_BACK:
                if (k.shift) e.redo();
                else e.undo();
                return;
            default: return;
        }
    }

    void fkey(int n, bool sh, bool ct, bool al) {
        Editor& e = E();
        switch (n) {
            case 1:
                helpPage = 0;
                return;
            case 2:
                if (al || sh) {
                    toggleWrap();
                } else {
                    rulerMode = true;
                    rulerCol = e.lay.colOf(*e.doc, e.cur);
                    say(U("Ruler: arrows move, L R margins, T # > ^ tabs, - clears, E even tabs, F2/Esc done"));
                }
                return;
            case 3:
                if (ct) {
                    A.copy(e);
                    say(U("Copied to the Windows clipboard"));
                } else copyMarked(false);
                return;
            case 4:
                if (sh) pushDelete();
                else copyMarked(true);
                return;
            case 5:
                if (ct) {
                    if (!findText(e.find.text, e.find.matchCase, false, e.find.backward)) notFound(e.find.text);
                } else findPrompt(sh);
                return;
            case 6:
                replacePrompt();
                return;
            case 7:
                if (al || sh) {
                    unmark();
                    say(U("Unmarked"));
                } else startMark(1);
                return;
            case 8:
                if (al || sh) {
                    unmark();
                    say(U("Unmarked"));
                } else startMark(2);
                return;
            case 9:
                if (al) spellFrom(e.cur);
                else fileMenu();
                return;
            case 10:
                if (al) thesaurus();
                else formatMenu();
                return;
            default: return;
        }
    }

    void switchDoc(int d) {
        int n = (int)A.eds.size();
        if (n < 2) {
            say(U("Only one file is being edited (F9 L loads another)"));
            return;
        }
        markMode = 0;
        A.selectDoc((A.curEd + d + n) % n);
        say(U("File ") + itou(A.curEd + 1) + U(" of ") + itou(n) + U(": ") + upper(docName(E())));
    }

    void toggleWrap() {
        Editor& e = E();
        bool w = !wrapOn(e);
        wrapOv[e.doc.get()] = w;
        layoutFor(e);
        e.leftCol = 0;
        say(w ? U("Wrap: lines wrap between the ruler margins") : U("Nowrap: lines run on to the right"));
    }

    // ------------------------------------------------------------ menus on the status line
    void escMenu() {
        askKey(U("Cmd: G=Goto S=Spell T=Thes U=Undo R=Redo W=Wrap C=Colors D=DOS X=Exit M=More "),
               [this](char32_t c) {
                   Editor& e = E();
                   switch (c) {
                       case U'G': gotoPrompt(); break;
                       case U'S': spellFrom(e.cur); break;
                       case U'T': thesaurus(); break;
                       case U'U': e.undo(); break;
                       case U'R': e.redo(); break;
                       case U'W': toggleWrap(); break;
                       case U'C': {
                           int i = (A.opt("pcw.colors", 0) + 1) % kNumPC;
                           A.setOpt("pcw.colors", i);
                           say(U("Colors: ") + U(kPC[i].name) + U("   (Esc C again for the next set)"));
                           break;
                       }
                       case U'D':
                           ask(U("DOS command: "), U(""), [this](const std::u32string& v) { A.runCommand(toW(v)); });
                           break;
                       case U'X': exitCheck(); break;
                       case U'M': moreMenu(); break;
                       default: break;
                   }
               });
    }

    void moreMenu() {
        askKey(U("More: K=Count G=Goal V=Revise A=Comment O=Outline M=Merge R/P=Macro E=Setup "),
               [this](char32_t c) {
                   Editor& e = E();
                   switch (c) {
                       case U'K': say(countLine(A, e)); break;
                       case U'G':
                           ask(U("Word goal for this file (0 = none): "), itou(e.doc->wordGoal),
                               [this](const std::u32string& v) {
                                   Editor& e = E();
                                   e.doc->wordGoal = std::max(0, (int)std::wcstol(toW(v).c_str(), nullptr, 10));
                                   say(countLine(A, e));
                               });
                           break;
                       case U'V': reviseMenu(); break;
                       case U'A': startComment(); break;
                       case U'O': A.openOutline(e); break;
                       case U'M': mergeMenu(); break;
                       case U'R': macroRecordKey(); break;
                       case U'P': macroPlayKey(); break;
                       case U'E': setupMenu(); break;
                       default: break;
                   }
               });
    }

    // ------------------------------------------------------------ 1.7: macros (Alt-R / Alt-P)
    std::u32string lastMacro = U"A";
    void macroRecordKey() {
        if (A.macroRecording()) {
            A.macroStop();
            say(U("Macro ") + lastMacro + U(" recorded.  Alt-P plays it"));
            return;
        }
        ask(U("Record a macro on key (letter, digit or a name): "), lastMacro, [this](const std::u32string& v) {
            std::u32string n = upper(v);
            if (n.empty()) return;
            lastMacro = n;
            A.macroRecord(n);
            say(U("Recording macro ") + n + U(": type the keys, then Alt-R to stop"));
        });
    }
    void macroPlayKey() {
        if (A.macroRecording()) {
            error("Stop recording first (Alt-R)");
            return;
        }
        ask(U("Play macro (Up/Down = list; name,times): "), lastMacro, [this](const std::u32string& v) {
            std::u32string n = upper(v);
            int times = 1;
            size_t cm = n.find(U',');
            if (cm != std::u32string::npos) {
                times = std::max(1, (int)std::wcstol(toW(n.substr(cm + 1)).c_str(), nullptr, 10));
                n.resize(cm);
            }
            while (!n.empty() && n.back() == U' ') n.pop_back();
            if (n.empty()) return;
            lastMacro = n;
            if (!A.macroPlay(n, times)) error(toW(U("No macro ") + n));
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

    // ------------------------------------------------------------ 1.7: revisions and comments (Alt-V, Alt-C)
    void reviseMenu() {
        Editor& e = E();
        std::u32string lab = U("Revise") + U(e.tracking() ? " (tracking on)" : "") +
                             U(": T=Track N/B=Next/Back A=Accept R=Reject Y/Z=All yes/no C=Compare L=List ");
        askKey(lab, [this](char32_t c) {
            Editor& e = E();
            switch (c) {
                case U'T':
                    e.setTracking(!e.tracking());
                    say(e.tracking() ? U("Tracking changes: insertions and deletions are marked")
                                     : U("Tracking off"));
                    break;
                case U'N':
                case U'B':
                    if (!e.nextRevision(c == U'N' ? 1 : -1)) say(U("No more revisions"));
                    else say(U("Revision marked.  Alt-V A accepts it, Alt-V R rejects it"));
                    break;
                case U'A':
                case U'R': {
                    int n = c == U'A' ? e.acceptRevisions(false) : e.rejectRevisions(false);
                    say(n ? itou(n) + U(c == U'A' ? " accepted" : " rejected") + U(", ") + itou(e.revisionCount()) + U(" left")
                          : U("No revision at the cursor (N finds the next one)"));
                    break;
                }
                case U'Y':
                case U'Z': {
                    int n = c == U'Y' ? e.acceptRevisions(true) : e.rejectRevisions(true);
                    say(itou(n) + U(c == U'Y' ? " revisions accepted" : " revisions rejected"));
                    break;
                }
                case U'C':
                    askFile(U("Compare with the older file: "), [this](const std::wstring& p) {
                        std::wstring err;
                        std::u32string m = compareRun(A, E(), p, err);
                        if (!err.empty()) error(err);
                        else say(m);
                    });
                    break;
                case U'L': A.openRevisions(e); break;
                default: break;
            }
        });
    }
    void startComment() {
        Editor& e = E();
        markMode = 0;
        int id = e.commentAt();
        scratchOpen(note, e, SK_COMMENT, id, U'#');
        say(U(id ? "Revising the comment at the cursor" : "New comment: type it, F10 stores it (empty = delete)"));
    }

    // ------------------------------------------------------------ 1.7: headers, footers, page numbers (F10 H)
    void headerMenu() {
        Editor& e = E();
        const DocSettings& d = e.doc->set;
        std::u32string lab = U("Page: H=Header B=Bottom (footer) #=Number (") + itou(d.pageNumPos) +
                             U(") F=First page ") + U(d.hfSkipFirst ? "(skip) " : "(print) ");
        askKey(lab, [this](char32_t c) {
            Editor& e = E();
            if (c == U'H' || c == U'B') {
                markMode = 0;
                scratchOpen(note, e, c == U'H' ? SK_HEADER : SK_FOOTER, 0, U'#');
                say(U(c == U'H' ? "Header" : "Footer") + U(" lines: # = page number, ## = pages.  F10 when done"));
            } else if (c == U'#' || c == U'N') {
                askKey(U("Page number: 0=None 1/2/3=Top L/C/R 5/6/7=Bottom L/C/R 4/8=Alternating "),
                       [this](char32_t c) {
                           if (c < U'0' || c > U'8') return;
                           int pos = c - U'0';
                           Editor& e = E();
                           if (!pos) {
                               e.setPageNumbers(0, e.doc->set.pageNumStart, e.doc->set.pageNumFmt);
                               say(U("No page numbers"));
                               return;
                           }
                           ask(U("First page number: "), itou(e.doc->set.pageNumStart), [this, pos](const std::u32string& v) {
                               Editor& e = E();
                               int st = std::max(1, (int)std::wcstol(toW(v).c_str(), nullptr, 10));
                               e.setPageNumbers(pos, st, e.doc->set.pageNumFmt);
                               say(U("Page numbers at position ") + itou(pos) + U(", starting with ") + itou(st));
                           });
                       });
            } else if (c == U'F') {
                e.setSkipFirstPage(!e.doc->set.hfSkipFirst);
                say(e.doc->set.hfSkipFirst ? U("No header, footer or page number on the first page")
                                           : U("Header, footer and page number on every page"));
            }
        });
    }

    // ------------------------------------------------------------ 1.7: mail merge (F9 M, Alt-M)
    void mergeMenu() {
        askKey(U("Merge: F=Field here D=Data file -> new file P=Merge and print L=Merge screen "),
               [this](char32_t c) {
                   Editor& e = E();
                   if (c == U'F') {
                       ask(U("Field name: "), U(""), [this](const std::u32string& v) {
                           if (v.empty()) return;
                           E().insertFrag(mergeFieldFrag(v, MSYN_WORD), false);
                       });
                   } else if (c == U'D' || c == U'P') {
                       bool print = c == U'P';
                       std::wstring def = mergeDataFileOf(*e.doc);
                       askFile(U("Data file (.CSV .TXT .XLSX): "), [this, print](const std::wstring& p) {
                           std::wstring err;
                           std::u32string m = mergeRun(A, E(), p, print, err);
                           if (!err.empty()) error(err);
                           else say(m);
                       }, fromW(def));
                   } else if (c == U'L') {
                       A.openMerge(e);
                   }
               });
    }

    // ------------------------------------------------------------ 1.7: setup (ED.DEF)
    void setupMenu() {
        const Settings& t = A.set;
        std::u32string lab = U("Setup: B=Backup (") + (t.backupMinutes ? itou(t.backupMinutes) + U(" min") : U("off")) +
                             U(") K=Keep .BAK (") + U(t.keepBak ? "on" : "off") + U(") S=Spell as you type (") +
                             U(t.liveSpell ? "on" : "off") + U(") U=User ");
        askKey(lab, [this](char32_t c) {
            Settings& t = A.set;
            if (c == U'B') {
                ask(U("Timed backup every how many minutes (0 = off): "), itou(t.backupMinutes),
                    [this](const std::u32string& v) {
                        A.set.backupMinutes = std::clamp((int)std::wcstol(toW(v).c_str(), nullptr, 10), 0, 999);
                        A.saveSettings();
                        say(A.set.backupMinutes ? U("Timed backup every ") + itou(A.set.backupMinutes) + U(" minutes")
                                                : U("Timed backup off"));
                    });
            } else if (c == U'K') {
                t.keepBak = !t.keepBak;
                A.saveSettings();
                say(t.keepBak ? U("Saving keeps the old version as .BAK") : U("No .BAK files"));
            } else if (c == U'S') {
                t.liveSpell = !t.liveSpell;
                A.saveSettings();
                say(t.liveSpell ? U("Spell as you type: misspelled words are marked") : U("Spell as you type off"));
            } else if (c == U'U') {
                ask(U("Your name (for revisions and comments): "), fromW(t.userName), [this](const std::u32string& v) {
                    if (v.empty()) return;
                    A.set.userName = toW(v);
                    A.saveSettings();
                    say(U("User name: ") + v);
                });
            }
        });
    }

    void fileMenu() {
        askKey(U("File: F9=Save N=Name L=Load C=Clear W=Next Q=Quit P=Print F=PDF M=Merge X=Exit "),
               [this](char32_t c) {
                   Editor& e = E();
                   switch (c) {
                       case U'\r':
                       case U'S':
                           saveCurrent([this]() { say(U("Saved ") + upper(docName(E()))); }, "Save as file name: ");
                           break;
                       case U'N':
                           askFile(U("New file name to save as: "),
                                   [this](const std::wstring& p) {
                                       if (saveTo(p)) say(U("Saved as ") + upper(docName(E())));
                                   },
                                   e.doc->path.empty() ? U("") : fromW(e.doc->path));
                           break;
                       case U'L':
                           askFile(U("File to edit? "), [this](const std::wstring& p) {
                               markMode = 0;
                               if (openPath(p)) {
                                   Editor& n = E();
                                   say(n.doc->path.empty() || !fileExists(n.doc->path)
                                           ? U("New file ") + upper(docName(n))
                                           : U("Loaded ") + upper(docName(n)));
                               }
                           });
                           break;
                       case U'C':
                           markMode = 0;
                           A.newDoc();
                           say(U("New file.  F9 S saves it (you will be asked for a name)"));
                           break;
                       case U'W': switchDoc(1); break;
                       case U'Q':
                           markMode = 0;
                           closeCurrent([this]() { say(U("File closed")); });
                           break;
                       case U'P': printDoc(true); break;
                       case U'F': {
                           std::u32string def = e.doc->path.empty() ? U("NONAME.PDF") : fromW(e.doc->path);
                           size_t dot = def.rfind(U'.');
                           size_t sl = def.find_last_of(U"\\/");
                           if (dot != std::u32string::npos && (sl == std::u32string::npos || dot > sl)) def.resize(dot);
                           if (!e.doc->path.empty()) def += U(".pdf");
                           askFile(U("Print to PDF file: "), [this](const std::wstring& p) {
                               if (pdfTo(p)) say(U("Printed to ") + fromW(p));
                           }, def);
                           break;
                       }
                       case U'M': mergeMenu(); break;
                       case U'X': exitCheck(); break;
                       default: break;
                   }
               });
    }

    void formatMenu() {
        askKey(U("Format: C=Ctr R=Right J=Just L=Left I=Ind O=Outd P=Page N=Note H=Hdr S=Style "),
               [this](char32_t c) {
                   Editor& e = E();
                   switch (c) {
                       case U'C': e.setAlign(AL_CENTER); break;
                       case U'R': e.setAlign(AL_RIGHT); break;
                       case U'J': e.setAlign(AL_JUSTIFY); break;
                       case U'L': e.setAlign(AL_LEFT); break;
                       case U'I': e.indent(std::max(1, e.doc->set.tab), 0); break;
                       case U'O': e.indent(-std::max(1, e.doc->set.tab), 0); break;
                       case U'P': {
                           Pos p = e.cur;
                           if (p.o > 0) e.newline();
                           e.doc->paras[e.cur.p].pageBefore = true;
                           e.doc->touchParas(e.cur.p, e.cur.p);
                           break;
                       }
                       case U'N': startNote(); break;
                       case U'H': headerMenu(); break;
                       case U'S':
                           askKey(U("Style: N=Normal T=Title 1-4=Heading level Q=Quote  O=Outline view "),
                                  [this](char32_t c) {
                                      Editor& e = E();
                                      if (c == U'O') {
                                          A.openOutline(e);
                                          return;
                                      }
                                      int st = styleByKey(c);
                                      if (st < 0) return;
                                      e.setStyle(st);
                                      say(U("Style: ") + e.doc->styles[st].name);
                                  });
                           break;
                       default: break;
                   }
               });
    }

    std::u32string saveQuestion(Editor& e) override {
        return U("Save ") + upper(docName(e, false)) + U(" before leaving?  Y=Yes  N=No (changes lost)  Esc=Resume ");
    }

    // ------------------------------------------------------------ find / replace / go to
    void notFound(const std::u32string& v) {
        Editor& e = E();
        if (!e.find.error.empty()) {
            msg = U("Bad search pattern: ") + e.find.error;
            A.beep();
        } else say(U("Not found: ") + v);
    }
    void findPrompt(bool backward) {
        Editor& e = E();
        ask(backward ? U("Find backward: ") : U("Find: "), e.find.text, [this, backward](const std::u32string& v) {
            if (v.empty()) return;
            if (!findText(v, false, false, backward)) notFound(v);
            else say(U("Found.  Ctrl-F5 finds it again"));
        });
    }
    void replacePrompt() {
        Editor& e = E();
        ask(U("Replace: "), e.find.text, [this](const std::u32string& v) {
            if (v.empty()) return;
            Editor& e = E();
            ask(U("Replace \"") + v + U("\" with: "), e.find.repl, [this, v](const std::u32string& r) {
                Editor& e = E();
                e.find.text = v;
                e.find.repl = r;
                e.find.matchCase = false;
                e.find.wholeWord = false;
                e.find.backward = false;
                replaceLoop([this](int n) {
                                if (!E().find.error.empty()) notFound(U(""));
                                else say(itou(n) + U(" replaced"));
                            },
                            "Replace this one?  Y=Yes  N=No  A=All the rest  Esc=Stop ");
            });
        });
    }
    void gotoPrompt() {
        ask(U("Go to page (or L and a line number): "), U(""), [this](const std::u32string& v0) {
            Editor& e = E();
            std::u32string v;
            for (char32_t c : v0)
                if (c != U' ') v += c;
            if (v.empty()) return;
            bool line = upc(v[0]) == U'L' || !wrapOn(e);
            bool page = upc(v[0]) == U'P';
            if (line || page) {
                if (upc(v[0]) == U'L' || page) v.erase(0, 1);
            }
            long n = std::strtol(toUtf8(v).c_str(), nullptr, 10);
            if (n < 1) {
                error("Type a page number, or L and a line number");
                return;
            }
            e.ensureLayout();
            if (!line) {
                if (n > e.lay.pages()) n = e.lay.pages();
                int li = e.lay.firstLineOfPage((int)n);
                e.moveTo(e.lay.posAt(*e.doc, li, 0), false);
                say(U("Page ") + itou(n));
            } else if (!wrapOn(e)) {
                int p = std::min((int)n - 1, (int)e.doc->paras.size() - 1);
                e.moveTo(Pos{p, 0}, false);
                say(U("Line ") + itou(p + 1));
            } else {
                int cnt = 0, li = 0;
                for (int i = 0; i < (int)e.lay.lines.size(); ++i)
                    if (e.lay.lines[i].kind == LK_TEXT) {
                        li = i;
                        if (++cnt == n) break;
                    }
                e.moveTo(e.lay.posAt(*e.doc, li, 0), false);
                say(U("Line ") + itou(cnt));
            }
        });
    }

    // ------------------------------------------------------------ spelling / thesaurus
    void spellFrom(Pos from) {
        if (!spellAvailable()) {
            error("The spelling checker is not available on this computer");
            return;
        }
        Pos a, b;
        std::u32string word;
        std::vector<std::u32string> sugg;
        if (!nextMisspelling(from, a, b, word, sugg)) {
            E().endSel();
            say(U("Spelling check done: no more misspelled words"));
            return;
        }
        Editor& e = E();
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        std::u32string lab = U("Spell \"") + word + U("\"? ");
        std::u32string tail = U(" I=Ignore A=Add Enter=Skip Esc=Stop ");
        for (size_t i = 0; i < sugg.size() && i < 9; ++i) {
            std::u32string one = itou((long long)i + 1) + U("=") + sugg[i] + U(" ");
            if ((int)(lab.size() + one.size() + tail.size()) > W) break;
            lab += one;
        }
        lab += tail;
        askKey(lab, [this, a, b, word, sugg](char32_t c) {
            Editor& e = E();
            e.endSel();
            if (c >= U'1' && c <= U'9' && (size_t)(c - U'1') < sugg.size()) {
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
            E().endSel();
            E().moveTo(a, false);
            say(U("Spelling check stopped"));
        };
    }

    void thesaurus() {
        Pos a, b;
        thesLines.clear();
        if (!thesAvailable()) {
            error("The thesaurus is not available");
            return;
        }
        if (!synonyms(a, b, thesHead, thesWords, &thesLines)) {
            error("No synonyms found for the word at the cursor");
            return;
        }
        if (thesWords.size() > 35) thesWords.resize(35);
        thesOn = true;
        askKey(U("Thesaurus: press the number or letter of a word to use it, Esc to leave "),
               [this, a, b](char32_t c) {
                   thesOn = false;
                   int i = -1;
                   if (c >= U'1' && c <= U'9') i = c - U'1';
                   else if (c >= U'A' && c <= U'Z') i = 9 + (c - U'A');
                   if (i >= 0 && i < (int)thesWords.size()) {
                       E().replaceWord(a, b, thesWords[i]);
                       say(U("Replaced with \"") + thesWords[i] + U("\""));
                   }
               });
        pr.onCancel = [this]() { thesOn = false; };
    }
};

}  // namespace

Theme* makePCWTheme(App& a) { return new PCWTheme(a); }
