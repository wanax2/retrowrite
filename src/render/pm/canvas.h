// canvas.h - the drawing surface of graphical (OS/2 Presentation Manager style) looks.
//
// A look whose family is LF_OS2 implements Theme::paint(Canvas&) instead of draw(Screen&). The
// canvas covers the whole client area in device pixels; `scale` is the zoom the user chose
// (Ctrl-Shift-+/-, 1.0 = OS/2's own 96-dpi sizes), and fonts are created already scaled, so a
// look lays out with font metrics and multiplies its own fixed sizes (borders, buttons) by S(n).
// Colours are 0xRRGGBB. Mouse coordinates for these looks are device pixels too.
#pragma once
#include <cstdint>
#include <string>

enum : uint32_t {  // the OS/2 2.x / Warp default system colours
    PM_WHITE = 0xFFFFFF, PM_BLACK = 0x000000, PM_PALEGRAY = 0xCCCCCC, PM_GRAY = 0x808080, PM_DARKGRAY = 0x404040,
    PM_DESKTOP = 0x408080,       // teal desktop of OS/2 2.1
    PM_ACTIVETITLE = 0x000080,   // dark blue active title bar, white text
    PM_INACTIVETITLE = 0x808080,
    PM_MENU = 0xCCCCCC, PM_MENUHILITE = 0x000080,
    PM_WINDOW = 0xFFFFFF, PM_WINDOWTEXT = 0x000000,
    PM_SELECTION = 0x000080, PM_SELECTIONTEXT = 0xFFFFFF,
    PM_BUTTON = 0xCCCCCC,
};

// logical fonts every canvas provides (more with createFont)
enum CanvasFont {
    PMF_SYSTEM = 0,    // "System Proportional" 10: menus, title bars, dialogs (bold-ish sans)
    PMF_SYSTEM_BOLD,
    PMF_MONO,          // "System Monospaced" 10: the System Editor, code
    PMF_TEXT,          // document text (Times New Roman look) 12
    PMF_SMALL,         // "Helv" 8: status lines, rulers
    PMF_BUILTIN_COUNT
};

class Canvas {
public:
    virtual ~Canvas() {}
    int w = 0, h = 0;          // device pixels
    double scale = 1.0;        // zoom
    bool caretOn = true;       // the blink phase for the look's own text cursor
    int S(double n) const { return (int)(n * scale + 0.5); }

    virtual void fill(int x, int y, int cw, int ch, uint32_t rgb) = 0;
    virtual void line(int x0, int y0, int x1, int y1, uint32_t rgb) = 0;  // 1 device pixel, inclusive
    virtual void clip(int x, int y, int cw, int ch) = 0;                  // until unclip()
    virtual void unclip() = 0;

    // text: top-left at (x, y); returns the advance in pixels. maxw > 0 cuts off what doesn't fit.
    virtual int text(int x, int y, const std::u32string& s, int font, uint32_t rgb, int maxw = -1) = 0;
    virtual int textWidth(const std::u32string& s, int font) = 0;
    virtual int fontHeight(int font) = 0;   // line height
    virtual int fontAscent(int font) = 0;
    // a font of the canvas's family: face like "Times New Roman"; size in points before zoom
    virtual int createFont(const wchar_t* face, double points, bool bold, bool italic, bool underline) = 0;

    // a picture: px holds pw x ph pixels (0x00RRGGBB, rows top-down), drawn scaled into
    // (x, y, dw, dh). The default goes pixel by pixel through fill; a host can do better.
    virtual void image(int x, int y, int dw, int dh, const uint32_t* px, int pw, int ph) {
        if (dw <= 0 || dh <= 0 || pw <= 0 || ph <= 0) return;
        for (int j = 0; j < dh; ++j) {
            const uint32_t* row = px + (size_t)((long long)j * ph / dh) * pw;
            for (int i = 0; i < dw; ++i) fill(x + i, y + j, 1, 1, row[(long long)i * pw / dw]);
        }
    }

    // helpers built on the primitives
    void frame(int x, int y, int cw, int ch, uint32_t rgb, int t = 1) {
        fill(x, y, cw, t, rgb);
        fill(x, y + ch - t, cw, t, rgb);
        fill(x, y, t, ch, rgb);
        fill(x + cw - t, y, t, ch, rgb);
    }
    // PM 3-D edge: light top/left, dark bottom/right (raised) or the reverse (sunken)
    void bevel(int x, int y, int cw, int ch, bool raised, int depth = 1) {
        uint32_t lt = raised ? PM_WHITE : PM_GRAY, dk = raised ? PM_GRAY : PM_WHITE;
        for (int i = 0; i < depth; ++i) {
            fill(x + i, y + i, cw - 2 * i, 1, lt);
            fill(x + i, y + i, 1, ch - 2 * i, lt);
            fill(x + i, y + ch - 1 - i, cw - 2 * i, 1, dk);
            fill(x + cw - 1 - i, y + i, 1, ch - 2 * i, dk);
        }
    }
    int textCentered(int x, int y, int cw, const std::u32string& s, int font, uint32_t rgb) {
        int tw = textWidth(s, font);
        return text(x + (cw - tw) / 2, y, s, font, rgb);
    }
};
