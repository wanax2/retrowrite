// dosedit.cpp - the MS-DOS Editor (EDIT.COM, MS-DOS 5.0, 1991): a blue editing window with a
// single-line frame and the file name in the top border, scroll bars, a grey menu bar (Alt or
// F10, then the highlighted letter; Alt+F opens File directly) and the cyan status bar with
// "<F1=Help>" and the line:column counter. No word wrap, like the original.
#include "menulook.h"

using namespace menulook;

namespace {

const std::vector<MMenu>& editMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~N~ew", "", C_NEW}, {"~O~pen...", "", C_OPEN}, {"~S~ave", "", C_SAVE}, {"Save ~A~s...", "", C_SAVEAS},
                    {nullptr, nullptr, 0}, {"~P~rint...", "", C_PRINT}, {nullptr, nullptr, 0}, {"E~x~it", "", C_EXIT}}},
        {"~E~dit", {{"Cu~t~", "Shift+Del", C_CUT}, {"~C~opy", "Ctrl+Ins", C_COPY}, {"~P~aste", "Shift+Ins", C_PASTE},
                    {"Cl~e~ar", "Del", C_DELLINE}}},
        {"~S~earch", {{"~F~ind...", "", C_FIND}, {"~R~epeat Last Find", "F3", C_AGAIN}, {"~C~hange...", "", C_REPLACE}}},
        {"~O~ptions", {{"~D~isplay...", "", C_COLORS}, {"~W~ord Wrap", "", C_WRAP}, {"~S~ettings...", "", C_OPTIONS}}},
        {"~H~elp", {{"~G~etting Started", "", C_HELP}, {"~K~eyboard", "F1", C_HELP}, {nullptr, nullptr, 0},
                    {"~A~bout...", "", C_INFO}}},
    };
    return m;
}

// F1: the keys (Alt+letters open the menus, so these are function and Ctrl keys)
const HelpItem kEditHelp[] = {
    {nullptr, "MOVING AND SELECTING", -1, 0},
    {"Ctrl+\x1B\x1A", "Word left / right", C_NONE, 0},
    {"Ctrl+Home", "Top of file", C_NONE, 0},
    {"Ctrl+End", "End of file", C_NONE, 0},
    {"Shift+keys", "Select text", C_NONE, 0},
    {"Ctrl+G", "Go to line", C_GOTO, 'G'},
    {nullptr, "EDITING", -1, 0},
    {"Shift+Del", "Cut", C_CUT, 0},
    {"Ctrl+Ins", "Copy", C_COPY, 0},
    {"Shift+Ins", "Paste", C_PASTE, 0},
    {"Ctrl+Y", "Delete line", C_DELLINE, 'Y'},
    {"Ctrl+Z", "Undo", C_UNDO, 'Z'},
    {nullptr, "FILE AND SEARCH", -1, 0},
    {"F3", "Repeat last find", C_AGAIN, 0},
    {"Ctrl+F", "Find", C_FIND, 'F'},
    {"Ctrl+S", "Save", C_SAVE, 'S'},
    {"Ctrl+O", "Open", C_OPEN, 'O'},
    {"Alt or F10", "The menus", C_MENU, 0},
    {"Ctrl+Shift+L", "Other looks", C_NONE, 0},
};

const Brand kEditBrand = {K_DOSEDIT, "edit.", kEditHelp, (int)(sizeof(kEditHelp) / sizeof(kEditHelp[0])),
                          "Keyboard", "MS-DOS Editor", "MS-DOS Editor  <F1=Help> Press ALT or F10 to activate menus",
                          "MS-DOS Editor - look", "after the MS-DOS Editor (MS-DOS 5.0, 1991)", "About", &editMenus()};

class DosEditTheme : public MenuLook {
public:
    explicit DosEditTheme(App& a) : MenuLook(a, kEditBrand) { msg.clear(); }
    const wchar_t* name() const override { return L"MS-DOS Editor"; }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 1;
        y = 2;
        w = W - 3;  // frame left, scroll bar right
        h = H - 5;  // menu bar, frame top, bottom scroll bar, status bar
    }
    bool altLetter(int vk) override { return menuByLetter(vk); }
    bool fkey(int n, const Key& k) override {
        if (n == 3) {
            run(C_AGAIN);
            return true;
        }
        return false;
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        drawMenuBar(s, modal == MD_MENU);
        // EDIT's menu bar has no clock
        s.fill(W - 8, 0, 8, 1, U' ', P.menu);
        Editor& e = E();
        int y0 = 1, h = H - 2;
        s.box(0, y0, W, h, P.frame, false);
        std::u32string t = U" " + (e.doc->path.empty() ? std::u32string(U"Untitled") : upper(docName(e))) + U" ";
        s.text(std::max(1, (W - (int)t.size()) / 2), y0, t, P.title, W - 4);
        // the maximise arrow at the top right
        s.put(W - 4, y0, 0x2524, P.frame);
        s.put(W - 3, y0, 0x2191, P.title);
        s.put(W - 2, y0, 0x251C, P.frame);
    }
    void drawFrameExtras(Screen& s) override {
        Editor& e = E();
        // vertical scroll bar in the right border
        int x = W - 1, y0 = ty, h = th;
        if (h >= 3) {
            s.put(x, y0, 0x2191, P.scroll);
            s.put(x, y0 + h - 1, 0x2193, P.scroll);
            for (int y = y0 + 1; y < y0 + h - 1; ++y) s.put(x, y, 0x2591, P.scroll);
            int n = std::max(1, (int)e.lay.lines.size() - 1);
            int pos = y0 + 1 + (int)((long long)e.lay.lineOf(e.cur) * std::max(0, h - 3) / n);
            s.put(x, std::min(pos, y0 + h - 2), U' ', AT(BLACK, BLACK));
        }
        // horizontal scroll bar on the row under the text
        int y = ty + th;
        s.put(1, y, 0x2190, P.scroll);
        for (int i = 2; i < W - 2; ++i) s.put(i, y, 0x2591, P.scroll);
        s.put(W - 2, y, 0x2192, P.scroll);
        int hp = 2 + std::min(W - 5, e.leftCol * (W - 5) / 255);
        s.put(hp, y, U' ', AT(BLACK, BLACK));
    }
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.bar);
        Editor& e = E();
        char pos[24];
        std::snprintf(pos, sizeof pos, "%05d:%03d", e.cur.p + 1, e.curCol() + 1);
        std::u32string right = U(pos);
        s.put(W - (int)right.size() - 3, y, 0x2502, P.bar);
        s.text(W - (int)right.size() - 1, y, right, P.bar);
        if (e.overwrite) s.text(W - (int)right.size() - 7, y, "OVR", P.bar);
        std::u32string left = !msg.empty() ? msg : modal == MD_MENU ? std::u32string(U"F1=Help \x2502 Enter=Execute  Esc=Cancel  \x2190\x2192=Next Item")
                                                              : U(B->welcome);
        s.text(1, y, left, P.bar, W - (int)right.size() - 10);
    }
    bool chromeClick(int x, int y) override {
        if (y == H - 1 && x < 16) {
            run(C_HELP);
            return true;
        }
        if (x == W - 1 && y >= ty && y < ty + th) {
            Editor& e = E();
            if (y == ty) onWheel(-1);
            else if (y == ty + th - 1) onWheel(1);
            else if (y < ty + th / 2) e.pageUp(th - 1, false);
            else e.pageDown(th - 1, false);
            return true;
        }
        return false;
    }
};

}  // namespace

Theme* makeDosEditTheme(App& a) { return new DosEditTheme(a); }
