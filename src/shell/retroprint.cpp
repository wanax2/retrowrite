// retroprint.cpp - Ctrl+Shift+I, the RETRO PRINTER: the document printed as an old printer would
// have put it on paper, saved as a PDF (one picture per page) or as PNG pictures.
//   Epson FX-80        9-pin dot matrix: each character from 9 rows of round dots, the ribbon's
//                      grey, bold by double strike
//   Epson LQ-500       24-pin "letter quality" dot matrix: finer, darker dots
//   HP LaserJet II     Courier 12 point, crisp and black
//   Diablo 630         daisy wheel: Courier struck by a wheel - each letter a little darker or
//                      lighter, a little high or low
// Paper: greenbar tractor feed (the green bands, the tractor holes and the perforations), white
// tractor feed, or plain sheets. The ribbon can be fresh or worn. The pages are laid out as
// printing lays them out (headers, footers, page numbers, columns, tables).
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "app.h"
#include "fileio.h"
#include "layout.h"
#include "util.h"
#include "vgafont.h"
#include "third_party/miniz.h"

namespace {

enum Printer { P_FX80, P_LQ500, P_LASER, P_DAISY, P_COUNT };
enum Paper { PA_GREENBAR, PA_TRACTOR, PA_PLAIN, PA_COUNT };
const char32_t* kPrinters[] = {U"Epson FX-80 (9-pin dot matrix)", U"Epson LQ-500 (24-pin letter quality)", U"HP LaserJet II (laser)",
                               U"Diablo 630 (daisy wheel)"};
const char32_t* kPapers[] = {U"Greenbar tractor feed", U"White tractor feed", U"Plain sheets"};

const int DPI = 150;  // the pictures: 150 dots per inch

struct Page {
    int w = 0, h = 0;
    std::vector<uint8_t> rgb;
    void init(int W, int H) {
        w = W;
        h = H;
        rgb.assign((size_t)W * H * 3, 255);
    }
    // darken a pixel toward ink by a (0..1)
    void ink(int x, int y, double a, uint8_t r = 20, uint8_t g = 20, uint8_t b = 28) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        a = std::min(1.0, a);
        uint8_t* p = &rgb[((size_t)y * w + x) * 3];
        p[0] = (uint8_t)(p[0] * (1 - a) + r * a);
        p[1] = (uint8_t)(p[1] * (1 - a) + g * a);
        p[2] = (uint8_t)(p[2] * (1 - a) + b * a);
    }
    void fill(int x0, int y0, int ww, int hh, uint8_t r, uint8_t g, uint8_t b) {
        for (int y = std::max(0, y0); y < std::min(h, y0 + hh); ++y)
            for (int x = std::max(0, x0); x < std::min(w, x0 + ww); ++x) {
                uint8_t* p = &rgb[((size_t)y * w + x) * 3];
                p[0] = r;
                p[1] = g;
                p[2] = b;
            }
    }
    // a round dot with soft edges
    void dot(double cx, double cy, double rad, double a) {
        int x0 = (int)std::floor(cx - rad - 1), x1 = (int)std::ceil(cx + rad + 1);
        int y0 = (int)std::floor(cy - rad - 1), y1 = (int)std::ceil(cy + rad + 1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                double d = std::hypot(x + 0.5 - cx, y + 0.5 - cy);
                double cov = std::clamp(rad + 0.5 - d, 0.0, 1.0);
                if (cov > 0) ink(x, y, cov * a);
            }
    }
};

// the 8x16 VGA glyph of a character (blank if there is none)
const uint8_t* glyphBits(char32_t c) {
    int lo = 0, hi = VGA_GLYPHS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (vga_cp[mid] == c) return vga_bits[mid];
        if (vga_cp[mid] < c) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

unsigned rnd(unsigned& s) {
    s = s * 1103515245u + 12345u;
    return (s >> 16) & 0x7fff;
}
double frand(unsigned& s) { return rnd(s) / 32767.0; }

struct Job {
    int printer = P_FX80, paper = PA_GREENBAR;
    bool worn = false, pdf = true;
};

// the paper: greenbar bands, tractor strips with holes, perforations
void drawPaper(Page& pg, int paper, int stripW) {
    if (paper == PA_PLAIN) return;
    int bandH = DPI / 2;  // half an inch: three lines at 6 lines per inch
    if (paper == PA_GREENBAR)
        for (int y = 0; y < pg.h; y += bandH * 2) pg.fill(stripW, y + bandH, pg.w - 2 * stripW, bandH, 214, 236, 210);
    // the strips: a little greyer, round holes every half inch, a perforated line
    for (int side = 0; side < 2; ++side) {
        int x0 = side ? pg.w - stripW : 0;
        pg.fill(x0, 0, stripW, pg.h, 247, 247, 244);
        double cx = x0 + stripW / 2.0;
        for (int y = DPI / 4; y < pg.h; y += DPI / 2) {
            double r = DPI * 5.0 / 64;  // 5/32" holes
            for (int yy = (int)(y - r - 1); yy <= y + r + 1; ++yy)
                for (int xx = (int)(cx - r - 1); xx <= cx + r + 1; ++xx) {
                    double d = std::hypot(xx + 0.5 - cx, yy + 0.5 - y);
                    if (d <= r) pg.fill(xx, yy, 1, 1, 120, 120, 120);
                    else if (d <= r + 1) pg.ink(xx, yy, 0.25);
                }
        }
        int px = side ? pg.w - stripW : stripW;
        for (int y = 0; y < pg.h; y += 6) pg.fill(px, y, 1, 3, 190, 190, 190);
    }
    for (int x = 0; x < pg.w; x += 6) pg.fill(x, 0, 3, 1, 180, 180, 180);  // the fold
}

// one character on a dot-matrix printer: 9 rows of dots (or 24 pins: every row of the glyph)
void dotChar(Page& pg, char32_t c, double x, double y, int pins, bool bold, bool under, bool ital, double strength, unsigned& seed) {
    const uint8_t* g = glyphBits(c);
    double cw = DPI / 10.0;         // 10 characters per inch
    double colStep = cw / 9.0;      // the head fires on half-steps across the cell
    int rows = pins == 9 ? 9 : 16;
    double rowStep = pins == 9 ? DPI / 72.0 : DPI / 144.0 * 1.15;  // 9 pins: 1/72" apart
    double rad = pins == 9 ? DPI / 72.0 * 0.52 : DPI / 144.0 * 0.75;
    double top = y + (pins == 9 ? DPI * 0.02 : DPI * 0.015);
    auto on = [&](int r, int col) -> bool {
        if (!g) return false;
        if (pins == 9) {
            // 9 rows of the 16: the ones that carry the letter, with descenders
            // each pin covers a band of the glyph's rows (2..14): fired if any row in it is set
            int a = 2 + r * 13 / 9, b = 2 + (r + 1) * 13 / 9;
            for (int sr = a; sr < std::max(a + 1, b); ++sr)
                if ((g[sr] >> (7 - col)) & 1) return true;
            return false;
        }
        return (g[r] >> (7 - col)) & 1;
    };
    for (int strike = 0; strike < (bold ? 2 : 1); ++strike)
        for (int r = 0; r < rows; ++r)
            for (int col = 0; col < 8; ++col) {
                if (!on(r, col)) continue;
                double dx = x + 1.5 + col * colStep * 1.1 + strike * colStep * 0.55 + (ital ? (rows - r) * 0.25 : 0);
                double dy = top + r * rowStep;
                double a = strength * (0.82 + 0.18 * frand(seed));
                pg.dot(dx + (frand(seed) - 0.5) * 0.3, dy + (frand(seed) - 0.5) * 0.3, rad, a);
            }
    if (under)
        for (int col = 0; col < 9; ++col) pg.dot(x + 1.5 + col * cw / 9.0, top + (rows + (pins == 9 ? 0.6 : 1.5)) * rowStep, rad, strength * 0.9);
}

// laser / daisy wheel: text drawn by Windows in Courier, then laid on the page
void gdiChars(Page& pg, const std::u32string& text, double x, double y, uint8_t attr, bool daisy, double strength, unsigned& seed) {
    if (text.empty()) return;
    int cw = DPI / 10, lh = DPI / 6;
    int W = (int)text.size() * cw + 8, H = lh + 4;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bm) {
        DeleteDC(dc);
        return;
    }
    HGDIOBJ ob = SelectObject(dc, bm);
    RECT rc = {0, 0, W, H};
    FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
    LOGFONTW lf = {};
    lf.lfHeight = -MulDiv(12, DPI, 72);
    lf.lfWeight = (attr & A_BOLD) ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = (attr & A_ITALIC) ? TRUE : FALSE;
    lf.lfUnderline = (attr & A_UNDER) ? TRUE : FALSE;
    lf.lfQuality = ANTIALIASED_QUALITY;
    lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    wcscpy(lf.lfFaceName, L"Courier New");
    HFONT f = CreateFontIndirectW(&lf);
    HGDIOBJ of = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t ch = text[i] < 0x10000 ? (wchar_t)text[i] : L'?';
        int jy = daisy ? (int)std::lround((frand(seed) - 0.5) * 2.2) : 0;
        TextOutW(dc, 2 + (int)i * cw, 2 + jy, &ch, 1);
        if (daisy && (attr & A_BOLD)) TextOutW(dc, 3 + (int)i * cw, 2 + jy, &ch, 1);
    }
    GdiFlush();
    int stride = ((W * 3 + 3) / 4) * 4;
    const uint8_t* px = (const uint8_t*)bits;
    std::vector<double> charDark(text.size(), 1.0);
    if (daisy)
        for (auto& d : charDark) d = 0.72 + 0.28 * frand(seed);  // each strike a little different
    for (int yy = 0; yy < H; ++yy)
        for (int xx = 0; xx < W; ++xx) {
            const uint8_t* p = px + (size_t)yy * stride + xx * 3;
            double a = 1.0 - (p[0] + p[1] + p[2]) / (3.0 * 255.0);
            if (a <= 0.02) continue;
            int ci = std::clamp((xx - 2) / cw, 0, (int)text.size() - 1);
            pg.ink((int)x + xx - 2, (int)y + yy - 2, a * strength * charDark[ci]);
        }
    SelectObject(dc, of);
    DeleteObject(f);
    SelectObject(dc, ob);
    DeleteObject(bm);
    DeleteDC(dc);
}

std::vector<Page> render(const Document& d, const Job& j) {
    Layout lay;
    printLayout(d, lay);
    int pages = std::max(1, lay.pages());
    bool tractor = j.paper != PA_PLAIN;
    int stripW = tractor ? DPI / 2 : 0;
    int W = (int)(DPI * 8.5) + 2 * stripW, H = DPI * 11;
    double cw = DPI / 10.0, lh = DPI / 6.0;
    std::vector<Page> out;
    std::vector<PrintRun> runs;
    unsigned seed = 1234567u;
    for (int pg = 1; pg <= pages; ++pg) {
        Page p;
        p.init(W, H);
        drawPaper(p, j.paper, stripW);
        pageRuns(d, lay, pg, runs, false);
        // a worn ribbon: fainter, and fading across each line
        for (const PrintRun& r : runs) {
            double x = stripW + (d.set.marginL + r.col) * cw;
            double y = DPI + r.row * lh;
            double strength = j.printer == P_LASER ? 1.0 : j.worn ? 0.55 : 0.92;
            if (j.printer == P_FX80 || j.printer == P_LQ500) {
                for (size_t i = 0; i < r.text.size(); ++i) {
                    double s = strength * (j.worn ? 0.8 + 0.2 * std::sin((r.row * 7 + r.col + i) * 0.37) : 1.0);
                    dotChar(p, r.text[i], x + i * cw, y, j.printer == P_FX80 ? 9 : 24, (r.a & A_BOLD) != 0, (r.a & A_UNDER) != 0,
                            (r.a & A_ITALIC) != 0, s, seed);
                }
            } else
                gdiChars(p, r.text, x, y, r.a, j.printer == P_DAISY, strength, seed);
            if (r.strike)
                for (int k = 0; k < (int)(r.text.size() * cw); ++k) p.ink((int)x + k, (int)(y + lh * 0.45), 0.8 * strength);
        }
        out.push_back(std::move(p));
    }
    return out;
}

bool writePng(const std::wstring& path, const Page& p) {
    size_t len = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(p.rgb.data(), p.w, p.h, 3, &len, 6, MZ_FALSE);
    if (!png) return false;
    bool ok = writeFileBytes(path, std::string((const char*)png, len));
    mz_free(png);
    return ok;
}

// a PDF with one full-page picture per page
bool writePdf(const std::wstring& path, const std::vector<Page>& pages, const std::string& title) {
    std::string o = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offs;
    auto obj = [&](const std::string& body) {
        offs.push_back(o.size());
        o += std::to_string(offs.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    int n = (int)pages.size();
    // 1 catalog, 2 pages, 3 info, then per page: page, contents, image
    std::string kids;
    for (int i = 0; i < n; ++i) kids += std::to_string(4 + i * 3) + " 0 R ";
    obj("<< /Type /Catalog /Pages 2 0 R >>");
    obj("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(n) + " >>");
    std::string t;
    for (char c : title)
        if (c == '(' || c == ')' || c == '\\') t += std::string("\\") + c;
        else if ((unsigned char)c >= 32 && (unsigned char)c < 127) t += c;
    obj("<< /Title (" + t + ") /Producer (RetroWrite retro printer) >>");
    for (int i = 0; i < n; ++i) {
        const Page& p = pages[i];
        double wpt = p.w * 72.0 / DPI, hpt = p.h * 72.0 / DPI;
        char box[128];
        std::snprintf(box, sizeof box, "[0 0 %.2f %.2f]", wpt, hpt);
        int pageObj = 4 + i * 3;
        obj("<< /Type /Page /Parent 2 0 R /MediaBox " + std::string(box) + " /Contents " + std::to_string(pageObj + 1) +
            " 0 R /Resources << /XObject << /Im0 " + std::to_string(pageObj + 2) + " 0 R >> >> >>");
        char cs[128];
        std::snprintf(cs, sizeof cs, "q %.2f 0 0 %.2f 0 0 cm /Im0 Do Q", wpt, hpt);
        obj("<< /Length " + std::to_string(std::strlen(cs)) + " >>\nstream\n" + cs + "\nendstream");
        mz_ulong cl = mz_compressBound((mz_ulong)p.rgb.size());
        std::string z(cl, '\0');
        if (mz_compress2((unsigned char*)&z[0], &cl, p.rgb.data(), (mz_ulong)p.rgb.size(), 6) != MZ_OK) return false;
        z.resize(cl);
        obj("<< /Type /XObject /Subtype /Image /Width " + std::to_string(p.w) + " /Height " + std::to_string(p.h) +
            " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length " + std::to_string(z.size()) + " >>\nstream\n" + z +
            "\nendstream");
    }
    size_t xref = o.size();
    o += "xref\n0 " + std::to_string(offs.size() + 1) + "\n0000000000 65535 f \n";
    for (size_t off : offs) {
        char b[32];
        std::snprintf(b, sizeof b, "%010zu 00000 n \n", off);
        o += b;
    }
    o += "trailer\n<< /Size " + std::to_string(offs.size() + 1) + " /Root 1 0 R /Info 3 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return writeFileBytes(path, o);
}

std::wstring printsDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, buf))) dir = buf;
    else dir = gApp->cwd();
    dir += L"\\RetroWrite Prints";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

// ---------------------------------------------------------------- the box
bool gOpen = false;
int gField = 0;  // 0 printer, 1 paper, 2 ribbon, 3 output, 4 print
Job gJob;
std::u32string gMsg;
std::wstring gLast;

const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE),
              cHot = AT(YELLOW, BLUE);

bool active() { return gOpen; }

void loadJob() {
    gJob.printer = std::clamp(gApp->opt("rprint.printer", P_FX80), 0, P_COUNT - 1);
    gJob.paper = std::clamp(gApp->opt("rprint.paper", PA_GREENBAR), 0, PA_COUNT - 1);
    gJob.worn = gApp->opt("rprint.worn", 0) != 0;
    gJob.pdf = gApp->opt("rprint.pdf", 1) != 0;
}
void saveJob() {
    gApp->setOpt("rprint.printer", gJob.printer);
    gApp->setOpt("rprint.paper", gJob.paper);
    gApp->setOpt("rprint.worn", gJob.worn);
    gApp->setOpt("rprint.pdf", gJob.pdf);
}

void doPrint() {
    saveJob();
    Editor& e = gApp->ed();
    std::vector<Page> pages = render(*e.doc, gJob);
    std::wstring base = e.doc->path.empty() ? L"Untitled" : fileNameOf(e.doc->path);
    size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos) base.resize(dot);
    static const wchar_t* tags[] = {L"FX-80", L"LQ-500", L"LaserJet", L"Diablo"};
    std::wstring stem = printsDir() + L"\\" + base + L" - " + tags[gJob.printer];
    bool ok = true;
    if (gJob.pdf) {
        gLast = stem + L".pdf";
        ok = writePdf(gLast, pages, wToUtf8(base));
    } else {
        for (size_t i = 0; i < pages.size() && ok; ++i) {
            std::wstring p = stem + (pages.size() > 1 ? L" page " + std::to_wstring(i + 1) : L"") + L".png";
            ok = writePng(p, pages[i]);
            if (i == 0) gLast = p;
        }
    }
    if (!ok) {
        gMsg = U"Could not write the printout.";
        return;
    }
    gMsg = U"Printed " + fromW(std::to_wstring(pages.size())) + (pages.size() == 1 ? U" page" : U" pages") + U" to " + fromW(fileNameOf(gLast)) +
           U"   V view it   O open the folder";
}

void draw(Screen& s) {
    if (!gOpen) return;
    int w = 64, h = 15, x = (s.w - w) / 2, y = (s.h - h) / 2;
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    s.text(x + (w - 16) / 2, y, U" RETRO PRINTER ", cFrame);
    s.shadow(x, y, w, h);
    auto row = [&](int i, const char32_t* label, std::u32string val) {
        int yy = y + 2 + i * 2;
        bool on = gField == i;
        s.text(x + 3, yy, label, cDim);
        std::u32string v = U"\x25c4 " + val + U" \x25ba";
        s.fill(x + 13, yy, w - 16, 1, U' ', on ? cHi : cText);
        s.text(x + 14, yy, v, on ? cHi : cText, w - 18);
    };
    row(0, U"Printer", kPrinters[gJob.printer]);
    row(1, U"Paper", kPapers[gJob.paper]);
    row(2, U"Ribbon", gJob.printer == P_LASER ? U"(toner)" : gJob.worn ? U"Worn" : U"Fresh");
    row(3, U"Save as", gJob.pdf ? U"PDF (all pages in one file)" : U"PNG pictures (one per page)");
    bool on = gField == 4;
    std::u32string b = U"  Print  ";
    s.text(x + (w - (int)b.size()) / 2, y + 11, b, on ? cHi : cHot);
    s.text(x + 2, y + h - 2, gMsg.empty() ? std::u32string(U"\x2191\x2193 choose  \x2190\x2192 change  Enter print  Esc close") : gMsg, gMsg.empty() ? cDim : cHot,
           w - 4);
    s.curOn = false;
}

int key(const Key& k) {
    if (!gOpen) {
        if (k.ctrl && k.shift && !k.alt && k.vk == 'I') {
            gOpen = true;
            gField = 0;
            gMsg.clear();
            loadJob();
            return 1;
        }
        return 0;
    }
    switch (k.vk) {
        case VK_ESCAPE: gOpen = false; return 1;
        case 'I':
            if (k.ctrl && k.shift) gOpen = false;
            return 1;
        case VK_UP: gField = (gField + 4) % 5; return 1;
        case VK_DOWN:
        case VK_TAB: gField = (gField + 1) % 5; return 1;
        case VK_LEFT:
        case VK_RIGHT: {
            int d = k.vk == VK_RIGHT ? 1 : -1;
            gMsg.clear();
            if (gField == 0) gJob.printer = (gJob.printer + d + P_COUNT) % P_COUNT;
            if (gField == 1) gJob.paper = (gJob.paper + d + PA_COUNT) % PA_COUNT;
            if (gField == 2) gJob.worn = !gJob.worn;
            if (gField == 3) gJob.pdf = !gJob.pdf;
            return 1;
        }
        case VK_RETURN:
            gMsg = U"Printing ...";
            gApp->redraw();
            doPrint();
            return 1;
        case 'V':
            if (!gLast.empty()) ShellExecuteW((HWND)gApp->hwnd, L"open", gLast.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 1;
        case 'O': {
            std::wstring d = printsDir();
            ShellExecuteW((HWND)gApp->hwnd, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 1;
        }
        default: return 1;
    }
}
bool ch(char32_t) { return true; }

OverlayReg reg({active, key, ch, draw});

}  // namespace

// Windows 3.1's Print Manager opens the box
void openRetroPrinter() {
    gOpen = true;
    gField = 0;
    gMsg.clear();
    loadJob();
}

// for tests and other callers: print the document to a file without the box
bool retroPrintToFile(const Document& d, int printer, int paper, bool worn, const std::wstring& path) {
    Job j;
    j.printer = std::clamp(printer, 0, P_COUNT - 1);
    j.paper = std::clamp(paper, 0, PA_COUNT - 1);
    j.worn = worn;
    std::vector<Page> pages = render(d, j);
    if (lowerW(extOf(path)) == L".png") return !pages.empty() && writePng(path, pages[0]);
    return writePdf(path, pages, "RetroWrite");
}
