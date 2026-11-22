// test_gpaint.cpp - the GEM Paint engine (apps/gem/core/gpaint.cpp), native: drawing, flood fill,
// text, pieces, and .IMG / .BMP files round trip.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include "gpaint.h"

using namespace gpaint;

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static bool same(const Bitmap& a, const Bitmap& b) { return a.w == b.w && a.h == b.h && a.px == b.px; }

static std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
// a raw PBM (P4)
static bool readPBM(const std::string& d, Bitmap& b) {
    std::istringstream in(d);
    std::string magic;
    int w = 0, h = 0;
    in >> magic >> w >> h;
    if (magic != "P4" || w <= 0 || h <= 0) return false;
    in.get();
    b.resize(w, h);
    int bpl = (w + 7) / 8;
    for (int y = 0; y < h; ++y)
        for (int i = 0; i < bpl; ++i) {
            int v = in.get();
            for (int k = 0; k < 8 && i * 8 + k < w; ++k) b.set(i * 8 + k, y, (v >> (7 - k)) & 1);
        }
    return true;
}

int main(int argc, char** argv) {
    std::string dataDir = argc > 1 ? argv[1] : "tests/data";
    // patterns
    CHECK(!patBit(PAT_WHITE, 3, 3));
    CHECK(patBit(PAT_BLACK, 5, 1));
    CHECK(patBit(2, 0, 0) && !patBit(2, 1, 0) && patBit(2, 1, 1));

    // pens and lines
    Bitmap b(64, 48);
    dab(b, 10, 10, 1, PAT_BLACK);
    CHECK(b.black() == 1 && b.get(10, 10));
    b.clear();
    dab(b, 10, 10, 4, PAT_BLACK);
    CHECK(b.black() == 16);
    b.clear();
    line(b, 0, 0, 9, 0, 1, PAT_BLACK);
    CHECK(b.black() == 10);
    b.clear();
    line(b, 0, 0, 9, 9, 1, PAT_BLACK);
    CHECK(b.black() == 10 && b.get(5, 5));
    b.clear();
    line(b, -5, 2, 70, 2, 1, PAT_BLACK);  // clipped
    CHECK(b.black() == 64);

    // rectangles
    b.clear();
    rect(b, 2, 2, 11, 11, 1, PAT_BLACK, PAT_WHITE, true, false);
    CHECK(b.black() == 36);   // a 10 x 10 frame
    CHECK(!b.get(5, 5) && b.get(2, 5) && b.get(11, 11));
    b.clear();
    rect(b, 11, 11, 2, 2, 2, PAT_BLACK, PAT_WHITE, true, false);  // corners either way, width 2
    CHECK(b.black() == 100 - 36);
    b.clear();
    rect(b, 2, 2, 11, 11, 1, PAT_BLACK, PAT_BLACK, true, true);
    CHECK(b.black() == 100);
    b.clear();
    rect(b, 0, 0, 7, 7, 1, PAT_BLACK, 2, false, true);  // 50% grey filled, no frame
    CHECK(b.black() == 32);

    // ovals: symmetric, inside the box, filled has more than framed
    b.clear();
    oval(b, 10, 10, 30, 30, 1, PAT_BLACK, PAT_WHITE, true, false);
    int framed = b.black();
    CHECK(framed > 40 && framed < 120);
    CHECK(b.get(20, 10) && b.get(20, 30) && b.get(10, 20) && b.get(30, 20));
    CHECK(!b.get(10, 10) && !b.get(20, 20));
    bool sym = true;
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x)
            if (x <= 40 && b.get(x, y) != b.get(40 - x, y)) sym = false;
    CHECK(sym);
    b.clear();
    oval(b, 10, 10, 30, 30, 1, PAT_BLACK, PAT_BLACK, true, true);
    CHECK(b.black() > framed * 2 && b.get(20, 20));
    // round rectangle: corners cut
    b.clear();
    roundRect(b, 0, 0, 40, 30, 1, PAT_BLACK, PAT_BLACK, true, true);
    CHECK(!b.get(0, 0) && b.get(20, 0) && b.get(20, 15) && !b.get(40, 30));

    // flood fill: inside a frame only
    b.clear();
    rect(b, 5, 5, 20, 20, 1, PAT_BLACK, PAT_WHITE, true, false);
    int n = flood(b, 10, 10, PAT_BLACK);
    CHECK(n == 14 * 14);
    CHECK(b.get(10, 10) && !b.get(30, 30));
    // flood the outside with grey: the frame stays, the inside too
    n = flood(b, 0, 0, 2);
    CHECK(n == 64 * 48 - 16 * 16);
    CHECK(b.get(6, 6));
    // flooding black with white
    Bitmap c(10, 10);
    fillRect(c, 0, 0, 10, 10, true);
    CHECK(flood(c, 3, 3, PAT_WHITE) == 100 && c.black() == 0);

    // spray stays in its circle
    b.clear();
    unsigned seed = 7;
    for (int i = 0; i < 50; ++i) spray(b, 32, 24, 6, PAT_BLACK, seed);
    CHECK(b.black() > 20);
    bool inCircle = true;
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x)
            if (b.get(x, y) && (x - 32) * (x - 32) + (y - 24) * (y - 24) > 36) inCircle = false;
    CHECK(inCircle);

    // text
    b.clear();
    CHECK(text(b, 0, 0, U"Hi", 0) == 16);
    int plain = b.black();
    CHECK(plain > 10);
    b.clear();
    CHECK(text(b, 0, 0, U"Hi", ST_BOLD) == 18);
    CHECK(b.black() > plain);
    b.clear();
    text(b, 0, 0, U"Hi", ST_UNDER);
    CHECK(b.black() >= plain + 16 - 2);
    b.clear();
    text(b, 0, 0, U"l", ST_ITALIC);
    int topX = -1, botX = -1;
    for (int x = 0; x < 16; ++x) {
        if (b.get(x, 3) && topX < 0) topX = x;
        if (b.get(x, 10) && botX < 0) botX = x;
    }
    CHECK(topX > botX && botX >= 0);   // leans right
    b.clear();
    text(b, 0, 0, U"I", ST_OUTLINE);
    CHECK(b.black() > 0);

    // pieces
    b.clear();
    rect(b, 0, 0, 3, 1, 1, PAT_BLACK, PAT_BLACK, true, true);
    Bitmap piece = crop(b, 0, 0, 8, 2);
    CHECK(piece.w == 8 && piece.black() == 8);
    flipH(piece);
    CHECK(piece.get(7, 0) && !piece.get(0, 0));
    flipV(piece);
    CHECK(piece.get(7, 1));
    invert(piece);
    CHECK(piece.black() == 8 && piece.get(0, 0));
    Bitmap dst(10, 10);
    paste(dst, piece, 2, 2, true);
    CHECK(dst.black() == 8 && dst.get(2, 2));
    fillRect(dst, 0, 0, 10, 10, true);
    paste(dst, piece, 2, 2, false);   // opaque: its white pixels too
    CHECK(dst.black() == 100 - 8);

    // dithering
    std::vector<uint32_t> grey(16 * 16, 0x808080), white(16, 0xFFFFFF), black(16, 0);
    Bitmap g = fromRGB(grey.data(), 16, 16);
    CHECK(g.black() > 90 && g.black() < 170);
    CHECK(fromRGB(white.data(), 4, 4).black() == 0);
    CHECK(fromRGB(black.data(), 4, 4).black() == 16);

    // .IMG round trip: a busy picture, solid rows, repeated rows, widths not a multiple of 8
    for (int W : {64, 61, 300}) {
        Bitmap p(W, 50);
        oval(p, 3, 3, W - 4, 40, 2, PAT_BLACK, 3, true, true);
        text(p, 5, 20, U"GEM", ST_BOLD);
        fillRect(p, 0, 44, W, 3, true);
        std::string img = saveIMG(p);
        CHECK(img.size() > 16 && (unsigned char)img[1] == 1 && (unsigned char)img[3] == 8);
        Bitmap q;
        std::string err;
        CHECK(loadIMG(img, q, err));
        CHECK(same(p, q));
        CHECK(img.size() < (size_t)((W + 7) / 8) * 50);  // it compressed
    }
    // a hand-made IMG: pattern run, vertical replication, solid runs
    {
        std::string img;
        auto w16 = [&](int v) { img += (char)(v >> 8); img += (char)v; };
        for (int v : {1, 8, 1, 2, 85, 85, 32, 4}) w16(v);
        // line 0: a pattern run of AA 55 twice
        img += std::string("\x00\x02\xAA\x55", 4);
        // lines 1-2: vertical replication of a solid black line
        img += std::string("\x00\x00\xFF\x02", 4);
        img += (char)0x84;
        // line 3: a bit string of 4 bytes
        img += std::string("\x80\x04\x01\x02\x03\x04", 6);
        Bitmap q;
        std::string err;
        CHECK(loadIMG(img, q, err));
        CHECK(q.w == 32 && q.h == 4);
        CHECK(q.get(0, 0) && !q.get(1, 0) && q.get(9, 0));
        CHECK(q.get(5, 1) && q.get(31, 2));
        CHECK(q.get(7, 3) && !q.get(0, 3) && q.get(14, 3));
        CHECK(!loadIMG("short", q, err));
    }
    // .BMP round trip and reading colour BMPs
    {
        Bitmap p(37, 21);
        oval(p, 0, 0, 36, 20, 1, PAT_BLACK, 2, true, true);
        std::string bmp = saveBMP(p);
        CHECK(bmp.substr(0, 2) == "BM");
        Bitmap q;
        std::string err;
        CHECK(loadBMP(bmp, q, err));
        CHECK(same(p, q));
        // a 24-bit BMP: left half black, right half white, top-down
        std::string o = "BM";
        auto l32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) o += (char)(v >> (8 * i)); };
        auto l16 = [&](int v) { o += (char)v; o += (char)(v >> 8); };
        int W = 8, H = 2, stride = 24;
        l32(54 + stride * H); l32(0); l32(54); l32(40); l32(W); l32((uint32_t)-H); l16(1); l16(24); l32(0); l32(stride * H);
        l32(0); l32(0); l32(0); l32(0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                char v = x < 4 ? 0 : (char)255;
                o += v; o += v; o += v;
            }
        CHECK(loadBMP(o, q, err));
        CHECK(q.w == 8 && q.h == 2 && q.get(0, 0) && !q.get(7, 1) && q.black() == 8);
        CHECK(!loadBMP("BMnonsense", q, err));
    }

    // an .IMG another program wrote (netpbm's pbmtogem) reads as the same picture
    {
        Bitmap a, g;
        std::string err;
        CHECK(readPBM(slurp(dataDir + "/gemtext.pbm"), a));
        CHECK(loadIMG(slurp(dataDir + "/gemtext.img"), g, err));
        CHECK(a.black() > 50);
        CHECK(same(a, g));
    }

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
