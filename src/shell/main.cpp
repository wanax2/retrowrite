// main.cpp - Win32 host: window, VGA text renderer, input, printing, files
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winspool.h>
#include <algorithm>
#include <cstdio>
#include <unordered_map>
#include "app.h"
#include "util.h"
#include "vgafont.h"
#include "canvas_gdi.h"
#include "pmui.h"
#include "install.h"
#include "third_party/miniz.h"
#include <array>

App* gApp = nullptr;

// global overlays (look picker, settings, find in files): overlay.cpp
bool overlayActive();
int overlayKey(const Key& k);
bool overlayChar(char32_t c);
void overlayDraw(Screen& s);
// extras.cpp: macro REC marker, .BAK + timed-backup cleanup on save, clean exit, crash recovery
void extrasDrawAlways(Screen& s);
void extrasBeforeSave(const std::wstring& path);
void extrasSaved(const Document& d);
void extrasShutdown();
void extrasStartup();

std::vector<OverlayHooks>& overlayRegistry() {
    static std::vector<OverlayHooks> v;
    return v;
}
// any overlay (built-in or a module's) open?
static bool anyOverlay() {
    if (overlayActive()) return true;
    for (const OverlayHooks& h : overlayRegistry())
        if (h.active()) return true;
    return false;
}
static int anyOverlayKey(const Key& k) {
    for (const OverlayHooks& h : overlayRegistry())  // an open module overlay first
        if (h.active()) return h.key(k);
    if (int r = overlayKey(k)) return r;
    for (const OverlayHooks& h : overlayRegistry())  // then their hotkeys
        if (int r = h.key(k)) return r;
    return 0;
}
static void anyOverlayChar(char32_t c) {
    for (const OverlayHooks& h : overlayRegistry())
        if (h.active()) {
            h.ch(c);
            return;
        }
    overlayChar(c);
}
static void anyOverlayDraw(Screen& s) {
    extrasDrawAlways(s);
    if (overlayActive()) overlayDraw(s);
    for (const OverlayHooks& h : overlayRegistry())
        if (h.active()) h.draw(s);
}

namespace {

HWND gWnd = nullptr;
Screen gScr;
std::vector<uint32_t> gPix;
std::unordered_map<char32_t, int> gGlyph;
int gQuestion = 0;
bool gBlinkOn = true;
int gCellW = 9, gScale = 1, gOffX = 0, gOffY = 0, gDrawW = 720, gDrawH = 400;
WINDOWPLACEMENT gPlacement = {sizeof(WINDOWPLACEMENT)};
HGLOBAL gDevMode = nullptr, gDevNames = nullptr;
wchar_t gHighSurrogate = 0;
bool gMouseDown = false;
std::wstring gIni;

const uint32_t kPal[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                           0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};

void buildNoteGlyphs();
void buildGlyphs() {
    for (int i = 0; i < VGA_GLYPHS; ++i) gGlyph[vga_cp[i]] = i;
    gQuestion = gGlyph[U'?'];
    buildNoteGlyphs();
    // common typographic characters that the VGA font lacks
    auto alias = [](char32_t from, char32_t to) {
        if (!gGlyph.count(from) && gGlyph.count(to)) gGlyph[from] = gGlyph[to];
    };
    alias(0x2018, U'\''); alias(0x2019, U'\''); alias(0x201C, U'"'); alias(0x201D, U'"');
    alias(0x2013, U'-'); alias(0x2014, U'-'); alias(0x2026, 0x2219); alias(0x00A0, U' ');
    alias(0x2212, U'-'); alias(0x2022, 0x2219); alias(0x2122, U'T'); alias(0x20AC, U'E');
}

// extra glyphs made at startup: footnote numbers 10..99 as two 3x5 digits in one cell
std::vector<std::array<uint8_t, 16>> gExtra;
void buildNoteGlyphs() {
    static const char* dig[10] = {"111101101101111", "010110010010111", "111001111100111", "111001111001111",
                                  "101101111001001", "111100111001111", "111100111101111", "111001010010010",
                                  "111101111101111", "111101111001111"};
    gExtra.assign(90, {});
    for (int n = 10; n < 100; ++n) {
        auto& g = gExtra[n - 10];
        for (int r = 0; r < 5; ++r) {
            uint8_t bits = 0;
            for (int k = 0; k < 3; ++k) {
                if (dig[n / 10][r * 3 + k] == '1') bits |= 0x80 >> k;
                if (dig[n % 10][r * 3 + k] == '1') bits |= 0x80 >> (k + 4);
            }
            g[2 + r] = bits;  // raised like a superscript
        }
    }
}

inline int glyphIndex(char32_t c) {
    if (isNoteGlyph(c)) return VGA_GLYPHS + (int)(c - NOTE_GLYPH - 10);
    if (c && c < 32) c = cp437_to_uni[c];  // control characters show as their CP437 pictures
    auto it = gGlyph.find(c);
    return it == gGlyph.end() ? gQuestion : it->second;
}

// ------------------------------------------------------------------ settings
std::wstring iniPath() {
    if (!gIni.empty()) return gIni;
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) {
        std::wstring dir = std::wstring(buf) + L"\\RetroWrite";
        CreateDirectoryW(dir.c_str(), nullptr);
        gIni = dir + L"\\RetroWrite.ini";
    } else gIni = L"RetroWrite.ini";
    return gIni;
}
int iniInt(const wchar_t* k, int def) {
    wchar_t buf[32] = {};
    GetPrivateProfileStringW(L"RetroWrite", k, L"", buf, 32, iniPath().c_str());
    if (!buf[0]) return def;
    return (int)wcstol(buf, nullptr, 10);
}
void iniSet(const wchar_t* k, int v) {
    WritePrivateProfileStringW(L"RetroWrite", k, std::to_wstring(v).c_str(), iniPath().c_str());
}
std::wstring iniStr(const wchar_t* k) {
    wchar_t buf[1024] = {};
    GetPrivateProfileStringW(L"RetroWrite", k, L"", buf, 1024, iniPath().c_str());
    return buf;
}

void loadSettings(Settings& s) {
    s.theme = iniInt(L"Theme", TH_WP);
    s.nineDot = iniInt(L"NineDot", 1) != 0;
    s.scale = iniInt(L"Scale", 0);
    s.wordstar = iniInt(L"WordStar", 0) != 0;
    s.autoIndent = iniInt(L"AutoIndent", 1) != 0;
    s.tcWrap = iniInt(L"TCWrap", 1) != 0;
    s.wpColors = iniInt(L"WPColors", 0);
    s.blink = iniInt(L"Blink", 1) != 0;
    s.fixed80 = iniInt(L"Fixed80x25", 0) != 0;
    s.gramLevel = iniInt(L"GrammarLevel", 1);
    s.wsColors = iniInt(L"WSColors", 0);
    s.wsHelp = iniInt(L"WSHelpLevel", 3);
    s.wdColors = iniInt(L"WordColors", 0);
    s.wdRuler = iniInt(L"WordRuler", 1) != 0;
    s.wdVisible = iniInt(L"WordVisible", 0);
    s.syntax = iniInt(L"SyntaxColour", 1) != 0;
    s.lineNumbers = iniInt(L"LineNumbers", 0) != 0;
    s.bracketMatch = iniInt(L"BracketMatch", 1) != 0;
    s.regexSearch = iniInt(L"RegexSearch", 0) != 0;
    s.backupMinutes = iniInt(L"BackupMinutes", 10);
    s.keepBak = iniInt(L"KeepBak", 0) != 0;
    s.liveSpell = iniInt(L"LiveSpell", 0) != 0;
    s.userName = iniStr(L"UserName");
    if (s.userName.empty()) {
        wchar_t un[256];
        DWORD n = 256;
        s.userName = GetUserNameW(un, &n) ? std::wstring(un) : std::wstring(L"RetroWrite");
    }
    Editor::globalRegex = s.regexSearch;
    if (const LookInfo* byKey = lookByKey(iniStr(L"Look"))) s.theme = byKey->id;  // Look=wp51 wins over Theme=n
    if (!lookById(s.theme) || lookById(s.theme)->family == LF_EXTERNAL) s.theme = TH_WP;
    s.winX = iniInt(L"WinX", -1);
    s.winY = iniInt(L"WinY", -1);
    s.winW = iniInt(L"WinW", 0);
    s.winH = iniInt(L"WinH", 0);
    s.maximized = iniInt(L"Maximized", 0) != 0;
    s.lastDir = iniStr(L"LastDir");
    s.singleInstance = iniInt(L"SingleInstance", 1) != 0;
    s.restoreSession = iniInt(L"RestoreSession", 1) != 0;
    s.watchFiles = iniInt(L"WatchFiles", 1) != 0;
    {
        // [Looks] key=value pairs
        std::vector<wchar_t> buf(32768);
        DWORD n = GetPrivateProfileSectionW(L"Looks", buf.data(), (DWORD)buf.size(), iniPath().c_str());
        for (DWORD i = 0; i < n;) {
            std::wstring kv(&buf[i]);
            i += (DWORD)kv.size() + 1;
            size_t eq = kv.find(L'=');
            if (eq != std::wstring::npos) s.opts[wToUtf8(kv.substr(0, eq))] = _wtoi(kv.c_str() + eq + 1);
        }
    }
    s.recent.clear();
    for (int i = 1; i <= 9; ++i) {
        std::wstring r = iniStr((L"Recent" + std::to_wstring(i)).c_str());
        if (!r.empty()) s.recent.push_back(r);
    }
}

// ------------------------------------------------------------------ grid / render
// ------------------------------------------------------------------ OS/2 (graphical) looks
GdiCanvas* gCanvas = nullptr;
Screen gOv;       // global overlays over a graphical look: a text grid drawn on top of the canvas
int gOvScale = 1;

bool pmLook() {
    const LookInfo* l = gApp && gApp->theme ? lookById(gApp->set.theme) : nullptr;
    return l && l->family == LF_OS2;
}

// zoom of graphical looks: automatic grows with the window; Ctrl-Shift-+/- steps by a quarter
double pmScale(int ch) {
    if (gApp->set.scale > 0) return 0.75 + 0.25 * gApp->set.scale;
    double s = std::clamp(ch / 720.0, 1.0, 3.0);
    return (int)(s * 4 + 0.5) / 4.0;
}

void computeGrid() {
    RECT rc;
    GetClientRect(gWnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0) return;
    if (pmLook()) {  // the look draws in pixels; overlays get a text grid of whole VGA cells
        gCellW = 9;
        gOvScale = std::max(1, (int)(pmScale(ch) + 0.25));
        int cols = std::max(80, cw / (9 * gOvScale)), rows = std::max(25, ch / (16 * gOvScale));
        if (cols != gScr.w || rows != gScr.h || gScr.c.empty()) gScr.resize(cols, rows);
        gScale = gOvScale;
        gDrawW = cw;
        gDrawH = ch;
        gOffX = gOffY = 0;
        gApp->cols = cols;
        gApp->rows = rows;
        return;
    }
    gCellW = gApp->set.nineDot ? 9 : 8;
    int cols, rows;
    if (gApp->set.fixed80) {
        cols = 80;
        rows = 25;
        int pw = cols * gCellW, ph = rows * 16;
        double f = std::min((double)cw / pw, (double)ch / ph);
        if (f >= 1.0 && f - (int)f < 0.08) f = (int)f;  // snap to a crisp integer scale
        gDrawW = (int)(pw * f);
        gDrawH = (int)(ph * f);
        gScale = 1;
    } else {
        int fit = std::max(1, std::min(cw / (80 * gCellW), ch / (25 * 16)));  // largest scale showing 80x25
        int sc = gApp->set.scale > 0 ? std::min(gApp->set.scale, fit) : fit;
        cols = std::max(80, cw / (gCellW * sc));
        rows = std::max(25, ch / (16 * sc));
        gScale = sc;
        gDrawW = cols * gCellW * sc;
        gDrawH = rows * 16 * sc;
        if (gDrawW > cw || gDrawH > ch) {
            // window smaller than 80x25: shrink to fit
            double f = std::min((double)cw / gDrawW, (double)ch / gDrawH);
            gDrawW = (int)(gDrawW * f);
            gDrawH = (int)(gDrawH * f);
        }
    }
    gOffX = (cw - gDrawW) / 2;
    gOffY = (ch - gDrawH) / 2;
    if (cols != gScr.w || rows != gScr.h || gScr.c.empty()) gScr.resize(cols, rows);
    gApp->cols = cols;
    gApp->rows = rows;
}

void renderCells() {
    const int cw = gCellW, W = gScr.w, H = gScr.h;
    const int pw = W * cw, ph = H * 16;
    gPix.assign((size_t)pw * ph, 0);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const Cell& c = gScr.c[(size_t)y * W + x];
            uint32_t fg = kPal[c.at & 15], bg = kPal[(c.at >> 4) & 15];
            int gi = glyphIndex(c.ch);
            const uint8_t* g = gi < VGA_GLYPHS ? vga_bits[gi] : gExtra[gi - VGA_GLYPHS].data();
            bool dup = cw == 9 && gi < VGA_GLYPHS && vga_dup9[gi];
            uint32_t* row0 = &gPix[(size_t)(y * 16) * pw + x * cw];
            for (int r = 0; r < 16; ++r) {
                uint32_t* p = row0 + (size_t)r * pw;
                uint8_t bits = g[r];
                bool line = ((c.fx & FX_UNDER) && r == 14) || ((c.fx & FX_STRIKE) && r == 8);
                if (line) bits = 0xFF;
                if ((c.fx & FX_WAVY) && r == 15) bits = (x & 1) ? 0x55 : 0xAA;  // dotted line under the cell
                for (int b = 0; b < 8; ++b) p[b] = (bits & (0x80 >> b)) ? fg : bg;
                if (cw == 9) p[8] = ((dup && (bits & 1)) || line) ? fg : bg;
            }
        }
    }
    if (gScr.curOn && gBlinkOn && gScr.curX >= 0 && gScr.curX < W && gScr.curY >= 0 && gScr.curY < H) {
        const Cell& c = gScr.c[(size_t)gScr.curY * W + gScr.curX];
        uint32_t fg = kPal[c.at & 15];
        int r0 = gScr.curBlock ? 0 : 13, r1 = gScr.curBlock ? 16 : 15;
        for (int r = r0; r < r1; ++r) {
            uint32_t* p = &gPix[(size_t)(gScr.curY * 16 + r) * pw + gScr.curX * cw];
            for (int b = 0; b < cw; ++b) p[b] = gScr.curBlock ? (p[b] == fg ? kPal[(c.at >> 4) & 15] : fg) : fg;
        }
    }
}

bool gIgnoreChar = false;  // the WM_CHAR of a key an overlay used

// draw the cells of `scr` that hold something (ch != 0) over 32-bit pixels, each VGA cell
// os times its size: the global overlays on top of a graphical look
void renderCellsOver(uint32_t* bits, int pw, int ph, const Screen& scr, int os) {
    for (int y = 0; y < scr.h; ++y)
        for (int x = 0; x < scr.w; ++x) {
            const Cell& c = scr.c[(size_t)y * scr.w + x];
            if (!c.ch) continue;
            uint32_t fg = kPal[c.at & 15], bg = kPal[(c.at >> 4) & 15];
            int gi = glyphIndex(c.ch);
            const uint8_t* g = gi < VGA_GLYPHS ? vga_bits[gi] : gExtra[gi - VGA_GLYPHS].data();
            bool dup = gi < VGA_GLYPHS && vga_dup9[gi];
            bool cur = scr.curOn && gBlinkOn && x == scr.curX && y == scr.curY;
            for (int r = 0; r < 16; ++r) {
                uint8_t row = g[r];
                bool line = ((c.fx & FX_UNDER) && r == 14) || ((c.fx & FX_STRIKE) && r == 8) || (cur && r >= 13 && r < 15);
                for (int b = 0; b < 9; ++b) {
                    bool on = line || (b < 8 ? (row & (0x80 >> b)) != 0 : (dup && (row & 1)));
                    uint32_t col = on ? fg : bg;
                    for (int yy = 0; yy < os; ++yy) {
                        int py = (y * 16 + r) * os + yy;
                        if (py >= ph) break;
                        uint32_t* prow = bits + (size_t)py * pw;
                        for (int xx = 0; xx < os; ++xx) {
                            int px = (x * 9 + b) * os + xx;
                            if (px < pw) prow[px] = col;
                        }
                    }
                }
            }
        }
}


void paintPM(HDC dc) {
    RECT rc;
    GetClientRect(gWnd, &rc);
    if (!gCanvas) gCanvas = new GdiCanvas();
    gCanvas->resize(rc.right, rc.bottom, pmScale(rc.bottom));
    gCanvas->caretOn = gBlinkOn;
    gCanvas->unclip();
    pmStyle = 0;  // looks that want the Windows 3.1 style set it in paint
    gApp->theme->paint(*gCanvas);
    gCanvas->unclip();
    if (anyOverlay()) {
        if (gOv.w != gScr.w || gOv.h != gScr.h) gOv.resize(gScr.w, gScr.h);
        gOv.fill(0, 0, gOv.w, gOv.h, 0, 0);
        gOv.curOn = false;
        anyOverlayDraw(gOv);
        renderCellsOver(gCanvas->bits(), gCanvas->w, gCanvas->h, gOv, gOvScale);
    }
    BitBlt(dc, 0, 0, rc.right, rc.bottom, gCanvas->dc(), 0, 0, SRCCOPY);
}

void paint(HDC dc) {
    if (gScr.c.empty()) computeGrid();
    if (pmLook()) {
        paintPM(dc);
        return;
    }
    gApp->theme->draw(gScr);
    anyOverlayDraw(gScr);
    renderCells();
    RECT rc;
    GetClientRect(gWnd, &rc);
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RECT r1 = {0, 0, rc.right, gOffY}, r2 = {0, gOffY + gDrawH, rc.right, rc.bottom};
    RECT r3 = {0, gOffY, gOffX, gOffY + gDrawH}, r4 = {gOffX + gDrawW, gOffY, rc.right, gOffY + gDrawH};
    FillRect(dc, &r1, black);
    FillRect(dc, &r2, black);
    FillRect(dc, &r3, black);
    FillRect(dc, &r4, black);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = gScr.w * gCellW;
    bi.bmiHeader.biHeight = -(gScr.h * 16);
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    int pw = gScr.w * gCellW, ph = gScr.h * 16;
    SetStretchBltMode(dc, (gDrawW < pw) ? HALFTONE : COLORONCOLOR);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, gOffX, gOffY, gDrawW, gDrawH, 0, 0, pw, ph, gPix.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
}

void updateTitle() {
    std::wstring t = L"RetroWrite - ";
    if (gApp->ext.on && (!gApp->ext.subject.empty() || !gApp->ext.to.empty())) {  // e-mail: what it is
        t += gApp->ext.subject.empty() ? L"(no subject)" : toW(gApp->ext.subject);
        if (!gApp->ext.to.empty()) t += L" - to " + toW(gApp->ext.to);
        t += L" - ";
    }
    t += gApp->theme->name();
    if (!gApp->eds.empty()) {
        const Document& d = *gApp->ed().doc;
        t += L" - ";
        t += d.path.empty() ? L"(untitled)" : fileNameOf(d.path);
        if (d.dirty) t += L" *";
    }
    SetWindowTextW(gWnd, t.c_str());
}

void refresh() {
    gBlinkOn = true;
    InvalidateRect(gWnd, nullptr, FALSE);
    updateTitle();
}

bool cellAt(LPARAM lp, int& cx, int& cy) {
    int x = (short)LOWORD(lp) - gOffX, y = (short)HIWORD(lp) - gOffY;
    if (x < 0 || y < 0 || x >= gDrawW || y >= gDrawH) return false;
    cx = x * gScr.w / gDrawW;
    cy = y * gScr.h / gDrawH;
    return true;
}

// ------------------------------------------------------------------ printing
HDC printerDC(bool dialog, int pages, int& from, int& to, bool& cancelled) {
    cancelled = false;
    if (dialog) {
        PRINTDLGW pd = {};
        pd.lStructSize = sizeof pd;
        pd.hwndOwner = gWnd;
        pd.hDevMode = gDevMode;
        pd.hDevNames = gDevNames;
        pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
        pd.nMinPage = 1;
        pd.nMaxPage = (WORD)std::max(1, pages);
        pd.nFromPage = 1;
        pd.nToPage = (WORD)std::max(1, pages);
        BOOL res = PrintDlgW(&pd);
        gDevMode = pd.hDevMode;
        gDevNames = pd.hDevNames;
        if (!res) {
            cancelled = true;
            return nullptr;
        }
        if (pd.Flags & PD_PAGENUMS) {
            from = pd.nFromPage;
            to = pd.nToPage;
        }
        return pd.hDC;
    }
    if (gDevNames) {
        DEVNAMES* dn = (DEVNAMES*)GlobalLock(gDevNames);
        DEVMODEW* dm = gDevMode ? (DEVMODEW*)GlobalLock(gDevMode) : nullptr;
        HDC dc = CreateDCW((wchar_t*)dn + dn->wDriverOffset, (wchar_t*)dn + dn->wDeviceOffset, nullptr, dm);
        if (dm) GlobalUnlock(gDevMode);
        GlobalUnlock(gDevNames);
        if (dc) return dc;
    }
    PRINTDLGW pd = {};
    pd.lStructSize = sizeof pd;
    pd.hwndOwner = gWnd;
    pd.Flags = PD_RETURNDC | PD_RETURNDEFAULT;
    if (!PrintDlgW(&pd)) return nullptr;
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);
    return pd.hDC;
}

}  // namespace

// ================================================================== App
Editor* App::newDoc() {
    auto e = std::make_unique<Editor>(std::make_unique<Document>());
    // lowest unused "Doc n"
    int n = 1;
    for (bool used = true; used; ++n) {
        used = false;
        for (auto& x : eds)
            if (x->doc->number == n) used = true;
        if (!used) break;
    }
    e->doc->number = n;
    e->autoIndent = set.theme == TH_TC && set.autoIndent;
    eds.push_back(std::move(e));
    curEd = (int)eds.size() - 1;
    if (theme) updateTitle();
    return eds.back().get();
}

Editor* App::newView(Editor& of) {
    auto v = std::make_unique<Editor>(of.doc);
    v->cur = of.cur;
    v->top = of.top;
    v->autoIndent = of.autoIndent;
    v->lp = of.lp;
    views.push_back(std::move(v));
    return views.back().get();
}

void App::closeView(Editor* v) {
    for (size_t k = 0; k < views.size(); ++k)
        if (views[k].get() == v) {
            views.erase(views.begin() + k);
            return;
        }
}

Editor* App::primaryOf(const Editor* v) {
    if (!v) return nullptr;
    for (auto& e : eds)
        if (e->doc == v->doc) return e.get();
    return nullptr;
}

void App::closeDoc(int i) {
    if (i < 0 || i >= (int)eds.size()) return;
    std::shared_ptr<Document> d = eds[i]->doc;
    views.erase(std::remove_if(views.begin(), views.end(), [&](const std::unique_ptr<Editor>& v) { return v->doc == d; }),
                views.end());
    eds.erase(eds.begin() + i);
    if (eds.empty()) newDoc();
    if (curEd > i) --curEd;
    curEd = std::clamp(curEd, 0, (int)eds.size() - 1);
    updateTitle();
}

void App::selectDoc(int i) {
    if (i >= 0 && i < (int)eds.size()) curEd = i;
    updateTitle();
}

static void resetEditor(Editor& e) {
    e.cur = Pos{};
    e.anchor = Pos{};
    e.selOn = e.selSticky = false;
    e.bbSet = e.bkSet = false;
    for (bool& m : e.markSet) m = false;
    e.top = e.leftCol = 0;
    e.typingAttr = 0;
    e.goalCol = -1;
}

bool App::openInto(Editor& e, const std::wstring& path0, std::wstring& err, TextEnc enc) {
    std::wstring path = fullPath(path0);
    Document tmp;
    if (!loadDocument(path, tmp, err, enc)) return false;
    e.doc->takeContent(std::move(tmp));
    e.doc->path = path;
    e.doc->fmt = tmp.fmt;
    e.doc->textEnc = tmp.textEnc;
    e.doc->bom = tmp.bom;
    e.doc->eol = tmp.eol;
    e.doc->finalNewline = tmp.finalNewline;
    e.doc->mixedEol = tmp.mixedEol;
    e.doc->diskMtime = tmp.diskMtime;
    e.doc->diskSize = tmp.diskSize;
    e.doc->follow = false;
    e.doc->dirty = false;
    e.doc->undoStack.clear();
    e.doc->redoStack.clear();
    e.doc->touch();
    e.doc->dirty = false;
    resetEditor(e);
    setCwd(dirOf(path));
    addRecent(path);
    updateTitle();
    return true;
}

bool App::insertFile(Editor& e, const std::wstring& path, std::wstring& err, TextEnc enc) {
    Document tmp;
    if (!loadDocument(fullPath(path), tmp, err, enc)) return false;
    std::vector<Para> ps = tmp.paras;
    e.doc->adopt(tmp, ps);
    e.insertFrag(ps, false);
    return true;
}

bool App::save(Editor& e, const std::wstring& path0, std::wstring& err, FileFmt fmt, TextEnc enc, bool exportOnly) {
    std::wstring path = fullPath(path0);
    if (fmt == FMT_NONE) fmt = fmtFromExt(extOf(path));
    if (!ext.on) extrasBeforeSave(path);  // keepBak: the previous version as NAME.BAK
    if (!saveDocument(path, fmt, *e.doc, err, enc)) return false;
    if (fmt == FMT_TXT && lastSaveLossy() > 0) {
        TextEnc used = enc == ENC_AUTO ? e.doc->textEnc : enc;
        notice = itou(lastSaveLossy()) + U(" character(s) don't exist in ") + U(encName(used, false)) +
                 U(" and were saved as ?");
    }
    if (fmt == FMT_RTF && (lowerW(extOf(path)) == L".doc" || lowerW(extOf(path)) == L".dot"))
        notice = U("Saved as Rich Text in the .doc file - Word opens it as a Word document.");
    if (!exportOnly) {
        if (fmt == FMT_TXT && enc != ENC_AUTO && enc != e.doc->textEnc) {
            e.doc->textEnc = enc;
            e.doc->bom = enc == ENC_UTF16LE || enc == ENC_UTF16BE;
        }
        e.doc->path = path;
        e.doc->fmt = fmt;
        e.doc->dirty = false;
        fileStamp(path, e.doc->diskMtime, e.doc->diskSize);
        addRecent(path);
        extrasSaved(*e.doc);  // its timed backup is no longer needed
        extAfterSave(e);
    }
    updateTitle();
    return true;
}

Editor* App::open(const std::wstring& path0, int line, std::wstring& err) {
    std::wstring path = fullPath(path0);
    Editor* e = nullptr;
    for (int i = 0; i < (int)eds.size(); ++i)
        if (lowerW(eds[i]->doc->path) == lowerW(path)) {
            selectDoc(i);
            e = eds[i].get();
            break;
        }
    if (!e) {
        Editor& cur = ed();
        e = (cur.doc->empty() && !cur.doc->dirty && cur.doc->path.empty()) ? &cur : newDoc();
        if (!openInto(*e, path, err)) {
            if (!fileExists(path) && !isDir(path)) {
                // a new file with that name
                err.clear();
                e->doc->path = path;
                e->doc->fmt = fmtFromExt(extOf(path));
                if (e->doc->fmt == FMT_DOCX || e->doc->fmt == FMT_RTF) e->doc->textEnc = ENC_UTF8;
                updateTitle();
            } else {
                if (e != &cur) closeDoc(curEd);
                return nullptr;
            }
        }
        for (int i = 0; i < (int)eds.size(); ++i)
            if (eds[i].get() == e) selectDoc(i);
    }
    if (line > 0) {
        e->moveTo(Pos{std::min(line, (int)e->doc->paras.size()) - 1, 0}, false);
        e->top = std::max(0, e->top);  // the theme scrolls the cursor into view
    }
    return e;
}

bool App::reload(Editor& e, TextEnc enc, std::wstring& err, bool toEnd) {
    if (e.doc->path.empty()) return false;
    Document tmp;
    if (!loadDocument(e.doc->path, tmp, err, enc)) return false;
    Pos keep = e.cur;
    int keepTop = e.top;
    Document& d = *e.doc;
    std::wstring keepPath = d.path;
    d.takeContent(std::move(tmp));
    d.path = keepPath;
    d.fmt = tmp.fmt;
    d.textEnc = tmp.textEnc;
    d.bom = tmp.bom;
    d.eol = tmp.eol;
    d.finalNewline = tmp.finalNewline;
    d.mixedEol = tmp.mixedEol;
    d.diskMtime = tmp.diskMtime;
    d.diskSize = tmp.diskSize;
    d.undoStack.clear();
    d.redoStack.clear();
    d.touch();
    d.dirty = false;
    e.selOn = e.selSticky = false;
    e.bbSet = e.bkSet = false;
    e.cur = d.clamp(keep);
    e.anchor = e.cur;
    e.top = keepTop;
    if (toEnd) {
        e.cur = Pos{(int)d.paras.size() - 1, (int)d.paras.back().t.size()};
        e.anchor = e.cur;
    }
    e.goalCol = -1;
    updateTitle();
    return true;
}

void App::ignoreDiskChange(Editor& e) { fileStamp(e.doc->path, e.doc->diskMtime, e.doc->diskSize); }

void App::setFollow(Editor& e, bool on) {
    e.doc->follow = on;
    if (on && !e.doc->dirty) {
        std::wstring err;
        reload(e, ENC_AUTO, err, true);
    }
}

void App::checkDisk() {
    static bool busy = false;
    if (busy || !theme) return;
    busy = true;
    for (int i = 0; i < (int)eds.size(); ++i) {
        Document& d = *eds[i]->doc;
        if (d.path.empty() || d.diskSize < 0) continue;
        unsigned long long mt;
        long long sz;
        if (!fileStamp(d.path, mt, sz)) continue;  // deleted or renamed: keep the text, nothing to reload
        if (mt == d.diskMtime && sz == d.diskSize) continue;
        if (d.follow && !d.dirty) {
            std::wstring err;
            Editor& e = *eds[i];
            bool atEnd = e.cur.p == (int)d.paras.size() - 1 && e.cur.o == (int)d.paras.back().t.size();
            if (!reload(e, ENC_AUTO, err, atEnd || i != curEd)) d.follow = false;
            continue;
        }
        if (!set.watchFiles || !theme->idle()) continue;
        if (i != curEd) selectDoc(i);
        theme->onDiskChanged(i);
        break;  // one question at a time
    }
    busy = false;
}

std::u32string App::encLabel(const Editor& e) {
    const Document& d = *e.doc;
    if (d.fmt == FMT_DOCX) return U"DOCX";
    if (d.fmt == FMT_RTF) return U"RTF";
    std::u32string s = U(encName(d.textEnc, d.bom));
    s += U" ";
    s += U(eolName(d.eol));
    if (d.mixedEol) s += U"*";
    if (d.follow) s += U" TAIL";
    return s;
}

bool App::pdf(Editor& e, const std::wstring& path, std::wstring& err) { return exportPdf(fullPath(path), *e.doc, err); }

bool App::print(Editor& e, int pageFrom, int pageTo, bool dialog, std::wstring& err) {
    const Document& d = *e.doc;
    Layout lay;
    printLayout(d, lay);
    int pages = lay.pages();
    int from = pageFrom > 0 ? pageFrom : 1, to = pageTo > 0 ? pageTo : pages;
#ifdef RW_LINUX
    {  // no GDI printers here: the document goes out as PDF, to the default (CUPS) printer, or to
       // the PDF viewer when no printer is set up (see linux/winlin.cpp)
        (void)dialog;
        wchar_t tmp[MAX_PATH] = L"";
        GetTempPathW(MAX_PATH, tmp);
        std::wstring pdf = std::wstring(tmp) + L"RetroWrite-print-" + std::to_wstring(GetCurrentProcessId()) + L".pdf";
        if (!exportPdf(pdf, d, err)) return false;
        return rwPrintPdf(pdf.c_str(), (pageFrom > 0 || pageTo > 0) ? from : 0, to, err);
    }
#endif
    bool cancelled = false;
    HDC dc = printerDC(dialog, pages, from, to, cancelled);
    if (!dc) {
        if (!cancelled) err = L"No printer is available";
        return false;
    }
    int dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
    int offX = GetDeviceCaps(dc, PHYSICALOFFSETX), offY = GetDeviceCaps(dc, PHYSICALOFFSETY);
    double cw = dpiX / 10.0, lh = dpiY / 6.0;
    HFONT fonts[8] = {};
    HFONT smallFonts[2] = {};  // footnote numbers: one digit at 8 pt, two squeezed into one cell at 6 pt
    auto font = [&](uint8_t a) {
        int k = a & 7;
        if (!fonts[k]) {
            LOGFONTW lf = {};
            lf.lfHeight = -MulDiv(12, dpiY, 72);
            lf.lfWeight = (a & A_BOLD) ? FW_BOLD : FW_NORMAL;
            lf.lfItalic = (a & A_ITALIC) ? TRUE : FALSE;
            lf.lfUnderline = (a & A_UNDER) ? TRUE : FALSE;
            lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
            wcscpy(lf.lfFaceName, L"Courier New");
            fonts[k] = CreateFontIndirectW(&lf);
        }
        return fonts[k];
    };
    std::wstring docName = d.path.empty() ? L"RetroWrite document" : fileNameOf(d.path);
    DOCINFOW di = {};
    di.cbSize = sizeof di;
    di.lpszDocName = docName.c_str();
    HGDIOBJ oldFont = SelectObject(dc, GetStockObject(SYSTEM_FONT));
    bool ok = StartDocW(dc, &di) > 0;
    bool userCancel = !ok && GetLastError() == ERROR_CANCELLED;
    SetBkMode(dc, TRANSPARENT);
    SetTextAlign(dc, TA_BASELINE | TA_LEFT);
    int ascent = MulDiv(10, dpiY, 72);
    std::vector<INT> dx;
    std::vector<PrintRun> runs;
    for (int pg = from; ok && pg <= to && pg <= pages; ++pg) {
        if (StartPage(dc) <= 0) {
            ok = false;
            break;
        }
        pageRuns(d, lay, pg, runs, false);
        for (const PrintRun& r : runs) {
            int y = (int)(dpiY + r.row * lh) - offY + ascent;
            std::wstring run = toW(r.text);
            if (run.size() != r.text.size()) {  // characters outside the BMP: one '?' each
                run.clear();
                for (char32_t c : r.text) run += c < 0x10000 ? (wchar_t)c : L'?';
            }
            if (r.small) {
                int two = run.size() > 1 ? 1 : 0;
                if (!smallFonts[two]) {
                    LOGFONTW lf = {};
                    lf.lfHeight = -MulDiv(two ? 6 : 8, dpiY, 72);
                    lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
                    wcscpy(lf.lfFaceName, L"Courier New");
                    smallFonts[two] = CreateFontIndirectW(&lf);
                }
                SelectObject(dc, smallFonts[two]);
                dx.assign(run.size(), (INT)(cw / 2));
                int x = (int)(d.set.marginL * cw + r.col * cw) - offX;
                ExtTextOutW(dc, x, y - ascent / 2, 0, nullptr, run.c_str(), (UINT)run.size(), dx.data());
                continue;
            }
            SelectObject(dc, font(r.a));
            dx.assign(run.size(), (INT)cw);
            // spread rounding error so columns stay on the 10-cpi grid
            for (size_t k = 0; k < run.size(); ++k) dx[k] = (INT)((r.col + k + 1) * cw) - (INT)((r.col + k) * cw);
            int x = (int)(d.set.marginL * cw + r.col * cw) - offX;
            ExtTextOutW(dc, x, y, 0, nullptr, run.c_str(), (UINT)run.size(), dx.data());
            if (r.strike) {  // deleted revision: struck through like WP's strikeout
                int sy = y - (int)(ascent * 0.3), w = (int)(run.size() * cw), th = std::max(1, dpiY / 150);
                RECT rr = {x, sy, x + w, sy + th};
                FillRect(dc, &rr, (HBRUSH)GetStockObject(BLACK_BRUSH));
            }
        }
        if (EndPage(dc) <= 0) {
            ok = false;
            break;
        }
    }
    if (ok && from > pages) {  // nothing in range: still produce one (blank) page
        if (StartPage(dc) <= 0 || EndPage(dc) <= 0) ok = false;
    }
    if (ok) {
        if (EndDoc(dc) <= 0) ok = false;
    } else if (!userCancel) {
        AbortDoc(dc);
    }
    SelectObject(dc, oldFont);
    DeleteDC(dc);
    for (HFONT f : fonts)
        if (f) DeleteObject(f);
    for (HFONT f : smallFonts)
        if (f) DeleteObject(f);
    if (!ok && !userCancel) err = L"Printing failed";
    return ok;
}

bool App::printerSetup() {
    PRINTDLGW pd = {};
    pd.lStructSize = sizeof pd;
    pd.hwndOwner = gWnd;
    pd.hDevMode = gDevMode;
    pd.hDevNames = gDevNames;
    pd.Flags = PD_PRINTSETUP;
    BOOL res = PrintDlgW(&pd);
    gDevMode = pd.hDevMode;
    gDevNames = pd.hDevNames;
    return res != FALSE;
}

std::wstring App::printerName() {
    if (gDevNames) {
        DEVNAMES* dn = (DEVNAMES*)GlobalLock(gDevNames);
        std::wstring n = (wchar_t*)dn + dn->wDeviceOffset;
        GlobalUnlock(gDevNames);
        return n;
    }
    wchar_t buf[512];
    DWORD n = 512;
    if (GetDefaultPrinterW(buf, &n)) return buf;
    return L"(no printer)";
}

void App::openWithShell(const std::wstring& path) { ShellExecuteW(gWnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
void App::runCommand(const std::wstring& cmd) {
    std::wstring args = L"/k " + cmd;
    std::wstring dir = cwd();
    ShellExecuteW(gWnd, L"open", L"cmd.exe", args.c_str(), dir.c_str(), SW_SHOWNORMAL);
}

std::wstring App::cwd() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetCurrentDirectoryW(MAX_PATH * 2, buf);
    if (n == 0 || n >= MAX_PATH * 2) return L".";
    return std::wstring(buf, n);
}

void App::setCwd(const std::wstring& d) {
    if (d.empty()) return;
    if (SetCurrentDirectoryW(d.c_str())) {
        set.lastDir = d;
        WritePrivateProfileStringW(L"RetroWrite", L"LastDir", d.c_str(), iniPath().c_str());
    }
}

std::wstring App::fullPath(const std::wstring& p) {
    if (p.empty()) return cwd();
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetFullPathNameW(p.c_str(), MAX_PATH * 4, buf, nullptr);
    if (n == 0 || n >= MAX_PATH * 4) return p;
    return std::wstring(buf, n);
}

void App::addRecent(const std::wstring& p) {
    set.recent.erase(std::remove(set.recent.begin(), set.recent.end(), p), set.recent.end());
    set.recent.insert(set.recent.begin(), p);
    if (set.recent.size() > 9) set.recent.resize(9);
}

// ------------------------------------------------------------------ clipboard
static bool openClip();
std::u32string App::clipboardText() {
    std::u32string out;
    if (!openClip()) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) {
            out = fromW(p);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

static bool openClip() {
    for (int i = 0; i < 10; ++i) {
        if (OpenClipboard(gWnd)) return true;
        Sleep(10);
    }
    return false;
}

static void setClipboard(const std::u32string& text, const std::string& rtf) {
    if (!openClip()) return;
    EmptyClipboard();
    std::wstring w = toW(text);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (h) {
        memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    if (!rtf.empty()) {
        UINT fmt = RegisterClipboardFormatW(L"Rich Text Format");
        HGLOBAL r = GlobalAlloc(GMEM_MOVEABLE, rtf.size() + 1);
        if (r) {
            memcpy(GlobalLock(r), rtf.c_str(), rtf.size() + 1);
            GlobalUnlock(r);
            if (!SetClipboardData(fmt, r)) GlobalFree(r);
        }
    }
    CloseClipboard();
}

void App::copy(Editor& e) {
    bool col = e.colSel && e.hasSel();
    if (!e.copy()) return;
    clipColumn = col;
    clipFrag = e.clip;
    Document tmp;
    tmp.paras = clipFrag;
    setClipboard(e.clipText, buildRtf(tmp));
    clipSeq = GetClipboardSequenceNumber();
}

void App::cut(Editor& e) {
    Pos a, b;
    if (!e.getBlock(a, b)) return;
    bool col = e.colSel && e.hasSel();
    copy(e);
    if (col) e.colDelete();
    else e.cut();
}

void App::paste(Editor& e) {
    if (GetClipboardSequenceNumber() == clipSeq && !clipFrag.empty()) {
        if (clipColumn) e.colPaste(Document::fragText(clipFrag, U"\n"));
        else {
            std::vector<Para> ps = clipFrag;
            e.paste(ps);
        }
        return;
    }
    // formatted paste from Word etc.
    UINT rtfFmt = RegisterClipboardFormatW(L"Rich Text Format");
    if (IsClipboardFormatAvailable(rtfFmt) && openClip()) {
        std::string rtf;
        if (HANDLE h = GetClipboardData(rtfFmt)) {
            if (const char* p = (const char*)GlobalLock(h)) {
                rtf.assign(p, strnlen(p, GlobalSize(h)));
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
        std::vector<Para> paras;
        if (!rtf.empty() && parseRtf(rtf, paras)) {
            e.paste(paras);
            return;
        }
    }
    std::u32string t = clipboardText();
    if (!t.empty()) e.paste(Document::fragFromText(t, e.typingAttr));
}

// ------------------------------------------------------------------ misc
Theme* makeTheme(App& a, int id) {
    const LookInfo* l = lookById(id);
    return (l ? l : &looks()[0])->make(a);
}

const char* themeName(int id) {
    const LookInfo* l = lookById(id);
    return l ? l->name : looks()[0].name;
}

const char* themeYear(int id) {
    const LookInfo* l = lookById(id);
    return l ? l->year : "";
}

int App::opt(const char* key, int def) const {
    auto it = set.opts.find(key);
    return it == set.opts.end() ? def : it->second;
}
void App::setOpt(const char* key, int v) {
    set.opts[key] = v;
    std::wstring k = utf8ToW(key);
    WritePrivateProfileStringW(L"Looks", k.c_str(), std::to_wstring(v).c_str(), iniPath().c_str());
}

void extLookChosen(int id);  // external.cpp

void App::switchTheme(int id) {
    if (!lookById(id)) return;
    if (onSwitch && onSwitch(id)) return;  // DESQview: the program opens in a window of its own
    if (id == TH_DESCRIBE && amberProPath().empty()) id = TH_DESCRIBEN;  // no Amber Pro: the built-in DeScribe
    if (lookById(id)->family == LF_EXTERNAL) {  // Amber Pro: hand the document over, stay as we are
        openInSuiteProgram(id);
        return;
    }
    set.theme = id;
    extLookChosen(id);  // e-mail (RetroWrite /wait, /clip) is written in the word processor chosen last
    theme.reset();  // the old look first: it may still point at its split views
    views.clear();  // each look arranges its own windows; the new one starts with one per document
    if (curEd >= (int)eds.size()) curEd = 0;
    theme.reset(makeTheme(*this, id));
    computeGrid();  // DOS and OS/2 looks size their screens differently
    theme->onActivate();
    saveSettings();
    refresh();
}

void App::quit() {
    if (onQuit && onQuit()) return;  // a look that hosts others (DESQview) closes one window instead
    DestroyWindow(gWnd);
}
void App::minimize() { ShowWindow(gWnd, SW_MINIMIZE); }
void App::beep() { MessageBeep(MB_OK); }
void App::redraw() { refresh(); }

void App::saveSettings() {
    if (ext.on) return;  // a copy editing for another program leaves the settings to the main one
    gRevisionAuthor = fromW(set.userName);
    iniSet(L"Theme", set.theme);
    if (const LookInfo* l = lookById(set.theme))
        WritePrivateProfileStringW(L"RetroWrite", L"Look", utf8ToW(l->key).c_str(), iniPath().c_str());
    iniSet(L"NineDot", set.nineDot);
    iniSet(L"Scale", set.scale);
    iniSet(L"WordStar", set.wordstar);
    iniSet(L"AutoIndent", set.autoIndent);
    iniSet(L"TCWrap", set.tcWrap);
    iniSet(L"WPColors", set.wpColors);
    iniSet(L"Blink", set.blink);
    iniSet(L"Fixed80x25", set.fixed80);
    iniSet(L"GrammarLevel", set.gramLevel);
    iniSet(L"WSColors", set.wsColors);
    iniSet(L"WSHelpLevel", set.wsHelp);
    iniSet(L"WordColors", set.wdColors);
    iniSet(L"WordRuler", set.wdRuler);
    iniSet(L"WordVisible", set.wdVisible);
    iniSet(L"SyntaxColour", set.syntax);
    iniSet(L"LineNumbers", set.lineNumbers);
    iniSet(L"BracketMatch", set.bracketMatch);
    iniSet(L"RegexSearch", set.regexSearch);
    iniSet(L"BackupMinutes", set.backupMinutes);
    iniSet(L"KeepBak", set.keepBak);
    iniSet(L"LiveSpell", set.liveSpell);
    WritePrivateProfileStringW(L"RetroWrite", L"UserName", set.userName.c_str(), iniPath().c_str());
    iniSet(L"SingleInstance", set.singleInstance);
    iniSet(L"RestoreSession", set.restoreSession);
    iniSet(L"WatchFiles", set.watchFiles);
    for (int i = 1; i <= 9; ++i)
        WritePrivateProfileStringW(L"RetroWrite", (L"Recent" + std::to_wstring(i)).c_str(),
                                   i <= (int)set.recent.size() ? set.recent[i - 1].c_str() : nullptr, iniPath().c_str());
    if (!set.fullscreen && gWnd) {
        WINDOWPLACEMENT wp = {sizeof wp};
        GetWindowPlacement(gWnd, &wp);
        RECT r = wp.rcNormalPosition;
        iniSet(L"WinX", r.left);
        iniSet(L"WinY", r.top);
        iniSet(L"WinW", r.right - r.left);
        iniSet(L"WinH", r.bottom - r.top);
        iniSet(L"Maximized", wp.showCmd == SW_SHOWMAXIMIZED);
    }
}

void App::toggleFullscreen() {
    DWORD style = GetWindowLongW(gWnd, GWL_STYLE);
    if (!set.fullscreen) {
        MONITORINFO mi = {sizeof mi};
        if (GetWindowPlacement(gWnd, &gPlacement) && GetMonitorInfoW(MonitorFromWindow(gWnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongW(gWnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(gWnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            set.fullscreen = true;
        }
    } else {
        SetWindowLongW(gWnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(gWnd, &gPlacement);
        SetWindowPos(gWnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        set.fullscreen = false;
    }
    computeGrid();
    refresh();
}

void App::setFont9(bool on) {
    set.nineDot = on;
    computeGrid();
    saveSettings();
    refresh();
}

void App::setFixed80(bool on) {
    set.fixed80 = on;
    computeGrid();
    saveSettings();
    refresh();
}

void App::setZoom(int scale) {
    // never larger than the biggest scale at which 80x25 still fits the window: beyond that the
    // picture only shrinks back to fit, and zooming out again would seem to do nothing
    RECT rc;
    GetClientRect(gWnd, &rc);
    int cellW = set.nineDot ? 9 : 8;
    int maxSc = std::max(1, std::min((int)rc.right / (80 * cellW), (int)rc.bottom / (25 * 16)));
    set.scale = std::clamp(scale, 0, std::min(8, maxSc));
    if (set.scale) set.fixed80 = false;
    computeGrid();
    saveSettings();
    refresh();
}

int App::zoom() const { return gScale; }

bool App::capsLock() { return (GetKeyState(VK_CAPITAL) & 1) != 0; }

std::wstring App::dateTime(bool date, bool time) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t b[64] = L"";
    if (date && time) {
        int h = st.wHour % 12;
        if (!h) h = 12;
        swprintf(b, 64, L"%02d-%02d-%02d %02d:%02d%c", st.wMonth, st.wDay, st.wYear % 100, h, st.wMinute,
                 st.wHour < 12 ? L'a' : L'p');
    } else if (date) {
        swprintf(b, 64, L"%02d-%02d-%02d", st.wMonth, st.wDay, st.wYear % 100);
    } else {
        swprintf(b, 64, L"%02d:%02d", st.wHour, st.wMinute);
    }
    return b;
}

std::wstring formatDate(int style) {
    static const wchar_t* months[] = {L"January", L"February", L"March", L"April", L"May", L"June", L"July",
                                      L"August", L"September", L"October", L"November", L"December"};
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t b[96];
    const wchar_t* m = months[st.wMonth - 1];
    switch (style) {
        case 2: swprintf(b, 96, L"%d/%d/%02d", st.wMonth, st.wDay, st.wYear % 100); break;
        case 3: swprintf(b, 96, L"%d %.3ls %d", st.wDay, m, st.wYear); break;
        case 4: swprintf(b, 96, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay); break;
        case 5: {
            int h = st.wHour % 12;
            if (!h) h = 12;
            swprintf(b, 96, L"%ls %d, %d %d:%02d %ls", m, st.wDay, st.wYear, h, st.wMinute, st.wHour < 12 ? L"am" : L"pm");
            break;
        }
        default: swprintf(b, 96, L"%ls %d, %d", m, st.wDay, st.wYear); break;
    }
    return b;
}

// ------------------------------------------------------------------ files
std::vector<DirEntry> listDir(const std::wstring& dir, const std::wstring& pattern) {
    std::vector<DirEntry> out;
    std::wstring base = dir;
    if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base += L'\\';
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW((base + pattern).c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        std::wstring n = fd.cFileName;
        if (n == L".") continue;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) && (fd.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM)) continue;
        DirEntry e;
        e.name = n;
        e.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        e.mtime = ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        out.push_back(e);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

std::vector<std::wstring> listDrives() {
    std::vector<std::wstring> out;
    wchar_t buf[512];
    DWORD n = GetLogicalDriveStringsW(512, buf);
    for (wchar_t* p = buf; p < buf + n && *p; p += wcslen(p) + 1) out.push_back(p);
    return out;
}

std::u32string fmtFileTime(unsigned long long ft, bool wpStyle) {
    FILETIME f, lf;
    f.dwLowDateTime = (DWORD)ft;
    f.dwHighDateTime = (DWORD)(ft >> 32);
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&f, &lf);
    FileTimeToSystemTime(&lf, &st);
    char b[48];
    int h = st.wHour % 12;
    if (!h) h = 12;
    if (wpStyle)
        snprintf(b, sizeof b, "%02d-%02d-%02d %02d:%02d%c", st.wMonth, st.wDay, st.wYear % 100, h, st.wMinute,
                 st.wHour < 12 ? 'a' : 'p');
    else {
        static const char* m[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        snprintf(b, sizeof b, "%s %d, %d  %d:%02d%s", m[st.wMonth - 1], st.wDay, st.wYear, h, st.wMinute,
                 st.wHour < 12 ? "am" : "pm");
    }
    return U(b);
}

unsigned long long freeSpace(const std::wstring& dir) {
    ULARGE_INTEGER fb;
    if (GetDiskFreeSpaceExW(dir.c_str(), &fb, nullptr, nullptr)) return fb.QuadPart;
    return 0;
}
bool deleteFileW(const std::wstring& p) { return DeleteFileW(p.c_str()) != 0; }
bool renameFileW(const std::wstring& a, const std::wstring& b) { return MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_COPY_ALLOWED) != 0; }
bool copyFileW(const std::wstring& a, const std::wstring& b) { return CopyFileW(a.c_str(), b.c_str(), FALSE) != 0; }
bool isDir(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
bool fileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// ------------------------------------------------------------------ thesaurus data (RCDATA 2)
bool thesLoadBlob(std::string& out) {
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC r = FindResourceW(mod, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10));  // RT_RCDATA
    if (!r) return false;
    HGLOBAL g = LoadResource(mod, r);
    DWORD n = SizeofResource(mod, r);
    const char* p = g ? (const char*)LockResource(g) : nullptr;
    if (!p || !n) return false;
    out.assign(p, n);
    return true;
}

// ================================================================== window proc

// ------------------------------------------------------------------ Windows integration
static std::wstring exePath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return std::wstring(buf, n);
}

// ------------------------------------------------------------------ the suite's other programs
// Amber Pro lives in AmberPro\AmberPro.exe next to RetroWrite.exe (or where [Suite] AmberPro= in the
// INI says). The document goes across as a file both read (.docx, .txt, .md); RetroWrite notices
// when Amber Pro saves it (watch disk) and offers to reload.
// Amber Pro can also ride inside RetroWrite.exe (resource 3: a zip of the AmberPro folder); it is
// unpacked to %LOCALAPPDATA%\RetroWrite\AmberPro the first time it is needed, and again when the
// zip inside a newer RetroWrite.exe differs (a stamp file holds its size and checksum).
static std::wstring unpackAmberPro(bool doIt) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(3), (LPCWSTR)RT_RCDATA);
    if (!r) return L"";
    DWORD n = SizeofResource(nullptr, r);
    const unsigned char* p = (const unsigned char*)LockResource(LoadResource(nullptr, r));
    if (!p || !n) return L"";
    wchar_t la[MAX_PATH] = L"";
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return L"";
    std::wstring dir = std::wstring(la) + L"\\RetroWrite\\AmberPro", exe = dir + L"\\AmberPro.exe";
    uint32_t sum = (uint32_t)mz_adler32(MZ_ADLER32_INIT, p, n);
    std::string stamp = std::to_string(n) + " " + std::to_string(sum);
    std::string have;
    if (FILE* f = _wfopen((dir + L"\\stamp.txt").c_str(), L"rb")) {
        char buf[64] = {};
        have.assign(buf, fread(buf, 1, sizeof buf - 1, f));
        fclose(f);
    }
    if (have == stamp && fileExists(exe)) return exe;
    if (!doIt) return L"(packed)";
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    mz_zip_archive z = {};
    bool opened = mz_zip_reader_init_mem(&z, p, n, 0), ok = opened;
    for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&z); ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) { ok = false; break; }
        std::wstring rel = utf8ToW(st.m_filename);
        for (wchar_t& c : rel)
            if (c == L'/') c = L'\\';
        if (rel.find(L"..") != std::wstring::npos) continue;
        std::wstring out = dir + L"\\" + rel;
        if (mz_zip_reader_is_file_a_directory(&z, i)) {
            SHCreateDirectoryExW(nullptr, out.c_str(), nullptr);
            continue;
        }
        SHCreateDirectoryExW(nullptr, dirOf(out).c_str(), nullptr);
        size_t sz = 0;
        void* data = mz_zip_reader_extract_to_heap(&z, i, &sz, 0);
        if (!data) { ok = false; break; }
        HANDLE h = CreateFileW(out.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD w = 0;
        bool wrote = h != INVALID_HANDLE_VALUE && WriteFile(h, data, (DWORD)sz, &w, nullptr) && w == sz;
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        mz_free(data);
        if (!wrote) ok = false;   // e.g. Amber Pro is running from there: keep what is there
    }
    if (opened) mz_zip_reader_end(&z);
    if (ok)
        if (FILE* f = _wfopen((dir + L"\\stamp.txt").c_str(), L"wb")) {
            fwrite(stamp.data(), 1, stamp.size(), f);
            fclose(f);
        }
    SetCursor(old);
    return fileExists(exe) ? exe : L"";
}
std::wstring App::amberProPath(bool unpack) {
    std::wstring dir = dirOf(exePath());
    std::wstring tries[] = {iniStr(L"AmberPro"), dir + L"\\AmberPro\\AmberPro.exe", dir + L"\\AmberPro.exe"};
    for (const std::wstring& t : tries)
        if (!t.empty() && fileExists(t)) return t;
    return unpackAmberPro(unpack);   // the copy inside RetroWrite.exe
}
bool App::openInSuiteProgram(int lookId) {
    const LookInfo* l = lookById(lookId);
    if (!l) return false;
    std::wstring exe = amberProPath(true);
    if (exe.empty()) {
        bool packed = FindResourceW(nullptr, MAKEINTRESOURCEW(3), (LPCWSTR)RT_RCDATA) != nullptr;
        MessageBoxW(gWnd,
                    packed ? L"Amber Pro could not be unpacked to %LOCALAPPDATA%\\RetroWrite\\AmberPro.\n\n"
                             L"Close Amber Pro if it is running, check that the folder can be written to (an antivirus "
                             L"program may be holding it), and try again."
                           : L"This RetroWrite.exe was built without Amber Pro inside it (res\\amberpro.zip was missing "
                             L"when it was built).\n\nUse the RetroWrite.exe from a release zip, put an AmberPro folder "
                             L"next to RetroWrite.exe, or give its location in RetroWrite.ini, section [RetroWrite], "
                             L"AmberPro=C:\\path\\AmberPro.exe.",
                    L"RetroWrite", MB_ICONINFORMATION);
        return false;
    }
    Editor& e = ed();
    Document& d = *e.doc;
    std::wstring path = d.path, err;
    std::wstring ext = lowerW(path.substr(path.find_last_of(L'.') == std::wstring::npos ? path.size() : path.find_last_of(L'.')));
    bool readable = !path.empty() && (ext == L".docx" || ext == L".txt" || ext == L".md" || ext == L".htm" || ext == L".html");
    std::wstring name = d.path.empty() ? L"this document" : fileNameOf(d.path);
    if (d.path.empty()) {  // untitled: save it as a Word file first
        if (MessageBoxW(gWnd, (L"Save " + name + L" as a Word file so " + utf8ToW(l->name) + L" can open it?").c_str(), L"RetroWrite",
                        MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
            return false;
        wchar_t buf[MAX_PATH] = L"Document.docx";
        OPENFILENAMEW of = {};
        of.lStructSize = sizeof of;
        of.hwndOwner = gWnd;
        of.lpstrFilter = L"Word document (*.docx)\0*.docx\0";
        of.lpstrFile = buf;
        of.nMaxFile = MAX_PATH;
        of.lpstrDefExt = L"docx";
        of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&of)) return false;
        if (!save(e, buf, err, FMT_DOCX)) {
            MessageBoxW(gWnd, (L"The file could not be saved.\n" + err).c_str(), L"RetroWrite", MB_ICONWARNING);
            return false;
        }
        path = buf;
    } else if (!readable) {  // .rtf, code ...: a Word copy beside it
        std::wstring base = path.substr(0, path.find_last_of(L'.') == std::wstring::npos ? path.size() : path.find_last_of(L'.'));
        std::wstring copy = base + L".docx";
        if (MessageBoxW(gWnd, (utf8ToW(l->name) + L" opens Word files. Save a Word copy as " + fileNameOf(copy) + L"?").c_str(),
                        L"RetroWrite", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
            return false;
        if (!save(e, copy, err, FMT_DOCX, ENC_AUTO, true)) {
            MessageBoxW(gWnd, (L"The file could not be saved.\n" + err).c_str(), L"RetroWrite", MB_ICONWARNING);
            return false;
        }
        path = copy;
    } else if (d.dirty) {
        int r = MessageBoxW(gWnd, (L"Save the changes to " + name + L" so " + utf8ToW(l->name) + L" opens this version?").c_str(),
                            L"RetroWrite", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return false;
        if (r == IDYES && !save(e, path, err)) {
            MessageBoxW(gWnd, (L"The file could not be saved.\n" + err).c_str(), L"RetroWrite", MB_ICONWARNING);
            return false;
        }
    }
    std::wstring args = L"--interface " + utf8ToW(l->extArg) + L" \"" + path + L"\"";
    HINSTANCE h = ShellExecuteW(gWnd, L"open", exe.c_str(), args.c_str(), dirOf(exe).c_str(), SW_SHOWNORMAL);
    if ((INT_PTR)h <= 32) {
        MessageBoxW(gWnd, (L"Amber Pro could not be started:\n" + exe).c_str(), L"RetroWrite", MB_ICONWARNING);
        return false;
    }
    notice = U"Opened in " + fromW(utf8ToW(l->name)) + U"; saving there reloads it here.";
    return true;
}

static bool regSet(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& val) {
    HKEY k;
    if (RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)val.c_str(), (DWORD)((val.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static std::wstring regGet(HKEY root, const std::wstring& key, const wchar_t* name) {
    wchar_t buf[2048];
    DWORD sz = sizeof buf;
    if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return L"";
    return buf;
}

static const wchar_t* kTextExts[] = {L".txt", L".text", L".log", L".ini", L".cfg", L".conf", L".md", L".csv",
                                     L".json", L".xml", L".c", L".h", L".cpp", L".hpp", L".cs", L".py", L".js",
                                     L".bat", L".cmd", L".ps1", L".asm", L".rtf", L".docx", L".doc", nullptr};

bool App::shellRegistered() {
    std::wstring cmd = regGet(HKEY_CURRENT_USER, L"Software\\Classes\\*\\shell\\RetroWrite\\command", nullptr);
    return !cmd.empty() && lowerW(cmd).find(lowerW(exePath())) != std::wstring::npos;
}

bool App::shellRegister(bool on) {
    const std::wstring cls = L"Software\\Classes\\";
    std::wstring exe = exePath(), q = L"\"" + exe + L"\"";
    bool ok = true;
    if (on) {
        ok &= regSet(HKEY_CURRENT_USER, cls + L"*\\shell\\RetroWrite", nullptr, L"Edit with RetroWrite");
        ok &= regSet(HKEY_CURRENT_USER, cls + L"*\\shell\\RetroWrite", L"Icon", exe + L",0");
        ok &= regSet(HKEY_CURRENT_USER, cls + L"*\\shell\\RetroWrite\\command", nullptr, q + L" \"%1\"");
        std::wstring app = cls + L"Applications\\RetroWrite.exe";
        ok &= regSet(HKEY_CURRENT_USER, app, L"FriendlyAppName", L"RetroWrite");
        ok &= regSet(HKEY_CURRENT_USER, app + L"\\DefaultIcon", nullptr, exe + L",0");
        ok &= regSet(HKEY_CURRENT_USER, app + L"\\shell\\open\\command", nullptr, q + L" \"%1\"");
        for (int i = 0; kTextExts[i]; ++i) {
            regSet(HKEY_CURRENT_USER, app + L"\\SupportedTypes", kTextExts[i], L"");
            regSet(HKEY_CURRENT_USER, cls + kTextExts[i] + L"\\OpenWithList\\RetroWrite.exe", nullptr, L"");
        }
    } else {
        RegDeleteTreeW(HKEY_CURRENT_USER, (cls + L"*\\shell\\RetroWrite").c_str());
        RegDeleteTreeW(HKEY_CURRENT_USER, (cls + L"Applications\\RetroWrite.exe").c_str());
        for (int i = 0; kTextExts[i]; ++i)
            RegDeleteTreeW(HKEY_CURRENT_USER, (cls + kTextExts[i] + L"\\OpenWithList\\RetroWrite.exe").c_str());
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

static const wchar_t* kIfeo =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\notepad.exe";

bool App::notepadReplaced() {
    std::wstring dbg = regGet(HKEY_LOCAL_MACHINE, kIfeo, L"Debugger");
    return lowerW(dbg).find(L"retrowrite") != std::wstring::npos;
}

// runs in the elevated copy started by notepadReplace()
static int doNotepadReplace(bool on) {
    if (on) {
        std::wstring v = L"\"" + exePath() + L"\" /notepad";
        return regSet(HKEY_LOCAL_MACHINE, kIfeo, L"Debugger", v) ? 0 : 1;
    }
    HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kIfeo, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return 0;
    LONG r = RegDeleteValueW(k, L"Debugger");
    RegCloseKey(k);
    return (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) ? 0 : 1;
}

bool App::notepadReplace(bool on) {
    std::wstring exe = exePath();
    SHELLEXECUTEINFOW si = {sizeof si};
    si.fMask = SEE_MASK_NOCLOSEPROCESS;
    si.hwnd = (HWND)hwnd;
    si.lpVerb = L"runas";  // the IFEO key lives in HKLM: needs administrator rights
    si.lpFile = exe.c_str();
    si.lpParameters = on ? L"/install-notepad-replace" : L"/uninstall-notepad-replace";
    si.nShow = SW_HIDE;
    if (!ShellExecuteExW(&si) || !si.hProcess) return false;
    WaitForSingleObject(si.hProcess, 20000);
    DWORD code = 1;
    GetExitCodeProcess(si.hProcess, &code);
    CloseHandle(si.hProcess);
    return code == 0 && notepadReplaced() == on;
}

// ------------------------------------------------------------------ session
static void saveSession(App& a) {
    std::wstring ini = iniPath();
    WritePrivateProfileStringW(L"Session", nullptr, nullptr, ini.c_str());  // clear the section
    int n = 0;
    for (int i = 0; i < (int)a.eds.size(); ++i) {
        const Editor& e = *a.eds[i];
        if (e.doc->path.empty()) continue;
        ++n;
        std::wstring k = std::to_wstring(n);
        WritePrivateProfileStringW(L"Session", (L"File" + k).c_str(), e.doc->path.c_str(), ini.c_str());
        std::wstring pos = std::to_wstring(e.cur.p) + L"," + std::to_wstring(e.cur.o) + L"," + std::to_wstring(e.top);
        WritePrivateProfileStringW(L"Session", (L"Pos" + k).c_str(), pos.c_str(), ini.c_str());
        if (i == a.curEd) WritePrivateProfileStringW(L"Session", L"Current", k.c_str(), ini.c_str());
    }
}

static void restoreSession(App& a) {
    std::wstring ini = iniPath();
    wchar_t buf[2048];
    GetPrivateProfileStringW(L"Session", L"Current", L"1", buf, 16, ini.c_str());
    int current = _wtoi(buf), sel = -1;
    for (int n = 1; n <= 64; ++n) {
        std::wstring k = std::to_wstring(n);
        GetPrivateProfileStringW(L"Session", (L"File" + k).c_str(), L"", buf, 2048, ini.c_str());
        std::wstring path = buf;
        if (path.empty()) break;
        if (!fileExists(path)) continue;
        std::wstring err;
        Editor* e = a.open(path, 0, err);
        if (!e) continue;
        GetPrivateProfileStringW(L"Session", (L"Pos" + k).c_str(), L"0,0,0", buf, 64, ini.c_str());
        int p = 0, o = 0, top = 0;
        swscanf(buf, L"%d,%d,%d", &p, &o, &top);
        e->cur = e->anchor = e->doc->clamp(Pos{p, o});
        e->top = std::max(0, top);
        if (n == current) sel = a.curEd;
    }
    if (sel >= 0) a.selectDoc(sel);
}

// ------------------------------------------------------------------ command line
bool extParseArg(const std::wstring& la, App::ExternalEdit& x);  // external.cpp
std::wstring extClipFile();
void extSetup(App& a);
void extShutdown(App& a);
void extPrepare(App& a);
void extTick(App& a);
int extExitCode(App& a);

static int gStartExternal = -1;  // /amipro /wordpro /describe: open the document in Amber Pro once the window is up

struct OpenReq {
    std::wstring path;
    int line = 0;
};

// "file", "file:120", "-n120 file", "+120 file", "/notepad <notepad.exe> file"
static void parseArgs(const std::vector<std::wstring>& args, std::vector<OpenReq>& out, int& theme, bool& newWin,
                      int& admin, App::ExternalEdit& ext) {
    int pendingLine = 0;
    bool skipNext = false, notepadMode = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        std::wstring la = lowerW(a);
        if (skipNext) {
            skipNext = false;
            if (la.size() >= 11 && la.compare(la.size() - 11, 11, L"notepad.exe") == 0) continue;
        }
        if (extParseArg(la, ext)) continue;  // /wait /clip /html /noquote
        if ((la == L"/to" || la == L"--to" || la == L"/subject" || la == L"--subject") && i + 1 < args.size()) {
            (la == L"/to" || la == L"--to" ? ext.to : ext.subject) = fromW(args[++i]);
            continue;
        }
        if (la.size() > 1 && (la[0] == L'/' || la[0] == L'-') && lookByKey(la)) {
            if (lookByKey(la)->family != LF_EXTERNAL) theme = lookByKey(la)->id;  // /amipro etc. are Amber Pro's
            else if (lookByKey(la)->id == TH_DESCRIBE && App::amberProPath().empty()) theme = TH_DESCRIBEN;
            else gStartExternal = lookByKey(la)->id;
        }  // /wp51 /tc /os2e ...
        else if (la == L"/new" || la == L"-new" || la == L"-multiinst") newWin = true;
        else if (la == L"/notepad" || la == L"/z") skipNext = notepadMode = true;  // IFEO passes notepad's path first
        else if (la == L"/install-notepad-replace") admin = 1;
        else if (la == L"/uninstall-notepad-replace") admin = 2;
        else if (la == L"/register") admin = 3;
        else if (la == L"/unregister") admin = 4;
        else if (la == L"/uninstall") admin = 5;
        else if (la == L"/install") admin = 6;
        else if (la.size() > 2 && la[0] == L'-' && la[1] == L'n' && iswdigit(la[2])) pendingLine = _wtoi(la.c_str() + 2);
        else if (la.size() > 1 && la[0] == L'+' && iswdigit(la[1])) pendingLine = _wtoi(la.c_str() + 1);
        else if (la == L"/p" || la == L"/a" || la == L"/w") {
            // Notepad switches (print / ANSI / Unicode): ignored
        } else {
            OpenReq r;
            r.path = a;
            r.line = pendingLine;
            pendingLine = 0;
            // trailing ":line" or ":line:col" (but not the drive colon)
            if (!fileExists(a)) {
                std::wstring p = a;
                for (int round = 0; round < 2; ++round) {
                    size_t c = p.rfind(L':');
                    if (c == std::wstring::npos || c < 2 || c + 1 >= p.size()) break;
                    bool digits = true;
                    for (size_t j = c + 1; j < p.size(); ++j) digits = digits && iswdigit(p[j]);
                    if (!digits) break;
                    int v = _wtoi(p.c_str() + c + 1);
                    p.resize(c);
                    r.line = v;  // "file:line:col": the second round leaves the line number
                    if (fileExists(p)) break;
                }
                if (fileExists(p) || p != a) r.path = p;
            }
            out.push_back(r);
        }
    }
    // Notepad takes everything after the switches as one file name, spaces and all
    if (notepadMode && out.size() > 1) {
        std::wstring joined;
        for (size_t i = 0; i < out.size(); ++i) joined += (i ? L" " : L"") + out[i].path;
        if (fileExists(joined) || !fileExists(out[0].path)) out.assign(1, OpenReq{joined, 0});
    }
}

static void openRequests(App& a, const std::vector<OpenReq>& reqs) {
    for (const OpenReq& r : reqs) {
        std::wstring err;
        if (!a.open(r.path, r.line, err) && !err.empty()) MessageBoxW(gWnd, err.c_str(), L"RetroWrite", MB_ICONWARNING);
    }
}

// single instance: hand the command line to the running window
static const ULONG_PTR kCopyOpen = 0x52573130;  // 'RW10'

static bool passToRunning(const std::vector<OpenReq>& reqs) {
    HWND w = FindWindowW(L"RetroWriteWnd", nullptr);
    if (!w) return false;
    std::wstring blob;
    wchar_t cwdBuf[MAX_PATH * 2];
    GetCurrentDirectoryW(MAX_PATH * 2, cwdBuf);
    for (const OpenReq& r : reqs) {
        wchar_t full[MAX_PATH * 4];
        DWORD n = GetFullPathNameW(r.path.c_str(), MAX_PATH * 4, full, nullptr);
        blob += (n ? std::wstring(full, n) : r.path);
        blob += L'\n';
        blob += std::to_wstring(r.line);
        blob += L'\n';
    }
    COPYDATASTRUCT cd;
    cd.dwData = kCopyOpen;
    cd.cbData = (DWORD)((blob.size() + 1) * sizeof(wchar_t));
    cd.lpData = (void*)blob.c_str();
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    AllowSetForegroundWindow(pid);
    DWORD_PTR res = 0;
    if (!SendMessageTimeoutW(w, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 5000, &res) || res != 1) return false;
    return true;
}

static void receiveCopyData(const COPYDATASTRUCT* cd) {
    if (!cd || cd->dwData != kCopyOpen || !cd->lpData) return;
    std::wstring blob((const wchar_t*)cd->lpData, cd->cbData / sizeof(wchar_t));
    std::vector<OpenReq> reqs;
    size_t i = 0;
    while (i < blob.size() && blob[i]) {
        size_t a = blob.find(L'\n', i);
        if (a == std::wstring::npos) break;
        size_t b = blob.find(L'\n', a + 1);
        if (b == std::wstring::npos) break;
        OpenReq r;
        r.path = blob.substr(i, a - i);
        r.line = _wtoi(blob.substr(a + 1, b - a - 1).c_str());
        reqs.push_back(r);
        i = b + 1;
    }
    openRequests(*gApp, reqs);
    if (IsIconic(gWnd)) ShowWindow(gWnd, SW_RESTORE);
    SetForegroundWindow(gWnd);
    refresh();
}

static Key makeKey(WPARAM vk) {
    Key k;
    k.vk = (int)vk;
    k.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    k.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    k.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    return k;
}

void sidekickToggle();  // apps/sidekick/sidekick.cpp
static bool gCtrlAltTap = false;  // Ctrl and Alt pressed together with nothing else (SideKick's hot key)
static bool gAltTap = false;      // Alt pressed and let go by itself (DESQview's key, for looks that ask)

static bool isModifier(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU || vk == VK_CAPITAL ||
           vk == VK_NUMLOCK || vk == VK_SCROLL || vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS;
}

static void openDropped(HDROP drop) {
    UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < n; ++i) {
        wchar_t path[MAX_PATH * 2];
        DragQueryFileW(drop, i, path, MAX_PATH * 2);
        std::wstring err;
        if (!gApp->open(path, 0, err) && !err.empty()) MessageBoxW(gWnd, err.c_str(), L"RetroWrite", MB_ICONWARNING);
    }
    DragFinish(drop);
    refresh();
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_CREATE:
            gWnd = h;
            DragAcceptFiles(h, TRUE);
            SetTimer(h, 1, 265, nullptr);
            SetTimer(h, 2, 1500, nullptr);  // external file changes
            SetTimer(h, 3, 1000, nullptr);  // timed backup and other once-a-second work
            return 0;
        case WM_COPYDATA:
            receiveCopyData((const COPYDATASTRUCT*)lp);
            return 1;
        case WM_ACTIVATEAPP:
            if (wp) {
                gApp->checkDisk();
                refresh();
            }
            return 0;
        case WM_SIZE:
            computeGrid();
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            gApp->extGuard();  // the quoted thread of a reply stays as it was
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wp == 3) {
                gApp->tick();
                extTick(*gApp);  // e-mail: a draft every minute
                return 0;
            }
            if (wp == 2) {
                // only while we are in front (or following a file); background windows check on activation
                bool follow = false;
                for (auto& e : gApp->eds) follow = follow || e->doc->follow;
                if (follow || GetForegroundWindow() == h) {
                    unsigned long v = 0;
                    for (auto& e : gApp->eds) v += (unsigned long)e->doc->version;
                    gApp->checkDisk();
                    unsigned long v2 = 0;
                    for (auto& e : gApp->eds) v2 += (unsigned long)e->doc->version;
                    if (v != v2 || !gApp->theme->idle()) refresh();
                }
                return 0;
            }
            if (gApp->set.blink) {
                gBlinkOn = !gBlinkOn;
                InvalidateRect(h, nullptr, FALSE);
            } else if (!gBlinkOn) {
                gBlinkOn = true;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (isModifier(wp)) {
                if (wp == VK_MENU && !(lp & 0x40000000)) gAltTap = !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000);
                else if (wp != VK_MENU) gAltTap = false;
                bool lc = GetKeyState(VK_LCONTROL) & 0x8000, la = GetKeyState(VK_LMENU) & 0x8000;
                if ((wp == VK_CONTROL || wp == VK_MENU) && lc && la && !(GetKeyState(VK_SHIFT) & 0x8000) && !(GetKeyState(VK_RMENU) & 0x8000))
                    gCtrlAltTap = true;
                return 0;
            }
            gCtrlAltTap = false;
            gAltTap = false;
            Key k = makeKey(wp);
            // AltGr (Right Alt = Ctrl+Alt) typing a character: let WM_CHAR handle it
            if (k.ctrl && k.alt && (GetKeyState(VK_RMENU) & 0x8000) && MapVirtualKeyW((UINT)wp, MAPVK_VK_TO_CHAR))
                return 0;
            if (k.alt && wp == VK_RETURN) {
                gApp->toggleFullscreen();
                return 0;
            }
            if (int r = anyOverlayKey(k)) {  // overlays and their Ctrl-Shift keys come first
                if (r == 1 && !(k.ctrl && !k.alt) && MapVirtualKeyW((UINT)wp, MAPVK_VK_TO_CHAR)) gIgnoreChar = true;
                refresh();
                return 0;
            }
            if (k.ctrl && k.shift && !k.alt) {
                int z = gApp->set.scale ? gApp->set.scale : gScale;
                if (wp == VK_OEM_PLUS || wp == VK_ADD) {  // bigger text
                    gApp->setZoom(std::min(8, z + 1));
                    return 0;
                }
                if (wp == VK_OEM_MINUS || wp == VK_SUBTRACT) {
                    gApp->setZoom(std::max(1, z - 1));
                    return 0;
                }
                if (wp == '0' || wp == VK_NUMPAD0) {
                    gApp->setZoom(0);
                    return 0;
                }
            }
            if (k.ctrl && k.shift && !k.alt && wp == VK_RETURN && gApp->ext.on) {  // save and back to the other program
                gApp->ext.closing = false;
                gApp->extFinish();
                refresh();
                return 0;
            }
            if (k.ctrl && k.shift && !k.alt && wp == 'S' && gApp->ext.on) {  // save, close, and send it
                gApp->ext.closing = false;
                gApp->extFinish(true);
                refresh();
                return 0;
            }
            if (k.ctrl && k.shift && !k.alt && wp == 'T') {  // cycle through the looks
                gApp->switchTheme(nextLookId(gApp->set.theme, 1));
                return 0;
            }
            if (k.alt && wp == VK_F4 && gApp->set.theme == TH_TC) {
                PostMessageW(h, WM_CLOSE, 0, 0);
                return 0;
            }
            if (wp == VK_F11 && !k.alt && !k.ctrl && gApp->set.theme == TH_TC) {
                gApp->toggleFullscreen();
                return 0;
            }
            gApp->keyIn(k);  // to the look (through the macro recorder)
            refresh();
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (gCtrlAltTap && (wp == VK_CONTROL || wp == VK_MENU)) {
                gCtrlAltTap = false;
                gAltTap = false;
                sidekickToggle();
                refresh();
            }
            if (gAltTap && wp == VK_MENU) {
                gAltTap = false;
                if (gApp->theme && gApp->theme->wantsAltTap() && !anyOverlay()) {
                    Key k;
                    k.vk = VK_MENU;
                    gApp->keyIn(k);
                    refresh();
                }
            }
            if (m == WM_KEYUP) break;
            return 0;
        case WM_SYSCHAR:
            return 0;
        case WM_CHAR: {
            wchar_t c = (wchar_t)wp;
            if (c >= 0xD800 && c < 0xDC00) {
                gHighSurrogate = c;
                return 0;
            }
            char32_t ch = c;
            if (c >= 0xDC00 && c < 0xE000 && gHighSurrogate) {
                ch = 0x10000 + ((gHighSurrogate - 0xD800) << 10) + (c - 0xDC00);
                gHighSurrogate = 0;
            }
            if (gIgnoreChar) {
                gIgnoreChar = false;
                return 0;
            }
            if (anyOverlay()) {
                anyOverlayChar(ch);
                refresh();
                return 0;
            }
            if (ch < 32 || ch == 127) return 0;
            // AltGr chars arrive with Ctrl+Alt down; plain Ctrl+letter is handled in WM_KEYDOWN
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (ctrl && !alt) return 0;
            gApp->charIn(ch);
            refresh();
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONUP:
        case WM_MOUSEMOVE:
        case WM_RBUTTONDOWN: {
            if (anyOverlay()) return 0;
            int cx, cy;
            if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) {
                SetCapture(h);
                gMouseDown = true;
            }
            if (m == WM_LBUTTONUP) {
                ReleaseCapture();
                gMouseDown = false;
            }
            if (m == WM_MOUSEMOVE && !gMouseDown) return 0;
            if (pmLook()) {  // graphical looks get pixels
                MouseEv ev = m == WM_LBUTTONDOWN ? ME_DOWN : m == WM_LBUTTONDBLCLK ? ME_DBL : m == WM_LBUTTONUP ? ME_UP
                           : m == WM_RBUTTONDOWN ? ME_RDOWN : ME_MOVE;
                gApp->theme->onMouse((short)LOWORD(lp), (short)HIWORD(lp), ev);
                refresh();
                return 0;
            }
            if (!cellAt(lp, cx, cy)) {
                if (m != WM_MOUSEMOVE) return 0;
                // clamp while dragging
                int x = (short)LOWORD(lp) - gOffX, y = (short)HIWORD(lp) - gOffY;
                cx = std::clamp(x * gScr.w / std::max(1, gDrawW), 0, gScr.w - 1);
                cy = std::clamp(y * gScr.h / std::max(1, gDrawH), 0, gScr.h - 1);
            }
            MouseEv ev = m == WM_LBUTTONDOWN ? ME_DOWN : m == WM_LBUTTONDBLCLK ? ME_DBL : m == WM_LBUTTONUP ? ME_UP
                       : m == WM_RBUTTONDOWN ? ME_RDOWN : ME_MOVE;
            gApp->theme->onMouse(cx, cy, ev);
            refresh();
            return 0;
        }
        case WM_MOUSEWHEEL: {
            static int acc = 0;
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {  // Ctrl + wheel: text size
                static int zacc = 0;
                zacc += GET_WHEEL_DELTA_WPARAM(wp);
                if (zacc >= 120 || zacc <= -120) {
                    int z = gApp->set.scale ? gApp->set.scale : gScale;
                    gApp->setZoom(std::clamp(z + (zacc > 0 ? 1 : -1), 1, 8));
                    zacc = 0;
                }
                return 0;
            }
            if (anyOverlay()) return 0;
            acc += GET_WHEEL_DELTA_WPARAM(wp);
            int n = acc / 40;
            acc -= n * 40;
            if (n) {
                gApp->theme->onWheel(-n);
                refresh();
            }
            return 0;
        }
        case WM_DROPFILES:
            openDropped((HDROP)wp);
            return 0;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            gMouseDown = false;
            return 0;
        case WM_APP + 1:  // the compile/run reader thread has output
            gApp->runPump();
            refresh();
            return 0;
        case WM_CLOSE:
            gApp->ext.closing = true;  // the close box asks, as always (the exit keys save in one step)
            if (gApp->theme->requestClose()) DestroyWindow(h);
            else refresh();
            return 0;
        case WM_DESTROY:
            gApp->saveSettings();
            if (!gApp->ext.on) saveSession(*gApp);
            extShutdown(*gApp);  // /clip: the text back to the clipboard
            extrasShutdown();  // clean exit: timed backups go
            KillTimer(h, 1);
            KillTimer(h, 2);
            PostQuitMessage(0);
            return 0;
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize.x = 360;
            mm->ptMinTrackSize.y = 240;
            return 0;
        }
        case WM_DPICHANGED: {
            RECT* r = (RECT*)lp;
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void enableDpiAwareness() {
    HMODULE u = GetModuleHandleW(L"user32.dll");
    typedef BOOL(WINAPI * SetCtx)(HANDLE);
    if (auto f = (SetCtx)(void*)GetProcAddress(u, "SetProcessDpiAwarenessContext")) {
        if (f((HANDLE)-4)) return;  // PER_MONITOR_AWARE_V2
    }
    SetProcessDPIAware();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    enableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    buildGlyphs();
    static App app;
    gApp = &app;
    loadSettings(app.set);
    gRevisionAuthor = fromW(app.set.userName);  // author of revisions written to files

    // command line
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    LocalFree(argv);
    std::vector<OpenReq> reqs;
    bool newWin = false;
    int admin = 0;
    int themeBefore = app.set.theme;
    app.set.theme = -1;
    parseArgs(args, reqs, app.set.theme, newWin, admin, app.ext);
    app.ext.lookGiven = app.set.theme != -1;
    if (app.set.theme == -1) app.set.theme = themeBefore;
    if (admin == 1 || admin == 2) return doNotepadReplace(admin == 1);
    if (admin == 3 || admin == 4) return app.shellRegister(admin == 3) ? 0 : 1;
    if (admin == 5 || admin == 6) {  // Settings > Apps > Uninstall runs RetroWrite.exe /uninstall
        std::wstring msg;
        bool ok;
        if (admin == 5) {
            if (MessageBoxW(nullptr, L"Remove RetroWrite from this PC?\n\nYour documents and settings are kept.", L"RetroWrite",
                            MB_YESNO | MB_ICONQUESTION) != IDYES)
                return 1;
            if (app.shellRegistered()) app.shellRegister(false);
            ok = rwUninstall(msg);
        } else ok = rwInstall(msg);
        MessageBoxW(nullptr, msg.c_str(), L"RetroWrite", ok ? MB_ICONINFORMATION : MB_ICONWARNING);
        return ok ? 0 : 1;
    }
    for (OpenReq& r : reqs) {  // relative to where we were started, before the cwd moves to LastDir
        wchar_t full[MAX_PATH * 4];
        DWORD n = GetFullPathNameW(r.path.c_str(), MAX_PATH * 4, full, nullptr);
        if (n && n < MAX_PATH * 4) r.path.assign(full, n);
    }
    if (app.ext.on) {  // editing for another program: a window of its own for one file
        newWin = true;
        if (app.ext.clip) reqs.assign(1, OpenReq{extClipFile(), 0});
        if (reqs.empty()) {
            MessageBoxW(nullptr, L"RetroWrite /wait needs a file to edit:\n\n    RetroWrite.exe /wait message.txt\n\nor /clip to edit the text on the clipboard.",
                        L"RetroWrite", MB_ICONINFORMATION);
            return 2;
        }
        reqs.resize(1);
        app.ext.path = reqs[0].path;
    }
    if (app.set.singleInstance && !newWin && passToRunning(reqs)) return 0;
    if (!app.set.lastDir.empty() && isDir(app.set.lastDir)) SetCurrentDirectoryW(app.set.lastDir.c_str());
    else {
        wchar_t docs[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs))) SetCurrentDirectoryW(docs);
    }

    if (app.ext.on) extPrepare(app);  // the look and window last used for e-mail
    app.newDoc();
    app.theme.reset(makeTheme(app, app.set.theme));

    WNDCLASSEXW wc = {sizeof wc};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
    wc.lpszClassName = app.ext.on ? L"RetroWriteExtWnd" : L"RetroWriteWnd";  // other copies don't pass their files to it
    wc.hbrBackground = nullptr;
    RegisterClassExW(&wc);

    // default size: biggest integer multiple of 720x400 that fits the work area
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int ww = work.right - work.left, wh = work.bottom - work.top;
    int cw = app.set.nineDot ? 720 : 640;
    int sc = std::max(1, std::min((ww - 40) / cw, (wh - 80) / 400));
    RECT r = {0, 0, cw * sc, 400 * sc};
    AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int W = r.right - r.left, H = r.bottom - r.top;
    int X = work.left + (ww - W) / 2, Y = work.top + (wh - H) / 2;
    HWND hw = CreateWindowExW(0, wc.lpszClassName, L"RetroWrite", WS_OVERLAPPEDWINDOW, X, Y, W, H, nullptr, nullptr, inst, nullptr);
    if (!hw) return 1;
    bool restored = false;
    if (app.set.winW > 200 && app.set.winH > 150) {
        // saved rect is in workspace coordinates; SetWindowPlacement also keeps it on a visible monitor
        WINDOWPLACEMENT wpl = {sizeof wpl};
        GetWindowPlacement(hw, &wpl);
        wpl.rcNormalPosition = {app.set.winX, app.set.winY, app.set.winX + app.set.winW, app.set.winY + app.set.winH};
        wpl.showCmd = app.set.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        wpl.flags = 0;
        SetWindowPlacement(hw, &wpl);
        restored = true;
    }
    app.hwnd = hw;
    app.theme->onActivate();
    if (reqs.empty() && app.set.restoreSession && !newWin) restoreSession(app);
    else {
        openRequests(app, reqs);
        app.selectDoc(reqs.size() > 1 ? 0 : app.curEd);
    }
    if (app.ext.on) extSetup(app);
    bool wantFull = app.set.fullscreen;
    app.set.fullscreen = false;
    if (!restored) ShowWindow(hw, show);
    if (gStartExternal >= 0) {
        app.openInSuiteProgram(gStartExternal);
        gStartExternal = -1;
    }
    if (wantFull) app.toggleFullscreen();
    updateTitle();
    if (!app.ext.on) extrasStartup();  // offers timed backups left over from a crash

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    if (app.ext.on) return extExitCode(app);  // for the macro that started us: 0 saved, 3 send it, 1 not saved
    return 0;
}

// the settings file, for the modules (external.cpp, emailbox.cpp)
std::wstring rwIniPath() { return iniPath(); }
