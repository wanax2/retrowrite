// pmdesk.h - a Workplace Shell style desktop for the graphical looks: overlapping frame windows
// (move by the title bar, size by the border, minimize / maximize / close, the system menu,
// Ctrl+Tab (or Alt+Esc) to the next window, Ctrl+W (or Ctrl+Esc) for the Window List, F3 / Alt+F4
// to close),
// desktop icons, minimized windows as icons along the bottom, and PmEdit - a multi-line entry
// field (the PM MLE) for applets that hold text.
//
// Window rectangles are kept at scale 1 (OS/2 pixels) so a zoom change keeps the layout; the
// client area each window paints, and its mouse coordinates, are device pixels.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "pmui.h"

class PmDesk;

class PmWin {
public:
    virtual ~PmWin() {}
    std::u32string title;
    int icon = 0;                       // the look's icon number (drawn by PmDesk::drawIcon)
    PmRect r;                           // frame rectangle at scale 1 (w == 0: let the desk place it)
    PmRect restoreR;
    bool minimized = false, maximized = false, sizeable = true, hasMenu = true;
    int minW = 180, minH = 110;
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg;      // modal to this window
    bool wantClose = false;             // the window asks the desk to close it (after its own prompts)
    PmDesk* desk = nullptr;
    std::string kind;                   // what made it ("calc", "todo" ...): the look finds a window by it

    virtual void paint(Canvas& c, PmRect client, bool active) = 0;
    virtual void command(int id) {}
    virtual bool key(const Key& k) { return false; }
    virtual bool ch(char32_t c) { return false; }
    virtual void mouse(int x, int y, MouseEv ev) {}
    virtual void wheel(int lines) {}
    virtual void tick() {}              // every repaint (about 4 times a second): clocks, alarms, searches
    virtual bool canClose() { return true; }  // false: it asked something first (then sets wantClose)
    virtual void closed() {}            // after it left the desk: save
    virtual uint32_t clientColor() const { return PM_WINDOW; }
    virtual std::u32string frameTitle() const { return title; }
};

struct DeskIcon {
    std::u32string label;
    int icon = 0;
    int x = 0, y = 0;                    // scale 1
    std::function<void()> open;
};

class PmDesk {
public:
    std::vector<std::unique_ptr<PmWin>> wins;   // back to front: the last one is active
    std::vector<DeskIcon> icons;
    uint32_t color = PM_DESKTOP;
    bool deskFocus = false;             // the desktop (its icons) has the keyboard
    int iconSel = 0;
    std::unique_ptr<PmDialog> dlg;      // the desk's own (Window List, messages)
    std::function<void(Canvas&, int icon, int x, int y, int size)> drawIcon;
    std::function<void(int cmd)> deskCommand;   // the desktop's pop-up menu
    std::vector<PmMenuItem> deskMenu;   // shown on a right click on the desktop (empty: none)
    std::u32string statusText;          // a line drawn at the bottom of the desktop (hints)
    // menu commands pass through here first (the look's own commands, such as Help): true = handled
    std::function<bool(PmWin* w, int cmd)> onCommand;
    void run(PmWin* w, int cmd) {
        if (onCommand && onCommand(w, cmd)) return;
        w->command(cmd);
    }

    PmWin* add(std::unique_ptr<PmWin> w, bool activate = true);
    PmWin* active();
    PmWin* find(const std::string& kind);
    void activate(PmWin* w);
    void close(PmWin* w);               // asks it (canClose); removes it if it agrees
    void closeNow(PmWin* w);
    void minimize(PmWin* w);
    void toggleMax(PmWin* w);
    void restore(PmWin* w);
    void nextWindow(int dir = 1);
    void windowList();
    void message(const std::u32string& title, const std::u32string& text);
    PmRect area() const { return deskArea; }    // the desktop at scale 1 (last paint)

    void paint(Canvas& c);
    void key(const Key& k);
    void ch(char32_t c);
    void mouse(int x, int y, MouseEv ev);
    void wheel(int lines);
    bool idle() const;

    // scale-1 rectangle <-> device pixels
    PmRect dev(const PmRect& r) const;
    double scale = 1;

private:
    PmRect deskArea;
    struct Hit { PmWin* w = nullptr; PmFrame f; PmRect frame, bar, client; };
    std::vector<Hit> hits;              // per window, last paint (same order as wins)
    std::vector<std::pair<PmRect, PmWin*>> minRects;
    std::vector<PmRect> iconRects;
    // dragging
    enum Drag { D_NONE, D_MOVE, D_SIZE, D_CLIENT, D_ICON } drag = D_NONE;
    PmWin* dragWin = nullptr;
    int dragEdges = 0;                  // 1 left 2 right 4 top 8 bottom
    int dx0 = 0, dy0 = 0;
    PmRect r0;
    int dragIcon = -1;
    int keyMode = 0;                    // the system menu's Move (1) / Size (2) with the arrow keys
    // the system menu (or the desktop menu) as a pop-up
    struct Popup {
        bool open = false;
        PmWin* w = nullptr;             // nullptr: the desktop menu
        std::vector<PmMenuItem> items;
        int sel = 0, x = 0, y = 0;
        PmRect rect;
        std::vector<PmRect> rows;
    } pop;
    void openSysMenu(PmWin* w, int x, int y);
    void popupCommand(int id);
    void drawPopup(Canvas& c);
    void place(Canvas& c, PmWin* w);
    void reap();
};

// ---------------------------------------------------------------- PmEdit: a multi-line entry field
class PmEdit {
public:
    std::vector<std::u32string> L{U""};
    int cl = 0, cc = 0;                 // caret line / column
    int al = -1, ac = 0;                // selection anchor (al < 0: none)
    int top = 0;                        // first visual row shown
    bool wrap = true, ruled = false, readOnly = false;
    int font = PMF_MONO;
    uint32_t bg = PM_WHITE, fg = PM_BLACK, rule = 0x9090FF;
    bool changed = false;
    std::function<std::u32string()> clipGet;       // paste
    std::function<void(const std::u32string&)> clipSet;  // copy / cut

    void setText(const std::u32string& s);
    std::u32string text() const;
    void draw(Canvas& c, PmRect r, bool focus);
    bool key(const Key& k);
    bool ch(char32_t c);
    void mouse(int x, int y, MouseEv ev);
    void wheel(int lines);
    bool hasSel() const { return al >= 0 && (al != cl || ac != cc); }
    std::u32string selText() const;
    void insert(const std::u32string& s);
    void delSel();
    void selectAll();
    void copy();
    void cut();
    void paste();

private:
    struct VRow { int line, start, len; };
    std::vector<VRow> rows;
    PmRect box;
    int cw = 8, lh = 16, cols = 40, nrows = 10;
    void layout();
    int rowOf(int line, int col) const;
    void ensureVisible();
    void moveTo(int line, int col, bool extend);
    void selRange(int& l1, int& c1, int& l2, int& c2) const;
};
