// canvas_ft.cpp - the Linux implementation of the host's Canvas (shell/canvas_gdi.h): 32-bit
// pixels that fill/line write directly, and text drawn with FreeType. As on Windows the text
// is not anti-aliased (OS/2 had none): glyphs are rendered one bit per pixel, hinted.
//
// Fonts are found with Fontconfig. The faces the looks ask for are Windows ones; Fontconfig
// already maps Times New Roman, Arial and Courier New to the metric-compatible Liberation
// fonts, and Tahoma (menus, dialogs) is sent to Liberation Sans here.
#include <ft2build.h>
#include FT_FREETYPE_H
#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "winlin.h"
#include "winlin_int.h"
#include "canvas.h"
#include "canvas_gdi.h"

namespace {
struct FontSpec {
    std::wstring face;
    double points;
    bool bold, italic, under;
};
struct Glyph {
    int w = 0, h = 0, left = 0, top = 0, advance = 0;
    std::vector<uint8_t> bits;  // one byte per pixel, 0 or 1
};
struct Font {
    FT_Face face = nullptr, fallback = nullptr;
    int px = 0, height = 0, ascent = 0, descent = 0;
    bool under = false, fakeBold = false;
    std::unordered_map<char32_t, Glyph> glyphs;
};

FT_Library gFt = nullptr;
std::map<std::string, FT_Face> gFaces;  // by file|index: a face is shared by every size of it

FT_Face openFace(const std::string& file, int index) {
    if (!gFt && FT_Init_FreeType(&gFt) != 0) return nullptr;
    std::string key = file + "|" + std::to_string(index);
    auto it = gFaces.find(key);
    if (it != gFaces.end()) return it->second;
    FT_Face f = nullptr;
    if (FT_New_Face(gFt, file.c_str(), index, &f) != 0) f = nullptr;
    gFaces[key] = f;
    return f;
}
// the best installed match for a family list, e.g. {"Tahoma", "Liberation Sans"}
FT_Face matchFace(const std::vector<std::string>& families, bool bold, bool italic, bool mono, bool* gotBold) {
    static bool init = FcInit();
    (void)init;
    FcPattern* pat = FcPatternCreate();
    for (const std::string& f : families) FcPatternAddString(pat, FC_FAMILY, (const FcChar8*)f.c_str());
    FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pat, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    if (mono) FcPatternAddInteger(pat, FC_SPACING, FC_MONO);
    FcPatternAddBool(pat, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(nullptr, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult res;
    FcPattern* m = FcFontMatch(nullptr, pat, &res);
    FT_Face face = nullptr;
    if (m) {
        FcChar8* file = nullptr;
        int index = 0, weight = FC_WEIGHT_REGULAR;
        FcPatternGetInteger(m, FC_INDEX, 0, &index);
        FcPatternGetInteger(m, FC_WEIGHT, 0, &weight);
        if (FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch) face = openFace((const char*)file, index);
        if (gotBold) *gotBold = weight >= FC_WEIGHT_DEMIBOLD;
        FcPatternDestroy(m);
    }
    FcPatternDestroy(pat);
    return face;
}
std::string narrow(const std::wstring& w) { return rwU8(w); }
bool isFixed(const std::wstring& f) { return f == L"Courier New" || f == L"Courier" || f == L"Consolas" || f == L"Lucida Console"; }

void setSize(Font& f, FT_Face face) {
    if (face) FT_Set_Pixel_Sizes(face, 0, (FT_UInt)std::max(4, f.px));
}
Font* makeFont(const FontSpec& s, double scale) {
    Font* f = new Font;
    f->px = (int)(s.points * scale * 96.0 / 72.0 + 0.5);
    f->under = s.under;
    bool fixed = isFixed(s.face);
    std::vector<std::string> fam = {narrow(s.face)};
    if (s.face == L"Tahoma" || s.face == L"MS Sans Serif" || s.face == L"Segoe UI" || s.face == L"Helv") {
        fam.push_back("Liberation Sans");
        fam.push_back("DejaVu Sans");
    } else if (fixed) {
        fam.push_back("Liberation Mono");
        fam.push_back("DejaVu Sans Mono");
    }
    bool gotBold = false;
    f->face = matchFace(fam, s.bold, s.italic, fixed, &gotBold);
    f->fakeBold = s.bold && !gotBold;
    f->fallback = matchFace({fixed ? "DejaVu Sans Mono" : "DejaVu Sans"}, s.bold, false, fixed, nullptr);
    if (!f->face) f->face = f->fallback;
    if (f->face) {
        setSize(*f, f->face);
        const FT_Size_Metrics& m = f->face->size->metrics;
        f->ascent = (int)((m.ascender + 63) >> 6);
        f->descent = (int)((-m.descender + 63) >> 6);
        f->height = f->ascent + f->descent;
    } else {  // no fonts at all: the layout still needs numbers
        f->ascent = f->px;
        f->descent = f->px / 4;
        f->height = f->ascent + f->descent;
    }
    return f;
}
const Glyph& glyphOf(Font& f, char32_t c) {
    auto it = f.glyphs.find(c);
    if (it != f.glyphs.end()) return it->second;
    Glyph g;
    FT_Face face = f.face;
    FT_UInt gi = face ? FT_Get_Char_Index(face, c) : 0;
    if (!gi && f.fallback && f.fallback != face) {
        FT_UInt g2 = FT_Get_Char_Index(f.fallback, c);
        if (g2) {
            face = f.fallback;
            gi = g2;
        }
    }
    if (face) {
        setSize(f, face);  // faces are shared between sizes
        if (FT_Load_Glyph(face, gi, FT_LOAD_RENDER | FT_LOAD_TARGET_MONO) == 0) {
            const FT_GlyphSlot s = face->glyph;
            g.w = (int)s->bitmap.width;
            g.h = (int)s->bitmap.rows;
            g.left = s->bitmap_left;
            g.top = s->bitmap_top;
            g.advance = (int)((s->advance.x + 32) >> 6);
            g.bits.assign((size_t)g.w * g.h, 0);
            for (int y = 0; y < g.h; ++y) {
                const unsigned char* row = s->bitmap.buffer + (ptrdiff_t)y * s->bitmap.pitch;
                for (int x = 0; x < g.w; ++x)
                    if (s->bitmap.pixel_mode == FT_PIXEL_MODE_MONO ? (row[x >> 3] & (0x80 >> (x & 7))) : row[x] > 127) g.bits[(size_t)y * g.w + x] = 1;
            }
            if (f.fakeBold && g.w > 0) {  // no bold face installed: smear one pixel to the right
                Glyph b = g;
                b.w = g.w + 1;
                b.bits.assign((size_t)b.w * b.h, 0);
                for (int y = 0; y < g.h; ++y)
                    for (int x = 0; x < g.w; ++x)
                        if (g.bits[(size_t)y * g.w + x]) b.bits[(size_t)y * b.w + x] = b.bits[(size_t)y * b.w + x + 1] = 1;
                b.advance = g.advance + 1;
                g = b;
            }
        }
    }
    if (!g.advance && c != 0) g.advance = std::max(1, f.px / 2);
    return f.glyphs.emplace(c, std::move(g)).first->second;
}
}  // namespace

struct GdiCanvas::Impl {
    HDC dc = nullptr;
    std::vector<uint32_t> pix;
    std::vector<FontSpec> specs;
    std::vector<Font*> fonts;
    double fontScale = 0;
    RECT clip = {0, 0, 0, 0};
    void dropFonts() {
        for (Font* f : fonts) delete f;
        fonts.assign(specs.size(), nullptr);
    }
    Font& font(int i, double scale) {
        if (i < 0 || i >= (int)specs.size()) i = PMF_SYSTEM;
        if (fonts.size() < specs.size()) fonts.resize(specs.size(), nullptr);
        if (!fonts[(size_t)i]) fonts[(size_t)i] = makeFont(specs[(size_t)i], scale);
        return *fonts[(size_t)i];
    }
};

GdiCanvas::GdiCanvas() : p(new Impl) {
    p->specs = {
        {L"Tahoma", 9, false, false, false},           // PMF_SYSTEM
        {L"Tahoma", 9, true, false, false},            // PMF_SYSTEM_BOLD
        {L"Courier New", 10, true, false, false},      // PMF_MONO
        {L"Times New Roman", 12, false, false, false}, // PMF_TEXT
        {L"Tahoma", 8, false, false, false},           // PMF_SMALL
    };
    p->dc = rwCreateMemDC();
}
GdiCanvas::~GdiCanvas() {
    for (Font* f : p->fonts) delete f;
    rwDeleteMemDC(p->dc);
    delete p;
}
void GdiCanvas::resize(int cw, int ch, double sc) {
    cw = std::max(1, cw);
    ch = std::max(1, ch);
    if (cw != w || ch != h || p->pix.empty()) {
        p->pix.assign((size_t)cw * ch, 0);
        w = cw;
        h = ch;
        rwSetMemDC(p->dc, p->pix.data(), w, h);
    }
    scale = sc;
    if (p->fontScale != sc) {  // fonts follow the zoom
        p->dropFonts();
        p->fontScale = sc;
    }
    unclip();
}
HDC GdiCanvas::dc() { return p->dc; }
uint32_t* GdiCanvas::bits() { return p->pix.data(); }

int GdiCanvas::createFont(const wchar_t* face, double points, bool bold, bool italic, bool underline) {
    for (size_t i = 0; i < p->specs.size(); ++i) {
        const FontSpec& s = p->specs[i];
        if (s.face == face && s.points == points && s.bold == bold && s.italic == italic && s.under == underline) return (int)i;
    }
    p->specs.push_back({face, points, bold, italic, underline});
    p->fonts.push_back(nullptr);
    return (int)p->specs.size() - 1;
}
void GdiCanvas::fill(int x, int y, int cw, int ch, uint32_t rgb) {
    if (p->pix.empty()) return;
    int x0 = std::max(x, (int)p->clip.left), y0 = std::max(y, (int)p->clip.top);
    int x1 = std::min(x + cw, (int)p->clip.right), y1 = std::min(y + ch, (int)p->clip.bottom);
    for (int yy = y0; yy < y1; ++yy) {
        uint32_t* row = p->pix.data() + (size_t)yy * w;
        std::fill(row + x0, row + std::max(x0, x1), rgb);
    }
}
void GdiCanvas::line(int x0, int y0, int x1, int y1, uint32_t rgb) {
    if (p->pix.empty()) return;
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        if (x0 >= p->clip.left && x0 < p->clip.right && y0 >= p->clip.top && y0 < p->clip.bottom) p->pix[(size_t)y0 * w + x0] = rgb;
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}
void GdiCanvas::clip(int x, int y, int cw, int ch) {
    p->clip = {std::max(0, x), std::max(0, y), std::min(w, x + cw), std::min(h, y + ch)};
    if (p->clip.right < p->clip.left) p->clip.right = p->clip.left;
    if (p->clip.bottom < p->clip.top) p->clip.bottom = p->clip.top;
}
void GdiCanvas::unclip() { p->clip = {0, 0, w, h}; }

int GdiCanvas::textWidth(const std::u32string& s, int font) {
    if (s.empty()) return 0;
    Font& f = p->font(font, scale);
    int wd = 0;
    for (char32_t c : s) wd += glyphOf(f, c == U'\t' ? U' ' : c).advance;
    return wd;
}
int GdiCanvas::text(int x, int y, const std::u32string& s, int font, uint32_t rgb, int maxw) {
    if (s.empty() || p->pix.empty()) return 0;
    Font& f = p->font(font, scale);
    int total = textWidth(s, font);
    int cl = p->clip.left, ct = p->clip.top, cr = p->clip.right, cb = p->clip.bottom;
    bool cut = maxw > 0 && total > maxw;
    if (cut) cr = std::min(cr, x + maxw);
    int pen = x, base = y + f.ascent;
    for (char32_t c : s) {
        const Glyph& g = glyphOf(f, c == U'\t' ? U' ' : c);
        int gx = pen + g.left, gy = base - g.top;
        if (gx < cr && gx + g.w > cl)
            for (int j = 0; j < g.h; ++j) {
                int py = gy + j;
                if (py < ct || py >= cb) continue;
                const uint8_t* row = &g.bits[(size_t)j * g.w];
                uint32_t* out = p->pix.data() + (size_t)py * w;
                for (int i = 0; i < g.w; ++i) {
                    int px = gx + i;
                    if (row[i] && px >= cl && px < cr) out[px] = rgb;
                }
            }
        pen += g.advance;
        if (pen >= cr) break;
    }
    if (f.under) {
        int uy = base + std::max(1, f.descent / 3), ut = std::max(1, f.px / 14);
        int x0 = std::max(x, cl), x1 = std::min(x + (cut ? maxw : total), cr);
        for (int yy = std::max(uy, ct); yy < std::min(uy + ut, cb); ++yy)
            if (x1 > x0) std::fill(p->pix.data() + (size_t)yy * w + x0, p->pix.data() + (size_t)yy * w + x1, rgb);
    }
    return cut ? maxw : total;
}
int GdiCanvas::fontHeight(int font) { return p->font(font, scale).height; }
int GdiCanvas::fontAscent(int font) { return p->font(font, scale).ascent; }

void GdiCanvas::image(int x, int y, int dw, int dh, const uint32_t* px, int pw, int ph) {
    if (p->pix.empty() || dw <= 0 || dh <= 0 || pw <= 0 || ph <= 0) return;
    int x0 = std::max(x, (int)p->clip.left), y0 = std::max(y, (int)p->clip.top);
    int x1 = std::min(x + dw, (int)p->clip.right), y1 = std::min(y + dh, (int)p->clip.bottom);
    for (int yy = y0; yy < y1; ++yy) {
        const uint32_t* src = px + (size_t)((long long)(yy - y) * ph / dh) * pw;
        uint32_t* row = p->pix.data() + (size_t)yy * w;
        for (int xx = x0; xx < x1; ++xx) row[xx] = src[(long long)(xx - x) * pw / dw];
    }
}
