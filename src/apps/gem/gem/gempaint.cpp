// gempaint.cpp - GEM Paint (Digital Research, 1985-87): the black-and-white painting program of
// GEM. The tool palette down the left (selection, grabber hand, text, paint bucket, spray can,
// brush, pencil, line, eraser, and the hollow and filled rectangles, rounded rectangles and
// ovals), the line widths under it, the fill patterns along the bottom and the picture in a GEM
// window with scroll bars. Fat Bits (Options) shows the pixels eight times as large to edit
// them one by one. Pictures are GEM .IMG files (or Windows .BMP); the drawing itself is
// apps/gem/core/gpaint.cpp.
//
// Started from the GEM Desktop (double-clicking an .IMG, or Desk > GEM Paint), Quit goes back
// to the desktop.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "gem.h"
#include "gpaint.h"
#include "util.h"

using gpaint::Bitmap;

// the GEM Desktop asks for a picture (or none) before switching to this look
std::wstring gPendingPicture;
bool gPaintFromGem = false;
void gemPaintOpen(const std::wstring& path) {
    gPendingPicture = path;
    gPaintFromGem = true;
}

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
const uint32_t W_ = gem::WHITE, B_ = gem::BLACK;

enum Tool {
    T_SELECT, T_HAND, T_TEXT, T_FILL, T_SPRAY, T_BRUSH, T_PENCIL, T_LINE, T_ERASER,
    T_RECT, T_FRECT, T_RRECT, T_FRRECT, T_OVAL, T_FOVAL, T_COUNT
};
const char* kToolNames[T_COUNT] = {"Selection", "Grabber", "Text", "Paint bucket", "Spray can", "Brush", "Pencil", "Line", "Eraser",
                                   "Rectangle", "Filled rectangle", "Rounded rectangle", "Filled rounded rectangle", "Oval", "Filled oval"};

enum Cmd {
    C_INFO = 1, C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_REVERT, C_QUIT,
    C_UNDO, C_CUT, C_COPY, C_PASTE, C_CLEAR, C_SELALL, C_INVERT, C_FLIPH, C_FLIPV,
    C_FAT, C_BRUSH1, C_BRUSH2, C_BRUSH4, C_BRUSH8, C_LW1, C_LW2, C_LW3, C_LW4, C_SIZE,
    C_NORMAL, C_BOLD, C_ITALIC, C_UNDER, C_OUTLINE, C_KEYS,
};

// the icons of the palette, 16 x 16 ('#' black)
const char* kIcons[][16] = {
    {},  // selection: drawn
    {"      ##        ", "   ## #  ##     ", "  #  ##  # #    ", "  #  ##  #  #   ", "   #  #  #  #   ", "   #  #  #  #   ",
     " ## #       # # ", "#  ##        #  ", "#   #        #  ", " #           #  ", "  #          #  ", "  #         #   ",
     "   #        #   ", "    #      #    ", "    #      #    ", "    ########    "},
    {"                ", "       ##       ", "      ####      ", "      #  #      ", "     ##  ##     ", "     #    #     ",
     "    ##    ##    ", "    ########    ", "   ##      ##   ", "   #        #   ", "  ##        ##  ", " ####      #### ",
     "                ", "                ", "                ", "                "},
    {"     #          ", "    # #         ", "    #  #        ", "    # # #       ", "    # #  #      ", "   ## #   #     ",
     "  # # #    #    ", " #  #  #    #   ", "#   #   #    #  ", "#    #   #### ##", "#     #      # #", " #     #    #  #",
     "  #     #  #   #", "   #     ##    #", "    #   #      #", "     ###        "},
    {"  # #  #        ", " #  # #  ##     ", "   # #  ####    ", "  #  # # ##     ", "    #   ####    ", "       #    #   ",
     "       #    #   ", "      ##    ##  ", "      #      #  ", "      #      #  ", "      #      #  ", "      #      #  ",
     "      #      #  ", "      #      #  ", "      ########  ", "                "},
    {"            ##  ", "           #  # ", "          #  #  ", "         #  #   ", "        #  #    ", "       #  #     ",
     "      #  #      ", "     ####       ", "    #####       ", "   ######       ", "   #####        ", "  #####         ",
     "  ####          ", " ###            ", " #              ", "                "},
    {"           ##   ", "          #  #  ", "         #  ##  ", "        #  # #  ", "       #  # #   ", "      #  # #    ",
     "     #  # #     ", "    #  # #      ", "   #  # #       ", "   ##  #        ", "  # ###         ", "  #  #          ",
     " ###            ", " ##             ", " #              ", "                "},
    {},  // line: drawn
    {"                ", "        ######  ", "       #     ## ", "      #     # # ", "     #     #  # ", "    #     #  #  ",
     "   #     #  #   ", "  ########  #   ", "  #      # #    ", "  #      ##     ", "  ########      ", "                ",
     "                ", "                ", "                ", "                "},
};

Bitmap iconOf(int t) {
    Bitmap b(16, 16);
    if (t < 9 && kIcons[t][0]) {
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) b.set(x, y, kIcons[t][y][x] == '#');
        return b;
    }
    switch (t) {
        case T_SELECT:
            for (int i = 1; i < 15; ++i)
                if (i % 4 < 2) {
                    b.set(i, 2, true);
                    b.set(i, 13, true);
                    b.set(1, i, true);
                    b.set(14, i, true);
                }
            break;
        case T_LINE: gpaint::line(b, 2, 13, 13, 2, 1, gpaint::PAT_BLACK); break;
        case T_RECT: gpaint::rect(b, 1, 3, 14, 12, 1, 1, 0, true, false); break;
        case T_FRECT: gpaint::rect(b, 1, 3, 14, 12, 1, 1, 2, true, true); break;
        case T_RRECT: gpaint::roundRect(b, 1, 3, 14, 12, 1, 1, 0, true, false); break;
        case T_FRRECT: gpaint::roundRect(b, 1, 3, 14, 12, 1, 1, 2, true, true); break;
        case T_OVAL: gpaint::oval(b, 1, 3, 14, 12, 1, 1, 0, true, false); break;
        case T_FOVAL: gpaint::oval(b, 1, 3, 14, 12, 1, 1, 2, true, true); break;
    }
    return b;
}

// the picture and the tools, kept while RetroWrite runs (looks come and go)
struct State {
    bool init = false;
    Bitmap pic, undo, base;
    bool hasUndo = false, dirty = false;
    std::wstring path, dir;
    int tool = T_PENCIL, pat = gpaint::PAT_BLACK, lineW = 1, brush = 4, style = 0;
    int zoom = 1, ox = 0, oy = 0;
    // the selection: a rectangle, lifted ("floating") when moved or pasted
    bool sel = false, floating = false;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    Bitmap flo;
    Bitmap clip;
    DWORD clipSeq = 0;
    // text being typed
    bool typing = false;
    int tx = 0, ty = 0;
    std::u32string text;
    Bitmap textBase;
};
State& ST() {
    static State s;
    return s;
}

std::wstring picturesDir() {
    wchar_t prof[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
    std::wstring d = (n && n < MAX_PATH) ? std::wstring(prof) + L"\\Pictures" : L"C:\\";
    if (GetFileAttributesW(d.c_str()) == INVALID_FILE_ATTRIBUTES) d = (n && n < MAX_PATH) ? std::wstring(prof) : L"C:\\";
    return d;
}

class GemPaint : public Theme {
public:
    explicit GemPaint(App& a) : A(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            S.pic.resize(640, 400);
            S.dir = picturesDir();
        }
        fromGem = gPaintFromGem;
        gPaintFromGem = false;
        if (!gPendingPicture.empty()) {
            std::wstring p = gPendingPicture;
            gPendingPicture.clear();
            openPath(p);
        }
        buildMenus();
    }
    const wchar_t* name() const override { return L"GEM Paint"; }
    bool idle() const override { return !dlg && !mb.active(); }
    bool requestClose() override {
        quit();
        return false;
    }

    // ================================================================ painting
    void paint(Canvas& c) override {
        W = c.w;
        H = c.h;
        p = gem::px(c);
        cw = gem::cw(c);
        chh = gem::ch(c);
        settle();
        adopt();
        mbH = mb.height(c);
        gem::dither(c, 0, mbH, W, H - mbH, W_, B_);
        mb.draw(c, 0, W);
        drawPalette(c);
        drawPatterns(c);
        drawWindow(c);
        mb.drawDrop(c);
        if (dlg) dlg->draw(c);
    }

private:
    App& A;
    State& S;
    gem::MenuBar mb;
    std::unique_ptr<gem::Dialog> dlg, pending;
    bool fromGem = false, backToGem = false;
    int W = 0, H = 0, p = 1, cw = 8, chh = 16, mbH = 0;
    // geometry of the last paint
    int palX = 0, palY = 0, cell = 24, lwY = 0, lwH = 0;
    int patX = 0, patY = 0, patW = 24, patH = 16, patN = 0;
    int winX = 0, winY = 0, winW = 0, winH = 0;
    int wx = 0, wy = 0, ww = 0, wh = 0;  // the work area
    int vsx = 0, hsy = 0, sbw = 0;        // the scroll bars
    int closeX = 0, fullX = 0, titleH = 0;
    // the mouse
    bool down = false, moved = false;
    int mode = 0;          // what the drag does: 0 nothing, 1 tool, 2 move selection, 3 marquee, 4 hand, 5 v slider, 6 h slider
    int bx0 = 0, by0 = 0, lastBx = 0, lastBy = 0, grabX = 0, grabY = 0, oox = 0, ooy = 0;
    bool pencilBlack = true;
    int pressX = 0, pressY = 0;
    unsigned seed = 12345;
    int hoverX = -1, hoverY = -1;
    const Document* lastDoc = nullptr;

    // ---------------------------------------------------------------- menus
    static gem::MenuItem it(const char* l, int id, const char* key = "") {
        gem::MenuItem m;
        m.label = U8(l);
        m.id = id;
        m.key = U8(key);
        return m;
    }
    static gem::MenuItem sep() {
        gem::MenuItem m;
        m.sep = true;
        return m;
    }
    void buildMenus() {
        mb.menus = {
            {U"Desk", {it("GEM Paint Info...", C_INFO), it("Keys...", C_KEYS)}},
            {U"File", {it("New", C_NEW, "^N"), it("Open...", C_OPEN, "^O"), it("Save", C_SAVE, "^S"), it("Save As...", C_SAVEAS),
                       it("Revert", C_REVERT), sep(), it("Quit", C_QUIT, "^Q")}},
            {U"Edit", {it("Undo", C_UNDO, "^Z"), sep(), it("Cut", C_CUT, "^X"), it("Copy", C_COPY, "^C"), it("Paste", C_PASTE, "^V"),
                       it("Clear", C_CLEAR, "Del"), it("Select All", C_SELALL, "^A"), sep(), it("Invert", C_INVERT, "^I"),
                       it("Flip Horizontal", C_FLIPH, "^H"), it("Flip Vertical", C_FLIPV, "^J")}},
            {U"Options", {it("Fat Bits", C_FAT, "^F"), sep(), it("Brush: 1 dot", C_BRUSH1), it("Brush: 2 dots", C_BRUSH2),
                          it("Brush: 4 dots", C_BRUSH4), it("Brush: 8 dots", C_BRUSH8), sep(), it("Line: 1", C_LW1), it("Line: 2", C_LW2),
                          it("Line: 3", C_LW3), it("Line: 4", C_LW4), sep(), it("Picture Size...", C_SIZE)}},
            {U"Style", {it("Normal", C_NORMAL), sep(), it("Bold", C_BOLD), it("Italic", C_ITALIC), it("Underlined", C_UNDER),
                        it("Outlined", C_OUTLINE)}},
        };
        mb.onOpen = [this](int i) {
            for (auto& m : mb.menus[i].items) {
                switch (m.id) {
                    case C_UNDO: m.disabled = !S.hasUndo; break;
                    case C_CUT: case C_COPY: case C_CLEAR: m.disabled = !S.sel; break;
                    case C_REVERT: m.disabled = S.path.empty() || !S.dirty; break;
                    case C_FAT: m.checked = S.zoom > 1; break;
                    case C_BRUSH1: m.checked = S.brush == 1; break;
                    case C_BRUSH2: m.checked = S.brush == 2; break;
                    case C_BRUSH4: m.checked = S.brush == 4; break;
                    case C_BRUSH8: m.checked = S.brush == 8; break;
                    case C_LW1: case C_LW2: case C_LW3: case C_LW4: m.checked = S.lineW == m.id - C_LW1 + 1; break;
                    case C_NORMAL: m.checked = S.style == 0; break;
                    case C_BOLD: m.checked = S.style & gpaint::ST_BOLD; break;
                    case C_ITALIC: m.checked = S.style & gpaint::ST_ITALIC; break;
                    case C_UNDER: m.checked = S.style & gpaint::ST_UNDER; break;
                    case C_OUTLINE: m.checked = S.style & gpaint::ST_OUTLINE; break;
                }
            }
        };
    }

    // ---------------------------------------------------------------- dialogs
    void show(std::unique_ptr<gem::Dialog> d) {
        if (d && d->focus < 0) d->focusFirst();
        pending = std::move(d);
    }
    void settle() {
        if (dlg && dlg->done) dlg.reset();
        if (pending) {
            dlg = std::move(pending);
            if (dlg->focus < 0) dlg->focusFirst();
        }
    }
    void alert(int icon, const std::u32string& t) { show(gem::alert(icon, t, {U"OK"}, nullptr)); }

    // a picture opened from Explorer or the command line arrives as a document
    void adopt() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc) return;
        lastDoc = e.doc.get();
        std::wstring x = extOf(e.doc->path);
        if (x != L".img" && x != L".bmp") return;
        std::wstring path = e.doc->path;
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
        }
        openPath(path);
    }

    // ---------------------------------------------------------------- the picture
    void snapshot() {
        S.undo = S.pic;
        S.hasUndo = true;
    }
    void changed() { S.dirty = true; }
    std::u32string picName() const { return S.path.empty() ? U"UNTITLED.IMG" : fromW(fileNameOf(S.path)); }
    bool openPath(const std::wstring& path) {
        std::string data;
        if (!readFileBytes(path, data)) {
            alert(3, U"GEM Paint cannot open\n" + fromW(fileNameOf(path)) + U".");
            return false;
        }
        Bitmap b;
        std::string err;
        bool ok = extOf(path) == L".bmp" || (data.size() > 2 && data[0] == 'B' && data[1] == 'M') ? gpaint::loadBMP(data, b, err)
                                                                                                 : gpaint::loadIMG(data, b, err);
        if (!ok) {
            alert(3, U"GEM Paint cannot read\n" + fromW(fileNameOf(path)) + U":\n" + U8(err));
            return false;
        }
        endEdits();
        S.pic = b;
        S.path = path;
        S.dir = dirOf(path);
        S.dirty = false;
        S.hasUndo = false;
        S.sel = S.floating = false;
        S.ox = S.oy = 0;
        A.addRecent(path);
        return true;
    }
    bool saveTo(const std::wstring& path0) {
        endEdits();
        std::wstring path = path0;
        if (extOf(path).empty()) path += L".IMG";
        std::string data = extOf(path) == L".bmp" ? gpaint::saveBMP(S.pic) : gpaint::saveIMG(S.pic);
        if (!writeFileBytes(path, data)) {
            alert(3, U"GEM Paint cannot write\n" + fromW(fileNameOf(path)) + U".");
            return false;
        }
        S.path = path;
        S.dir = dirOf(path);
        S.dirty = false;
        A.addRecent(path);
        return true;
    }
    void saveAs(std::function<void()> then = nullptr) {
        std::wstring nm = S.path.empty() ? L"UNTITLED.IMG" : fileNameOf(S.path);
        show(gem::fileSelector(U"Save the picture as (.IMG or .BMP):", S.dir, L"*.IMG", nm, [this, then](const std::wstring& p) {
            if (saveTo(p) && then) then();
        }));
    }
    void askSave(std::function<void()> then) {
        endEdits();
        if (!S.dirty) {
            then();
            return;
        }
        show(gem::alert(2, U"Save the changes to\n" + picName() + U"?", {U"Save", U"Discard", U"Cancel"}, [this, then](int b) {
            if (b == 0) {
                if (S.path.empty()) saveAs(then);
                else if (saveTo(S.path)) then();
            } else if (b == 1) {
                S.dirty = false;
                then();
            }
        }));
    }
    void quit() {
        askSave([this] {
            if (fromGem) backToGem = true;
            else A.quit();
        });
    }
    // finish typing and put down a lifted selection
    void endEdits() {
        S.typing = false;
        if (S.floating) {
            gpaint::paste(S.pic, S.flo, S.sx, S.sy);
            S.floating = false;
            changed();
        }
    }
    void deselect() {
        endEdits();
        S.sel = false;
    }
    // the selection's pixels (lifted or not)
    Bitmap selPixels() { return S.floating ? S.flo : gpaint::crop(S.pic, S.sx, S.sy, S.sw, S.sh); }
    void lift(bool copy) {
        if (S.floating || !S.sel) return;
        snapshot();
        S.flo = gpaint::crop(S.pic, S.sx, S.sy, S.sw, S.sh);
        if (!copy) gpaint::fillRect(S.pic, S.sx, S.sy, S.sw, S.sh, false);
        S.floating = true;
        changed();
    }
    void renderText() {
        S.pic = S.textBase;
        int y = S.ty;
        size_t a = 0;
        while (a <= S.text.size()) {
            size_t b = S.text.find(U'\n', a);
            std::u32string line = S.text.substr(a, b == std::u32string::npos ? std::u32string::npos : b - a);
            gpaint::text(S.pic, S.tx, y, line, S.style);
            y += 16;
            if (b == std::u32string::npos) break;
            a = b + 1;
        }
        changed();
    }

    // ---------------------------------------------------------------- the clipboard
    void toClipboard(const Bitmap& b) {
        S.clip = b;
        std::string bmp = gpaint::saveBMP(b);
        if (!OpenClipboard((HWND)A.hwnd)) return;
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bmp.size() - 14);
        if (h) {
            memcpy(GlobalLock(h), bmp.data() + 14, bmp.size() - 14);
            GlobalUnlock(h);
            SetClipboardData(CF_DIB, h);
        }
        CloseClipboard();
        S.clipSeq = GetClipboardSequenceNumber();
    }
    bool fromClipboard(Bitmap& out) {
        if (GetClipboardSequenceNumber() == S.clipSeq && S.clip.w) {
            out = S.clip;
            return true;
        }
        if (!IsClipboardFormatAvailable(CF_DIB) || !OpenClipboard((HWND)A.hwnd)) {
            if (S.clip.w) {
                out = S.clip;
                return true;
            }
            return false;
        }
        bool ok = false;
        if (HGLOBAL h = GetClipboardData(CF_DIB)) {
            size_t n = GlobalSize(h);
            const unsigned char* d = (const unsigned char*)GlobalLock(h);
            if (d && n >= 40) {
                uint32_t hs = d[0] | (d[1] << 8) | (d[2] << 16) | ((uint32_t)d[3] << 24);
                int bpp = d[14] | (d[15] << 8);
                uint32_t comp = d[16] | (d[17] << 8), used = d[32] | (d[33] << 8);
                uint32_t palBytes = bpp <= 8 ? 4 * (used ? used : (1u << bpp)) : 0;
                if (comp == 3 && hs == 40) palBytes = 12;
                std::string f = "BM";
                uint32_t off = 14 + hs + palBytes, size = (uint32_t)(14 + n);
                for (uint32_t v : {size, 0u, off})
                    for (int i = 0; i < 4; ++i) f += (char)((v >> (8 * i)) & 255);
                f.append((const char*)d, n);
                std::string err;
                ok = gpaint::loadBMP(f, out, err);
            }
            GlobalUnlock(h);
        }
        CloseClipboard();
        return ok;
    }

    // ---------------------------------------------------------------- drawing the screen
    void drawBitmapIcon(Canvas& c, int x, int y, const Bitmap& b, bool inv) {
        for (int j = 0; j < b.h; ++j)
            for (int i = 0; i < b.w; ++i)
                if (b.get(i, j) != inv) c.fill(x + i * p, y + j * p, p, p, B_);
    }
    void drawPalette(Canvas& c) {
        cell = 24 * p;
        palX = 4 * p;
        palY = mbH + 4 * p;
        int rows = (T_COUNT + 1) / 2;
        c.fill(palX, palY, 2 * cell + p, rows * cell + p, W_);
        for (int t = 0; t < T_COUNT; ++t) {
            int x = palX + (t % 2) * cell, y = palY + (t / 2) * cell;
            bool on = S.tool == t;
            if (on) c.fill(x, y, cell, cell, B_);
            drawBitmapIcon(c, x + 4 * p, y + 4 * p, iconOf(t), on);
        }
        for (int r = 0; r <= rows; ++r) c.fill(palX, palY + r * cell, 2 * cell + p, p, B_);
        for (int k = 0; k <= 2; ++k) c.fill(palX + k * cell, palY, p, rows * cell + p, B_);
        // the line widths
        lwY = palY + rows * cell + 6 * p;
        lwH = 10 * p;
        c.fill(palX, lwY, 2 * cell + p, 4 * lwH + p, W_);
        c.frame(palX, lwY, 2 * cell + p, 4 * lwH + p, B_, p);
        for (int i = 0; i < 4; ++i) {
            int y = lwY + i * lwH;
            bool on = S.lineW == i + 1;
            if (on) c.fill(palX + p, y + p, 2 * cell - p, lwH - p, B_);
            c.fill(palX + 6 * p, y + lwH / 2 - (i + 1) * p / 2, 2 * cell - 11 * p, (i + 1) * p, on ? W_ : B_);
        }
    }
    void drawPattern(Canvas& c, int x, int y, int w, int h, int pat) {
        for (int j = 0; j < h / p; ++j)
            for (int i = 0; i < w / p; ++i)
                if (gpaint::patBit(pat, i, j)) c.fill(x + i * p, y + j * p, p, p, B_);
    }
    void drawPatterns(Canvas& c) {
        patH = 16 * p;
        patY = H - patH - 6 * p;
        int curW = 40 * p;
        int x0 = palX;
        // the current pattern, larger
        c.fill(x0, patY, curW, patH, W_);
        drawPattern(c, x0 + p, patY + p, curW - 2 * p, patH - 2 * p, S.pat);
        c.frame(x0, patY, curW, patH, B_, p);
        patX = x0 + curW + 8 * p;
        patW = std::min(24 * p, (W - patX - 4 * p) / gpaint::NPAT);
        patN = gpaint::NPAT;
        if (patW < 6 * p) {
            patW = 6 * p;
            patN = std::max(1, (W - patX - 4 * p) / patW);
        }
        for (int i = 0; i < patN; ++i) {
            int x = patX + i * patW;
            c.fill(x, patY, patW, patH, W_);
            drawPattern(c, x + p, patY + p, patW - p, patH - 2 * p, i);
            c.frame(x, patY, patW + p, patH, B_, p);
            if (i == S.pat) c.frame(x + p, patY + p, patW - p, patH - 2 * p, B_, p);
        }
    }
    void drawWindow(Canvas& c) {
        winX = palX + 2 * cell + 10 * p;
        winY = mbH + 4 * p;
        winW = W - winX - 4 * p;
        winH = patY - 6 * p - winY;
        int x = winX, y = winY;
        c.fill(x, y, winW, winH, W_);
        c.frame(x, y, winW, winH, B_, p);
        titleH = chh + 2 * p;
        gem::dither(c, x + p, y + p, winW - 2 * p, titleH - p, W_, B_);
        c.fill(x, y + titleH, winW, p, B_);
        int bw = 2 * cw + 2 * p;
        closeX = x;
        fullX = x + winW - bw;
        c.fill(x + p, y + p, bw - p, titleH - p, W_);
        c.fill(x + bw, y, p, titleH, B_);
        gem::glyph(c, x + p + cw / 2 + p, y + 2 * p, U'\x25A0', B_, p);
        c.fill(x + winW - bw, y + p, bw - p, titleH - p, W_);
        c.fill(x + winW - bw - p, y, p, titleH, B_);
        gem::glyph(c, x + winW - bw + cw / 2 + p, y + 2 * p, U'\x25C6', B_, p);
        std::u32string t = U" " + (S.path.empty() ? picName() : fromW(S.path)) + (S.dirty ? U" *" : U"") + U" ";
        int maxT = winW - 2 * bw - 4 * cw;
        if ((int)t.size() * cw > maxT) t = U" ..." + t.substr(t.size() - std::max(4, maxT / cw - 4));
        int tw = (int)t.size() * cw;
        c.fill(x + (winW - tw) / 2, y + p, tw, titleH - p, W_);
        gem::text(c, x + (winW - tw) / 2, y + 2 * p, t, B_);
        // the info line: the tool, the pointer's position, the size
        int iy = y + titleH + p;
        std::u32string info = U8(kToolNames[S.tool]);
        if (hoverX >= 0) info += U"   x " + itou(hoverX) + U"  y " + itou(hoverY);
        if (S.sel) info += U"   selection " + itou(S.sw) + U" x " + itou(S.sh);
        info += U"   picture " + itou(S.pic.w) + U" x " + itou(S.pic.h) + (S.zoom > 1 ? U"   FAT BITS" : U"");
        gem::text(c, x + cw, iy, info, B_, winW - 2 * cw);
        c.fill(x, iy + chh, winW, p, B_);
        // the work area and the scroll bars
        sbw = cw + 4 * p;
        wx = x + p;
        wy = iy + chh + p;
        ww = winW - 2 * p - sbw;
        wh = y + winH - p - wy - sbw;
        vsx = x + winW - p - sbw;
        hsy = wy + wh;
        clampScroll();
        drawPicture(c);
        drawScrolls(c);
    }
    int scale() const { return S.zoom * p; }
    void clampScroll() {
        int vw = ww / scale(), vh = wh / scale();
        S.ox = std::clamp(S.ox, 0, std::max(0, S.pic.w - vw));
        S.oy = std::clamp(S.oy, 0, std::max(0, S.pic.h - vh));
    }
    void drawPicture(Canvas& c) {
        int z = scale();
        int vw = std::min(S.pic.w - S.ox, (ww + z - 1) / z), vh = std::min(S.pic.h - S.oy, (wh + z - 1) / z);
        gem::dither(c, wx, wy, ww, wh, W_, gem::BLACK);
        if (vw <= 0 || vh <= 0) return;
        std::vector<uint32_t> buf((size_t)vw * vh);
        for (int j = 0; j < vh; ++j)
            for (int i = 0; i < vw; ++i) {
                int X = S.ox + i, Y = S.oy + j;
                bool b = S.pic.get(X, Y);
                if (S.floating && X >= S.sx && Y >= S.sy && X < S.sx + S.sw && Y < S.sy + S.sh) b = S.flo.get(X - S.sx, Y - S.sy);
                buf[(size_t)j * vw + i] = b ? B_ : W_;
            }
        c.clip(wx, wy, ww, wh);
        c.image(wx, wy, vw * z, vh * z, buf.data(), vw, vh);
        if (S.zoom >= 4) {  // fat bits: a white line between the pixels
            for (int i = 1; i <= vw; ++i) c.fill(wx + i * z - p, wy, p, vh * z, 0xC0C0C0);
            for (int j = 1; j <= vh; ++j) c.fill(wx, wy + j * z - p, vw * z, p, 0xC0C0C0);
        }
        // the selection's marching-ants frame
        if (S.sel) {
            int x0 = wx + (S.sx - S.ox) * z, y0 = wy + (S.sy - S.oy) * z, x1 = x0 + S.sw * z, y1 = y0 + S.sh * z;
            int dash = 4 * p;
            for (int xx = x0; xx < x1; xx += dash) {
                uint32_t col = ((xx - x0) / dash) % 2 ? W_ : B_;
                c.fill(xx, y0 - p, std::min(dash, x1 - xx), p, col);
                c.fill(xx, y1, std::min(dash, x1 - xx), p, col);
            }
            for (int yy = y0; yy < y1; yy += dash) {
                uint32_t col = ((yy - y0) / dash) % 2 ? W_ : B_;
                c.fill(x0 - p, yy, p, std::min(dash, y1 - yy), col);
                c.fill(x1, yy, p, std::min(dash, y1 - yy), col);
            }
        }
        // the text caret
        if (S.typing && c.caretOn) {
            int lines = 0;
            size_t lastNl = S.text.rfind(U'\n');
            for (char32_t ch : S.text) lines += ch == U'\n';
            int col = (int)(lastNl == std::u32string::npos ? S.text.size() : S.text.size() - lastNl - 1);
            int adv = (S.style & gpaint::ST_BOLD) ? 9 : 8;
            int cx = wx + (S.tx + col * adv - S.ox) * z, cy = wy + (S.ty + lines * 16 - S.oy) * z;
            c.fill(cx, cy, std::max(p, z), 16 * z, 0x808080);
        }
        // fat bits: the picture at its own size in the corner
        if (S.zoom >= 4) {
            int bw = std::min(vw, 64), bh = std::min(vh, 48);
            int px0 = wx + 4 * p, py0 = wy + 4 * p;
            c.fill(px0 - p, py0 - p, bw * p + 2 * p, bh * p + 2 * p, B_);
            std::vector<uint32_t> small((size_t)bw * bh);
            for (int j = 0; j < bh; ++j)
                for (int i = 0; i < bw; ++i) small[(size_t)j * bw + i] = buf[(size_t)j * vw + i];
            c.image(px0, py0, bw * p, bh * p, small.data(), bw, bh);
        }
        c.unclip();
    }
    void drawScrolls(Canvas& c) {
        int z = scale();
        // vertical
        c.fill(vsx, wy, p, wh, B_);
        c.fill(vsx + p, wy, sbw - p, wh, W_);
        gem::glyph(c, vsx + p + (sbw - p - cw) / 2, wy, U'\x2191', B_, p);
        gem::glyph(c, vsx + p + (sbw - p - cw) / 2, wy + wh - chh, U'\x2193', B_, p);
        int tTop = wy + chh, tH = wh - 2 * chh;
        gem::dither(c, vsx + p, tTop, sbw - p, tH, W_, B_);
        int vh = wh / z;
        if (S.pic.h > 0 && tH > 0) {
            int sh = std::max(chh / 2, tH * std::min(vh, S.pic.h) / S.pic.h);
            int sy = tTop + (S.pic.h > vh ? (tH - sh) * S.oy / std::max(1, S.pic.h - vh) : 0);
            c.fill(vsx + p, sy, sbw - p, sh, W_);
            c.frame(vsx + p, sy, sbw - p, sh, B_, p);
        }
        // horizontal
        c.fill(wx, hsy, ww, p, B_);
        c.fill(wx, hsy + p, ww, sbw - p, W_);
        gem::glyph(c, wx, hsy + p + (sbw - p - chh) / 2, U'\x2190', B_, p);
        gem::glyph(c, wx + ww - cw, hsy + p + (sbw - p - chh) / 2, U'\x2192', B_, p);
        int tLeft = wx + cw, tW = ww - 2 * cw;
        gem::dither(c, tLeft, hsy + p, tW, sbw - p, W_, B_);
        int vw = ww / z;
        if (S.pic.w > 0 && tW > 0) {
            int sw = std::max(cw, tW * std::min(vw, S.pic.w) / S.pic.w);
            int sx = tLeft + (S.pic.w > vw ? (tW - sw) * S.ox / std::max(1, S.pic.w - vw) : 0);
            c.fill(sx, hsy + p, sw, sbw - p, W_);
            c.frame(sx, hsy + p, sw, sbw - p, B_, p);
        }
        c.fill(vsx, hsy, sbw + p, sbw, W_);
        c.frame(vsx, hsy, sbw + p, sbw, B_, p);
    }

    // ---------------------------------------------------------------- commands
    void setFat(bool on, int cx = -1, int cy = -1) {
        int oldZ = scale();
        if (cx < 0 && hoverX >= 0) {
            cx = hoverX;
            cy = hoverY;
        }
        if (cx < 0) {
            cx = S.sel ? S.sx + S.sw / 2 : S.ox + ww / std::max(1, oldZ) / 2;
            cy = S.sel ? S.sy + S.sh / 2 : S.oy + wh / std::max(1, oldZ) / 2;
        }
        S.zoom = on ? 8 : 1;
        int z = scale();
        S.ox = cx - ww / z / 2;
        S.oy = cy - wh / z / 2;
        clampScroll();
    }
    void command(int id) {
        mb.close();
        if (id != C_UNDO && id != C_PASTE && id != C_COPY && id != C_CUT && id != C_CLEAR) S.typing = false;
        switch (id) {
            case C_INFO:
                show(gem::alert(1, U"GEM Paint\nDigital Research, 1985-87\n\nA RetroWrite look. Pictures\nare GEM .IMG or .BMP files.", {U"OK"}, nullptr));
                return;
            case C_KEYS:
                show(gem::alert(1,
                                U"Click a tool, a line width and a pattern.\nShift: straight lines, squares, circles.\n"
                                U"Double-click: eraser clears the picture,\npencil = Fat Bits, selection = all.\n"
                                U"Arrows scroll, or move a selection.\nCtrl: X C V cut copy paste, Z undo,\nF Fat Bits, S save, O open, Q quit.",
                                {U"OK"}, nullptr));
                return;
            case C_NEW:
                askSave([this] {
                    S.pic.resize(S.pic.w ? S.pic.w : 640, S.pic.h ? S.pic.h : 400);
                    S.pic.clear();
                    S.path.clear();
                    S.dirty = S.hasUndo = false;
                    S.sel = S.floating = false;
                    S.ox = S.oy = 0;
                });
                return;
            case C_OPEN:
                askSave([this] {
                    show(gem::fileSelector(U"Open a picture (.IMG or .BMP):", S.dir, L"*.IMG", L"", [this](const std::wstring& p) { openPath(p); }));
                });
                return;
            case C_SAVE:
                if (S.path.empty()) saveAs();
                else saveTo(S.path);
                return;
            case C_SAVEAS: saveAs(); return;
            case C_REVERT:
                if (!S.path.empty()) {
                    std::wstring pth = S.path;
                    S.dirty = false;
                    openPath(pth);
                }
                return;
            case C_QUIT: quit(); return;
            case C_UNDO:
                if (S.typing) S.typing = false;
                if (S.floating) {  // put the lifted pixels back where they came from: the undo picture has them
                    S.floating = false;
                }
                if (S.hasUndo) {
                    std::swap(S.pic, S.undo);
                    S.sel = false;
                    changed();
                }
                return;
            case C_CUT:
            case C_COPY:
                if (!S.sel) return;
                toClipboard(selPixels());
                if (id == C_CUT) command(C_CLEAR);
                return;
            case C_CLEAR:
                if (!S.sel) return;
                if (S.floating) S.floating = false;
                else {
                    snapshot();
                    gpaint::fillRect(S.pic, S.sx, S.sy, S.sw, S.sh, false);
                }
                S.sel = false;
                changed();
                return;
            case C_PASTE: {
                Bitmap b;
                if (!fromClipboard(b) || !b.w) return;
                endEdits();
                snapshot();
                S.tool = T_SELECT;
                S.flo = b;
                S.sel = S.floating = true;
                S.sw = b.w;
                S.sh = b.h;
                int z = scale();
                S.sx = S.ox + std::max(0, (ww / z - b.w) / 2);
                S.sy = S.oy + std::max(0, (wh / z - b.h) / 2);
                changed();
                return;
            }
            case C_SELALL:
                endEdits();
                S.tool = T_SELECT;
                S.sel = true;
                S.sx = S.sy = 0;
                S.sw = S.pic.w;
                S.sh = S.pic.h;
                return;
            case C_INVERT:
            case C_FLIPH:
            case C_FLIPV: {
                auto op = [id](Bitmap& b) {
                    if (id == C_INVERT) gpaint::invert(b);
                    else if (id == C_FLIPH) gpaint::flipH(b);
                    else gpaint::flipV(b);
                };
                if (S.sel) {
                    lift(false);
                    op(S.flo);
                } else {
                    snapshot();
                    op(S.pic);
                }
                changed();
                return;
            }
            case C_FAT: setFat(S.zoom == 1); return;
            case C_BRUSH1: S.brush = 1; return;
            case C_BRUSH2: S.brush = 2; return;
            case C_BRUSH4: S.brush = 4; return;
            case C_BRUSH8: S.brush = 8; return;
            case C_LW1: case C_LW2: case C_LW3: case C_LW4: S.lineW = id - C_LW1 + 1; return;
            case C_SIZE: sizeDialog(); return;
            case C_NORMAL: S.style = 0; restyle(); return;
            case C_BOLD: S.style ^= gpaint::ST_BOLD; restyle(); return;
            case C_ITALIC: S.style ^= gpaint::ST_ITALIC; restyle(); return;
            case C_UNDER: S.style ^= gpaint::ST_UNDER; restyle(); return;
            case C_OUTLINE: S.style ^= gpaint::ST_OUTLINE; restyle(); return;
        }
    }
    void restyle() {
        if (S.tool == T_TEXT && !S.text.empty() && S.textBase.w) {
            S.typing = true;
            renderText();
        }
    }
    void sizeDialog() {
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"PICTURE SIZE";
        d->w = 36;
        d->h = 9;
        d->add(gem::label(2, 2, U"Width:"));
        d->add(gem::entry(1, 12, 2, 6, itou(S.pic.w), 5));
        d->add(gem::label(2, 4, U"Height:"));
        d->add(gem::entry(2, 12, 4, 6, itou(S.pic.h), 5));
        d->add(gem::button(10, 6, 6, 10, U"OK", true));
        d->add(gem::button(11, 19, 6, 10, U"Cancel", false, true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 10) return;
            int w = std::atoi(toUtf8(dd.textOf(1)).c_str()), h = std::atoi(toUtf8(dd.textOf(2)).c_str());
            if (w < 8 || h < 8 || w > 4096 || h > 4096) {
                dd.done = false;
                return;
            }
            endEdits();
            snapshot();
            Bitmap nb(w, h);
            gpaint::paste(nb, S.pic, 0, 0);
            S.pic = nb;
            S.sel = false;
            changed();
        };
        show(std::move(d));
    }

    // ---------------------------------------------------------------- keys
public:
    void onKey(const Key& k) override {
        onKey0(k);
        afterEvent();
    }
    void onChar(char32_t ch) override {
        onChar0(ch);
        afterEvent();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        onMouse0(x, y, ev);
        afterEvent();
    }
    void onWheel(int lines) override {
        if (dlg) return;
        S.oy += lines * 16 / S.zoom;
        clampScroll();
    }

private:
    bool eat = false;
    void afterEvent() {
        if (!backToGem) return;
        backToGem = false;
        A.switchTheme(TH_GEMDESK);  // this look is gone: nothing may follow
    }
    void onKey0(const Key& k) {
        eat = false;
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (dlg) {
            dlg->key(k);
            return;
        }
        if (int r = mb.key(k)) {
            if (r > 0) command(r);
            return;
        }
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            for (int i = 0; i < (int)mb.menus.size(); ++i)
                if ((char32_t)toupper((int)mb.menus[i].title[0]) == (char32_t)k.vk) {
                    mb.openMenu(i);
                    eat = true;
                    return;
                }
            return;
        }
        if (k.ctrl && !k.alt) {
            int c = 0;
            switch (k.vk) {
                case 'N': c = C_NEW; break;
                case 'O': c = C_OPEN; break;
                case 'S': c = C_SAVE; break;
                case 'Q': c = C_QUIT; break;
                case 'Z': c = C_UNDO; break;
                case 'X': c = C_CUT; break;
                case 'C': case VK_INSERT: c = C_COPY; break;
                case 'V': c = C_PASTE; break;
                case 'A': c = C_SELALL; break;
                case 'I': c = C_INVERT; break;
                case 'H': c = C_FLIPH; break;
                case 'J': c = C_FLIPV; break;
                case 'F': c = C_FAT; break;
            }
            if (c) {
                eat = true;
                command(c);
            }
            return;
        }
        if (S.typing) {
            switch (k.vk) {
                case VK_RETURN:
                    eat = true;
                    S.text += U'\n';
                    renderText();
                    return;
                case VK_BACK:
                    eat = true;
                    if (!S.text.empty()) {
                        S.text.pop_back();
                        renderText();
                    }
                    return;
                case VK_ESCAPE:
                    eat = true;
                    S.typing = false;
                    return;
            }
            return;
        }
        if (k.shift && k.vk == VK_INSERT) {
            command(C_PASTE);
            return;
        }
        if (k.shift && k.vk == VK_DELETE) {
            command(C_CUT);
            return;
        }
        int step = std::max(1, 16 / S.zoom);
        int dx = 0, dy = 0;
        switch (k.vk) {
            case VK_LEFT: dx = -1; break;
            case VK_RIGHT: dx = 1; break;
            case VK_UP: dy = -1; break;
            case VK_DOWN: dy = 1; break;
            case VK_PRIOR: S.oy -= wh / scale(); clampScroll(); return;
            case VK_NEXT: S.oy += wh / scale(); clampScroll(); return;
            case VK_HOME: S.ox = S.oy = 0; return;
            case VK_DELETE:
            case VK_BACK:
                eat = true;
                command(C_CLEAR);
                return;
            case VK_ESCAPE:
                eat = true;
                if (S.zoom > 1) setFat(false);
                else deselect();
                return;
            case VK_F1: command(C_KEYS); return;
        }
        if (dx || dy) {
            if (S.sel) {  // nudge the selection a pixel
                lift(false);
                S.sx += dx;
                S.sy += dy;
            } else {
                S.ox += dx * step;
                S.oy += dy * step;
                clampScroll();
            }
        }
    }
    void onChar0(char32_t ch) {
        if (eat) {
            eat = false;
            return;
        }
        if (dlg) {
            dlg->chr(ch);
            return;
        }
        if (mb.active() || ch < 32) return;
        if (S.typing) {
            S.text += ch;
            renderText();
        }
    }

    // ---------------------------------------------------------------- the mouse
    bool toBitmap(int x, int y, int& bx, int& by) const {
        int z = scale();
        bx = S.ox + (int)std::floor((double)(x - wx) / z);
        by = S.oy + (int)std::floor((double)(y - wy) / z);
        return x >= wx && y >= wy && x < wx + ww && y < wy + wh;
    }
    void constrain(int& x, int& y, bool line) {
        int dx = x - bx0, dy = y - by0;
        if (line) {
            if (std::abs(dx) > 2 * std::abs(dy)) y = by0;
            else if (std::abs(dy) > 2 * std::abs(dx)) x = bx0;
            else {
                int m = std::max(std::abs(dx), std::abs(dy));
                x = bx0 + (dx < 0 ? -m : m);
                y = by0 + (dy < 0 ? -m : m);
            }
        } else {
            int m = std::max(std::abs(dx), std::abs(dy));
            x = bx0 + (dx < 0 ? -m : m);
            y = by0 + (dy < 0 ? -m : m);
        }
    }
    void onMouse0(int x, int y, MouseEv ev) {
        if (dlg) {
            dlg->mouse(x, y, ev);
            return;
        }
        if (int r = mb.mouse(x, y, ev)) {
            if (r > 0) command(r);
            return;
        }
        if (mb.active()) return;
        int bx, by;
        bool inPic = toBitmap(x, y, bx, by);
        if (ev == ME_MOVE) {
            if (inPic) {
                hoverX = bx;
                hoverY = by;
            } else hoverX = hoverY = -1;
            if (down) drag(x, y, bx, by);
            return;
        }
        if (ev == ME_UP) {
            if (down) release(bx, by);
            down = false;
            mode = 0;
            return;
        }
        if (ev != ME_DOWN && ev != ME_DBL) return;
        bool dbl = ev == ME_DBL;
        // the palette
        int rows = (T_COUNT + 1) / 2;
        if (x >= palX && x < palX + 2 * cell && y >= palY && y < palY + rows * cell) {
            int t = ((y - palY) / cell) * 2 + (x - palX) / cell;
            if (t >= 0 && t < T_COUNT) pickTool(t, dbl);
            return;
        }
        if (x >= palX && x < palX + 2 * cell && y >= lwY && y < lwY + 4 * lwH) {
            S.lineW = std::clamp((y - lwY) / lwH + 1, 1, 4);
            return;
        }
        if (y >= patY && y < patY + patH && x >= patX && x < patX + patN * patW) {
            S.pat = std::clamp((x - patX) / patW, 0, gpaint::NPAT - 1);
            restyle();
            return;
        }
        // the window's boxes and scroll bars
        if (y >= winY && y < winY + titleH) {
            if (x < closeX + 2 * cw + 2 * p) quit();
            else if (x >= fullX) setFat(S.zoom == 1);
            return;
        }
        if (x >= vsx && x < vsx + sbw && y >= wy && y < wy + wh) {
            int z = scale(), page = wh / z;
            if (y < wy + chh) S.oy -= 16 / S.zoom + 1;
            else if (y >= wy + wh - chh) S.oy += 16 / S.zoom + 1;
            else {
                down = true;
                mode = 5;
                drag(x, y, bx, by);
                (void)page;
            }
            clampScroll();
            return;
        }
        if (y >= hsy && y < hsy + sbw && x >= wx && x < wx + ww) {
            if (x < wx + cw) S.ox -= 16 / S.zoom + 1;
            else if (x >= wx + ww - cw) S.ox += 16 / S.zoom + 1;
            else {
                down = true;
                mode = 6;
                drag(x, y, bx, by);
            }
            clampScroll();
            return;
        }
        if (!inPic) return;
        pressX = x;
        pressY = y;
        press(bx, by, dbl);
    }
    void pickTool(int t, bool dbl) {
        if (S.tool != t) {
            endEdits();
            if (t != T_SELECT) S.sel = false;
        }
        S.tool = t;
        if (!dbl) return;
        if (t == T_ERASER) {  // double-click the eraser: a clean picture
            endEdits();
            snapshot();
            S.pic.clear();
            S.sel = false;
            changed();
        } else if (t == T_PENCIL) setFat(S.zoom == 1);
        else if (t == T_SELECT) command(C_SELALL);
        else if (t == T_HAND) {
            S.ox = S.oy = 0;
            setFat(false, 0, 0);
        }
    }
    bool shiftDown() const { return (GetKeyState(VK_SHIFT) & 0x8000) != 0; }
    bool ctrlDown() const { return (GetKeyState(VK_CONTROL) & 0x8000) != 0; }
    void press(int bx, int by, bool dbl) {
        down = true;
        moved = false;
        bx0 = lastBx = bx;
        by0 = lastBy = by;
        int t = S.tool;
        if (t != T_TEXT && S.typing) S.typing = false;
        if (t == T_SELECT) {
            if (S.sel && bx >= S.sx && by >= S.sy && bx < S.sx + S.sw && by < S.sy + S.sh) {
                lift(ctrlDown());  // Ctrl-drag: a copy
                mode = 2;
                grabX = bx - S.sx;
                grabY = by - S.sy;
                return;
            }
            deselect();
            mode = 3;
            S.sel = true;
            S.sx = bx;
            S.sy = by;
            S.sw = S.sh = 1;
            return;
        }
        if (t == T_HAND) {
            mode = 4;
            oox = S.ox;
            ooy = S.oy;
            return;
        }
        deselect();
        if (t == T_TEXT) {
            S.typing = true;
            S.tx = bx;
            S.ty = by - 12;  // the click is on the base line
            S.text.clear();
            S.textBase = S.pic;
            snapshot();
            return;
        }
        snapshot();
        S.base = S.pic;
        mode = 1;
        switch (t) {
            case T_FILL:
                gpaint::flood(S.pic, bx, by, S.pat);
                changed();
                down = false;
                mode = 0;
                return;
            case T_PENCIL:
                pencilBlack = !S.pic.get(bx, by);
                S.pic.set(bx, by, pencilBlack);
                break;
            case T_BRUSH: gpaint::dab(S.pic, bx, by, S.brush, S.pat); break;
            case T_ERASER: gpaint::dab(S.pic, bx, by, std::max(2, 16 / S.zoom), gpaint::PAT_WHITE); break;
            case T_SPRAY: gpaint::spray(S.pic, bx, by, 8, S.pat, seed); break;
            default: break;  // lines and shapes appear as the mouse moves
        }
        changed();
        (void)dbl;
    }
    void drag(int x, int y, int bx, int by) {
        if (mode == 5) {  // the vertical slider
            int tTop = wy + chh, tH = wh - 2 * chh;
            if (tH > 0) S.oy = (y - tTop) * S.pic.h / tH - wh / scale() / 2;
            clampScroll();
            return;
        }
        if (mode == 6) {
            int tLeft = wx + cw, tW = ww - 2 * cw;
            if (tW > 0) S.ox = (x - tLeft) * S.pic.w / tW - ww / scale() / 2;
            clampScroll();
            return;
        }
        if (bx == lastBx && by == lastBy) return;
        moved = true;
        // drawing near the edge scrolls the picture
        int z = scale();
        if (mode == 1 || mode == 2 || mode == 3) {
            if (x < wx) S.ox -= 4;
            if (x >= wx + ww) S.ox += 4;
            if (y < wy) S.oy -= 4;
            if (y >= wy + wh) S.oy += 4;
            clampScroll();
            (void)z;
        }
        switch (mode) {
            case 2:
                S.sx = bx - grabX;
                S.sy = by - grabY;
                break;
            case 3: {
                int x0 = std::clamp(std::min(bx0, bx), 0, S.pic.w - 1), y0 = std::clamp(std::min(by0, by), 0, S.pic.h - 1);
                int x1 = std::clamp(std::max(bx0, bx), 0, S.pic.w - 1), y1 = std::clamp(std::max(by0, by), 0, S.pic.h - 1);
                S.sx = x0;
                S.sy = y0;
                S.sw = x1 - x0 + 1;
                S.sh = y1 - y0 + 1;
                break;
            }
            case 4:  // the grabber: the picture follows the hand
                S.ox = oox - (x - pressX) / std::max(1, z);
                S.oy = ooy - (y - pressY) / std::max(1, z);
                clampScroll();
                break;
            case 1: {
                int t = S.tool;
                if (t == T_PENCIL) gpaint::line(S.pic, lastBx, lastBy, bx, by, 1, pencilBlack ? gpaint::PAT_BLACK : gpaint::PAT_WHITE);
                else if (t == T_BRUSH) gpaint::line(S.pic, lastBx, lastBy, bx, by, S.brush, S.pat);
                else if (t == T_ERASER) gpaint::line(S.pic, lastBx, lastBy, bx, by, std::max(2, 16 / S.zoom), gpaint::PAT_WHITE);
                else if (t == T_SPRAY) gpaint::spray(S.pic, bx, by, 8, S.pat, seed);
                else {
                    int ex = bx, ey = by;
                    if (shiftDown()) constrain(ex, ey, t == T_LINE);
                    S.pic = S.base;
                    shapeTo(ex, ey);
                }
                changed();
                break;
            }
        }
        lastBx = bx;
        lastBy = by;
    }
    void shapeTo(int ex, int ey) {
        int t = S.tool, w = S.lineW;
        bool filled = t == T_FRECT || t == T_FRRECT || t == T_FOVAL;
        switch (t) {
            case T_LINE: gpaint::line(S.pic, bx0, by0, ex, ey, w, gpaint::PAT_BLACK); break;
            case T_RECT: case T_FRECT: gpaint::rect(S.pic, bx0, by0, ex, ey, w, gpaint::PAT_BLACK, S.pat, true, filled); break;
            case T_RRECT: case T_FRRECT: gpaint::roundRect(S.pic, bx0, by0, ex, ey, w, gpaint::PAT_BLACK, S.pat, true, filled); break;
            case T_OVAL: case T_FOVAL: gpaint::oval(S.pic, bx0, by0, ex, ey, w, gpaint::PAT_BLACK, S.pat, true, filled); break;
        }
    }
    void release(int bx, int by) {
        if (mode == 3 && !moved) S.sel = false;  // a click: no selection
        (void)bx;
        (void)by;
    }
};

}  // namespace

Theme* makeGemPaintTheme(App& a) { return new GemPaint(a); }
