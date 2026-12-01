// gdraw.h - the drawing engine of the GEM Draw look (no UI, no Windows): a page of objects
// (lines with arrowheads, polylines, rectangles, rounded rectangles, ovals, text), each with a
// line width, a line style and a fill pattern (gpaint's patterns); hit testing, moving and
// scaling them; drawing them on a gpaint::Bitmap; and the files: GEM metafiles (.GEM, the VDI
// records GEM Draw and GEM Output used, in raster coordinates; NDC files are read too) and SVG.
// tests/test_gdraw.cpp tests it natively; apps/gem/gem/gemdraw.cpp is the look.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "gpaint.h"

namespace gdraw {

enum Kind { K_LINE, K_POLY, K_RECT, K_RRECT, K_OVAL, K_TEXT, K_COUNT };
enum Dash { D_SOLID, D_LONG, D_DOT, D_DASHDOT, D_COUNT };
enum Ends { E_START = 1, E_END = 2 };

struct Pt {
    int x = 0, y = 0;
};
struct Obj {
    int kind = K_LINE;
    std::vector<Pt> p;            // line: 2, polyline: 2+, the box shapes: two corners, text: its top-left
    int width = 1;                // line width in pixels (1, 3, 5, 7)
    int dash = D_SOLID;
    bool filled = false;          // box shapes: painted inside with `fill`
    int fill = gpaint::PAT_BLACK; // a gpaint pattern
    int ends = 0;                 // lines and polylines: E_START / E_END arrowheads
    std::u32string text;          // K_TEXT: lines split on '\n'
    int style = 0;                // K_TEXT: gpaint::ST_BOLD / ST_ITALIC / ST_UNDER
};
struct Drawing {
    int w = 640, h = 880;         // the page in pixels (8 x 11 inches at 80 dpi)
    std::vector<Obj> objs;        // back to front
};

struct Box {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // inclusive, x0 <= x1, y0 <= y1
};
Box bbox(const Obj& o);
Box bbox(const Drawing& d, const std::vector<int>& which);
bool hit(const Obj& o, int x, int y, int tol = 3);
int hitTop(const Drawing& d, int x, int y, int tol = 3);   // the front-most object there, or -1
void move(Obj& o, int dx, int dy);
void scaleTo(Obj& o, const Box& from, const Box& to);    // fit the points of `from` into `to`

void render(const Obj& o, gpaint::Bitmap& b);
void render(const Drawing& d, gpaint::Bitmap& b);        // the page (b is resized to it)

// files
std::string saveGEM(const Drawing& d);
bool loadGEM(const std::string& data, Drawing& d, std::string& err);
std::string saveSVG(const Drawing& d);

}  // namespace gdraw
