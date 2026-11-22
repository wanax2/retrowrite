// editor.h - editing engine shared by both themes
#pragma once
#include <memory>
#include <string>
#include "doc.h"
#include "layout.h"

struct FindOpts {
    std::u32string text, repl;
    bool matchCase = false, wholeWord = false, backward = false;
    bool regex = false;          // ECMAScript regular expression, one paragraph at a time; $1.. in repl
    std::u32string error;        // set when the pattern doesn't compile
};

class Editor {
public:
    explicit Editor(std::shared_ptr<Document> d);  // several editors may share one document (split views)
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    std::shared_ptr<Document> doc;
    Layout lay;
    LayoutParams lp;

    Pos cur;                 // cursor
    Pos anchor;              // selection anchor
    bool selOn = false;      // selection active
    bool selSticky = false;  // WP block mode: stays on while moving
    Pos bb, bk;              // Turbo C Ctrl-K block marks
    bool bbSet = false, bkSet = false, blockHidden = false;
    Pos marks[10];
    bool markSet[10] = {};
    bool overwrite = false;
    bool autoIndent = false;
    bool enterEndsFormat = false;  // WordPerfect: [C], [A], [->Indent] end at the hard return
    bool forceWrap = false;  // e-mail editing (/wait, /clip): wrapped on screen in every look, saved as paragraphs
    int lockFrom = -1;       // paragraphs from here on are the quoted thread of a reply: read-only, dimmed
    uint8_t typingAttr = 0;
    int goalCol = -1;        // remembered column for up/down
    int top = 0, leftCol = 0;// scroll position (line index, column)
    FindOpts find;

    void relayout();
    void ensureLayout() {
        if (lay.stale(*doc, lp)) relayout();
    }
    int curLine();
    int curCol();

    // selection
    bool hasSel() const { return selOn && anchor != cur; }
    void selRange(Pos& a, Pos& b) const;
    bool blockValid() const { return bbSet && bkSet && bb < bk; }
    void startSel(bool sticky);
    void endSel();
    // "the block": selection if any, else Ctrl-K block
    bool getBlock(Pos& a, Pos& b) const;

    // movement (extend=true keeps selection growing)
    void moveTo(Pos p, bool extend, bool keepGoal = false);
    void left(bool ext);
    void right(bool ext);
    void up(bool ext, int n = 1);
    void down(bool ext, int n = 1);
    void wordLeft(bool ext);
    void wordRight(bool ext);
    void lineHome(bool ext);
    void lineEnd(bool ext);
    void docHome(bool ext);
    void docEnd(bool ext);
    void pageUp(int rows, bool ext);
    void pageDown(int rows, bool ext);
    void scrollToCursor(int rows, int cols);

    // editing
    // undo grouping: kind 1=typing,2=delete,0=other(always new); p0..p1 = paragraphs the edit touches
    // (any paragraphs it inserts or removes are accounted for automatically); p1 < 0 = whole document
    void beginEdit(int kind, int p0 = 0, int p1 = -1);
    void typeChar(char32_t c);
    void newline();
    void hardPage();
    void backspace();
    void del();
    void deleteSel();
    void delWordRight();
    void delWordAt();
    void delToLineEnd();
    void delLine();
    void delToPageEnd();
    void insertFrag(const Frag& f, bool inherit);
    void insertText(const std::u32string& s);
    void toggleAttr(uint8_t mask);   // on selection or typing attribute
    void setAttr(uint8_t mask, bool on);
    uint8_t attrAtCursor() const;
    void setAlign(uint8_t al);       // current para / selection; toggles back to left
    void indent(int l, int r);       // add to indents of current/selected paras
    void undo();
    void redo();

    // clipboard (internal + Windows text)
    Frag clip;
    std::u32string clipText;
    bool copy();
    bool cut();
    void paste(const Frag& f);

    // search
    bool findNext(bool fromCurrent = false);   // uses find
    void replaceCurrent();                     // replace the found (selected) text
    int replaceAll();                          // from cursor to end/start

    // word under the cursor (or the selection, if it is within one paragraph)
    bool wordAt(Pos& a, Pos& b) const;
    // replace [a,b) with text, keeping the original's capitalisation style
    void replaceWord(Pos a, Pos b, const std::u32string& with);

    // ---- tables (paragraphs tagged with table/row/col; see doc.h)
    bool inTable() const { return doc->paras[cur.p].table != 0; }
    void insertTable(int rows, int cols, int totalWidth = 0);  // after the current paragraph
    bool nextCell(int dir);            // Tab / Shift-Tab; Tab in the last cell adds a row
    void tableInsertRow(bool below);
    void tableDeleteRow();
    void tableInsertCol(bool right);
    void tableDeleteCol();
    void tableSetWidths(const std::vector<int16_t>& widths);
    void tableSetBorder(int border);   // 0 none, 1 single, 2 double
    void tableDelete();
    // ---- newspaper columns (n < 2 turns them off) for the selection, the current paragraph,
    // or from here to the end of the document
    void setColumns(int n, bool toEnd);
    // ---- tab stops (empty = evenly spaced) for the selection / current paragraph / to the end
    void setTabStops(const std::vector<TabStop>& stops, bool toEnd);
    const std::vector<TabStop>* tabStops() const { return doc->tabsOf(doc->paras[cur.p]); }
    // ---- footnotes
    int insertFootnote(const Frag& text);          // at the cursor; returns the note id
    int footnoteAt() const;                        // note whose reference is at/just before the cursor
    void setFootnoteText(int id, const Frag& text);

    // ---- column (box) selection: anchor..cur spans paragraphs x display columns
    bool colSel = false;
    bool colRect(int& p0, int& p1, int& c0, int& c1) const;  // c1 exclusive; false if no column selection
    bool inColRect(int p, int displayCol) const;
    std::u32string colText() const;               // lines joined with \n
    void colDelete();
    void colPaste(const std::u32string& text);    // each line at the cursor column on successive lines
    int offsetForCol(int p, int col) const;       // character offset where display column col starts
    static bool globalRegex;                      // RetroWrite setting: default of find.regex for new editors

    // ---- 1.7: styles and outline (headings are paragraphs whose style has a level)
    void setStyle(int style, bool toEnd = false); // current or selected paragraphs; also takes its align/indents
    int styleAt() const;                          // style of the cursor's paragraph
    int headingLevelAt() const;                   // 0 = body text
    bool outlineMove(int dir);                    // move the heading (with everything under it) up / down
    bool outlineLevel(int delta);                 // promote (-1) / demote (+1) the heading(s) at the cursor
    int renumberHeadings(bool on = true);         // literal "1." "1.1" numbers before headings (off: remove)
    struct OutlineItem { int p, level; std::u32string text; };
    std::vector<OutlineItem> outline() const;     // all headings in order

    // ---- 1.7: revisions (track changes) and comments
    bool tracking() const { return doc->set.trackChanges; }
    void setTracking(bool on);
    bool nextRevision(int dir);                   // select the next / previous inserted or deleted run
    int acceptRevisions(bool all);                // the selected (or cursor) run / everything; returns runs done
    int rejectRevisions(bool all);
    int revisionCount() const;
    int insertComment(const Frag& text, const std::u32string& author);  // at the cursor; returns id
    int commentAt() const;                        // comment anchored at / just before the cursor
    void setCommentText(int id, const Frag& text);
    void deleteComment(int id);

    // ---- 1.7: headers, footers, page numbers (undoable)
    void setHeader(bool footer, const Frag& text);
    void setPageNumbers(int pos, int start, int fmt);
    void setSkipFirstPage(bool on);

    // word count etc.
    void stats(int& words, int& chars, int& paras) const;
    static bool isWordChar(char32_t c);

private:
    std::u32string pendingRepl_;   // regex replacement for the current match
    Pos matchA_{-1, -1}, matchB_{-1, -1};
    bool regexFind(Pos start);
    int lastEditKind_ = 0;
    int groupLen_ = 0;
    Pos lastEditPos_{-1, -1};
    const void* lastSnap_ = nullptr;  // undo entry the current typing group lives in
    size_t lastSnapDepth_ = 0;
    void afterEdit();
};
