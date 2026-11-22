// doc.h - document model: paragraphs of attributed characters
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

enum : uint8_t { A_BOLD = 1, A_UNDER = 2, A_ITALIC = 4,
                 A_INS = 0x40, A_DEL = 0x80 };  // revision marks (track changes): inserted / deleted text
constexpr uint8_t A_FORMAT = A_BOLD | A_UNDER | A_ITALIC;
enum : uint8_t { AL_LEFT = 0, AL_CENTER = 1, AL_RIGHT = 2, AL_JUSTIFY = 3 };
enum FileFmt { FMT_NONE = 0, FMT_TXT, FMT_RTF, FMT_DOCX };
enum TextEnc { ENC_AUTO = 0, ENC_UTF8, ENC_CP437, ENC_CP1252, ENC_UTF16LE, ENC_UTF16BE };
enum Eol : uint8_t { EOL_CRLF = 0, EOL_LF, EOL_CR };

// 4 bytes per character: 24-bit code point + 8 attribute bits
struct Ch {
    char32_t c : 24;
    char32_t a : 8;
    Ch() : c(0), a(0) {}
    Ch(char32_t ch, uint8_t at) : c(ch & 0xFFFFFF), a(at) {}
};
static_assert(sizeof(Ch) == 4, "Ch should pack into 4 bytes");

// footnote references are single characters in the text: NOTE_BASE + note id
constexpr char32_t NOTE_BASE = 0xF0000;
inline bool isNoteRef(char32_t c) { return c >= NOTE_BASE && c < 0x100000; }
// comment (annotation) anchors: COMMENT_BASE + comment id; text in Document::comments
constexpr char32_t COMMENT_BASE = 0x100000;
inline bool isCommentRef(char32_t c) { return c >= COMMENT_BASE && c < COMMENT_BASE + 0x10000; }
// fields used in headers and footers
constexpr char32_t FIELD_PAGE = 0x110000;   // page number
constexpr char32_t FIELD_PAGES = 0x110001;  // number of pages
inline bool isField(char32_t c) { return c >= FIELD_PAGE && c <= FIELD_PAGES; }
// characters that are not text (a reference, anchor or field)
inline bool isSpecialChar(char32_t c) { return c >= NOTE_BASE && c < 0x120000; }

// paragraph styles (Document::styles; Para::style indexes it, 0 = Normal)
struct StyleDef {
    std::u32string name;
    uint8_t attr = 0;                // character formatting the style adds (A_BOLD ...)
    uint8_t align = AL_LEFT;
    int16_t indL = 0, indR = 0;
    uint8_t level = 0;               // outline level: 0 body text, 1..9 headings
    uint8_t spaceBefore = 0;         // blank lines before (print / layout hint)
};
enum : uint8_t { STY_NORMAL = 0, STY_TITLE, STY_HEADING1, STY_HEADING2, STY_HEADING3, STY_HEADING4, STY_QUOTE, STY_BUILTIN };


enum : uint8_t { TAB_LEFT = 0, TAB_CENTER, TAB_RIGHT, TAB_DECIMAL };
struct TabStop {
    int16_t pos = 0;      // column from the left margin (0-based)
    uint8_t kind = TAB_LEFT;
};
inline bool operator==(const TabStop& a, const TabStop& b) { return a.pos == b.pos && a.kind == b.kind; }

// a table: column widths (text columns per cell; one border column between cells)
struct TableDef {
    std::vector<int16_t> widths;
    uint8_t border = 1;   // 0 none, 1 single lines, 2 double lines
};

struct Para {
    std::vector<Ch> t;
    uint8_t align = AL_LEFT;
    int16_t indL = 0, indR = 0;  // indents in columns
    bool pageBefore = false;     // hard page break before this paragraph
    uint16_t tabSet = 0;         // 1-based index into Document::tabSets (0 = evenly spaced tabs)
    uint16_t table = 0;          // 1-based index into Document::tables (0 = not in a table)
    uint16_t row = 0;            // table cell this paragraph belongs to
    uint8_t col = 0;
    uint8_t ncols = 0;           // newspaper columns (0 or 1 = normal text)
    uint8_t style = 0;           // index into Document::styles (0 = Normal)
    // paragraphs belong to the same "region" when they may be merged by deleting the break
    bool sameRegion(const Para& o) const { return table == o.table && (table == 0 || (row == o.row && col == o.col)); }
};

struct Comment {
    std::u32string author, initials, date;  // date: ISO 8601 "2026-10-12T14:30:00Z"
    std::vector<Para> text;
};

struct Pos {
    int p = 0, o = 0;
};
inline bool operator<(Pos a, Pos b) { return a.p < b.p || (a.p == b.p && a.o < b.o); }
inline bool operator==(Pos a, Pos b) { return a.p == b.p && a.o == b.o; }
inline bool operator!=(Pos a, Pos b) { return !(a == b); }
inline bool operator<=(Pos a, Pos b) { return !(b < a); }
inline bool operator>(Pos a, Pos b) { return b < a; }
inline bool operator>=(Pos a, Pos b) { return !(a < b); }

using Frag = std::vector<Para>;  // N paragraphs = N-1 paragraph breaks

struct DocSettings {
    int marginL = 10, marginR = 74;  // WordPerfect "Pos" columns (10 cpi)
    int tab = 5;                     // tab interval in columns
    int linesPerPage = 54;
    int width() const { return marginR - marginL + 1; }
    // headers, footers and page numbers (printed in the top / bottom margin; not in the body layout)
    std::vector<Para> header, footer;  // empty = none; may contain FIELD_PAGE / FIELD_PAGES
    uint8_t pageNumPos = 0;   // WP 4.2's choices: 0 none, 1 top left, 2 top centre, 3 top right,
                              // 4 alternating top, 5 bottom left, 6 bottom centre, 7 bottom right,
                              // 8 alternating bottom
    int pageNumStart = 1;     // number of the first page
    uint8_t pageNumFmt = 0;   // 0 1 2 3, 1 i ii iii, 2 I II III
    bool hfSkipFirst = false; // no header, footer or page number on the first page
    bool trackChanges = false;  // edits are recorded as revisions (A_INS / A_DEL)
};

class Document {
public:
    Document();
    std::vector<Para> paras;
    DocSettings set;
    std::wstring path;  // empty = untitled
    FileFmt fmt = FMT_NONE;
    bool dirty = false;
    // plain-text file properties, kept so a file is saved the way it came in
    TextEnc textEnc = ENC_UTF8;
    bool bom = false;
    Eol eol = EOL_CRLF;
    bool finalNewline = true;
    bool mixedEol = false;
    // what the file on disk looked like when we last loaded/saved it
    unsigned long long diskMtime = 0;
    long long diskSize = -1;
    bool follow = false;  // tail mode: reload and jump to the end when the file grows
    int number = 1;  // "Doc 1"
    int wordGoal = 0;  // words the writer is aiming for (0 = none; shown by word counts)
    int version = 0;  // bumps on every change (layout cache key)

    // tab stop sets and table layouts are append-only (paragraphs refer to them by index, and
    // undo snapshots may bring old references back); footnote texts live here too, keyed by id
    std::vector<std::vector<TabStop>> tabSets;
    std::vector<TableDef> tables;
    std::map<int, std::vector<Para>> notes;
    int nextNote = 1;
    std::map<int, Comment> comments;   // annotations, keyed by id (anchor: COMMENT_BASE + id)
    int nextComment = 1;
    int newComment(const Comment& c);  // returns the id; insert Ch{COMMENT_BASE + id}
    std::vector<StyleDef> styles;      // built-in ones first (ST_*); never shrinks
    const StyleDef& styleOf(const Para& P) const { return styles[P.style < styles.size() ? P.style : 0]; }
    int levelOf(const Para& P) const { return styleOf(P).level; }
    int findStyle(const std::u32string& name) const;   // -1 if none (case-insensitive)
    int addStyle(const StyleDef& s);                   // reuses one with the same name
    int addTabSet(const std::vector<TabStop>& stops);   // returns the 1-based index (reuses equal sets)
    int addTable(const TableDef& def);                  // returns the 1-based index
    const std::vector<TabStop>* tabsOf(const Para& P) const {
        return (P.tabSet && P.tabSet <= tabSets.size()) ? &tabSets[P.tabSet - 1] : nullptr;
    }
    const TableDef* tableOf(const Para& P) const {
        return (P.table && P.table <= tables.size()) ? &tables[P.table - 1] : nullptr;
    }
    int newNote(const std::vector<Para>& text);         // returns the id; insert Ch{NOTE_BASE + id}
    // paragraphs [first,last] of the table that paragraph p is in (false if not in a table)
    bool tableRange(int p, int& first, int& last) const;
    // paragraphs that come from another document: re-point their tab sets, tables and
    // footnote references at copies held by this document
    void adopt(const Document& from, std::vector<Para>& ps);
    // take everything from a freshly loaded document (paragraphs, settings, tables, notes)
    void takeContent(Document&& from);
    // raw structural edits (keep tracked positions and the layout journal right)
    void insertParas(int at, const std::vector<Para>& ps);
    void eraseParas(int at, int n);

    // positions that follow edits (cursor, block marks, markers ...)
    void track(Pos* p);
    void untrack(Pos* p);

    Pos insert(Pos at, const Frag& f, bool inheritProps);
    void erase(Pos a, Pos b);
    Frag extract(Pos a, Pos b) const;
    Pos end() const;
    Pos clamp(Pos p) const;
    bool empty() const { return paras.size() == 1 && paras[0].t.empty(); }
    void clear();
    void touch() {  // whole document changed (layout rebuilds everything)
        dirty = true;
        ++version;
        journalAll();
    }
    void touchParas(int p0, int p1) {  // paragraphs p0..p1 changed in place
        dirty = true;
        ++version;
        splice(p0, p1 - p0 + 1, p1 - p0 + 1);
    }

    // syntax colouring cache (syntax.cpp): start state of each paragraph, valid below synDirty
    std::vector<uint8_t> synState;
    int synDirty = 0;
    int synLang = -1;

    // change journal for incremental layout: paragraphs [at, at+removed) were
    // replaced by `inserted` paragraphs
    struct Splice {
        int at, removed, inserted;
    };
    std::vector<Splice> journal;
    unsigned long long journalBase = 0;  // sequence number of journal[0]
    bool journalOverflow = false;
    void splice(int at, int removed, int inserted);
    void journalAll();

    // undo
    struct Snap {  // paragraphs p0..p0+count-1 as they were, when the document had `total` paragraphs
        int p0 = 0, count = 0, total = 0;
        std::vector<Para> paras;
        DocSettings set;
        Pos cur;
        int noteId = 0;                // also restores the text of this footnote (footnote edits)
        std::vector<Para> note;
    };
    std::vector<Snap> undoStack, redoStack;
    void pushUndo(Pos cur, int p0 = 0, int p1 = -1);  // p1 < 0: whole document
    void pushNoteUndo(Pos cur, int id);               // before changing the text of footnote id
    bool undo(Pos& cur);
    bool redo(Pos& cur);

    static Frag fragFromText(const std::u32string& s, uint8_t attr = 0);
    static std::u32string fragText(const Frag& f, const char32_t* nl = U"\r\n");
    std::u32string text(Pos a, Pos b) const { return fragText(extract(a, b), U"\n"); }

private:
    std::vector<Pos*> tracked_;
    void eraseSimple(Pos a, Pos b);
    void clampTracked();
};
