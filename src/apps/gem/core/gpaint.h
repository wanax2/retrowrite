// gpaint.h - the drawing engine of the GEM Paint look (no UI, no Windows): a black-and-white
// bitmap, GEM Paint's fill patterns, the pencil / brush / spray / line / rectangle / oval / flood
// fill and text operations, selections (copy, flip, invert, paste), and the files: GEM's .IMG
// (the run-length coded "bit image" of GEM Paint and Ventura) and Windows .BMP (1-bit written;
// 1, 4, 8, 24 and 32-bit read, colours dithered to black and white). tests/test_gpaint.cpp
// tests it natively; apps/gem/gem/gempaint.cpp is the look.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gpaint {

struct Bitmap {
    int w = 0, h = 0;
    std::vector<uint8_t> px;  // 1 = black, row by row
    Bitmap() {}
    Bitmap(int ww, int hh) { resize(ww, hh); }
    void resize(int ww, int hh) {
        w = ww;
        h = hh;
        px.assign((size_t)w * h, 0);
    }
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    bool get(int x, int y) const { return in(x, y) && px[(size_t)y * w + x]; }
    void set(int x, int y, bool b) {
        if (in(x, y)) px[(size_t)y * w + x] = b ? 1 : 0;
    }
    void clear() { std::fill(px.begin(), px.end(), (uint8_t)0); }
    int black() const;  // pixels set (tests)
};

// the patterns: 8 x 8, bit 0x80 the leftmost pixel; 1 = black
const int NPAT = 24;
extern const uint8_t kPatterns[NPAT][8];
const int PAT_WHITE = 0, PAT_BLACK = 1;
inline bool patBit(int pat, int x, int y) { return (kPatterns[pat][y & 7] >> (7 - (x & 7))) & 1; }

// a pen paints a square of `size` pixels centred on the point with a pattern
void dab(Bitmap& b, int x, int y, int size, int pat);
void line(Bitmap& b, int x0, int y0, int x1, int y1, int size, int pat);
// shapes in the box between two corners; frame (line width, pattern) and / or fill pattern
void rect(Bitmap& b, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill);
void roundRect(Bitmap& b, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill);
void oval(Bitmap& b, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill);
// the area of the colour under (x, y), 4-connected, painted with the pattern; returns pixels
int flood(Bitmap& b, int x, int y, int pat);
// a spray can: n random dots in a circle of radius r (seed: the caller's random state)
void spray(Bitmap& b, int x, int y, int r, int pat, unsigned& seed, int n = 12);

// text in the 8 x 16 VGA font: style bits; returns the width drawn
enum { ST_BOLD = 1, ST_ITALIC = 2, ST_UNDER = 4, ST_OUTLINE = 8 };
int text(Bitmap& b, int x, int y, const std::u32string& s, int style);

// pieces
Bitmap crop(const Bitmap& b, int x, int y, int w, int h);
// put s at (x, y): opaque, or only its black pixels (transparent)
void paste(Bitmap& b, const Bitmap& s, int x, int y, bool transparent = false);
void fillRect(Bitmap& b, int x, int y, int w, int h, bool black);
void invert(Bitmap& b);
void flipH(Bitmap& b);
void flipV(Bitmap& b);

// from colour pixels (0xRRGGBB): dithered (a 4 x 4 ordered dither) or by a threshold
Bitmap fromRGB(const uint32_t* rgb, int w, int h, bool dither = true);

// files
std::string saveIMG(const Bitmap& b, int dpi = 96);
bool loadIMG(const std::string& data, Bitmap& b, std::string& err);
std::string saveBMP(const Bitmap& b);
bool loadBMP(const std::string& data, Bitmap& b, std::string& err);

}  // namespace gpaint
