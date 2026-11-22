// prowrite.cpp - three of the simpler menu-driven DOS word processors that came with many PCs:
//   Professional Write 2 (Software Publishing Corporation, 1989), PFS:Write's successor: a blue
//     typing screen with a pull-down menu bar (F10 or Alt+letter), the function-key line and the
//     document / page / line status at the bottom; F5 underline, F6 bold, F9 the speller.
//   Volkswriter 3 (Lifetree Software, 1985): the status line and the ruler at the top, the
//     command line at the bottom; Esc brings up its one-line command menu (Save, Load, Print ...).
//   Leading Edge Word Processor (Leading Edge, 1985): a two-line function-key template at the
//     bottom, the status line above the text.
// They are built from what is remembered of their screens; each is "after" the original.
#include "menulook.h"

using namespace menulook;

namespace {

enum Variant { V_PROWRITE, V_VOLKS, V_LEADING };

const std::vector<MMenu>& proMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~G~et file...", "Alt-G", C_OPEN}, {"~S~ave", "F8", C_SAVE}, {"Save ~a~s...", "", C_SAVEAS},
                    {"~N~ew document", "", C_NEW}, {"~C~lose", "", C_CLOSE}, {nullptr, nullptr, 0},
                    {"~L~ist files", "", C_DIR}, {"~D~OS commands", "", C_SHELL}, {nullptr, nullptr, 0},
                    {"E~x~it", "", C_EXIT}}},
        {"~E~dit", {{"~U~ndo", "Ctrl-U", C_UNDO}, {nullptr, nullptr, 0}, {"Mar~k~ block", "", C_MARK},
                    {"Cu~t~", "Shift-Del", C_CUT}, {"~C~opy", "F3", C_COPY}, {"~P~aste", "Shift-Ins", C_PASTE},
                    {"~D~elete line", "F4", C_DELLINE}, {nullptr, nullptr, 0}, {"~F~ind...", "F7", C_FIND},
                    {"Find ~n~ext", "", C_AGAIN}, {"~R~eplace...", "", C_REPLACE}, {"~G~o to line...", "", C_GOTO}}},
        {"~P~rint", {{"~P~rint document...", "F2", C_PRINT}, {"Page ~l~ayout...", "", C_OPTIONS}}},
        {"~S~pell", {{"~C~heck spelling", "F9", C_SPELL}, {"~T~hesaurus", "Alt-T", C_THES}, {"~W~ord count", "", C_WORDS}}},
        {"~O~ptions", {{"~W~ord wrap", "", C_WRAP}, {"~T~abs...", "", C_TABS}, {"~C~olors...", "", C_COLORS},
                       {"~S~ettings...", "", C_OPTIONS}}},
        {"~H~elp", {{"~K~eys", "F1", C_HELP}, {"~A~bout...", "", C_INFO}}},
    };
    return m;
}

const HelpItem kProHelp[] = {
    {nullptr, "TYPING", -1, 0},
    {"F1", "Help", C_HELP, 0},
    {"F2", "Print", C_PRINT, 0},
    {"F3", "Copy block", C_COPY, 0},
    {"F4", "Delete line", C_DELLINE, 0},
    {"F5", "Underline", C_NONE, 0},
    {"F6", "Boldface", C_NONE, 0},
    {"F7", "Find", C_FIND, 0},
    {"F8", "Save", C_SAVE, 0},
    {"F9", "Check spelling", C_SPELL, 0},
    {"F10", "Menu bar", C_MENU, 0},
    {nullptr, "BLOCKS AND MORE", -1, 0},
    {"Shift+keys", "Highlight text", C_NONE, 0},
    {"Shift+Del", "Cut", C_CUT, 0},
    {"Shift+Ins", "Paste", C_PASTE, 0},
    {"Ctrl-U", "Undo", C_UNDO, 0},
    {"Alt-G", "Get a file", C_OPEN, 'G'},
    {"Alt-T", "Thesaurus", C_THES, 'T'},
    {"Alt-R", "Replace", C_REPLACE, 'R'},
};
const HelpItem kVolksHelp[] = {
    {nullptr, "TYPING", -1, 0},
    {"Esc", "Command menu", C_NONE, 0},
    {"F1", "Help", C_HELP, 0},
    {"F2", "Underline", C_NONE, 0},
    {"F3", "Boldface", C_NONE, 0},
    {"F4", "Center line", C_NONE, 0},
    {"F5", "Mark block", C_MARK, 0},
    {"F6", "Copy block", C_COPY, 0},
    {"F7", "Move block", C_CUT, 0},
    {"F8", "Delete line", C_DELLINE, 0},
    {"F9", "Find", C_FIND, 0},
    {"F10", "Find again", C_AGAIN, 0},
    {nullptr, "COMMAND MENU (Esc)", -1, 0},
    {"S L P", "Save, Load, Print", C_NONE, 0},
    {"F R", "Find, Replace", C_NONE, 0},
    {"C N", "Check spelling, New", C_NONE, 0},
    {"Q", "Quit", C_EXIT, 0},
};
const HelpItem kLeadHelp[] = {
    {nullptr, "FUNCTION KEYS", -1, 0},
    {"F1", "Help", C_HELP, 0},
    {"F2", "Save", C_SAVE, 0},
    {"F3", "Load", C_OPEN, 0},
    {"F4", "Print", C_PRINT, 0},
    {"F5", "Search", C_FIND, 0},
    {"F6", "Replace", C_REPLACE, 0},
    {"F7", "Bold", C_NONE, 0},
    {"F8", "Underline", C_NONE, 0},
    {"F9", "Spell", C_SPELL, 0},
    {"F10", "Exit", C_EXIT, 0},
    {nullptr, "SHIFTED", -1, 0},
    {"Shift-F3", "Copy", C_COPY, 0},
    {"Shift-F4", "Move", C_CUT, 0},
    {"Shift-F5", "Search again", C_AGAIN, 0},
    {"Shift-F7", "Center", C_NONE, 0},
    {"Shift-F9", "Thesaurus", C_THES, 0},
    {"Shift-F10", "Directory", C_DIR, 0},
};

const Brand kProBrand = {K_PROWRITE, "prowrite.", kProHelp, (int)(sizeof(kProHelp) / sizeof(kProHelp[0])),
                         "PROFESSIONAL WRITE HELP", "Professional Write", "Press F10 for the menu bar, F1 for help",
                         "Professional Write - look", "after Software Publishing Corporation's Professional Write 2 (1989)",
                         "About Professional Write", &proMenus()};
const Brand kVolksBrand = {K_VOLKS, "volks.", kVolksHelp, (int)(sizeof(kVolksHelp) / sizeof(kVolksHelp[0])),
                           "VOLKSWRITER 3 HELP", "VOLKSWRITER 3", "Press Esc for the command menu, F1 for help",
                           "Volkswriter 3 - look", "after Lifetree Software's Volkswriter 3 (1985)", "VOLKSWRITER 3", nullptr};
const Brand kLeadBrand = {K_LEADING, "leading.", kLeadHelp, (int)(sizeof(kLeadHelp) / sizeof(kLeadHelp[0])),
                          "LEADING EDGE HELP", "LEADING EDGE WORD PROCESSOR", "Ready.  Press F1 for help.",
                          "Leading Edge Word Processor - look", "after the Leading Edge Word Processor (1985)",
                          "LEADING EDGE", nullptr};

class ProWriteTheme : public MenuLook {
public:
    ProWriteTheme(App& a, Variant v)
        : MenuLook(a, v == V_PROWRITE ? kProBrand : v == V_VOLKS ? kVolksBrand : kLeadBrand), var(v) {}
    const wchar_t* name() const override {
        return var == V_PROWRITE ? L"Professional Write" : var == V_VOLKS ? L"Volkswriter 3" : L"Leading Edge Word Processor";
    }

    void draw(Screen& s) override {
        MenuLook::draw(s);
        if (var == V_VOLKS && cmdMenu) drawVolksMenu(s);
    }
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (cmdMenu) {
            volksKey(k);
            return;
        }
        bool typing = modal == MD_NONE && pr.type == Prompt::NONE;
        if (typing && !k.alt && !k.ctrl && var == V_VOLKS && k.vk == VK_ESCAPE) {
            Editor& e = E();
            if (e.selOn) e.endSel();
            else cmdMenu = true;
            eatChar = true;
            return;
        }
        if (typing && k.ctrl && !k.alt && k.vk == 'U' && var == V_PROWRITE) {
            run(C_UNDO);
            return;
        }
        if (typing && k.ctrl && !k.alt && (k.vk == 'B' || k.vk == 'U')) {
            E().toggleAttr(k.vk == 'B' ? A_BOLD : A_UNDER);
            return;
        }
        MenuLook::onKey(k);
    }
    void onChar(char32_t c) override {
        if (cmdMenu) {
            if (eatChar) eatChar = false;
            return;  // the letters arrive in onKey
        }
        MenuLook::onChar(c);
    }

protected:
    Variant var;
    std::vector<int> keyX;  // Professional Write: where each function key label starts
    bool cmdMenu = false;  // Volkswriter's command menu on the bottom lines

    bool busy() const override { return cmdMenu || MenuLook::busy(); }

    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        switch (var) {
            case V_PROWRITE: y = 1; h = H - 3; break;   // menu bar; function keys, status
            case V_VOLKS: y = 2; h = H - 3; break;      // status, ruler; command line
            default: y = 1; h = H - 4; break;           // status; the two-line key template, a message line
        }
        w = W;
    }
    bool altLetter(int vk) override { return var == V_PROWRITE && menuByLetter(vk); }

    bool fkey(int n, const Key& k) override {
        Editor& e = E();
        if (var == V_PROWRITE) {
            switch (n) {
                case 2: run(C_PRINT); return true;
                case 3: run(C_COPY); return true;
                case 4: run(C_DELLINE); return true;
                case 5: e.toggleAttr(A_UNDER); return true;
                case 6: e.toggleAttr(A_BOLD); return true;
                case 7: run(C_FIND); return true;
                case 8: run(C_SAVE); return true;
                case 9: run(C_SPELL); return true;
                case 10: run(C_MENU); return true;
                default: return false;
            }
        }
        if (var == V_VOLKS) {
            switch (n) {
                case 2: e.toggleAttr(A_UNDER); return true;
                case 3: e.toggleAttr(A_BOLD); return true;
                case 4: e.setAlign(AL_CENTER); return true;
                case 5: run(C_MARK); return true;
                case 6: run(C_COPY); return true;
                case 7: run(C_CUT); return true;
                case 8: run(C_DELLINE); return true;
                case 9: run(C_FIND); return true;
                case 10: run(C_AGAIN); return true;
                default: return false;
            }
        }
        if (k.shift) {
            switch (n) {
                case 3: run(C_COPY); return true;
                case 4: run(C_CUT); return true;
                case 5: run(C_AGAIN); return true;
                case 7: e.setAlign(AL_CENTER); return true;
                case 9: run(C_THES); return true;
                case 10: run(C_DIR); return true;
                default: return false;
            }
        }
        switch (n) {
            case 2: run(C_SAVE); return true;
            case 3: run(C_OPEN); return true;
            case 4: run(C_PRINT); return true;
            case 5: run(C_FIND); return true;
            case 6: run(C_REPLACE); return true;
            case 7: e.toggleAttr(A_BOLD); return true;
            case 8: e.toggleAttr(A_UNDER); return true;
            case 9: run(C_SPELL); return true;
            case 10: run(C_EXIT); return true;
            default: return false;
        }
    }

    void drawChrome(Screen& s) override {
        s.clear(P.text);
        if (var == V_PROWRITE) {
            drawMenuBar(s, modal == MD_MENU);
            s.fill(W - 8, 0, 8, 1, U' ', P.menu);
            s.text(W - 7, 0, clock(), P.menu);
        } else if (var == V_VOLKS) {
            drawVolksStatus(s);
            drawRuler(s, 1);
        } else {
            drawLeadStatus(s);
        }
    }

    // ---- Professional Write: the key line and the status line
    void drawStatus(Screen& s) override {
        if (var == V_VOLKS) {
            int y = H - 1;
            s.fill(0, y, W, 1, U' ', P.text);
            std::u32string t = !msg.empty() ? msg : U(B->welcome);
            s.text(0, y, U("Command: ") + t, P.bold, W);
            return;
        }
        if (var == V_LEADING) {
            drawLeadKeys(s);
            return;
        }
        int y = H - 2;
        s.fill(0, y, W, 1, U' ', P.text);
        const char* keys[][2] = {{"F1", "Help"}, {"F2", "Prnt"}, {"F3", "Copy"}, {"F4", "Del"}, {"F5", "Undl"},
                                 {"F6", "Bold"}, {"F7", "Find"}, {"F8", "Save"}, {"F9", "Spell"}, {"F10", "Menu"}};
        int x = 0;
        keyX.clear();
        for (auto& k : keys) {
            keyX.push_back(x);
            x += s.text(x, y, k[0], P.bold);
            x += s.text(x, y, U("-") + U(k[1]), P.text) + 1;
        }
        keyX.push_back(x);
        y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        if (!msg.empty() || modal == MD_MENU) {
            s.text(1, y, modal == MD_MENU && msg.empty() ? std::u32string(U"\x2190\x2192 choose a menu, Enter selects, Esc returns to typing")
                                                         : fitMsg(msg, W - 2),
                   P.status, W - 2);
            return;
        }
        Editor& e = E();
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        std::u32string t = U("Doc: ") + upper(docName(e)) + (e.doc->dirty ? U("*") : U("")) + U("   Page ") + itou(v.page) +
                           U("  Line ") + itou(v.lineInPage) + U("  Col ") + itou(e.curCol() + 1);
        s.text(1, y, t, P.status, W - 14);
        uint8_t a = e.attrAtCursor();
        std::u32string r = (a & A_BOLD ? U("Bold ") : U("")) + (a & A_UNDER ? U("Undl ") : U("")) + (e.overwrite ? U("Ovr") : U("Ins"));
        s.text(W - (int)r.size() - 1, y, r, P.status);
    }

    // ---- Volkswriter: status line and ruler at the top, the command menu at the bottom
    void drawVolksStatus(Screen& s) {
        Editor& e = E();
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        s.fill(0, 0, W, 1, U' ', P.sel);
        std::u32string t = U("VOLKSWRITER 3   ") + upper(docName(e)) + (e.doc->dirty ? U(" (changed)") : U("")) +
                           U("   Page ") + itou(v.page) + U("  Line ") + itou(v.lineInPage) + U("  Col ") + itou(e.curCol() + 1);
        s.text(1, 0, t, P.sel, W - 12);
        std::u32string r = e.overwrite ? U("OVERTYPE") : U("INSERT");
        s.text(W - (int)r.size() - 1, 0, r, P.sel);
    }
    void drawRuler(Screen& s, int y) {
        Editor& e = E();
        int L = 0, R = std::min(W - 1, std::max(10, tw - 1));
        std::u32string r;
        for (int c = 0; c < W; ++c) {
            char32_t ch = U'-';
            if (c == L) ch = U'L';
            else if (c == R) ch = U'R';
            else if (c > L && c < R && c % std::max(1, tabs) == 0) ch = U'T';
            else if (c > R) ch = U' ';
            r += ch;
        }
        s.text(0, y, r, P.bold);
        int cx = e.curCol() - e.leftCol;
        if (cx >= 0 && cx < W) s.put(cx, y, 0x25B2, P.bold);
    }
    struct VItem { char key; const char* label; int cmd; };
    static const std::vector<VItem>& volksItems() {
        static const std::vector<VItem> v = {
            {'S', "Save", C_SAVE}, {'L', "Load", C_OPEN}, {'P', "Print", C_PRINT}, {'F', "Find", C_FIND},
            {'R', "Replace", C_REPLACE}, {'C', "Check spelling", C_SPELL}, {'T', "Thesaurus", C_THES},
            {'D', "Directory", C_DIR}, {'N', "New document", C_NEW}, {'O', "Options", C_OPTIONS}, {'Q', "Quit", C_EXIT},
        };
        return v;
    }
    void drawVolksMenu(Screen& s) {
        int y = H - 2;
        s.fill(0, y, W, 2, U' ', P.sel);
        int x = 1;
        for (const VItem& it : volksItems()) {
            int w = (int)std::strlen(it.label) + 2;
            if (x + w > W) { y = H - 1; x = 1; }
            s.put(x, y, (char32_t)it.key, P.bold);
            s.text(x + 1, y, U(it.label + 1), P.sel);
            x += w;
        }
        s.text(W - 22, H - 1, "Esc returns to text", P.sel);
    }
    void volksKey(const Key& k) {
        eatChar = true;
        if (k.vk == VK_ESCAPE) { cmdMenu = false; return; }
        if (k.vk == FK(1)) { cmdMenu = false; run(C_HELP); return; }
        for (const VItem& it : volksItems())
            if (k.vk == it.key) {
                cmdMenu = false;
                run(it.cmd);
                return;
            }
    }

    // ---- Leading Edge: a status line above the text, the key template at the bottom
    void drawLeadStatus(Screen& s) {
        Editor& e = E();
        e.ensureLayout();
        const VLine& v = e.lay.lines[e.lay.lineOf(e.cur)];
        s.fill(0, 0, W, 1, U' ', P.status);
        std::u32string t = U("File: ") + upper(docName(e)) + (e.doc->dirty ? U("*") : U("")) + U("   Pg ") + itou(v.page) +
                           U("  Ln ") + itou(v.lineInPage) + U("  Col ") + itou(e.curCol() + 1);
        s.text(1, 0, t, P.status, W - 22);
        std::u32string r = U(e.overwrite ? "OVER" : "INS") + U("  LEADING EDGE");
        s.text(W - (int)r.size() - 1, 0, r, P.status);
    }
    void drawLeadKeys(Screen& s) {
        int y = H - 3;
        s.fill(0, y, W, 1, U' ', P.text);
        if (!msg.empty()) s.text(0, y, fitMsg(msg, W), P.bold, W);
        const char* top[] = {"Help", "Save", "Load", "Print", "Find", "Repl", "Bold", "Undl", "Spell", "Exit"};
        const char* bot[] = {"", "", "Copy", "Move", "Again", "", "Centr", "", "Thes", "Dir"};
        int slot = std::max(8, W / 10);
        for (int row = 0; row < 2; ++row) {
            int yy = H - 2 + row;
            s.fill(0, yy, W, 1, U' ', P.text);
            for (int i = 0; i < 10; ++i) {
                int x = i * slot;
                std::u32string n = (row ? U("S") : U("F")) + itou(i + 1);
                s.text(x, yy, n, P.text);
                const char* l = row ? bot[i] : top[i];
                if (*l) s.text(x + (int)n.size(), yy, pad(U(l), slot - (int)n.size() - 1), P.sel);
            }
        }
    }

    bool chromeClick(int x, int y) override {
        if (var == V_PROWRITE && y == H - 2) {
            int n = 0;
            for (int i = 0; i + 1 < (int)keyX.size(); ++i)
                if (x >= keyX[i] && x < keyX[i + 1]) n = i + 1;
            Key k;
            k.vk = FK(n);
            if (n >= 1 && n <= 10) {
                if (n == 1) run(C_HELP);
                else fkey(n, k);
                return true;
            }
        }
        if (var == V_LEADING && y >= H - 2) {
            int slot = std::max(8, W / 10), n = x / slot + 1;
            Key k;
            k.vk = FK(n);
            k.shift = y == H - 1;
            if (n >= 1 && n <= 10) {
                if (n == 1 && !k.shift) run(C_HELP);
                else fkey(n, k);
                return true;
            }
        }
        return false;
    }
};

}  // namespace

Theme* makeProWriteTheme(App& a) { return new ProWriteTheme(a, V_PROWRITE); }
Theme* makeVolkswriterTheme(App& a) { return new ProWriteTheme(a, V_VOLKS); }
Theme* makeLeadingEdgeTheme(App& a) { return new ProWriteTheme(a, V_LEADING); }
