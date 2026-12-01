// ws2000.cpp - WordStar 2000 (MicroPro, 1984): MicroPro's new word processor, which dropped
// WordStar's diamond of Ctrl keys for mnemonic ones - Ctrl-C copy, Ctrl-D delete, Ctrl-M move,
// Ctrl-F find, Ctrl-U undo - each opening a menu of the next letters at the top of the screen,
// with the ruler under it and the status line. Old WordStar users disliked it; the WordStar 3.3 and
// 7 looks are RetroWrite's other two WordStars. Built from memory of the program, "after" it.
#include "menulook.h"

using namespace menulook;

namespace {

enum WsCmd { X_ABOUT = 200, X_BOLD, X_UNDER, X_ITALIC, X_PLAIN, X_CENTER, X_RIGHT, X_LEFT, X_JUSTIFY, X_PAGE, X_HELPLEVEL };

const HelpItem kWsHelp[] = {
    {nullptr, "THE MNEMONIC KEYS", -1, 0},
    {"^B", "Block: mark it (again: end)", C_MARK, 0},
    {"^C", "Copy the block (to the clipboard)", C_COPY, 0},
    {"^M", "Move: cut the block", C_CUT, 0},
    {"^V", "Put the clipboard here", C_PASTE, 0},
    {"^D", "Delete: then W word, L line, B block", C_NONE, 0},
    {"^F", "Find (^N again)", C_FIND, 0},
    {"^R", "Replace", C_REPLACE, 0},
    {"^G", "Go to: then T top, E end, L line", C_NONE, 0},
    {"^T", "Text: then B bold, U underline, I italic, N normal", C_NONE, 0},
    {"^L", "Layout: then C centre, R right, L left, J justify, P page", C_NONE, 0},
    {"^U", "Undo", C_UNDO, 0},
    {"^P", "Print", C_PRINT, 0},
    {"^S", "Spelling (^K thesaurus)", C_SPELL, 0},
    {"^Q", "Quit: then S save, Q save and quit, A abandon", C_NONE, 0},
    {"^O", "Open another document", C_OPEN, 0},
    {"F1", "This list", C_HELP, 0},
};

const Brand kWsBrand = {K_WS2000, "ws2k.", kWsHelp, (int)(sizeof(kWsHelp) / sizeof(kWsHelp[0])), "WORDSTAR 2000 COMMANDS",
                        "WordStar 2000", "Press a Ctrl key for its menu, F1 for the list", "WordStar 2000 - look",
                        "after MicroPro's WordStar 2000 (1984)", "WordStar 2000", nullptr};

class WS2000Theme : public MenuLook {
public:
    explicit WS2000Theme(App& a) : MenuLook(a, kWsBrand) { helpLevel = A.opt("ws2k.help", 1) != 0; }
    const wchar_t* name() const override { return L"WordStar 2000"; }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        bool typing = modal == MD_NONE && pr.type == Prompt::NONE;
        if (typing && prefix) {
            eatChar = true;
            char p = prefix;
            prefix = 0;
            if (k.vk == VK_ESCAPE) return;
            int vk = k.vk;
            if (vk >= 'A' && vk <= 'Z') second(p, (char)vk);
            return;
        }
        if (typing && k.ctrl && !k.alt && !k.shift && k.vk >= 'A' && k.vk <= 'Z') {
            eatChar = true;
            switch (k.vk) {
                case 'B': run(C_MARK); return;
                case 'C': run(C_COPY); return;
                case 'M': run(C_CUT); return;
                case 'V': run(C_PASTE); return;
                case 'F': run(C_FIND); return;
                case 'N': run(C_AGAIN); return;
                case 'R': run(C_REPLACE); return;
                case 'U': run(C_UNDO); return;
                case 'P': run(C_PRINT); return;
                case 'S': run(C_SPELL); return;
                case 'K': run(C_THES); return;
                case 'O': run(C_OPEN); return;
                case 'D': case 'G': case 'T': case 'L': case 'Q': prefix = (char)k.vk; return;
                default: break;
            }
        }
        MenuLook::onKey(k);
    }

protected:
    char prefix = 0;      // a Ctrl key whose menu is up, waiting for the next letter
    bool helpLevel = true;

    int panelH() const { return helpLevel || prefix ? 4 : 0; }
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = panelH() + 2;  // the menu panel, the status line, the ruler
        w = W;
        h = H - y;
    }
    bool fkey(int n, const Key& k) override {
        if (k.shift || k.ctrl || k.alt) return false;
        if (n == 2) { lookCmd(X_HELPLEVEL); return true; }
        if (n == 10) { run(C_SAVE); return true; }
        return false;
    }
    void second(char p, char c) {
        Editor& e = E();
        switch (p) {
            case 'D':
                if (c == 'W') e.delWordRight();
                else if (c == 'L') run(C_DELLINE);
                else if (c == 'B') run(C_CUT);
                return;
            case 'G':
                if (c == 'T') e.docHome(false);
                else if (c == 'E') e.docEnd(false);
                else if (c == 'L') run(C_GOTO);
                return;
            case 'T':
                if (c == 'B') lookCmd(X_BOLD);
                else if (c == 'U') lookCmd(X_UNDER);
                else if (c == 'I') lookCmd(X_ITALIC);
                else if (c == 'N') lookCmd(X_PLAIN);
                return;
            case 'L':
                if (c == 'C') lookCmd(X_CENTER);
                else if (c == 'R') lookCmd(X_RIGHT);
                else if (c == 'L') lookCmd(X_LEFT);
                else if (c == 'J') lookCmd(X_JUSTIFY);
                else if (c == 'P') lookCmd(X_PAGE);
                return;
            case 'Q':
                if (c == 'S') run(C_SAVE);
                else if (c == 'Q') {
                    run(C_SAVE);
                    run(C_EXIT);
                } else if (c == 'A') run(C_EXIT);
                return;
        }
    }
    bool lookCmd(int cmd) override {
        Editor& e = E();
        switch (cmd) {
            case X_ABOUT: say(U("WordStar 2000 - a RetroWrite look after MicroPro's WordStar 2000 (1984)")); return true;
            case X_BOLD: e.toggleAttr(A_BOLD); return true;
            case X_UNDER: e.toggleAttr(A_UNDER); return true;
            case X_ITALIC: e.toggleAttr(A_ITALIC); return true;
            case X_PLAIN: e.setAttr(A_FORMAT, false); return true;
            case X_CENTER: e.setAlign(AL_CENTER); return true;
            case X_RIGHT: e.setAlign(AL_RIGHT); return true;
            case X_LEFT: e.setAlign(AL_LEFT); return true;
            case X_JUSTIFY: e.setAlign(AL_JUSTIFY); return true;
            case X_PAGE: e.hardPage(); return true;
            case X_HELPLEVEL:
                helpLevel = !helpLevel;
                A.setOpt("ws2k.help", helpLevel);
                say(helpLevel ? U("The menu panel is shown (F2 hides it)") : U("The menu panel is hidden (F2 shows it)"));
                return true;
            default: return false;
        }
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        Editor& e = E();
        int y = 0;
        if (panelH()) {
            s.fill(0, 0, W, 4, U' ', P.box);
            struct Item { const char* key; const char* what; };
            static const Item main[] = {{"^B", "Block"}, {"^C", "Copy"}, {"^D", "Delete"}, {"^F", "Find"}, {"^G", "Go to"},
                                        {"^L", "Layout"}, {"^M", "Move"}, {"^O", "Open"}, {"^P", "Print"}, {"^Q", "Quit"},
                                        {"^R", "Replace"}, {"^S", "Spell"}, {"^T", "Text"}, {"^U", "Undo"}, {"^V", "Put"},
                                        {"F1", "Help"}};
            static const Item dI[] = {{"W", "word"}, {"L", "line"}, {"B", "block"}};
            static const Item gI[] = {{"T", "top of document"}, {"E", "end of document"}, {"L", "line number"}};
            static const Item tI[] = {{"B", "bold"}, {"U", "underline"}, {"I", "italic"}, {"N", "normal"}};
            static const Item lI[] = {{"C", "centre"}, {"R", "right"}, {"L", "left"}, {"J", "justify"}, {"P", "page break"}};
            static const Item qI[] = {{"S", "save, go on"}, {"Q", "save and quit"}, {"A", "abandon"}};
            const Item* it = main;
            int n = 16;
            const char* title = "EDIT MENU";
            switch (prefix) {
                case 'D': it = dI; n = 3; title = "DELETE"; break;
                case 'G': it = gI; n = 3; title = "GO TO"; break;
                case 'T': it = tI; n = 4; title = "TEXT"; break;
                case 'L': it = lI; n = 5; title = "LAYOUT"; break;
                case 'Q': it = qI; n = 3; title = "QUIT"; break;
            }
            s.text(1, 0, U(title), P.boxTitle);
            int colW = 16, cols = std::max(1, (W - 2) / colW);
            for (int i = 0; i < n; ++i) {
                int x = 1 + (i % cols) * colW, yy = 1 + i / cols;
                if (yy > 3) break;
                s.text(x, yy, U(it[i].key), P.boxKey);
                s.text(x + 3, yy, U(it[i].what), P.box, colW - 4);
            }
            y = 4;
        }
        // the status line
        s.fill(0, y, W, 1, U' ', P.status);
        const VLine* v = e.lay.lines.empty() ? nullptr : &e.lay.lines[std::min(e.lay.lineOf(e.cur), (int)e.lay.lines.size() - 1)];
        std::u32string nm = e.doc->path.empty() ? U"UNTITLED" : upper(docName(e, true));
        std::u32string st = U" " + nm + U"   P" + itou(v ? v->page : 1) + U" L" + itou(v ? v->lineInPage : 1) + U" C" + itou(e.curCol() + 1) +
                            U"   " + (e.overwrite ? U"Typeover" : U"Insert");
        if (e.selOn) st += U"   Block";
        s.text(0, y, st, P.status, W - 16);
        s.text(W - 15, y, U"WordStar 2000", P.statusHi);
        // the ruler: L and R margins, ! tab stops
        int R = std::min(W - 1, std::max(10, tw - 1));
        std::u32string r;
        for (int c = 0; c < W; ++c) {
            char32_t ch = U'-';
            if (c == 0) ch = U'L';
            else if (c == R) ch = U'R';
            else if (c > R) ch = U' ';
            else if (c % std::max(1, tabs) == 0) ch = U'!';
            r += ch;
        }
        s.text(0, y + 1, r, P.bold);
    }
    void drawStatus(Screen& s) override {
        if (msg.empty()) return;
        s.fill(0, H - 1, W, 1, U' ', P.status);
        s.text(1, H - 1, fitMsg(msg, W - 2), P.status, W - 2);
    }
};

}  // namespace

Theme* makeWS2000Theme(App& a) { return new WS2000Theme(a); }
