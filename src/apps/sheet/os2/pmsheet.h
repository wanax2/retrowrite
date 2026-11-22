// pmsheet.h - a worksheet on an OS/2 canvas, shared by the graphical spreadsheet looks
// (1-2-3/G, IBM Works): the grid with column letters and row numbers, the cell pointer and the
// selected range, typing entries (VALUE / LABEL / EDIT and POINT mode, where arrows point at
// cells while a formula is typed), End + arrow, and charts of a sheet's graph settings.
//
// worksStyle: formulas typed and shown the way IBM Works writes them - =SUM(B2:B5) - which go
// into the sheet as 1-2-3's @SUM(B2..B5).
#pragma once
#include <string>
#include <vector>
#include "canvas.h"
#include "input.h"
#include "pmui.h"
#include "sheet.h"

namespace pmsheet {

enum Mode { M_READY = 0, M_VALUE, M_LABEL, M_EDIT, M_POINT };

struct View {
    int curC = 0, curR = 0, topR = 0, leftC = 0;
    bool sel = false;
    int ancC = 0, ancR = 0;          // the other corner of the selected range
    // the entry being typed
    int mode = M_READY;
    std::u32string buf;
    int caret = 0;
    int pointAt = -1, pointC = 0, pointR = 0, pointAncC = 0, pointAncR = 0;
    bool pointAnchored = false;
    bool endMode = false;
    bool eatChar = false;            // the '.' that anchored a POINT range
    bool worksStyle = false;
    // geometry of the last draw
    PmRect client, grid, colHead, rowHead;
    PmScroll vs, hs;
    std::vector<std::pair<int, int>> colX;   // (column, x) of the shown columns
    int rowH = 16, rows = 1, headW = 40;

    sheet::Range selection() const;
    std::string selText() const;     // "A1..C4" (or "A1:C4" in works style)
    void draw(Canvas& c, const sheet::Sheet& s, PmRect r, bool active);
    // the contents box text of the current cell (format tag, then what was typed)
    std::u32string contents(const sheet::Sheet& s) const;

    // input. key/ch return true when they used the event; `changed` is set when the sheet changed
    // and `msg` gets a message. In READY, ch() leaves '/' to the caller (the menu key).
    bool key(const Key& k, sheet::Sheet& s, std::u32string& msg, bool& changed);
    bool ch(char32_t c, sheet::Sheet& s);
    // a click (down) or drag (move) in the grid; true if it was in the grid
    bool mouse(int x, int y, bool drag, sheet::Sheet& s, std::u32string& msg, bool& changed);
    bool wheel(int lines);
    bool scrollHit(Canvas& c, int x, int y);
    bool commit(sheet::Sheet& s, std::u32string& msg, bool& changed);
    void cancel();
    void moveBy(int dc, int dr, bool extend);

private:
    bool hitCell(int x, int y, int& col, int& row) const;
    void endMove(const sheet::Sheet& s, int dc, int dr, bool extend);
    bool pointable() const;
    void startPoint();
    void updatePoint();
    void cycleAbsolute();
};

// IBM Works formulas <-> 1-2-3's
std::string fromWorks(const std::string& typed);   // "=SUM(B2:B5)" -> "@SUM(B2..B5)"
std::string toWorks(const std::string& lotus);     // "@SUM(B2..B5)" -> "=SUM(B2:B5)"

// charts of s.graph
bool graphData(const sheet::Sheet& s, std::vector<std::vector<double>>& ser, std::vector<std::u32string>& xl,
               std::vector<std::u32string>& legend, std::vector<int>& which);
void drawChart(Canvas& c, const sheet::Sheet& s, PmRect r);
// graph ranges from a range of data: the first column labels X, a first row of labels names the series
bool autoGraph(sheet::Sheet& s, const sheet::Range& r);

}  // namespace pmsheet
