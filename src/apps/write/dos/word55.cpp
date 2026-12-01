// word55.cpp - Microsoft Word 5.5 for DOS (1990): the Word that dropped the command menu at the
// bottom of Word 5 for pull-down menus in the SAA style - File Edit View Insert Format Utilities
// Macro Window Help across the top (Alt or F10), the document in a framed window with its name in
// the top border and a scroll bar, the optional ruler, and the status line at the bottom with the
// page, line and column and the mode indicators. Formatting moved to Ctrl keys (Ctrl+B bold,
// Ctrl+I italic, Ctrl+U underline, Ctrl+Space plain, Ctrl+L/C/R/J alignment). Built from memory
// of the program, "after" Word 5.5.
#include "menulook.h"

using namespace menulook;

namespace {

enum W55Cmd { M_ABOUT = 200, M_RULER, M_DATE, M_BOLD, M_ITALIC, M_UNDER, M_PLAIN, M_LEFT, M_CENTER, M_RIGHT, M_JUSTIFY, M_PAGE };

const std::vector<MMenu>& w55Menus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~N~ew...", "", C_NEW}, {"~O~pen...", "", C_OPEN}, {"~C~lose", "", C_CLOSE}, {nullptr, nullptr, 0},
                    {"~S~ave", "Alt+Shift+F2", C_SAVE}, {"Save ~A~s...", "F12", C_SAVEAS}, {nullptr, nullptr, 0},
                    {"~P~rint...", "Ctrl+F8", C_PRINT}, {"~F~ile Management...", "", C_DIR}, {"~D~OS Commands...", "", C_SHELL},
                    {nullptr, nullptr, 0}, {"E~x~it Word", "Alt+F4", C_EXIT}}},
        {"~E~dit", {{"~U~ndo", "Alt+Bksp", C_UNDO}, {"~R~epeat Search", "Shift+F4", C_AGAIN}, {nullptr, nullptr, 0},
                    {"Cu~t~", "Shift+Del", C_CUT}, {"~C~opy", "Ctrl+Ins", C_COPY}, {"~P~aste", "Shift+Ins", C_PASTE},
                    {nullptr, nullptr, 0}, {"~S~earch...", "", C_FIND}, {"R~e~place...", "", C_REPLACE},
                    {"~G~o To...", "F5", C_GOTO}, {"Select ~A~ll", "Shift+F10", C_SELALL}}},
        {"~V~iew", {{"~R~uler", "", M_RULER}, {"~S~tatus Line", "", C_STATUSFMT}}},
        {"~I~nsert", {{"~B~reak (Page)", "Ctrl+Enter", M_PAGE}, {"~F~ile...", "", C_INSERTFILE}, {"~D~ate", "", M_DATE}}},
        {"F~o~rmat", {{"~B~old", "Ctrl+B", M_BOLD}, {"~I~talic", "Ctrl+I", M_ITALIC}, {"~U~nderline", "Ctrl+U", M_UNDER},
                      {"~P~lain Text", "Ctrl+Space", M_PLAIN}, {nullptr, nullptr, 0}, {"~L~eft", "Ctrl+L", M_LEFT},
                      {"~C~entered", "Ctrl+C", M_CENTER}, {"~R~ight", "Ctrl+R", M_RIGHT}, {"~J~ustified", "Ctrl+J", M_JUSTIFY},
                      {nullptr, nullptr, 0}, {"~T~abs...", "", C_TABS}}},
        {"~U~tilities", {{"~S~pelling...", "F7", C_SPELL}, {"~T~hesaurus...", "Shift+F7", C_THES}, {"~W~ord Count", "", C_WORDS},
                         {nullptr, nullptr, 0}, {"~C~ustomize...", "", C_OPTIONS}, {"C~o~lors...", "", C_COLORS}}},
        {"~M~acro", {{"~R~ecord (RetroWrite)", "Ctrl+Shift+R", C_NONE}}},
        {"~W~indow", {{"~N~ext Window", "Ctrl+F6", C_NEXTFILE}, {"~L~ist Windows...", "", C_FILES}, {"~C~lose Window", "", C_CLOSE}}},
        {"~H~elp", {{"~K~eyboard", "F1", C_HELP}, {nullptr, nullptr, 0}, {"~A~bout...", "", M_ABOUT}}},
    };
    return m;
}

const HelpItem kW55Help[] = {
    {nullptr, "FILES", -1, 0},
    {"Alt+Shift+F2", "Save", C_SAVE, 0},
    {"F12", "Save as", C_SAVEAS, 0},
    {"Ctrl+F8", "Print", C_PRINT, 0},
    {"Ctrl+F6", "Next window", C_NEXTFILE, 0},
    {"Alt+F4", "Exit Word", C_EXIT, 0},
    {nullptr, "FORMATTING", -1, 0},
    {"Ctrl+B / I / U", "Bold, italic, underline", C_NONE, 0},
    {"Ctrl+Space", "Plain text", C_NONE, 0},
    {"Ctrl+L / C / R / J", "Left, centred, right, justified", C_NONE, 0},
    {"Ctrl+Enter", "Page break", C_NONE, 0},
    {nullptr, "EDITING", -1, 0},
    {"F5", "Go to", C_GOTO, 0},
    {"F6", "Extend selection", C_MARK, 0},
    {"F7 / Shift+F7", "Spelling / thesaurus", C_SPELL, 0},
    {"Shift+F4", "Repeat search", C_AGAIN, 0},
    {"Alt+Backspace", "Undo", C_UNDO, 0},
    {"F10 / Alt", "The menus", C_MENU, 0},
};

const Brand kW55Brand = {K_WORD55, "w55.", kW55Help, (int)(sizeof(kW55Help) / sizeof(kW55Help[0])), "MICROSOFT WORD HELP",
                         "Microsoft Word", "Press Alt to choose commands or F1 for Help", "Microsoft Word 5.5 - look",
                         "after Microsoft Word 5.5 for DOS (1990)", "About Microsoft Word", &w55Menus()};

class Word55Theme : public MenuLook {
public:
    explicit Word55Theme(App& a) : MenuLook(a, kW55Brand) { ruler = A.opt("w55.ruler", 1) != 0; }
    const wchar_t* name() const override { return L"Microsoft Word 5.5"; }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        bool typing = modal == MD_NONE && pr.type == Prompt::NONE;
        if (typing && k.ctrl && !k.alt && !k.shift) {
            int c = 0;
            switch (k.vk) {
                case 'B': c = M_BOLD; break;
                case 'I': c = M_ITALIC; break;
                case 'U': c = M_UNDER; break;
                case VK_SPACE: c = M_PLAIN; break;
                case 'L': c = M_LEFT; break;
                case 'C': c = M_CENTER; break;
                case 'R': c = M_RIGHT; break;
                case 'J': c = M_JUSTIFY; break;
                case VK_RETURN: c = M_PAGE; break;
            }
            if (c) {
                eatChar = true;
                lookCmd(c);
                return;
            }
        }
        if (typing && k.alt && !k.ctrl && k.vk == FK(4)) {
            run(C_EXIT);
            return;
        }
        if (typing && k.alt && k.shift && !k.ctrl && k.vk == FK(2)) {
            run(C_SAVE);
            return;
        }
        MenuLook::onKey(k);
    }

protected:
    bool ruler = true;

    void textRect(int& x, int& y, int& w, int& h) override {
        x = 1;
        y = ruler ? 3 : 2;      // menu bar, frame top (and the ruler)
        w = W - 3;              // the frame, the scroll bar
        h = H - y - 2;          // frame bottom, status line
    }
    bool altLetter(int vk) override { return menuByLetter(vk); }
    bool fkey(int n, const Key& k) override {
        if (k.ctrl && n == 6) { run(C_NEXTFILE); return true; }
        if (k.ctrl && n == 8) { run(C_PRINT); return true; }
        if (k.shift && n == 4) { run(C_AGAIN); return true; }
        if (k.shift && n == 7) { run(C_THES); return true; }
        if (k.shift && n == 10) { run(C_SELALL); return true; }
        if (k.shift || k.ctrl || k.alt) return false;
        switch (n) {
            case 5: run(C_GOTO); return true;
            case 6: run(C_MARK); return true;
            case 7: run(C_SPELL); return true;
            case 12: run(C_SAVEAS); return true;
            default: return false;
        }
    }
    bool lookCmd(int cmd) override {
        Editor& e = E();
        switch (cmd) {
            case M_ABOUT: say(U("Microsoft Word 5.5 - a RetroWrite look after Word 5.5 for DOS (1990)")); return true;
            case M_RULER:
                ruler = !ruler;
                A.setOpt("w55.ruler", ruler);
                return true;
            case M_DATE: {
                SYSTEMTIME t;
                GetLocalTime(&t);
                char b[32];
                std::snprintf(b, sizeof b, "%d/%d/%02d", t.wMonth, t.wDay, t.wYear % 100);
                for (const char* q = b; *q; ++q) e.typeChar((char32_t)*q);
                return true;
            }
            case M_BOLD: e.toggleAttr(A_BOLD); return true;
            case M_ITALIC: e.toggleAttr(A_ITALIC); return true;
            case M_UNDER: e.toggleAttr(A_UNDER); return true;
            case M_PLAIN: e.setAttr(A_FORMAT, false); return true;
            case M_LEFT: e.setAlign(AL_LEFT); return true;
            case M_CENTER: e.setAlign(AL_CENTER); return true;
            case M_RIGHT: e.setAlign(AL_RIGHT); return true;
            case M_JUSTIFY: e.setAlign(AL_JUSTIFY); return true;
            case M_PAGE: e.hardPage(); return true;
            default: return false;
        }
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        drawMenuBar(s, modal == MD_MENU);
        Editor& e = E();
        int y0 = 1, h = H - 2;
        s.box(0, y0, W, h, P.frame, false);
        std::u32string t = U" " + (e.doc->path.empty() ? std::u32string(U"Document" + itou(A.curEd + 1)) : upper(docName(e, true))) + U" ";
        s.text(std::max(2, (W - (int)t.size()) / 2), y0, t, P.title, W - 6);
        s.text(1, y0, U"[" + itou(A.curEd + 1) + U"]", P.frame);
        if (ruler) {
            // Word's ruler: [ the left indent, ] the right, tab stops as dots between, numbers every inch
            int R = std::min(W - 3, std::max(10, tw - 1));
            std::u32string r;
            for (int c = 0; c < W - 3; ++c) {
                char32_t ch = U'.';
                if (c == 0) ch = U'[';
                else if (c == R) ch = U']';
                else if (c > R) ch = U' ';
                else if (c % 10 == 0) ch = U'0' + (c / 10) % 10;
                else if (c % std::max(1, tabs) == 0) ch = U'\x2502';
                r += ch;
            }
            s.text(1, 2, r, P.frame);
        }
    }
    void drawFrameExtras(Screen& s) override {
        Editor& e = E();
        int x = W - 2, y0 = ty, h = th;
        if (h < 3) return;
        s.put(x, y0, 0x2191, P.scroll);
        s.put(x, y0 + h - 1, 0x2193, P.scroll);
        for (int y = y0 + 1; y < y0 + h - 1; ++y) s.put(x, y, 0x2591, P.scroll);
        int n = std::max(1, (int)e.lay.lines.size() - 1);
        int pos = y0 + 1 + (int)((long long)e.lay.lineOf(e.cur) * std::max(0, h - 3) / n);
        s.put(x, std::min(pos, y0 + h - 2), 0x2588, P.scroll);
    }
    void drawStatus(Screen& s) override {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', P.bar);
        Editor& e = E();
        if (!msg.empty() || modal == MD_MENU) {
            s.text(1, y, !msg.empty() ? fitMsg(msg, W - 2) : std::u32string(U"\x2190\x2192 menus  \x2191\x2193 commands  Enter choose  Esc cancel"),
                   P.bar, W - 2);
            return;
        }
        const VLine* v = e.lay.lines.empty() ? nullptr : &e.lay.lines[std::min(e.lay.lineOf(e.cur), (int)e.lay.lines.size() - 1)];
        std::u32string t = U("Pg") + itou(v ? v->page : 1) + U(" Li") + itou(v ? v->lineInPage : 1) + U(" Co") + itou(e.curCol() + 1);
        s.text(1, y, t, P.bar);
        uint8_t at = e.attrAtCursor();
        std::u32string fmt = std::u32string((at & A_BOLD) ? U"B" : U" ") + ((at & A_ITALIC) ? U"I" : U" ") + ((at & A_UNDER) ? U"U" : U" ");
        s.text(22, y, U"{" + fmt + U"}", P.bar);
        std::u32string modes = std::u32string(e.selSticky ? U"EX " : U"   ") + (e.overwrite ? U"OT " : U"   ") + (A.capsLock() ? U"CL" : U"  ");
        s.text(W - 30, y, modes, P.bar);
        s.text(W - 16, y, U"Microsoft Word", P.barKey);
    }
};

}  // namespace

Theme* makeWord55Theme(App& a) { return new Word55Theme(a); }
