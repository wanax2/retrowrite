// pmui.h - OS/2 Presentation Manager style controls drawn on a Canvas: the frame window, the
// menu bar with pull-downs, scroll bars, and modal dialogs (static text, entry fields, list boxes,
// check boxes, push buttons) plus message boxes. Shared by every OS/2 look.
//
// Sizes are given at scale 1 (OS/2's 96-dpi pixels) and scaled with Canvas::S(). Keys and mouse
// follow input.h; each handler returns whether it used the event.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "canvas.h"
#include "input.h"

// the look of the controls: OS/2 Presentation Manager, or Windows 3.1 (white menus, a black
// sizing border, the system menu's "spacebar", arrow minimize / maximize buttons). A look sets it
// at the start of its paint (the Windows looks restore PMS_OS2 when they are left).
enum PmStyle { PMS_OS2 = 0, PMS_WIN31 = 1 };
extern int pmStyle;

struct PmRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool in(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// ---------------------------------------------------------------- frame window
struct PmFrame {
    PmRect sysMenu, minBtn, maxBtn, title, client;
};
// a sizeable frame window filling r: border, title bar with system menu and min/max buttons;
// returns the parts (client = what is left for the menu bar and the window's contents)
PmFrame pmDrawFrame(Canvas& c, PmRect r, const std::u32string& title, bool active = true);

// ---------------------------------------------------------------- menus
struct PmMenuItem {
    std::u32string label;   // "~Open..." (~ marks the mnemonic); empty + sep = separator line
    int id = 0;             // command (> 0)
    std::u32string accel;   // "Ctrl+Ins" shown on the right
    bool sep = false, checked = false, disabled = false;
};
struct PmMenu {
    std::u32string label;   // "~File"
    std::vector<PmMenuItem> items;
    int id = 0;             // a menu without items (1-2-3/G's Copy, Move, Quit): choosing it is this command
};

class PmMenuBar {
public:
    std::vector<PmMenu> menus;
    std::function<void(int menu)> onOpen;  // refresh checks / disabled states before showing

    int height(Canvas& c);
    // the bar in `bar` and, when open, its pull-down (call last: it covers the window's contents)
    void draw(Canvas& c, PmRect bar);
    bool isActive() const { return open >= 0 || focus; }
    void close() {
        open = -1;
        focus = false;
    }
    // >0: a command was chosen; -1: the key was used; 0: not ours
    int key(const Key& k);
    int altLetter(int vk);            // Alt+letter: opens the menu with that mnemonic (an item-less menu: its id)
    int mouse(int x, int y, MouseEv ev);

    int open = -1, sel = 0;
    bool focus = false;               // F10: the bar is selected, no pull-down yet

private:
    std::vector<PmRect> barRects;
    PmRect pull;
    std::vector<PmRect> itemRects;
    int step(int dir);
    int choose();
};

// ---------------------------------------------------------------- scroll bars
struct PmScroll {
    bool vertical = true;
    int pos = 0, range = 1, page = 1;  // range = number of positions (lines / columns)
    PmRect r;
};
void pmDrawScroll(Canvas& c, PmScroll& s);
// where a click lands: -2 line back, -1 page back, 0 nothing, 1 page on, 2 line on, 3 thumb
int pmScrollHit(Canvas& c, const PmScroll& s, int x, int y);

// ---------------------------------------------------------------- dialogs
struct PmCtl {
    enum Kind { STATIC, ENTRY, LIST, BUTTON, CHECK, GROUP } kind = STATIC;
    int id = 0;
    PmRect r;                     // in dialog units: pixels at scale 1, from the dialog's client corner
    std::u32string text;
    bool isDefault = false;       // Enter presses it
    bool isCancel = false;        // Esc presses it
    bool checked = false;
    std::vector<std::u32string> items;  // LIST
    int sel = 0, top = 0;         // LIST
    int cur = 0;                  // ENTRY caret
    bool focusable() const { return kind == ENTRY || kind == LIST || kind == BUTTON || kind == CHECK; }
};

class PmDialog {
public:
    std::u32string title;
    int w = 300, h = 150;         // client size at scale 1
    std::vector<PmCtl> ctls;
    int focus = -1;
    bool done = false;
    // a button pressed (or Enter in a list / on the default button): its id; set done to close
    std::function<void(PmDialog& d, int id)> onCommand;
    std::function<void(PmDialog& d, int id)> onChange;  // list selection moved / entry edited

    PmCtl& add(PmCtl c);
    PmCtl* byId(int id);
    void draw(Canvas& c);         // centred on the canvas
    bool key(const Key& k);
    bool ch(char32_t c);
    bool mouse(int x, int y, MouseEv ev);
    void focusFirst();
    void focusOn(int index);      // an entry field focused this way has its text selected (typing replaces it)

private:
    int ox = 0, oy = 0;           // client origin on the canvas (last draw)
    double sc = 1;
    int fh = 16;  // list row height (last draw)
    int fresh = -1;               // the entry whose whole text is selected (just tabbed into)
    PmRect at(const PmCtl& c) const;
    void press(PmCtl& c);
    void moveFocus(int dir);
};

// a message box: text lines, buttons such as {"~Yes", "~No", "Cancel"}; done(index of the button,
// or -1 for Esc). The first button is the default.
std::unique_ptr<PmDialog> pmMessageBox(const std::u32string& title, const std::u32string& text,
                                       const std::vector<std::u32string>& buttons, std::function<void(int)> done);
