// layout.h - wraps paragraphs into display lines and pages (incremental)
//
// A display line (VLine) normally shows one piece of one paragraph.  Table rows and
// newspaper columns put several pieces side by side on one line: the first piece is in the
// VLine itself, the others are "segments" in an extra record, together with border
// decoration.  rowCells() turns any line into screen cells, so a look can draw it without
// knowing about tables, columns, tab stops or footnote references.
#pragma once
#include <algorithm>
#include "doc.h"
#include "screen.h"

enum LineKind : uint8_t { LK_TEXT = 0, LK_SOFTPAGE, LK_HARDPAGE, LK_BORDER };

struct LSeg {
    int p = 0, s = 0, e = 0;  // paragraph and [s,e) offsets
    int col0 = 0;             // screen column of the first char (indent, alignment and x0 included)
    int x0 = 0;               // left edge of the cell/column this piece lives in
    bool lastOfPara = true;
};

struct VLine {
    LineKind kind = LK_TEXT;
    bool lastOfPara = true;
    int p = 0, s = 0, e = 0;  // paragraph, [s,e) offsets (first piece)
    int col0 = 0;             // column of first char (indent + alignment)
    int page = 1;             // page number (1-based)
    int lineInPage = 1;       // 1-based
    int x0 = 0;               // left edge of the first piece's cell/column
    int extra = -1;           // index into Layout::extras (more pieces, borders), -1 = none
};

struct LExtra {
    std::vector<LSeg> segs;   // the other pieces on this line, left to right
    std::u32string deco;      // border characters by screen column (0 = nothing there)
};

struct LayoutParams {
    int width = 65;          // text columns
    int tab = 5;             // tab interval
    bool wrap = true;
    int linesPerPage = 0;    // 0 = no page breaks shown
    bool showPageLines = true;
};

// one screen column of a line, from rowCells()
enum : uint8_t { RC_EMPTY = 0, RC_TEXT, RC_TAB, RC_BORDER, RC_NOTE, RC_COMMENT };
// a comment anchor is one RC_COMMENT cell; ch is COMMENT_GLYPH (a look may draw its own glyph)
constexpr char32_t COMMENT_GLYPH = 0x00A4;
// footnote numbers 10..99 are drawn as one cell holding two small digits: NOTE_GLYPH + n
constexpr char32_t NOTE_GLYPH = 0xF1000;
inline bool isNoteGlyph(char32_t c) { return c >= NOTE_GLYPH + 10 && c < NOTE_GLYPH + 100; }
struct RowCell {
    char32_t ch = U' ';
    uint8_t a = 0;       // character attributes (A_BOLD ...)
    uint8_t kind = RC_EMPTY;
    int p = -1, o = 0;   // document position of the character (RC_TEXT/RC_TAB/RC_NOTE)
};

// 1.7: how every renderer shows revision marks (track changes), comment anchors and live
// spelling marks.  For a cell with attributes a drawn in colour `base` (the look's text colour):
//   fx  |= revisionFx(a)                      inserted text underlined, deleted text struck out
//   at   = revisionAttr(a, base, ins, del)    ins/del: the look's own colours (0 = derived from base)
//   RC_COMMENT cells: commentAttr(base, own)  misspelled words (App::spellLive): fx |= FX_WAVY
inline uint8_t revisionFx(uint8_t a) { return (a & A_DEL) ? FX_STRIKE : (a & A_INS) ? FX_UNDER : 0; }
inline bool revLightBg(uint8_t base) {
    uint8_t bg = base >> 4;
    return bg == LIGHTGRAY || bg == CYAN || bg == GREEN || bg >= DARKGRAY + 1;
}
inline uint8_t revisionAttr(uint8_t a, uint8_t base, uint8_t ins = 0, uint8_t del = 0) {
    if (!(a & (A_INS | A_DEL))) return base;
    uint8_t bg = base >> 4;
    if (a & A_DEL) return del ? del : AT(revLightBg(base) ? RED : (bg == RED ? YELLOW : LIGHTRED), bg);
    return ins ? ins : AT(revLightBg(base) ? (bg == LIGHTBLUE ? WHITE : BLUE) : (bg == GREEN ? YELLOW : LIGHTGREEN), bg);
}
inline uint8_t commentAttr(uint8_t base, uint8_t own = 0) {
    if (own) return own;
    return (base >> 4) == BROWN ? AT(WHITE, MAGENTA) : AT(BLACK, BROWN);
}

class Layout {
public:
    static constexpr int kColGap = 3;  // blank columns between newspaper columns
    // width of each of n newspaper columns on a line `width` wide
    static int columnWidth(int width, int n) { return n < 2 ? width : std::max(8, (width - kColGap * (n - 1)) / n); }
    std::vector<VLine> lines;   // includes page-break separator and table border lines
    std::vector<LExtra> extras;
    void build(const Document& d, const LayoutParams& lp);
    bool stale(const Document& d, const LayoutParams& lp) const;

    int lineOf(Pos p) const;                       // index into lines
    int colOf(const Document& d, Pos p) const;     // display column
    Pos posAt(const Document& d, int line, int col) const;
    int nextText(int line, int dir) const;         // next LK_TEXT line in direction
    int pages() const { return lines.empty() ? 1 : lines.back().page; }
    int firstLineOfPage(int page) const;

    // screen cells of a line, columns 0..width-1 (relative to the text area, before leftCol)
    void rowCells(const Document& d, int line, std::vector<RowCell>& out) const;
    // the pieces of a line (first piece + segments), left to right
    void pieces(int line, std::vector<LSeg>& out) const;
    const LExtra* extraOf(const VLine& v) const { return v.extra >= 0 ? &extras[v.extra] : nullptr; }
    // the piece of line `line` that holds position p (false if p isn't on that line)
    bool segOf(int line, Pos p, LSeg& out) const;

    // tab-aware width step: column after paragraph char i drawn at column col (col is relative
    // to the cell/column the paragraph lives in)
    int advanceAt(const Document& d, const Para& P, int i, int col) const {
        return P.t[i].c != U'\t' ? col + 1 : tabAdvance(d, P, i, col);
    }
    int tabAdvance(const Document& d, const Para& P, int i, int col) const;
    static int advance(char32_t c, int col, int tab) {
        return c == U'\t' ? (col / tab + 1) * tab : col + 1;
    }

    // footnotes: number shown for a note id (1, 2, ...) and the notes printed at the foot of
    // each page (pageNotes[page-1])
    int noteNumber(int id) const;
    std::vector<std::vector<int>> pageNotes;

    LayoutParams params;
    int rebuiltParas = 0;  // how many paragraphs the last build had to wrap (for tests)

private:
    struct PLine {
        int s, e, col0;
    };
    const Document* doc_ = nullptr;
    int version_ = -1;
    size_t nparas_ = 0;
    size_t journalSeen_ = 0;          // journal entries already applied
    unsigned long long journalBase_ = ~0ull;
    std::vector<std::vector<PLine>> per_;  // wrapped lines of each paragraph
    std::vector<int> paraFirst_;           // first line index for each paragraph
    std::vector<int> paraLast_;            // last line index for each paragraph
    std::vector<char> pageBefore_;         // hard page flags at the last flatten
    std::vector<char> hasNote_;            // paragraph contains a footnote reference
    std::map<int, int> noteNum_;
    bool special_ = false;                 // the last flatten had tables, columns or notes
    int widthFor(const Document& d, const Para& P) const;
    void wrapPara(const Document& d, const Para& P, std::vector<PLine>& out) const;
    void flatten(const Document& d);
};
