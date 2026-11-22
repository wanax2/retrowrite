// gem.h - Digital Research GEM (1985-) style screen pieces drawn on a Canvas: the 8x16 system
// font, the menu bar and its drop-downs, dialog boxes (labels, editable text with the "____"
// template, exit buttons with the thick default border, inverted on/off and radio boxes,
// scrolling lists), alerts with their ! ? and STOP icons, and the ITEM SELECTOR for files.
// Black and white, as GEM looked on most PCs. Sizes are in character cells of the system font
// (8 x 16 pixels, times the canvas zoom).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "canvas.h"
#include "input.h"

namespace gem {

const uint32_t WHITE = 0xFFFFFF, BLACK = 0x000000, GRAY = 0xAAAAAA, DGRAY = 0x555555;

int px(Canvas& c);                 // pixels per font pixel (the zoom, at least 1)
int cw(Canvas& c);                 // a character cell
int ch(Canvas& c);
// the system font; returns the width drawn
int text(Canvas& c, int x, int y, const std::u32string& s, uint32_t fg, int maxw = -1, bool bold = false);
int textW(Canvas& c, const std::u32string& s);
// the VGA 8x16 glyphs at any pixel size (pixel = device pixels per font pixel); one character
void glyph(Canvas& c, int x, int y, char32_t ch, uint32_t fg, int pixel, bool bold = false, bool italic = false);
void dither(Canvas& c, int x, int y, int w, int h, uint32_t a, uint32_t b);   // GEM's grey: a 50% pattern
void shadowBox(Canvas& c, int x, int y, int w, int h);                       // white, black edge, shadow

// ---------------------------------------------------------------- menus
struct MenuItem {
    std::u32string label;          // "Open Chapter..."
    int id = 0;
    std::u32string key;            // "^O"
    bool sep = false, disabled = false, checked = false;
};
struct Menu {
    std::u32string title;
    std::vector<MenuItem> items;
};
class MenuBar {
public:
    std::vector<Menu> menus;
    std::function<void(int)> onOpen;   // before a drop-down shows (update checks / disabled)
    int height(Canvas& c) { return ch(c) + 2 * px(c); }
    void draw(Canvas& c, int y, int w);        // the bar; call drawDrop last
    void drawDrop(Canvas& c);
    bool active() const { return open >= 0; }
    void close() { open = -1; }
    int key(const Key& k);                     // >0 command, -1 used, 0 not ours
    int mouse(int x, int y, MouseEv ev);       // same
    void openMenu(int i);
    int open = -1, sel = -1;

private:
    std::vector<std::pair<int, int>> titles;   // x, width
    int barY = 0, barH = 0;
    int dx = 0, dy = 0, dw = 0, rowH = 0;
};

// ---------------------------------------------------------------- dialogs
struct Ctl {
    enum Kind { LABEL, ENTRY, BUTTON, CHECK, RADIO, LIST, BOX } kind = LABEL;
    int id = 0;
    int x = 0, y = 0, w = 0, h = 1;   // character cells from the dialog's corner (LIST: h rows)
    std::u32string text;
    bool def = false, cancel = false; // BUTTON: Enter / Esc
    bool on = false;                  // CHECK, RADIO
    bool bold = false;                // LABEL
    int group = 0;                    // RADIO
    std::vector<std::u32string> items;// LIST
    int sel = 0, top = 0;             // LIST
    int cur = 0;                      // ENTRY caret
    int maxLen = 80;                  // ENTRY
    int enterId = 0;                  // ENTRY: Enter there sends this command instead of the default button
    bool focusable() const { return kind == ENTRY || kind == LIST; }
};
class Dialog {
public:
    std::u32string title;
    int w = 40, h = 10;               // character cells
    std::vector<Ctl> ctls;
    int focus = -1;
    bool done = false;
    int result = 0;
    // a button pressed: done is already set; set it back to false to keep the dialog up
    std::function<void(Dialog&, int)> onCommand;
    std::function<void(Dialog&, int)> onChange;   // a list moved, an entry changed, a box toggled
    std::function<void(Dialog&, int)> onDouble;   // a list item double-clicked

    Ctl& add(const Ctl& c);
    Ctl* byId(int id);
    std::u32string textOf(int id);
    void setText(int id, const std::u32string& t);
    bool isOn(int id);
    int radio(int group);              // the id that is on in a group (0 if none)
    void draw(Canvas& c);              // centred
    bool key(const Key& k);
    bool chr(char32_t c);
    bool mouse(int x, int y, MouseEv ev);
    void focusFirst();
    void press(int id);                // as if the button were clicked

private:
    int ox = 0, oy = 0, cx = 8, cy = 16;
    int pressing = -1;
    void moveFocus(int dir);
    void setOn(Ctl& c);
    void listScroll(Ctl& l);
};

// helpers to build dialogs
Ctl label(int x, int y, const std::u32string& t, bool bold = false);
Ctl entry(int id, int x, int y, int w, const std::u32string& t, int maxLen = 80);
Ctl button(int id, int x, int y, int w, const std::u32string& t, bool def = false, bool cancel = false);
Ctl check(int id, int x, int y, int w, const std::u32string& t, bool on);
Ctl radio(int id, int group, int x, int y, int w, const std::u32string& t, bool on);
Ctl list(int id, int x, int y, int w, int rows, const std::vector<std::u32string>& items, int sel = 0);

// an alert: icon 1 "!", 2 "?", 3 STOP; text lines split on '\n'; done(button index, -1 = Esc)
std::unique_ptr<Dialog> alert(int icon, const std::u32string& text, const std::vector<std::u32string>& buttons,
                              std::function<void(int)> done);
// the ITEM SELECTOR: dir is where to start, pattern like L"*.CHP"; done(full path) on OK
std::unique_ptr<Dialog> fileSelector(const std::u32string& title, const std::wstring& dir, const std::wstring& pattern,
                                     const std::wstring& name, std::function<void(const std::wstring&)> done);

}  // namespace gem
