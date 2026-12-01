// sprint.cpp - Borland Sprint (1987), "The Professional Word Processor": Borland's word processor
// for DOS, built on a programmable editor engine (its keyboard could be set up to work like
// WordStar, WordPerfect or Emacs) with a typesetting language behind the text. The menu bar
// across the top (F10 or Alt) - File Edit Insert Spell Typeset Utilities Window Customize Quit -
// the text full width in white on blue, and the status line at the bottom with the file, the
// line and column, and the Insert / Wrap modes. Built from memory of the program, "after" Sprint.
#include "menulook.h"

using namespace menulook;

namespace {

enum SpCmd { S_ABOUT = 200, S_BOLD, S_ITALIC, S_UNDER, S_PLAIN, S_CENTER, S_RIGHT, S_LEFT, S_DATE, S_PAGE, S_KEYS };

const std::vector<MMenu>& spMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~L~oad...", "F3", C_OPEN}, {"~S~ave", "F2", C_SAVE}, {"Save ~a~s...", "", C_SAVEAS}, {"~N~ew", "", C_NEW},
                    {"~C~lose", "", C_CLOSE}, {nullptr, nullptr, 0}, {"~D~irectory...", "", C_DIR}, {"DOS ~s~hell", "", C_SHELL},
                    {nullptr, nullptr, 0}, {"~Q~uit", "Alt-X", C_EXIT}}},
        {"~E~dit", {{"~U~ndo", "Ctrl-U", C_UNDO}, {nullptr, nullptr, 0}, {"~M~ark", "F6", C_MARK}, {"Cu~t~", "Shift-Del", C_CUT},
                    {"~C~opy", "Ctrl-Ins", C_COPY}, {"~P~aste", "Shift-Ins", C_PASTE}, {"~D~elete line", "Ctrl-Y", C_DELLINE},
                    {nullptr, nullptr, 0}, {"~S~earch...", "F5", C_FIND}, {"Search ~a~gain", "Shift-F5", C_AGAIN},
                    {"~R~eplace...", "F7", C_REPLACE}, {"~G~o to line...", "", C_GOTO}}},
        {"~I~nsert", {{"~F~ile...", "", C_INSERTFILE}, {"~D~ate", "", S_DATE}, {"~P~age break", "Ctrl-Enter", S_PAGE}}},
        {"~S~pell", {{"~C~heck document", "Alt-S", C_SPELL}, {"~T~hesaurus", "Alt-T", C_THES}, {"~W~ord count", "", C_WORDS}}},
        {"~T~ypeset", {{"~B~old", "Ctrl-B", S_BOLD}, {"~I~talic", "Ctrl-I", S_ITALIC}, {"~U~nderline", "", S_UNDER},
                       {"~P~lain", "Ctrl-N", S_PLAIN}, {nullptr, nullptr, 0}, {"~C~enter", "", S_CENTER},
                       {"~R~ight", "", S_RIGHT}, {"~L~eft", "", S_LEFT}, {nullptr, nullptr, 0}, {"~P~rint...", "Ctrl-F8", C_PRINT}}},
        {"~U~tilities", {{"~W~ord wrap", "", C_WRAP}, {"~I~ndent", "", C_INDENT}, {"~T~abs...", "", C_TABS}}},
        {"~W~indow", {{"~N~ext file", "F9", C_NEXTFILE}, {"~L~ist files...", "Alt-0", C_FILES}, {"~C~lose", "", C_CLOSE}}},
        {"~C~ustomize", {{"~C~olors...", "", C_COLORS}, {"~S~ettings...", "", C_OPTIONS}, {"~K~eyboard...", "", S_KEYS}}},
        {"~Q~uit", {{"~Q~uit Sprint", "Alt-X", C_EXIT}, {nullptr, nullptr, 0}, {"~A~bout Sprint...", "", S_ABOUT}}},
    };
    return m;
}

const HelpItem kSpHelp[] = {
    {nullptr, "FILES", -1, 0},
    {"F2", "Save", C_SAVE, 0},
    {"F3", "Load a file", C_OPEN, 0},
    {"F9", "Next file", C_NEXTFILE, 0},
    {"Alt-0", "List of files", C_FILES, '0'},
    {"Alt-X", "Quit", C_EXIT, 'X'},
    {nullptr, "EDITING", -1, 0},
    {"F5 / Shift-F5", "Search / again", C_FIND, 0},
    {"F7", "Replace", C_REPLACE, 0},
    {"F6", "Mark", C_MARK, 0},
    {"Ctrl-Y", "Delete line", C_DELLINE, 0},
    {"Ctrl-B / Ctrl-I", "Bold / italic", C_NONE, 0},
    {"Ctrl-N", "Plain text", C_NONE, 0},
    {"Ctrl-Enter", "Page break", C_NONE, 0},
    {"Alt-S", "Spelling", C_SPELL, 'S'},
    {"Alt-T", "Thesaurus", C_THES, 'T'},
    {"F10 / Alt", "The menus", C_MENU, 0},
};

const Brand kSpBrand = {K_SPRINT, "sprint.", kSpHelp, (int)(sizeof(kSpHelp) / sizeof(kSpHelp[0])), "SPRINT HELP", "Sprint",
                        "Sprint  -  F10 for the menus, F1 for help", "Sprint - look",
                        "after Borland's Sprint, The Professional Word Processor (1987)", "About Sprint", &spMenus()};

class SprintTheme : public MenuLook {
public:
    explicit SprintTheme(App& a) : MenuLook(a, kSpBrand) {}
    const wchar_t* name() const override { return L"Sprint"; }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        bool typing = modal == MD_NONE && pr.type == Prompt::NONE;
        if (typing && k.ctrl && !k.alt && !k.shift) {
            int c = 0;
            switch (k.vk) {
                case 'B': c = S_BOLD; break;
                case 'I': c = S_ITALIC; break;
                case 'N': c = S_PLAIN; break;
                case VK_RETURN: c = S_PAGE; break;
                case 'U': run(C_UNDO); eatChar = true; return;
            }
            if (c) {
                eatChar = true;
                lookCmd(c);
                return;
            }
        }
        if (typing && k.alt && !k.ctrl && k.vk == 'X') {
            run(C_EXIT);
            return;
        }
        MenuLook::onKey(k);
    }

protected:
    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = 1;          // the menu bar
        w = W;
        h = H - 2;      // the status line
    }
    bool altLetter(int vk) override {
        if (vk == 'S') { run(C_SPELL); return true; }
        if (vk == 'T') { run(C_THES); return true; }
        if (vk == '0') { run(C_FILES); return true; }
        return menuByLetter(vk);
    }
    bool fkey(int n, const Key& k) override {
        if (k.ctrl && n == 8) { run(C_PRINT); return true; }
        if (k.shift && n == 5) { run(C_AGAIN); return true; }
        if (k.shift || k.ctrl || k.alt) return false;
        switch (n) {
            case 2: run(C_SAVE); return true;
            case 3: run(C_OPEN); return true;
            case 5: run(C_FIND); return true;
            case 6: run(C_MARK); return true;
            case 7: run(C_REPLACE); return true;
            case 9: run(C_NEXTFILE); return true;
            case 10: run(C_MENU); return true;
            default: return false;
        }
    }
    bool lookCmd(int cmd) override {
        Editor& e = E();
        switch (cmd) {
            case S_ABOUT: say(U("Sprint - a RetroWrite look after Borland's Sprint (1987)")); return true;
            case S_KEYS: say(U("Sprint's keyboard: the Sprint keys (F1 lists them); RetroWrite's other looks are WordStar, WordPerfect, vi ...")); return true;
            case S_BOLD: e.toggleAttr(A_BOLD); return true;
            case S_ITALIC: e.toggleAttr(A_ITALIC); return true;
            case S_UNDER: e.toggleAttr(A_UNDER); return true;
            case S_PLAIN: e.setAttr(A_FORMAT, false); return true;
            case S_CENTER: e.setAlign(AL_CENTER); return true;
            case S_RIGHT: e.setAlign(AL_RIGHT); return true;
            case S_LEFT: e.setAlign(AL_LEFT); return true;
            case S_PAGE: e.hardPage(); return true;
            case S_DATE: {
                SYSTEMTIME t;
                GetLocalTime(&t);
                static const char* mon[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September",
                                            "October", "November", "December"};
                char b[48];
                std::snprintf(b, sizeof b, "%s %d, %d", mon[(t.wMonth + 11) % 12], t.wDay, t.wYear);
                for (const char* q = b; *q; ++q) e.typeChar((char32_t)*q);
                return true;
            }
            default: return false;
        }
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        drawMenuBar(s, modal == MD_MENU);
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
        std::u32string nm = e.doc->path.empty() ? U"NONAME" : upper(docName(e, true));
        s.text(1, y, nm + (e.doc->dirty ? U"*" : U""), P.barKey, 34);
        std::u32string pos = U("Line ") + itou(e.cur.p + 1) + U("  Col ") + itou(e.curCol() + 1);
        s.text(36, y, pos, P.bar);
        std::u32string modes = std::u32string(e.overwrite ? U"Overwrite" : U"Insert") + (wrap ? U"  Wrap" : U"");
        s.text(56, y, modes, P.bar);
        s.text(W - 7, y, U"Sprint", P.barKey);
    }
};

}  // namespace

Theme* makeSprintTheme(App& a) { return new SprintTheme(a); }
