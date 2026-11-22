// multiedit.cpp - Multi-Edit 6 (American Cybernetics, 1991), the programmer's editor for DOS: a
// grey menu bar across the top (File Edit Search Block Text Macro Window Other Help), each file
// in a framed blue window numbered in its top border, and a status line at the bottom with the
// line, column and the editing modes (Insert, Indent, Word Wrap). F3 saves, F2 is Search
// again; Alt+letter opens a menu. Built from memory of the program, "after" Multi-Edit.
#include "menulook.h"

using namespace menulook;

namespace {

enum MeCmd { M_ABOUT = 200, M_WINLIST, M_UPPER, M_LOWER, M_CENTER };

const std::vector<MMenu>& meMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~L~oad file...", "F3", C_OPEN}, {"~S~ave file", "F2", C_SAVE}, {"Save ~a~s...", "", C_SAVEAS},
                    {"~N~ew file", "", C_NEW}, {"~C~lose window", "Alt-F3", C_CLOSE}, {nullptr, nullptr, 0},
                    {"~D~irectory...", "", C_DIR}, {"~P~rint...", "", C_PRINT}, {"DOS ~s~hell", "", C_SHELL},
                    {nullptr, nullptr, 0}, {"E~x~it", "Alt-X", C_EXIT}}},
        {"~E~dit", {{"~U~ndo", "Alt-Bksp", C_UNDO}, {"~R~edo", "", C_REDO}, {nullptr, nullptr, 0},
                    {"Cu~t~", "Shift-Del", C_CUT}, {"~C~opy", "Ctrl-Ins", C_COPY}, {"~P~aste", "Shift-Ins", C_PASTE},
                    {"~D~elete line", "Ctrl-Y", C_DELLINE}, {nullptr, nullptr, 0}, {"Go to ~l~ine...", "Alt-G", C_GOTO}}},
        {"~S~earch", {{"~S~earch...", "F5", C_FIND}, {"Search ~a~gain", "Ctrl-F5", C_AGAIN}, {"~R~eplace...", "F6", C_REPLACE}}},
        {"~B~lock", {{"~M~ark lines", "F7", C_MARK}, {"~S~elect all", "", C_SELALL}, {"~C~opy", "Ctrl-Ins", C_COPY},
                     {"~M~ove (cut)", "Shift-Del", C_CUT}, {"~W~rite to file...", "", C_SAVEAS}, {"Read ~f~ile...", "", C_INSERTFILE}}},
        {"~T~ext", {{"~U~ppercase line", "", M_UPPER}, {"~L~owercase line", "", M_LOWER}, {"~C~enter line", "", M_CENTER},
                    {nullptr, nullptr, 0}, {"~W~ord wrap", "", C_WRAP}, {"~I~ndent", "", C_INDENT}, {"~T~abs...", "", C_TABS},
                    {nullptr, nullptr, 0}, {"~S~pell check", "", C_SPELL}, {"~W~ord count", "", C_WORDS}}},
        {"~M~acro", {{"~R~ecord / play (RetroWrite)", "Ctrl+Shift+R", C_NONE}}},
        {"~W~indow", {{"~N~ext window", "Alt-N", C_NEXTFILE}, {"~L~ist windows...", "Alt-0", C_FILES},
                      {"~O~pen new window", "", C_NEW}, {"~C~lose window", "Alt-F3", C_CLOSE}}},
        {"~O~ther", {{"~C~olors...", "", C_COLORS}, {"~S~ettings...", "", C_OPTIONS}, {"~T~hesaurus", "", C_THES},
                     {"File ~i~nfo", "", C_INFO}}},
        {"~H~elp", {{"~K~eys", "F1", C_HELP}, {nullptr, nullptr, 0}, {"~A~bout Multi-Edit...", "", M_ABOUT}}},
    };
    return m;
}

const HelpItem kMeHelp[] = {
    {nullptr, "FILES", -1, 0},
    {"F3", "Load a file", C_OPEN, 0},
    {"F2", "Save the file", C_SAVE, 0},
    {"Alt-F3", "Close the window", C_CLOSE, 0},
    {"Alt-N", "Next window", C_NEXTFILE, 'N'},
    {"Alt-0", "List of windows", C_FILES, 0},
    {"Alt-X", "Exit", C_EXIT, 'X'},
    {nullptr, "EDITING", -1, 0},
    {"F5 / F6", "Search / replace", C_FIND, 0},
    {"Ctrl-F5", "Search again", C_AGAIN, 0},
    {"F7", "Mark lines (block)", C_MARK, 0},
    {"Ctrl-Y", "Delete line", C_DELLINE, 0},
    {"Alt-Bksp", "Undo", C_UNDO, 0},
    {"Alt-G", "Go to line", C_GOTO, 'G'},
    {"F10 / Alt", "The menus", C_MENU, 0},
};

const Brand kMeBrand = {K_MULTIEDIT, "me.", kMeHelp, (int)(sizeof(kMeHelp) / sizeof(kMeHelp[0])), "MULTI-EDIT HELP",
                        "Multi-Edit", "F1 Help  F2 Save  F3 Load  F5 Search  F6 Replace  F10 Menu",
                        "Multi-Edit - look", "after American Cybernetics' Multi-Edit 6 (1991)", "About Multi-Edit",
                        &meMenus()};

class MultiEditTheme : public MenuLook {
public:
    explicit MultiEditTheme(App& a) : MenuLook(a, kMeBrand) {}
    const wchar_t* name() const override { return L"Multi-Edit"; }

    void onKey(const Key& k) override {
        bool typing = modal == MD_NONE && pr.type == Prompt::NONE;
        if (typing && k.alt && !k.ctrl) {
            if (k.vk == VK_BACK) { run(C_UNDO); return; }
            if (k.vk == 'X') { run(C_EXIT); return; }
            if (k.vk == 'N') { run(C_NEXTFILE); return; }
            if (k.vk == 'G') { run(C_GOTO); return; }
            if (k.vk == '0') { run(C_FILES); return; }
        }
        if (typing && k.ctrl && !k.alt && k.vk == FK(5)) { run(C_AGAIN); return; }
        MenuLook::onKey(k);
    }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 1;
        y = 2;
        w = W - 3;  // the frame, the scroll bar
        h = H - 4;  // menu bar, frame top and bottom, status line
    }
    bool altLetter(int vk) override { return menuByLetter(vk); }
    bool fkey(int n, const Key& k) override {
        if (k.alt && n == 3) { run(C_CLOSE); return true; }
        if (k.shift || k.ctrl || k.alt) return false;
        switch (n) {
            case 2: run(C_SAVE); return true;
            case 3: run(C_OPEN); return true;
            case 5: run(C_FIND); return true;
            case 6: run(C_REPLACE); return true;
            case 7: run(C_MARK); return true;
            default: return false;
        }
    }
    bool lookCmd(int cmd) override {
        Editor& e = E();
        switch (cmd) {
            case M_ABOUT: say(U("Multi-Edit - a RetroWrite look after American Cybernetics' Multi-Edit 6 (1991)")); return true;
            case M_UPPER: case M_LOWER: {
                Para& p = e.doc->paras[e.cur.p];
                for (Ch& c : p.t) c.c = cmd == M_UPPER ? upc(c.c) : (char32_t)towlower((wint_t)c.c);
                e.doc->touchParas(e.cur.p, e.cur.p);
                e.doc->dirty = true;
                return true;
            }
            case M_CENTER: e.setAlign(AL_CENTER); return true;
            default: return false;
        }
    }
    void drawChrome(Screen& s) override {
        s.clear(AT(LIGHTGRAY, BLACK));
        drawMenuBar(s, modal == MD_MENU);
        Editor& e = E();
        int y0 = 1, h = H - 2;
        s.fill(0, y0, W, h, U' ', P.text);
        s.box(0, y0, W, h, P.frame, true);
        std::u32string t = U" " + (e.doc->path.empty() ? std::u32string(U"NONAME") : upper(docName(e, true))) + U" ";
        s.text(std::max(4, (W - (int)t.size()) / 2), y0, t, P.title, W - 10);
        std::u32string n = U"[" + itou(A.curEd + 1) + U"]";
        s.text(2, y0, n, P.title);
        if (e.doc->dirty) s.put(W - 4, y0, U'*', P.title);
    }
    void drawFrameExtras(Screen& s) override {
        Editor& e = E();
        int x = W - 1, y0 = ty, h = th;
        if (h < 3) return;
        s.put(x, y0, 0x25B2, P.frame);
        s.put(x, y0 + h - 1, 0x25BC, P.frame);
        for (int y = y0 + 1; y < y0 + h - 1; ++y) s.put(x, y, 0x2591, P.frame);
        int n = std::max(1, (int)e.lay.lines.size() - 1);
        int pos = y0 + 1 + (int)((long long)e.lay.lineOf(e.cur) * std::max(0, h - 3) / n);
        s.put(x, std::min(pos, y0 + h - 2), 0x25A0, P.frameAct);
    }
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.bar);
        Editor& e = E();
        if (!msg.empty() || modal == MD_MENU) {
            s.text(1, y, !msg.empty() ? fitMsg(msg, W - 2) : std::u32string(U"\x2190\x2192 menus  \x2191\x2193 items  Enter select  Esc cancel"),
                   P.bar, W - 2);
            return;
        }
        std::u32string t = U("Line ") + itou(e.cur.p + 1) + U("  Col ") + itou(e.curCol() + 1);
        s.text(1, y, t, P.bar);
        std::u32string modes = std::u32string(e.overwrite ? U"Over  " : U"Insert") + U"  " + (autoIndent ? U"Indent" : U"      ") +
                               U"  " + (wrap ? U"WrdWrp" : U"      ");
        s.text(20, y, modes, P.bar);
        s.text(44, y, U(B->welcome), P.barKey, W - 45);
    }
};

}  // namespace

Theme* makeMultiEditTheme(App& a) { return new MultiEditTheme(a); }
