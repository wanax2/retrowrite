// canvas_gdi.cpp - the Windows implementation of Canvas (render/pm/canvas.h): a 32-bit DIB section
// that fill/line write directly and GDI draws text into (no anti-aliasing: OS/2 had none).
#include <windows.h>
#include <algorithm>
#include <vector>
#include "canvas.h"
#include "canvas_gdi.h"

namespace {
struct FontSpec {
    std::wstring face;
    double points;
    bool bold, italic, under;
};
}  // namespace

struct GdiCanvas::Impl {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr, oldBmp = nullptr;
    uint32_t* bits = nullptr;
    std::vector<FontSpec> specs;
    std::vector<HFONT> fonts;
    std::vector<TEXTMETRICW> metrics;
    double fontScale = 0;
    bool gdiDirty = false;   // GDI drew since the last GdiFlush
    RECT clip = {0, 0, 0, 0};
    bool clipped = false;
};

GdiCanvas::GdiCanvas() : p(new Impl) {
    p->specs = {
        {L"Tahoma", 9, false, false, false},          // PMF_SYSTEM
        {L"Tahoma", 9, true, false, false},           // PMF_SYSTEM_BOLD
        {L"Courier New", 10, true, false, false},     // PMF_MONO (System Monospaced was a heavy face)
        {L"Times New Roman", 12, false, false, false},// PMF_TEXT
        {L"Tahoma", 8, false, false, false},          // PMF_SMALL
    };
}

GdiCanvas::~GdiCanvas() {
    for (HFONT f : p->fonts)
        if (f) DeleteObject(f);
    if (p->dc) {
        SelectObject(p->dc, p->oldBmp);
        DeleteDC(p->dc);
    }
    if (p->bmp) DeleteObject(p->bmp);
    delete p;
}

static HFONT makeFont(const FontSpec& s, double scale) {
    LOGFONTW lf = {};
    lf.lfHeight = -(LONG)(s.points * scale * 96.0 / 72.0 + 0.5);
    lf.lfWeight = s.bold ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = s.italic;
    lf.lfUnderline = s.under;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = NONANTIALIASED_QUALITY;
    // monospaced faces ask for a fixed-pitch font, so a missing face falls back to another
    // monospaced one (System Monospaced columns must line up)
    bool fixed = s.face == L"Courier New" || s.face == L"Courier" || s.face == L"Consolas" || s.face == L"Lucida Console";
    lf.lfPitchAndFamily = fixed ? (FIXED_PITCH | FF_MODERN) : (VARIABLE_PITCH | FF_SWISS);
    wcsncpy(lf.lfFaceName, s.face.c_str(), LF_FACESIZE - 1);
    return CreateFontIndirectW(&lf);
}

void GdiCanvas::resize(int cw, int ch, double sc) {
    cw = std::max(1, cw);
    ch = std::max(1, ch);
    if (!p->dc) {
        HDC screen = GetDC(nullptr);
        p->dc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        SetBkMode(p->dc, TRANSPARENT);
    }
    if (cw != w || ch != h || !p->bmp) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = cw;
        bi.bmiHeader.biHeight = -ch;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP nb = CreateDIBSection(p->dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!nb) return;
        HBITMAP prev = (HBITMAP)SelectObject(p->dc, nb);
        if (!p->oldBmp) p->oldBmp = prev;
        if (p->bmp) DeleteObject(p->bmp);
        p->bmp = nb;
        p->bits = (uint32_t*)bits;
        w = cw;
        h = ch;
    }
    scale = sc;
    if (p->fontScale != sc) {  // fonts follow the zoom
        for (HFONT f : p->fonts)
            if (f) DeleteObject(f);
        p->fonts.assign(p->specs.size(), nullptr);
        p->metrics.assign(p->specs.size(), TEXTMETRICW{});
        p->fontScale = sc;
    }
    unclip();
}

HDC GdiCanvas::dc() {
    GdiFlush();
    return p->dc;
}

uint32_t* GdiCanvas::bits() {
    GdiFlush();
    p->gdiDirty = false;
    return p->bits;
}

static HFONT fontFor(GdiCanvas::Impl* p, int font, double scale) {
    if (font < 0 || font >= (int)p->specs.size()) font = PMF_SYSTEM;
    if ((int)p->fonts.size() < (int)p->specs.size()) {
        p->fonts.resize(p->specs.size(), nullptr);
        p->metrics.resize(p->specs.size(), TEXTMETRICW{});
    }
    if (!p->fonts[font]) {
        p->fonts[font] = makeFont(p->specs[font], scale);
        HGDIOBJ old = SelectObject(p->dc, p->fonts[font]);
        GetTextMetricsW(p->dc, &p->metrics[font]);
        SelectObject(p->dc, old);
    }
    return p->fonts[font];
}

int GdiCanvas::createFont(const wchar_t* face, double points, bool bold, bool italic, bool underline) {
    for (size_t i = 0; i < p->specs.size(); ++i) {
        const FontSpec& s = p->specs[i];
        if (s.face == face && s.points == points && s.bold == bold && s.italic == italic && s.under == underline) return (int)i;
    }
    p->specs.push_back({face, points, bold, italic, underline});
    p->fonts.push_back(nullptr);
    p->metrics.push_back(TEXTMETRICW{});
    return (int)p->specs.size() - 1;
}

static void flushIfNeeded(GdiCanvas::Impl* p) {
    if (p->gdiDirty) {
        GdiFlush();
        p->gdiDirty = false;
    }
}

void GdiCanvas::fill(int x, int y, int cw, int ch, uint32_t rgb) {
    if (!p->bits) return;
    flushIfNeeded(p);
    int x0 = std::max(x, (int)p->clip.left), y0 = std::max(y, (int)p->clip.top);
    int x1 = std::min(x + cw, (int)p->clip.right), y1 = std::min(y + ch, (int)p->clip.bottom);
    for (int yy = y0; yy < y1; ++yy) {
        uint32_t* row = p->bits + (size_t)yy * w;
        std::fill(row + x0, row + std::max(x0, x1), rgb);
    }
}

void GdiCanvas::line(int x0, int y0, int x1, int y1, uint32_t rgb) {
    if (!p->bits) return;
    flushIfNeeded(p);
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        if (x0 >= p->clip.left && x0 < p->clip.right && y0 >= p->clip.top && y0 < p->clip.bottom) p->bits[(size_t)y0 * w + x0] = rgb;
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
    HRGN r = CreateRectRgn(p->clip.left, p->clip.top, p->clip.right, p->clip.bottom);
    SelectClipRgn(p->dc, r);
    DeleteObject(r);
    p->clipped = true;
}

void GdiCanvas::unclip() {
    p->clip = {0, 0, w, h};
    if (p->dc) SelectClipRgn(p->dc, nullptr);
    p->clipped = false;
}

static std::wstring wide(const std::u32string& s) {
    std::wstring o;
    o.reserve(s.size());
    for (char32_t c : s) {
        if (c < 0x10000) o += (wchar_t)c;
        else {
            c -= 0x10000;
            o += (wchar_t)(0xD800 + (c >> 10));
            o += (wchar_t)(0xDC00 + (c & 0x3FF));
        }
    }
    return o;
}

int GdiCanvas::text(int x, int y, const std::u32string& s, int font, uint32_t rgb, int maxw) {
    if (s.empty() || !p->dc) return 0;
    HGDIOBJ old = SelectObject(p->dc, fontFor(p, font, scale));
    std::wstring ws = wide(s);
    SIZE sz = {};
    GetTextExtentPoint32W(p->dc, ws.c_str(), (int)ws.size(), &sz);
    SetTextColor(p->dc, RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
    if (maxw > 0 && sz.cx > maxw) {
        RECT r = {x, y, x + maxw, y + sz.cy};
        ExtTextOutW(p->dc, x, y, ETO_CLIPPED, &r, ws.c_str(), (UINT)ws.size(), nullptr);
        sz.cx = maxw;
    } else {
        ExtTextOutW(p->dc, x, y, 0, nullptr, ws.c_str(), (UINT)ws.size(), nullptr);
    }
    SelectObject(p->dc, old);
    p->gdiDirty = true;
    return sz.cx;
}

int GdiCanvas::textWidth(const std::u32string& s, int font) {
    if (s.empty() || !p->dc) return 0;
    HGDIOBJ old = SelectObject(p->dc, fontFor(p, font, scale));
    std::wstring ws = wide(s);
    SIZE sz = {};
    GetTextExtentPoint32W(p->dc, ws.c_str(), (int)ws.size(), &sz);
    SelectObject(p->dc, old);
    return sz.cx;
}

int GdiCanvas::fontHeight(int font) {
    fontFor(p, font, scale);
    int f = font < 0 || font >= (int)p->metrics.size() ? PMF_SYSTEM : font;
    return p->metrics[f].tmHeight + p->metrics[f].tmExternalLeading;
}

int GdiCanvas::fontAscent(int font) {
    fontFor(p, font, scale);
    int f = font < 0 || font >= (int)p->metrics.size() ? PMF_SYSTEM : font;
    return p->metrics[f].tmAscent;
}

void GdiCanvas::image(int x, int y, int dw, int dh, const uint32_t* px, int pw, int ph) {
    if (!p->bits || dw <= 0 || dh <= 0 || pw <= 0 || ph <= 0) return;
    flushIfNeeded(p);
    int x0 = std::max(x, (int)p->clip.left), y0 = std::max(y, (int)p->clip.top);
    int x1 = std::min(x + dw, (int)p->clip.right), y1 = std::min(y + dh, (int)p->clip.bottom);
    for (int yy = y0; yy < y1; ++yy) {
        const uint32_t* src = px + (size_t)((long long)(yy - y) * ph / dh) * pw;
        uint32_t* row = p->bits + (size_t)yy * w;
        for (int xx = x0; xx < x1; ++xx) row[xx] = src[(long long)(xx - x) * pw / dw];
    }
}
