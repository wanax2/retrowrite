// gpaint.cpp - the GEM Paint drawing engine (see gpaint.h).
#include "gpaint.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "vgafont.h"

namespace gpaint {

const uint8_t kPatterns[NPAT][8] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},  // white
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},  // black
    {0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55},  // 50% grey
    {0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00},  // light grey
    {0xDD, 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD, 0x77},  // dark grey
    {0x80, 0x00, 0x08, 0x00, 0x80, 0x00, 0x08, 0x00},  // sparse dots
    {0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00},  // horizontal lines
    {0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88},  // vertical lines
    {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80},  // diagonal /
    {0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01},  // diagonal back
    {0xFF, 0x88, 0x88, 0x88, 0xFF, 0x88, 0x88, 0x88},  // grid
    {0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81},  // cross-hatch
    {0xFF, 0x80, 0x80, 0x80, 0xFF, 0x08, 0x08, 0x08},  // bricks
    {0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x81},  // thick diagonal
    {0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00, 0xAA, 0x00},  // fine dots
    {0xF0, 0xF0, 0xF0, 0xF0, 0x0F, 0x0F, 0x0F, 0x0F},  // checks
    {0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00},  // wide horizontal
    {0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC},  // wide vertical
    {0x88, 0x54, 0x22, 0x45, 0x88, 0x14, 0x22, 0x51},  // weave
    {0x80, 0x80, 0x41, 0x3E, 0x08, 0x08, 0x14, 0xE3},  // scales
    {0x80, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00},  // very sparse
    {0x10, 0x28, 0x44, 0x82, 0x44, 0x28, 0x10, 0x00},  // diamonds
    {0x18, 0x24, 0x42, 0x81, 0x18, 0x24, 0x42, 0x81},  // zigzag
    {0x7F, 0xFF, 0xF7, 0xFF, 0x7F, 0xFF, 0xF7, 0xFF},  // near black
};

int Bitmap::black() const {
    int n = 0;
    for (uint8_t v : px) n += v;
    return n;
}

static void paintPx(Bitmap& b, int x, int y, int pat) {
    if (b.in(x, y)) b.px[(size_t)y * b.w + x] = (uint8_t)patBit(pat, x, y);
}

void dab(Bitmap& b, int x, int y, int size, int pat) {
    size = std::max(1, size);
    int x0 = x - (size - 1) / 2, y0 = y - (size - 1) / 2;
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i) paintPx(b, x0 + i, y0 + j, pat);
}

void line(Bitmap& b, int x0, int y0, int x1, int y1, int size, int pat) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (int guard = 0; guard < 100000; ++guard) {
        dab(b, x0, y0, size, pat);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) {
            e += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            e += dx;
            y0 += sy;
        }
    }
}

// the span of a shape on row y, `inset` pixels inside its outline; false: the row isn't in it
enum Kind { K_RECT, K_ROUND, K_OVAL };
static bool span(int kind, int x0, int y0, int x1, int y1, int inset, int y, int& l, int& r) {
    int ax = x0 + inset, bx = x1 - inset, ay = y0 + inset, by = y1 - inset;
    if (ax > bx || ay > by || y < ay || y > by) return false;
    if (kind == K_RECT) {
        l = ax;
        r = bx;
        return true;
    }
    if (kind == K_ROUND) {
        int rad = std::max(0, std::min({16 - inset, (bx - ax) / 2, (by - ay) / 2}));
        int d = 0;
        if (y < ay + rad) d = rad - (int)std::lround(std::sqrt(std::max(0.0, (double)rad * rad - std::pow(rad - (y - ay) - 0.5, 2))));
        else if (y > by - rad) d = rad - (int)std::lround(std::sqrt(std::max(0.0, (double)rad * rad - std::pow(rad - (by - y) - 0.5, 2))));
        l = ax + d;
        r = bx - d;
        return l <= r;
    }
    double cx = (ax + bx) / 2.0, cy = (ay + by) / 2.0, rx = (bx - ax) / 2.0 + 0.5, ry = (by - ay) / 2.0 + 0.5;
    double dy = (y - cy) / ry;
    double hw = rx * std::sqrt(std::max(0.0, 1 - dy * dy));
    l = (int)std::lround(cx - hw + 0.25);
    r = (int)std::lround(cx + hw - 0.25);
    if (l > r) l = r = (int)std::lround(cx);
    return true;
}
static void shape(Bitmap& b, int kind, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    width = std::max(1, width);
    for (int y = std::max(0, y0); y <= std::min(b.h - 1, y1); ++y) {
        int ol, orr, il = 0, ir = -1;
        if (!span(kind, x0, y0, x1, y1, 0, y, ol, orr)) continue;
        bool inner = span(kind, x0, y0, x1, y1, frame ? width : 0, y, il, ir);
        if (fill && inner)
            for (int x = il; x <= ir; ++x) paintPx(b, x, y, fillPat);
        if (frame)
            for (int x = ol; x <= orr; ++x)
                if (!inner || x < il || x > ir) paintPx(b, x, y, linePat);
    }
}
void rect(Bitmap& b, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill) {
    shape(b, K_RECT, x0, y0, x1, y1, width, linePat, fillPat, frame, fill);
}
void roundRect(Bitmap& b, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill) {
    shape(b, K_ROUND, x0, y0, x1, y1, width, linePat, fillPat, frame, fill);
}
void oval(Bitmap& b, int x0, int y0, int x1, int y1, int width, int linePat, int fillPat, bool frame, bool fill) {
    shape(b, K_OVAL, x0, y0, x1, y1, width, linePat, fillPat, frame, fill);
}

int flood(Bitmap& b, int x, int y, int pat) {
    if (!b.in(x, y)) return 0;
    uint8_t c = b.px[(size_t)y * b.w + x];
    std::vector<uint8_t> mask(b.px.size(), 0);
    std::vector<std::pair<int, int>> st{{x, y}};
    int n = 0;
    while (!st.empty()) {
        auto [sx, sy] = st.back();
        st.pop_back();
        size_t row = (size_t)sy * b.w;
        if (mask[row + sx] || b.px[row + sx] != c) continue;
        int l = sx, r = sx;
        while (l > 0 && !mask[row + l - 1] && b.px[row + l - 1] == c) --l;
        while (r < b.w - 1 && !mask[row + r + 1] && b.px[row + r + 1] == c) ++r;
        for (int i = l; i <= r; ++i) {
            mask[row + i] = 1;
            ++n;
        }
        for (int dy : {-1, 1}) {
            int ny = sy + dy;
            if (ny < 0 || ny >= b.h) continue;
            size_t nrow = (size_t)ny * b.w;
            bool open = false;
            for (int i = l; i <= r; ++i) {
                bool ok = !mask[nrow + i] && b.px[nrow + i] == c;
                if (ok && !open) st.push_back({i, ny});
                open = ok;
            }
        }
    }
    for (int yy = 0; yy < b.h; ++yy)
        for (int xx = 0; xx < b.w; ++xx)
            if (mask[(size_t)yy * b.w + xx]) b.px[(size_t)yy * b.w + xx] = (uint8_t)patBit(pat, xx, yy);
    return n;
}

void spray(Bitmap& b, int x, int y, int r, int pat, unsigned& seed, int n) {
    for (int k = 0; k < n; ++k) {
        seed = seed * 1103515245u + 12345u;
        int dx = (int)((seed >> 8) % (2 * r + 1)) - r;
        seed = seed * 1103515245u + 12345u;
        int dy = (int)((seed >> 8) % (2 * r + 1)) - r;
        if (dx * dx + dy * dy > r * r) continue;
        int px = x + dx, py = y + dy;
        if (patBit(pat, px, py)) b.set(px, py, true);
        else if (pat == PAT_WHITE) b.set(px, py, false);
    }
}

// ---------------------------------------------------------------- text
static const uint8_t* glyphRows(char32_t c) {
    int lo = 0, hi = VGA_GLYPHS - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (vga_cp[m] == c) return vga_bits[m];
        if (vga_cp[m] < c) lo = m + 1;
        else hi = m - 1;
    }
    return c == U'?' ? vga_bits[0] : glyphRows(U'?');
}
int text(Bitmap& b, int x, int y, const std::u32string& s, int style) {
    int adv = (style & ST_BOLD) ? 9 : 8;
    int cx = x;
    for (char32_t c : s) {
        // the glyph as a 12 x 16 mask (room for bold, italic and the outline)
        uint8_t m[18][12] = {};
        if (c != U' ') {
            const uint8_t* g = glyphRows(c < 0x10000 ? c : U'?');
            for (int row = 0; row < 16; ++row) {
                int sh = (style & ST_ITALIC) ? (12 - row) / 4 : 0;
                for (int col = 0; col < 8; ++col)
                    if (g[row] & (0x80 >> col)) {
                        int xx = col + sh + 1;
                        if (xx >= 0 && xx < 12) m[row + 1][xx] = 1;
                        if ((style & ST_BOLD) && xx + 1 < 12) m[row + 1][xx + 1] = 1;
                    }
            }
        }
        if (style & ST_UNDER)
            for (int col = 0; col < adv; ++col) m[15][col + 1] = 1;
        for (int row = 0; row < 18; ++row)
            for (int col = 0; col < 12; ++col) {
                bool on = m[row][col];
                if (style & ST_OUTLINE) {
                    bool near = false;
                    for (int dy = -1; dy <= 1 && !near; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            int rr = row + dy, cc = col + dx;
                            if (rr >= 0 && rr < 18 && cc >= 0 && cc < 12 && m[rr][cc]) near = true;
                        }
                    if (on) b.set(cx + col - 1, y + row - 1, false);
                    else if (near) b.set(cx + col - 1, y + row - 1, true);
                } else if (on)
                    b.set(cx + col - 1, y + row - 1, true);
            }
        cx += adv;
    }
    return cx - x;
}

// ---------------------------------------------------------------- pieces
Bitmap crop(const Bitmap& b, int x, int y, int w, int h) {
    Bitmap o(std::max(0, w), std::max(0, h));
    for (int j = 0; j < o.h; ++j)
        for (int i = 0; i < o.w; ++i) o.px[(size_t)j * o.w + i] = b.get(x + i, y + j);
    return o;
}
void paste(Bitmap& b, const Bitmap& s, int x, int y, bool transparent) {
    for (int j = 0; j < s.h; ++j)
        for (int i = 0; i < s.w; ++i) {
            bool v = s.px[(size_t)j * s.w + i];
            if (transparent && !v) continue;
            b.set(x + i, y + j, v);
        }
}
void fillRect(Bitmap& b, int x, int y, int w, int h, bool black) {
    for (int j = std::max(0, y); j < std::min(b.h, y + h); ++j)
        for (int i = std::max(0, x); i < std::min(b.w, x + w); ++i) b.px[(size_t)j * b.w + i] = black;
}
void invert(Bitmap& b) {
    for (auto& v : b.px) v ^= 1;
}
void flipH(Bitmap& b) {
    for (int j = 0; j < b.h; ++j) std::reverse(b.px.begin() + (size_t)j * b.w, b.px.begin() + (size_t)(j + 1) * b.w);
}
void flipV(Bitmap& b) {
    for (int j = 0; j < b.h / 2; ++j)
        std::swap_ranges(b.px.begin() + (size_t)j * b.w, b.px.begin() + (size_t)(j + 1) * b.w, b.px.begin() + (size_t)(b.h - 1 - j) * b.w);
}

Bitmap fromRGB(const uint32_t* rgb, int w, int h, bool dither) {
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    Bitmap o(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t c = rgb[(size_t)y * w + x];
            double lum = 0.299 * ((c >> 16) & 255) + 0.587 * ((c >> 8) & 255) + 0.114 * (c & 255);
            double t = dither ? (bayer[y & 3][x & 3] + 0.5) * 16 : 128;
            o.px[(size_t)y * w + x] = lum < t;
        }
    return o;
}

// ---------------------------------------------------------------- GEM .IMG
static void put16(std::string& s, int v) {
    s += (char)((v >> 8) & 255);
    s += (char)(v & 255);
}
std::string saveIMG(const Bitmap& b, int dpi) {
    std::string out;
    int microns = 25400 / std::max(1, dpi);
    for (int v : {1, 8, 1, 2, microns, microns, b.w, b.h}) put16(out, v);
    int bpl = (b.w + 7) / 8;
    auto lineBytes = [&](int y) {
        std::string l((size_t)bpl, '\0');
        for (int x = 0; x < b.w; ++x)
            if (b.px[(size_t)y * b.w + x]) l[x / 8] = (char)(l[x / 8] | (0x80 >> (x & 7)));
        return l;
    };
    int y = 0;
    while (y < b.h) {
        std::string l = lineBytes(y);
        int rep = 1;
        while (y + rep < b.h && rep < 255 && lineBytes(y + rep) == l) ++rep;
        if (rep > 1) {
            out += '\0';
            out += '\0';
            out += (char)0xFF;
            out += (char)rep;
        }
        size_t i = 0;
        while (i < l.size()) {
            unsigned char v = (unsigned char)l[i];
            if (v == 0x00 || v == 0xFF) {
                size_t n = 1;
                while (i + n < l.size() && (unsigned char)l[i + n] == v && n < 127) ++n;
                out += (char)((v ? 0x80 : 0) | (int)n);
                i += n;
                continue;
            }
            // a bit string until a run of two solid bytes
            size_t n = 1;
            while (i + n < l.size() && n < 255) {
                unsigned char a = (unsigned char)l[i + n];
                if ((a == 0 || a == 0xFF) && i + n + 1 < l.size() && (unsigned char)l[i + n + 1] == a) break;
                if ((a == 0 || a == 0xFF) && i + n + 1 == l.size()) break;
                ++n;
            }
            out += (char)0x80;
            out += (char)n;
            out += l.substr(i, n);
            i += n;
        }
        y += rep;
    }
    return out;
}

bool loadIMG(const std::string& d, Bitmap& b, std::string& err) {
    auto u8 = [&](size_t i) -> int { return i < d.size() ? (unsigned char)d[i] : -1; };
    auto w16 = [&](int i) { return (u8(2 * i) << 8) | u8(2 * i + 1); };
    if (d.size() < 16) {
        err = "Not a GEM image (too short)";
        return false;
    }
    int hlen = w16(1), planes = w16(2), patlen = w16(3), W = w16(6), H = w16(7);
    if (hlen < 8 || planes < 1 || planes > 8 || W <= 0 || H <= 0 || W > 16384 || H > 16384 || patlen > 8) {
        err = "Not a GEM image";
        return false;
    }
    b.resize(W, H);
    int bpl = (W + 7) / 8;
    size_t pos = (size_t)hlen * 2;
    std::vector<std::vector<uint8_t>> plane(planes, std::vector<uint8_t>((size_t)bpl));
    int y = 0;
    while (y < H) {
        if (pos >= d.size()) break;  // short file: the rest stays white
        int rep = 1;
        if (u8(pos) == 0 && u8(pos + 1) == 0 && u8(pos + 2) == 0xFF) {
            rep = std::max(1, u8(pos + 3));
            pos += 4;
        }
        for (int p = 0; p < planes; ++p) {
            std::vector<uint8_t>& L = plane[p];
            int x = 0;
            while (x < bpl) {
                int c = u8(pos++);
                if (c < 0) {
                    err = "The image data ends early";
                    return false;
                }
                if (c == 0) {  // a pattern run
                    int n = u8(pos++);
                    if (n <= 0) {
                        err = "Bad pattern run in the image";
                        return false;
                    }
                    for (int k = 0; k < n; ++k)
                        for (int q = 0; q < patlen && x < bpl; ++q) L[x++] = (uint8_t)std::max(0, u8(pos + q));
                    pos += patlen;
                } else if (c == 0x80) {  // a bit string
                    int n = u8(pos++);
                    for (int k = 0; k < n; ++k) {
                        int v = u8(pos++);
                        if (x < bpl) L[x++] = (uint8_t)std::max(0, v);
                    }
                } else {  // a solid run
                    int n = c & 0x7F;
                    uint8_t v = (c & 0x80) ? 0xFF : 0x00;
                    for (int k = 0; k < n && x < bpl; ++k) L[x++] = v;
                }
            }
        }
        for (int r = 0; r < rep && y < H; ++r, ++y)
            for (int x = 0; x < W; ++x) {
                int idx = 0;
                for (int p = 0; p < planes; ++p) idx |= ((plane[p][x / 8] >> (7 - (x & 7))) & 1) << p;
                b.px[(size_t)y * W + x] = idx != 0;
            }
    }
    return true;
}

// ---------------------------------------------------------------- Windows .BMP
static void le32(std::string& s, uint32_t v) {
    for (int i = 0; i < 4; ++i) s += (char)((v >> (8 * i)) & 255);
}
static void le16(std::string& s, int v) {
    s += (char)(v & 255);
    s += (char)((v >> 8) & 255);
}
std::string saveBMP(const Bitmap& b) {
    int stride = ((b.w + 31) / 32) * 4;
    uint32_t off = 14 + 40 + 8, size = off + (uint32_t)stride * b.h;
    std::string o = "BM";
    le32(o, size);
    le32(o, 0);
    le32(o, off);
    le32(o, 40);
    le32(o, (uint32_t)b.w);
    le32(o, (uint32_t)b.h);
    le16(o, 1);
    le16(o, 1);
    le32(o, 0);
    le32(o, (uint32_t)stride * b.h);
    le32(o, 3780);  // 96 dpi
    le32(o, 3780);
    le32(o, 2);
    le32(o, 2);
    le32(o, 0x000000);  // index 0 black
    le32(o, 0xFFFFFF);  // index 1 white
    for (int y = b.h - 1; y >= 0; --y) {
        std::string row((size_t)stride, '\0');
        for (int x = 0; x < b.w; ++x)
            if (!b.px[(size_t)y * b.w + x]) row[x / 8] = (char)(row[x / 8] | (0x80 >> (x & 7)));
        o += row;
    }
    return o;
}

bool loadBMP(const std::string& d, Bitmap& b, std::string& err) {
    auto u = [&](size_t i) -> uint32_t { return i < d.size() ? (unsigned char)d[i] : 0; };
    auto r16 = [&](size_t i) { return u(i) | (u(i + 1) << 8); };
    auto r32 = [&](size_t i) { return u(i) | (u(i + 1) << 8) | (u(i + 2) << 16) | (u(i + 3) << 24); };
    if (d.size() < 26 || d[0] != 'B' || d[1] != 'M') {
        err = "Not a BMP file";
        return false;
    }
    uint32_t off = r32(10), hs = r32(14);
    int W, H, bpp;
    uint32_t comp = 0, used = 0;
    bool core = hs == 12;
    if (core) {
        W = (int)r16(18);
        H = (int)(int16_t)r16(20);
        bpp = (int)r16(24);
    } else {
        W = (int)r32(18);
        H = (int)(int32_t)r32(22);
        bpp = (int)r16(28);
        comp = r32(30);
        used = r32(46);
    }
    bool topDown = H < 0;
    H = std::abs(H);
    if (W <= 0 || H <= 0 || W > 16384 || H > 16384) {
        err = "Unsupported BMP size";
        return false;
    }
    if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24 || bpp == 32) || !(comp == 0 || (comp == 3 && bpp == 32))) {
        err = "Unsupported BMP (compressed, or " + std::to_string(bpp) + " bits)";
        return false;
    }
    std::vector<uint32_t> pal;
    if (bpp <= 8) {
        int n = used ? (int)used : 1 << bpp;
        size_t p0 = 14 + hs;
        int es = core ? 3 : 4;
        for (int i = 0; i < n && i < 256; ++i) pal.push_back((u(p0 + i * es + 2) << 16) | (u(p0 + i * es + 1) << 8) | u(p0 + i * es));
        while ((int)pal.size() < (1 << bpp)) pal.push_back(0);
    }
    size_t stride = (((size_t)W * bpp + 31) / 32) * 4;
    if (off + stride * H > d.size() + stride) {
        err = "The BMP file is cut short";
        return false;
    }
    std::vector<uint32_t> rgb((size_t)W * H);
    bool twoTone = bpp == 1;
    for (int y = 0; y < H; ++y) {
        size_t row = off + stride * (size_t)(topDown ? y : H - 1 - y);
        for (int x = 0; x < W; ++x) {
            uint32_t c;
            if (bpp == 1) c = pal[(u(row + x / 8) >> (7 - (x & 7))) & 1];
            else if (bpp == 4) c = pal[(u(row + x / 2) >> ((x & 1) ? 0 : 4)) & 15];
            else if (bpp == 8) c = pal[u(row + x)];
            else {
                size_t q = row + (size_t)x * (bpp / 8);
                c = (u(q + 2) << 16) | (u(q + 1) << 8) | u(q);
            }
            rgb[(size_t)y * W + x] = c;
        }
    }
    b = fromRGB(rgb.data(), W, H, !twoTone);
    return true;
}

}  // namespace gpaint
