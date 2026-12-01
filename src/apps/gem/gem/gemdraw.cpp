// gemdraw.cpp - GEM Draw (Digital Research, 1985-87): the object drawing program of GEM. The
// tool palette down the left (the arrow, text, line, polyline, rectangle, rounded rectangle and
// oval), the line widths, line styles and arrowheads under it, the fill patterns along the bottom
// and the page in a GEM window with scroll bars. Every shape stays an object: click to select
// (Shift for more, or drag a frame round them), drag to move, drag a corner handle to size,
// Delete to remove; a pattern or line width clicked applies to what is selected. Drawings are
// GEM metafiles (.GEM); File > Export saves the page as a GEM .IMG picture or an SVG. The
// objects and the files are apps/gem/core/gdraw.cpp.
//
// Started from the GEM Desktop (double-clicking a .GEM, or Desk > GEM Draw), Quit goes back to
// the desktop. Built from memory of the program, "after" GEM Draw.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "fileio.h"
#include "gdraw.h"
#include "gem.h"
#include "gpaint.h"
#include "util.h"

using gdraw::Box;
using gdraw::Drawing;
using gdraw::Obj;
using gdraw::Pt;

// the GEM Desktop asks for a drawing (or none) before switching to this look
std::wstring gPendingDrawing;
bool gDrawFromGem = false;
void gemDrawOpen(const std::wstring& path) {
    gPendingDrawing = path;
    gDrawFromGem = true;
}

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
const uint32_t W_ = gem::WHITE, B_ = gem::BLACK;

enum Tool { T_ARROW, T_TEXT, T_LINE, T_POLY, T_RECT, T_RRECT, T_OVAL, T_COUNT };
const char* kToolNames[T_COUNT] = {"Select", "Text", "Line", "Polyline", "Rectangle", "Rounded rectangle", "Oval"};

enum Cmd {
    C_INFO = 1, C_KEYS, C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_EXPIMG, C_EXPSVG, C_QUIT,
    C_UNDO, C_CUT, C_COPY, C_PASTE, C_DELETE, C_DUP, C_SELALL,
    C_FRONT, C_BACK, C_SNAP, C_GRID, C_NORMAL, C_DOUBLE,
    C_TNORMAL, C_TBOLD, C_TITALIC, C_TUNDER,
};

struct State {
    bool init = false;
    Drawing d, undo;
    bool hasUndo = false, dirty = false;
    std::wstring path, dir;
    std::vector<int> sel;
    std::vector<Obj> clip;
    int tool = T_ARROW;
    int width = 1, dash = gdraw::D_SOLID, ends = 0, fill = -1;  // fill -1: hollow
    int tstyle = 0;
    int zoom = 1, ox = 0, oy = 0;
    bool snap = true, grid = false;
};
State& ST() {
    static State s;
    return s;
}
std::wstring drawingsDir() {
    wchar_t prof[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
    std::wstring d = (n && n < MAX_PATH) ? std::wstring(prof) + L"\\Pictures" : L"C:\\";
    if (GetFileAttributesW(d.c_str()) == INVALID_FILE_ATTRIBUTES) d = (n && n < MAX_PATH) ? std::wstring(prof) : L"C:\\";
    return d;
}

class GemDraw : public Theme {
public:
    explicit GemDraw(App& a) : A(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            S.dir = drawingsDir();
            S.snap = A.opt("gdraw.snap", 1) != 0;
            S.grid = A.opt("gdraw.grid", 0) != 0;
        }
        fromGem = gDrawFromGem;
        gDrawFromGem = false;
        if (!gPendingDrawing.empty()) {
            std::wstring p = gPendingDrawing;
            gPendingDrawing.clear();
            openPath(p);
        }
        buildMenus();
    }
    const wchar_t* name() const override { return L"GEM Draw"; }
    bool idle() const override { return !dlg && !mb.active(); }
    bool requestClose() override {
        askSave([this] { A.quit(); });
        return false;
    }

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
    void onKey(const Key& k) override {
        onKey0(k);
        after();
    }
    void onChar(char32_t ch) override {
        onChar0(ch);
        after();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        onMouse0(x, y, ev);
        after();
    }
    void onWheel(int lines) override {
        S.oy += lines * 32;
        clampScroll();
    }

private:
    App& A;
    State& S;
    gem::MenuBar mb;
    std::unique_ptr<gem::Dialog> dlg, pending;
    bool fromGem = false;
    int pendingLook = -1;
    bool eat = false;
    int W = 0, H = 0, p = 1, cw = 8, chh = 16, mbH = 0;
    // geometry of the last paint
    int palX = 0, palY = 0, cell = 24;
    int lwY = 0, lwH = 0, dsY = 0, enY = 0, rowH = 0;
    int patX = 0, patY = 0, patW = 24, patH = 16, patN = 0;
    int winX = 0, winY = 0, winW = 0, winH = 0;
    int wx = 0, wy = 0, ww = 0, wh = 0;
    int vsx = 0, hsy = 0, sbw = 0, titleH = 0;
    gpaint::Bitmap page;
    // the mouse
    bool down = false, moved = false;
    int mode = 0;           // 1 drawing a shape, 2 moving the selection, 3 marquee, 4 sizing, 5 v slider, 6 h slider
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    Obj rubber;
    bool haveRubber = false;
    int handle = -1;        // the corner being dragged: 0 top-left, 1 top-right, 2 bottom-right, 3 bottom-left
    Box sizeFrom;
    std::vector<Obj> before;   // the selection when a move or size started
    bool polyOn = false;    // a polyline is being clicked out
    int typing = -1;        // the text object being typed into
    int hoverX = -1, hoverY = -1;
    const Document* lastDoc = nullptr;

    void after() {
        if (pendingLook >= 0) {
            int id = pendingLook;
            pendingLook = -1;
            A.switchTheme(id);  // this look is gone: nothing may follow
        }
    }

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
            {U"Desk", {it("GEM Draw Info...", C_INFO), it("Keys...", C_KEYS)}},
            {U"File", {it("New", C_NEW, "^N"), it("Open...", C_OPEN, "^O"), it("Save", C_SAVE, "^S"), it("Save As...", C_SAVEAS), sep(),
                       it("Export Picture (.IMG)...", C_EXPIMG), it("Export SVG...", C_EXPSVG), sep(), it("Quit", C_QUIT, "^Q")}},
            {U"Edit", {it("Undo", C_UNDO, "^Z"), sep(), it("Cut", C_CUT, "^X"), it("Copy", C_COPY, "^C"), it("Paste", C_PASTE, "^V"),
                       it("Delete", C_DELETE, "Del"), it("Duplicate", C_DUP, "^D"), it("Select All", C_SELALL, "^A")}},
            {U"Arrange", {it("Bring to Front", C_FRONT, "^F"), it("Send to Back", C_BACK, "^B"), sep(), it("Snap to Grid", C_SNAP),
                          it("Show Grid", C_GRID), sep(), it("Normal Size", C_NORMAL, "^1"), it("Double Size", C_DOUBLE, "^2")}},
            {U"Text", {it("Normal", C_TNORMAL), sep(), it("Bold", C_TBOLD), it("Italic", C_TITALIC), it("Underlined", C_TUNDER)}},
        };
        mb.onOpen = [this](int i) {
            for (auto& m : mb.menus[i].items) {
                switch (m.id) {
                    case C_UNDO: m.disabled = !S.hasUndo; break;
                    case C_CUT: case C_COPY: case C_DELETE: case C_DUP: case C_FRONT: case C_BACK: m.disabled = S.sel.empty(); break;
                    case C_PASTE: m.disabled = S.clip.empty(); break;
                    case C_SNAP: m.checked = S.snap; break;
                    case C_GRID: m.checked = S.grid; break;
                    case C_NORMAL: m.checked = S.zoom == 1; break;
                    case C_DOUBLE: m.checked = S.zoom == 2; break;
                    case C_TNORMAL: m.checked = S.tstyle == 0; break;
                    case C_TBOLD: m.checked = S.tstyle & gpaint::ST_BOLD; break;
                    case C_TITALIC: m.checked = S.tstyle & gpaint::ST_ITALIC; break;
                    case C_TUNDER: m.checked = S.tstyle & gpaint::ST_UNDER; break;
                }
            }
        };
    }

    // ---------------------------------------------------------------- dialogs, files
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
    std::u32string drawName() const { return S.path.empty() ? U"UNTITLED.GEM" : fromW(fileNameOf(S.path)); }
    // a drawing opened from Explorer or the command line arrives as a document
    void adopt() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc) return;
        lastDoc = e.doc.get();
        if (extOf(e.doc->path) != L".gem") return;
        std::wstring path = e.doc->path;
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
        }
        openPath(path);
    }
    bool openPath(const std::wstring& path) {
        std::string data, err;
        Drawing d;
        if (!readFileBytes(path, data) || !gdraw::loadGEM(data, d, err)) {
            alert(3, U"GEM Draw cannot open\n" + fromW(fileNameOf(path)) + (err.empty() ? U"." : U":\n" + U8(err)));
            return false;
        }
        endEdits();
        S.d = d;
        S.path = path;
        S.dir = dirOf(path);
        S.dirty = S.hasUndo = false;
        S.sel.clear();
        S.ox = S.oy = 0;
        A.addRecent(path);
        return true;
    }
    bool saveTo(const std::wstring& path0) {
        endEdits();
        std::wstring path = path0;
        if (extOf(path).empty()) path += L".GEM";
        if (!writeFileBytes(path, gdraw::saveGEM(S.d))) {
            alert(3, U"GEM Draw cannot write\n" + fromW(fileNameOf(path)) + U".");
            return false;
        }
        S.path = path;
        S.dir = dirOf(path);
        S.dirty = false;
        A.addRecent(path);
        return true;
    }
    void saveAs(std::function<void()> then = nullptr) {
        std::wstring nm = S.path.empty() ? L"UNTITLED.GEM" : fileNameOf(S.path);
        show(gem::fileSelector(U"Save the drawing as:", S.dir, L"*.GEM", nm, [this, then](const std::wstring& p) {
            if (saveTo(p) && then) then();
        }));
    }
    void exportAs(bool svg) {
        std::wstring base = S.path.empty() ? L"UNTITLED" : fileNameOf(S.path);
        size_t dot = base.rfind(L'.');
        if (dot != std::wstring::npos) base.resize(dot);
        show(gem::fileSelector(svg ? U"Export the page as SVG:" : U"Export the page as a GEM picture (.IMG or .BMP):", S.dir,
                               svg ? L"*.SVG" : L"*.IMG", base + (svg ? L".SVG" : L".IMG"), [this, svg](const std::wstring& p0) {
                                   std::wstring path = p0;
                                   if (extOf(path).empty()) path += svg ? L".SVG" : L".IMG";
                                   std::string data;
                                   if (svg) data = gdraw::saveSVG(S.d);
                                   else {
                                       gpaint::Bitmap b;
                                       gdraw::render(S.d, b);
                                       data = extOf(path) == L".bmp" ? gpaint::saveBMP(b) : gpaint::saveIMG(b, 80);
                                   }
                                   if (!writeFileBytes(path, data)) alert(3, U"GEM Draw cannot write\n" + fromW(fileNameOf(path)) + U".");
                               }));
    }
    void askSave(std::function<void()> then) {
        endEdits();
        if (!S.dirty) {
            then();
            return;
        }
        show(gem::alert(2, U"Save the changes to\n" + drawName() + U"?", {U"Save", U"Discard", U"Cancel"}, [this, then](int b) {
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
            if (fromGem) pendingLook = TH_GEMDESK;
            else A.quit();
        });
    }

    // ---------------------------------------------------------------- editing
    void snapshot() {
        S.undo = S.d;
        S.hasUndo = true;
    }
    void changed() { S.dirty = true; }
    void endEdits() {
        if (typing >= 0 && typing < (int)S.d.objs.size() && S.d.objs[typing].text.empty()) {
            S.d.objs.erase(S.d.objs.begin() + typing);
            S.sel.clear();
        }
        typing = -1;
        if (polyOn) finishPoly();
    }
    void finishPoly() {
        polyOn = false;
        if (haveRubber && rubber.p.size() >= 2) {
            // the point that followed the mouse is dropped
            if (rubber.p.size() > 2) rubber.p.pop_back();
            snapshot();
            rubber.kind = rubber.p.size() == 2 ? gdraw::K_LINE : gdraw::K_POLY;
            S.d.objs.push_back(rubber);
            S.sel = {(int)S.d.objs.size() - 1};
            changed();
        }
        haveRubber = false;
    }
    bool isSel(int i) const { return std::find(S.sel.begin(), S.sel.end(), i) != S.sel.end(); }
    void deleteSel() {
        if (S.sel.empty()) return;
        snapshot();
        std::vector<int> s = S.sel;
        std::sort(s.rbegin(), s.rend());
        for (int i : s)
            if (i >= 0 && i < (int)S.d.objs.size()) S.d.objs.erase(S.d.objs.begin() + i);
        S.sel.clear();
        changed();
    }
    void copySel() {
        S.clip.clear();
        std::vector<int> s = S.sel;
        std::sort(s.begin(), s.end());
        for (int i : s)
            if (i >= 0 && i < (int)S.d.objs.size()) S.clip.push_back(S.d.objs[i]);
    }
    void pasteObjs(const std::vector<Obj>& v, int off) {
        if (v.empty()) return;
        snapshot();
        S.sel.clear();
        for (Obj o : v) {
            gdraw::move(o, off, off);
            S.d.objs.push_back(o);
            S.sel.push_back((int)S.d.objs.size() - 1);
        }
        changed();
    }
    void reorder(bool front) {
        if (S.sel.empty()) return;
        snapshot();
        std::vector<Obj> picked, rest;
        for (int i = 0; i < (int)S.d.objs.size(); ++i) (isSel(i) ? picked : rest).push_back(S.d.objs[i]);
        S.sel.clear();
        if (front) {
            S.d.objs = rest;
            for (auto& o : picked) {
                S.d.objs.push_back(o);
                S.sel.push_back((int)S.d.objs.size() - 1);
            }
        } else {
            S.d.objs = picked;
            for (int i = 0; i < (int)picked.size(); ++i) S.sel.push_back(i);
            for (auto& o : rest) S.d.objs.push_back(o);
        }
        changed();
    }
    // the palettes apply to the selection as well as to what is drawn next
    template <class F>
    void applySel(F f) {
        if (S.sel.empty()) return;
        snapshot();
        for (int i : S.sel)
            if (i >= 0 && i < (int)S.d.objs.size()) f(S.d.objs[i]);
        changed();
    }
    int snapV(int v) const { return S.snap ? (v + 4) / 8 * 8 : v; }

    void command(int id) {
        mb.close();
        if (id != C_UNDO) endEdits();
        switch (id) {
            case C_INFO:
                alert(1, U"GEM Draw\nDigital Research, 1985-87\n\nA RetroWrite look. Drawings\nare GEM metafiles (.GEM).");
                return;
            case C_KEYS:
                alert(1, U"Pick a tool, then drag on the page.\nPolyline: click the corners, double-\nclick or Enter to "
                         U"end. Text: click, type.\nArrow: click, Shift-click, drag a frame;\ndrag to move, a corner to size.\n"
                         U"Del deletes, arrows nudge (Shift: 8).\nCtrl: Z X C V D A, F front, B back,\n1 / 2 size, S save, Q quit.");
                return;
            case C_NEW:
                askSave([this] {
                    S.d = Drawing();
                    S.path.clear();
                    S.dirty = S.hasUndo = false;
                    S.sel.clear();
                    S.ox = S.oy = 0;
                });
                return;
            case C_OPEN:
                askSave([this] {
                    show(gem::fileSelector(U"Open a drawing (.GEM):", S.dir, L"*.GEM", L"", [this](const std::wstring& p) { openPath(p); }));
                });
                return;
            case C_SAVE:
                if (S.path.empty()) saveAs();
                else saveTo(S.path);
                return;
            case C_SAVEAS: saveAs(); return;
            case C_EXPIMG: exportAs(false); return;
            case C_EXPSVG: exportAs(true); return;
            case C_QUIT: quit(); return;
            case C_UNDO:
                if (S.hasUndo) {
                    std::swap(S.d, S.undo);
                    S.sel.clear();
                    typing = -1;
                    changed();
                }
                return;
            case C_CUT: copySel(); deleteSel(); return;
            case C_COPY: copySel(); return;
            case C_PASTE: pasteObjs(S.clip, 16); return;
            case C_DELETE: deleteSel(); return;
            case C_DUP: {
                copySel();
                std::vector<Obj> v = S.clip;
                pasteObjs(v, 16);
                return;
            }
            case C_SELALL:
                S.sel.clear();
                for (int i = 0; i < (int)S.d.objs.size(); ++i) S.sel.push_back(i);
                S.tool = T_ARROW;
                return;
            case C_FRONT: reorder(true); return;
            case C_BACK: reorder(false); return;
            case C_SNAP: S.snap = !S.snap; A.setOpt("gdraw.snap", S.snap); return;
            case C_GRID: S.grid = !S.grid; A.setOpt("gdraw.grid", S.grid); return;
            case C_NORMAL: S.zoom = 1; clampScroll(); return;
            case C_DOUBLE: S.zoom = 2; clampScroll(); return;
            case C_TNORMAL: case C_TBOLD: case C_TITALIC: case C_TUNDER: {
                int bit = id == C_TBOLD ? gpaint::ST_BOLD : id == C_TITALIC ? gpaint::ST_ITALIC : id == C_TUNDER ? gpaint::ST_UNDER : 0;
                S.tstyle = bit ? S.tstyle ^ bit : 0;
                int st = S.tstyle;
                applySel([st](Obj& o) {
                    if (o.kind == gdraw::K_TEXT) o.style = st;
                });
                return;
            }
        }
    }

    // ---------------------------------------------------------------- drawing the screen
    void toolIcon(Canvas& c, int t, int x, int y, int s, uint32_t col) {
        int q = s / 16;
        auto R = [&](int a, int b, int w, int h) { c.fill(x + a * q, y + b * q, std::max(1, w * q), std::max(1, h * q), col); };
        switch (t) {
            case T_ARROW:
                for (int i = 0; i < 10; ++i) R(4, 2 + i, i / 2 + 1, 1);
                R(7, 10, 2, 4);
                break;
            case T_TEXT: gem::glyph(c, x + (s - 8 * p) / 2, y + (s - 16 * p) / 2, U'A', col, p, true); break;
            case T_LINE:
                for (int i = 0; i < 12; ++i) R(2 + i, 13 - i, 1, 1);
                break;
            case T_POLY:
                for (int i = 0; i < 6; ++i) R(2 + i, 12 - 2 * i, 1, 2);
                for (int i = 0; i < 6; ++i) R(8 + i, 2 + 2 * i, 1, 2);
                break;
            case T_RECT:
                R(2, 4, 12, 1);
                R(2, 12, 12, 1);
                R(2, 4, 1, 9);
                R(13, 4, 1, 9);
                break;
            case T_RRECT:
                R(4, 4, 8, 1);
                R(4, 12, 8, 1);
                R(2, 6, 1, 5);
                R(13, 6, 1, 5);
                R(3, 5, 1, 1);
                R(12, 5, 1, 1);
                R(3, 11, 1, 1);
                R(12, 11, 1, 1);
                break;
            case T_OVAL:
                for (int i = 0; i < 32; ++i) {
                    double a = i * 3.14159265 / 16;
                    R(8 + (int)std::lround(6 * std::cos(a)), 8 + (int)std::lround(4 * std::sin(a)), 1, 1);
                }
                break;
        }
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
            toolIcon(c, t, x + 4 * p, y + 4 * p, 16 * p, on ? W_ : B_);
        }
        for (int r = 0; r <= rows; ++r) c.fill(palX, palY + r * cell, 2 * cell + p, p, B_);
        for (int k = 0; k <= 2; ++k) c.fill(palX + k * cell, palY, p, rows * cell + p, B_);
        // line widths 1 3 5 7, the four line styles, the arrowheads
        rowH = 10 * p;
        int bw = 2 * cell + p;
        lwY = palY + rows * cell + 6 * p;
        auto box = [&](int y0, int n) {
            c.fill(palX, y0, bw, n * rowH + p, W_);
            c.frame(palX, y0, bw, n * rowH + p, B_, p);
        };
        box(lwY, 4);
        for (int i = 0; i < 4; ++i) {
            int y = lwY + i * rowH, w = 2 * i + 1;
            bool on = S.width == w;
            if (on) c.fill(palX + p, y + p, bw - 2 * p, rowH - p, B_);
            c.fill(palX + 6 * p, y + rowH / 2 - w * p / 2, bw - 12 * p, std::max(1, w * p / 2 + p / 2), on ? W_ : B_);
        }
        dsY = lwY + 4 * rowH + 5 * p;
        box(dsY, 4);
        static const int dl[4][4] = {{1, 0, 0, 0}, {6, 3, 0, 0}, {1, 2, 0, 0}, {6, 2, 1, 2}};
        for (int i = 0; i < 4; ++i) {
            int y = dsY + i * rowH;
            bool on = S.dash == i;
            uint32_t col = on ? W_ : B_;
            if (on) c.fill(palX + p, y + p, bw - 2 * p, rowH - p, B_);
            int len = 0;
            for (int k = 0; k < 4; ++k) len += dl[i][k];
            for (int x = 0; x < bw - 12 * p; x += p) {
                int ph = (x / p) % len, acc = 0, ink = 1;
                for (int k = 0; k < 4; ++k) {
                    acc += dl[i][k];
                    if (ph < acc) {
                        ink = k % 2 == 0;
                        break;
                    }
                }
                if (ink) c.fill(palX + 6 * p + x, y + rowH / 2, p, p, col);
            }
        }
        enY = dsY + 4 * rowH + 5 * p;
        box(enY, 4);
        for (int i = 0; i < 4; ++i) {
            int y = enY + i * rowH;
            bool on = S.ends == i;
            uint32_t col = on ? W_ : B_;
            if (on) c.fill(palX + p, y + p, bw - 2 * p, rowH - p, B_);
            int x0 = palX + 8 * p, x1 = palX + bw - 8 * p, ym = y + rowH / 2;
            c.fill(x0, ym, x1 - x0, p, col);
            for (int k = 1; k <= 3; ++k) {
                if (i & gdraw::E_START) {
                    c.fill(x0 + k * p, ym - k * p, p, p, col);
                    c.fill(x0 + k * p, ym + k * p, p, p, col);
                }
                if (i & gdraw::E_END) {
                    c.fill(x1 - (k + 1) * p, ym - k * p, p, p, col);
                    c.fill(x1 - (k + 1) * p, ym + k * p, p, p, col);
                }
            }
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
        int x0 = palX, curW = 56 * p;
        // the current fill, larger: "hollow" is an empty box with an X
        c.fill(x0, patY, curW, patH, W_);
        if (S.fill >= 0) drawPattern(c, x0 + p, patY + p, curW - 2 * p, patH - 2 * p, S.fill);
        else gem::text(c, x0 + (curW - 6 * cw) / 2, patY, U"hollow", B_, curW);
        c.frame(x0, patY, curW, patH, B_, p);
        patX = x0 + curW + 8 * p;
        int n = gpaint::NPAT + 1;  // hollow, then the patterns
        patW = std::min(24 * p, (W - patX - 4 * p) / n);
        patN = n;
        if (patW < 6 * p) {
            patW = 6 * p;
            patN = std::max(1, (W - patX - 4 * p) / patW);
        }
        for (int i = 0; i < patN; ++i) {
            int x = patX + i * patW, pat = i - 1;
            c.fill(x, patY, patW, patH, W_);
            if (pat >= 0) drawPattern(c, x + p, patY + p, patW - p, patH - 2 * p, pat);
            else {  // hollow: a cross
                for (int k = 0; k < patH - 2 * p; k += p) {
                    int xx = x + p + k * (patW - 2 * p) / std::max(1, patH - 2 * p);
                    c.fill(xx, patY + p + k, p, p, B_);
                    c.fill(xx, patY + patH - 2 * p - k, p, p, B_);
                }
            }
            c.frame(x, patY, patW + p, patH, B_, p);
            if (pat == S.fill) c.frame(x + p, patY + p, patW - p, patH - 2 * p, B_, p);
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
        c.fill(x + p, y + p, bw - p, titleH - p, W_);
        c.fill(x + bw, y, p, titleH, B_);
        gem::glyph(c, x + p + cw / 2 + p, y + 2 * p, U'\x25A0', B_, p);
        c.fill(x + winW - bw, y + p, bw - p, titleH - p, W_);
        c.fill(x + winW - bw - p, y, p, titleH, B_);
        gem::glyph(c, x + winW - bw + cw / 2 + p, y + 2 * p, U'\x25C6', B_, p);
        std::u32string t = U" " + (S.path.empty() ? drawName() : fromW(S.path)) + (S.dirty ? U" *" : U"") + U" ";
        int maxT = winW - 2 * bw - 4 * cw;
        if ((int)t.size() * cw > maxT) t = U" ..." + t.substr(t.size() - std::max(4, maxT / cw - 4));
        int tw = (int)t.size() * cw;
        c.fill(x + (winW - tw) / 2, y + p, tw, titleH - p, W_);
        gem::text(c, x + (winW - tw) / 2, y + 2 * p, t, B_);
        // the info line
        int iy = y + titleH + p;
        std::u32string info = U8(kToolNames[S.tool]);
        if (hoverX >= 0) info += U"   x " + itou(hoverX) + U"  y " + itou(hoverY);
        info += U"   " + itou((long long)S.d.objs.size()) + U" objects";
        if (!S.sel.empty()) info += U", " + itou((long long)S.sel.size()) + U" selected";
        if (S.zoom > 1) info += U"   DOUBLE SIZE";
        gem::text(c, x + cw, iy, info, B_, winW - 2 * cw);
        c.fill(x, iy + chh, winW, p, B_);
        sbw = cw + 4 * p;
        wx = x + p;
        wy = iy + chh + p;
        ww = winW - 2 * p - sbw;
        wh = y + winH - p - wy - sbw;
        vsx = x + winW - p - sbw;
        hsy = wy + wh;
        clampScroll();
        drawPage(c);
        drawScrolls(c);
    }
    int scale() const { return S.zoom * p; }
    void clampScroll() {
        int z = std::max(1, scale());
        int vw = ww / z, vh = wh / z;
        S.ox = std::clamp(S.ox, 0, std::max(0, S.d.w - vw));
        S.oy = std::clamp(S.oy, 0, std::max(0, S.d.h - vh));
    }
    void drawPage(Canvas& c) {
        int z = scale();
        gdraw::render(S.d, page);
        if (haveRubber) gdraw::render(rubber, page);
        int vw = std::min(S.d.w - S.ox, (ww + z - 1) / z), vh = std::min(S.d.h - S.oy, (wh + z - 1) / z);
        gem::dither(c, wx, wy, ww, wh, W_, B_);
        if (vw <= 0 || vh <= 0) return;
        std::vector<uint32_t> buf((size_t)vw * vh);
        for (int j = 0; j < vh; ++j)
            for (int i = 0; i < vw; ++i) {
                int X = S.ox + i, Y = S.oy + j;
                bool b = page.get(X, Y);
                uint32_t col = b ? B_ : W_;
                if (!b && S.grid && X % 16 == 0 && Y % 16 == 0) col = 0x808080;
                buf[(size_t)j * vw + i] = col;
            }
        c.clip(wx, wy, ww, wh);
        c.image(wx, wy, vw * z, vh * z, buf.data(), vw, vh);
        // the selection: four black handles round each object
        auto sx = [&](int v) { return wx + (v - S.ox) * z; };
        auto sy = [&](int v) { return wy + (v - S.oy) * z; };
        int hs = 5 * p;
        for (int i : S.sel) {
            if (i < 0 || i >= (int)S.d.objs.size()) continue;
            Box b = gdraw::bbox(S.d.objs[i]);
            for (int k = 0; k < 4; ++k) {
                int hx = sx(k == 0 || k == 3 ? b.x0 : b.x1 + 1), hy = sy(k < 2 ? b.y0 : b.y1 + 1);
                c.fill(hx - hs / 2, hy - hs / 2, hs, hs, B_);
                c.frame(hx - hs / 2 - p, hy - hs / 2 - p, hs + 2 * p, hs + 2 * p, W_, p);
            }
        }
        // the marquee
        if (mode == 3) {
            int x0 = sx(std::min(bx0, bx1)), y0 = sy(std::min(by0, by1)), x1 = sx(std::max(bx0, bx1)), y1 = sy(std::max(by0, by1));
            for (int xx = x0; xx < x1; xx += 4 * p) {
                c.fill(xx, y0, 2 * p, p, B_);
                c.fill(xx, y1, 2 * p, p, B_);
            }
            for (int yy = y0; yy < y1; yy += 4 * p) {
                c.fill(x0, yy, p, 2 * p, B_);
                c.fill(x1, yy, p, 2 * p, B_);
            }
        }
        // the text caret
        if (typing >= 0 && typing < (int)S.d.objs.size() && c.caretOn) {
            const Obj& o = S.d.objs[typing];
            int lines = 0, col = 0;
            for (char32_t ch : o.text) {
                if (ch == U'\n') {
                    ++lines;
                    col = 0;
                } else
                    ++col;
            }
            int adv = (o.style & gpaint::ST_BOLD) ? 9 : 8;
            c.fill(sx(o.p[0].x + col * adv), sy(o.p[0].y + lines * 16), std::max(p, z), 16 * z, 0x808080);
        }
        c.unclip();
    }
    void drawScrolls(Canvas& c) {
        int z = scale();
        c.fill(vsx, wy, p, wh, B_);
        c.fill(vsx + p, wy, sbw - p, wh, W_);
        gem::glyph(c, vsx + p + (sbw - p - cw) / 2, wy, U'\x2191', B_, p);
        gem::glyph(c, vsx + p + (sbw - p - cw) / 2, wy + wh - chh, U'\x2193', B_, p);
        int tTop = wy + chh, tH = wh - 2 * chh;
        gem::dither(c, vsx + p, tTop, sbw - p, tH, W_, B_);
        int vh = wh / z;
        if (S.d.h > 0 && tH > 0) {
            int sh = std::max(chh / 2, tH * std::min(vh, S.d.h) / S.d.h);
            int sy = tTop + (S.d.h > vh ? (tH - sh) * S.oy / std::max(1, S.d.h - vh) : 0);
            c.fill(vsx + p, sy, sbw - p, sh, W_);
            c.frame(vsx + p, sy, sbw - p, sh, B_, p);
        }
        c.fill(wx, hsy, ww, p, B_);
        c.fill(wx, hsy + p, ww, sbw - p, W_);
        gem::glyph(c, wx, hsy + p + (sbw - p - chh) / 2, U'\x2190', B_, p);
        gem::glyph(c, wx + ww - cw, hsy + p + (sbw - p - chh) / 2, U'\x2192', B_, p);
        int tLeft = wx + cw, tW = ww - 2 * cw;
        gem::dither(c, tLeft, hsy + p, tW, sbw - p, W_, B_);
        int vw = ww / z;
        if (S.d.w > 0 && tW > 0) {
            int sw = std::max(cw, tW * std::min(vw, S.d.w) / S.d.w);
            int sx = tLeft + (S.d.w > vw ? (tW - sw) * S.ox / std::max(1, S.d.w - vw) : 0);
            c.fill(sx, hsy + p, sw, sbw - p, W_);
            c.frame(sx, hsy + p, sw, sbw - p, B_, p);
        }
        c.fill(vsx, hsy, sbw + p, sbw, W_);
        c.frame(vsx, hsy, sbw + p, sbw, B_, p);
    }

    // ---------------------------------------------------------------- keys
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
                case 'D': c = C_DUP; break;
                case 'A': c = C_SELALL; break;
                case 'F': c = C_FRONT; break;
                case 'B': c = C_BACK; break;
                case '1': c = C_NORMAL; break;
                case '2': c = C_DOUBLE; break;
            }
            if (c) {
                eat = true;
                command(c);
            }
            return;
        }
        if (typing >= 0 && typing < (int)S.d.objs.size()) {
            Obj& o = S.d.objs[typing];
            switch (k.vk) {
                case VK_RETURN: eat = true; o.text += U'\n'; changed(); return;
                case VK_BACK:
                    eat = true;
                    if (!o.text.empty()) o.text.pop_back();
                    changed();
                    return;
                case VK_ESCAPE: eat = true; endEdits(); return;
            }
            return;
        }
        if (polyOn) {
            if (k.vk == VK_RETURN) {
                eat = true;
                finishPoly();
            } else if (k.vk == VK_ESCAPE) {
                eat = true;
                polyOn = haveRubber = false;
            } else if (k.vk == VK_BACK && haveRubber && rubber.p.size() > 2) {
                eat = true;
                rubber.p.erase(rubber.p.end() - 2);
            }
            return;
        }
        if (k.shift && k.vk == VK_INSERT) { command(C_PASTE); return; }
        if (k.shift && k.vk == VK_DELETE) { command(C_CUT); return; }
        int step = k.shift ? 8 : 1, dx = 0, dy = 0;
        switch (k.vk) {
            case VK_LEFT: dx = -step; break;
            case VK_RIGHT: dx = step; break;
            case VK_UP: dy = -step; break;
            case VK_DOWN: dy = step; break;
            case VK_PRIOR: S.oy -= wh / std::max(1, scale()); clampScroll(); return;
            case VK_NEXT: S.oy += wh / std::max(1, scale()); clampScroll(); return;
            case VK_HOME: S.ox = S.oy = 0; return;
            case VK_DELETE: case VK_BACK: eat = true; command(C_DELETE); return;
            case VK_ESCAPE: eat = true; S.sel.clear(); return;
            case VK_F1: command(C_KEYS); return;
        }
        if (dx || dy) {
            if (!S.sel.empty()) {
                snapshot();
                for (int i : S.sel)
                    if (i >= 0 && i < (int)S.d.objs.size()) gdraw::move(S.d.objs[i], dx, dy);
                changed();
            } else {
                S.ox += dx * 8;
                S.oy += dy * 8;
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
        if (typing >= 0 && typing < (int)S.d.objs.size()) {
            S.d.objs[typing].text += ch;
            changed();
        }
    }

    // ---------------------------------------------------------------- the mouse
    bool toPage(int x, int y, int& bx, int& by) const {
        int z = std::max(1, scale());
        bx = S.ox + (int)std::floor((double)(x - wx) / z);
        by = S.oy + (int)std::floor((double)(y - wy) / z);
        return x >= wx && y >= wy && x < wx + ww && y < wy + wh;
    }
    int handleAt(int bx, int by) const {
        if (S.sel.size() != 1) return -1;
        int i = S.sel[0];
        if (i < 0 || i >= (int)S.d.objs.size() || S.d.objs[i].kind == gdraw::K_TEXT) return -1;
        Box b = gdraw::bbox(S.d.objs[i]);
        int tol = 4 / S.zoom + 1;
        int xs[4] = {b.x0, b.x1 + 1, b.x1 + 1, b.x0}, ys[4] = {b.y0, b.y0, b.y1 + 1, b.y1 + 1};
        for (int k = 0; k < 4; ++k)
            if (std::abs(bx - xs[k]) <= tol && std::abs(by - ys[k]) <= tol) return k;
        return -1;
    }
    void newObj(int kind, int x, int y) {
        rubber = Obj();
        rubber.kind = kind;
        rubber.width = S.width;
        rubber.dash = S.dash;
        rubber.ends = (kind == gdraw::K_LINE || kind == gdraw::K_POLY) ? S.ends : 0;
        rubber.filled = S.fill >= 0 && kind != gdraw::K_LINE && kind != gdraw::K_POLY;
        rubber.fill = S.fill >= 0 ? S.fill : gpaint::PAT_BLACK;
        rubber.p = {{x, y}, {x, y}};
        haveRubber = true;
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
        int bx = 0, by = 0;
        bool inPage = toPage(x, y, bx, by);
        if (ev == ME_MOVE) {
            if (inPage) {
                hoverX = bx;
                hoverY = by;
            } else
                hoverX = hoverY = -1;
        }
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (ev == ME_DOWN || ev == ME_DBL) {
            // the palettes
            int rows = (T_COUNT + 1) / 2, bw = 2 * cell + p;
            if (x >= palX && x < palX + 2 * cell && y >= palY && y < palY + rows * cell) {
                int t = ((y - palY) / cell) * 2 + (x - palX) / cell;
                if (t < T_COUNT) {
                    endEdits();
                    S.tool = t;
                    if (t != T_ARROW) S.sel.clear();
                }
                return;
            }
            auto row = [&](int y0) { return (y >= y0 && y < y0 + 4 * rowH && x >= palX && x < palX + bw) ? (y - y0) / rowH : -1; };
            if (int r = row(lwY); r >= 0) {
                S.width = 2 * r + 1;
                int w = S.width;
                applySel([w](Obj& o) {
                    if (o.kind != gdraw::K_TEXT) o.width = w;
                });
                return;
            }
            if (int r = row(dsY); r >= 0) {
                S.dash = r;
                applySel([r](Obj& o) {
                    if (o.kind != gdraw::K_TEXT) o.dash = r;
                });
                return;
            }
            if (int r = row(enY); r >= 0) {
                S.ends = r;
                applySel([r](Obj& o) {
                    if (o.kind == gdraw::K_LINE || o.kind == gdraw::K_POLY) o.ends = r;
                });
                return;
            }
            if (y >= patY && y < patY + patH && x >= patX && x < patX + patN * patW) {
                int f = (x - patX) / patW - 1;
                S.fill = f;
                applySel([f](Obj& o) {
                    if (o.kind == gdraw::K_RECT || o.kind == gdraw::K_RRECT || o.kind == gdraw::K_OVAL) {
                        o.filled = f >= 0;
                        if (f >= 0) o.fill = f;
                    }
                });
                return;
            }
            // the window's scroll bars
            if (x >= vsx && x < vsx + sbw && y >= wy && y < wy + wh) {
                if (y < wy + chh) S.oy -= 16;
                else if (y >= wy + wh - chh) S.oy += 16;
                else {
                    mode = 5;
                    down = true;
                    dragScroll(x, y);
                }
                clampScroll();
                return;
            }
            if (y >= hsy && y < hsy + sbw && x >= wx && x < wx + ww) {
                if (x < wx + cw) S.ox -= 16;
                else if (x >= wx + ww - cw) S.ox += 16;
                else {
                    mode = 6;
                    down = true;
                    dragScroll(x, y);
                }
                clampScroll();
                return;
            }
            if (!inPage) return;
            down = true;
            moved = false;
            bx0 = bx1 = bx;
            by0 = by1 = by;
            int sx = snapV(bx), sy = snapV(by);
            switch (S.tool) {
                case T_ARROW: {
                    endEdits();
                    if ((handle = handleAt(bx, by)) >= 0) {
                        mode = 4;
                        before = {S.d.objs[S.sel[0]]};
                        sizeFrom = gdraw::bbox(S.d.objs[S.sel[0]]);
                        sizeFrom.x1 += 1;
                        sizeFrom.y1 += 1;
                        return;
                    }
                    int h = gdraw::hitTop(S.d, bx, by, std::max(1, 3 / S.zoom));
                    if (h < 0) {
                        if (!shift) S.sel.clear();
                        mode = 3;
                        return;
                    }
                    if (ev == ME_DBL && S.d.objs[h].kind == gdraw::K_TEXT) {  // double-click a text to type into it
                        S.sel = {h};
                        snapshot();
                        typing = h;
                        down = false;
                        return;
                    }
                    if (shift) {
                        if (isSel(h)) S.sel.erase(std::find(S.sel.begin(), S.sel.end(), h));
                        else S.sel.push_back(h);
                    } else if (!isSel(h))
                        S.sel = {h};
                    mode = 2;
                    before.clear();
                    for (int i : S.sel) before.push_back(S.d.objs[i]);
                    return;
                }
                case T_TEXT: {
                    endEdits();
                    snapshot();
                    Obj o;
                    o.kind = gdraw::K_TEXT;
                    o.p = {{sx, sy}};
                    o.style = S.tstyle;
                    S.d.objs.push_back(o);
                    typing = (int)S.d.objs.size() - 1;
                    S.sel = {typing};
                    down = false;
                    return;
                }
                case T_POLY:
                    if (!polyOn) {
                        polyOn = true;
                        newObj(gdraw::K_POLY, sx, sy);
                    } else if (ev == ME_DBL) {
                        finishPoly();
                    } else {
                        rubber.p.back() = {sx, sy};
                        rubber.p.push_back({sx, sy});
                    }
                    down = false;
                    return;
                default: {
                    static const int kinds[T_COUNT] = {0, 0, gdraw::K_LINE, gdraw::K_POLY, gdraw::K_RECT, gdraw::K_RRECT, gdraw::K_OVAL};
                    newObj(kinds[S.tool], sx, sy);
                    mode = 1;
                    return;
                }
            }
        }
        if (ev == ME_MOVE) {
            if (polyOn && haveRubber && inPage) rubber.p.back() = {snapV(bx), snapV(by)};
            if (!down) return;
            if (mode == 5 || mode == 6) {
                dragScroll(x, y);
                return;
            }
            bx1 = bx;
            by1 = by;
            if (std::abs(bx1 - bx0) + std::abs(by1 - by0) > 1) moved = true;
            if (mode == 1) {
                int ex = snapV(bx), ey = snapV(by);
                if (shift && rubber.kind != gdraw::K_LINE) {  // squares and circles
                    int m = std::max(std::abs(ex - rubber.p[0].x), std::abs(ey - rubber.p[0].y));
                    ex = rubber.p[0].x + (ex < rubber.p[0].x ? -m : m);
                    ey = rubber.p[0].y + (ey < rubber.p[0].y ? -m : m);
                } else if (shift) {  // lines at 45-degree steps
                    int dx = ex - rubber.p[0].x, dy = ey - rubber.p[0].y;
                    if (std::abs(dx) > 2 * std::abs(dy)) ey = rubber.p[0].y;
                    else if (std::abs(dy) > 2 * std::abs(dx)) ex = rubber.p[0].x;
                    else {
                        int m = std::max(std::abs(dx), std::abs(dy));
                        ex = rubber.p[0].x + (dx < 0 ? -m : m);
                        ey = rubber.p[0].y + (dy < 0 ? -m : m);
                    }
                }
                rubber.p[1] = {ex, ey};
            } else if (mode == 2 && moved) {
                int dx = snapV(bx1 - bx0), dy = snapV(by1 - by0);
                for (size_t k = 0; k < S.sel.size() && k < before.size(); ++k) {
                    S.d.objs[S.sel[k]] = before[k];
                    gdraw::move(S.d.objs[S.sel[k]], dx, dy);
                }
            } else if (mode == 4 && !S.sel.empty()) {
                Box t = sizeFrom;
                int ex = snapV(bx), ey = snapV(by);
                if (handle == 0 || handle == 3) t.x0 = ex;
                else t.x1 = ex;
                if (handle < 2) t.y0 = ey;
                else t.y1 = ey;
                if (t.x1 - t.x0 < 2) (handle == 0 || handle == 3) ? t.x0 = t.x1 - 2 : t.x1 = t.x0 + 2;
                if (t.y1 - t.y0 < 2) (handle < 2) ? t.y0 = t.y1 - 2 : t.y1 = t.y0 + 2;
                Obj o = before[0];
                Box f = sizeFrom;
                gdraw::scaleTo(o, f, t);
                S.d.objs[S.sel[0]] = o;
            }
            return;
        }
        if (ev == ME_UP) {
            if (!down) return;
            down = false;
            int m = mode;
            mode = 0;
            if (m == 1) {
                haveRubber = false;
                if (!moved || (rubber.p[0].x == rubber.p[1].x && rubber.p[0].y == rubber.p[1].y)) return;
                snapshot();
                S.d.objs.push_back(rubber);
                S.sel = {(int)S.d.objs.size() - 1};
                changed();
            } else if (m == 2 && moved) {
                // the move becomes one undo step: the drawing as it was before the drag
                Drawing now = S.d;
                for (size_t k = 0; k < S.sel.size() && k < before.size(); ++k) S.d.objs[S.sel[k]] = before[k];
                snapshot();
                S.d = now;
                changed();
            } else if (m == 4 && moved) {
                Drawing now = S.d;
                S.d.objs[S.sel[0]] = before[0];
                snapshot();
                S.d = now;
                changed();
            } else if (m == 3) {
                Box r = {std::min(bx0, bx1), std::min(by0, by1), std::max(bx0, bx1), std::max(by0, by1)};
                for (int i = 0; i < (int)S.d.objs.size(); ++i) {
                    Box b = gdraw::bbox(S.d.objs[i]);
                    if (b.x0 >= r.x0 && b.x1 <= r.x1 && b.y0 >= r.y0 && b.y1 <= r.y1 && !isSel(i)) S.sel.push_back(i);
                }
            }
        }
    }
    void dragScroll(int x, int y) {
        int z = std::max(1, scale());
        if (mode == 5) {
            int tTop = wy + chh, tH = std::max(1, wh - 2 * chh);
            S.oy = (int)((long long)(y - tTop) * std::max(0, S.d.h - wh / z) / tH);
        } else {
            int tLeft = wx + cw, tW = std::max(1, ww - 2 * cw);
            S.ox = (int)((long long)(x - tLeft) * std::max(0, S.d.w - ww / z) / tW);
        }
        clampScroll();
    }
};

}  // namespace

Theme* makeGemDrawTheme(App& a) { return new GemDraw(a); }
