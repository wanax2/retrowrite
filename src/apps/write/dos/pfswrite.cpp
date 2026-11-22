// pfswrite.cpp - PFS:Write (Software Publishing Corporation, 1983): the numbered Main Menu
// (Esc brings it back from the typing screen), a plain typing screen with the function-key
// line and the document / page / line status at the bottom; F5 underline, F6 boldface.
#include "menulook.h"

using namespace menulook;

namespace {

const HelpItem kPfsHelp[] = {
    {nullptr, "TYPING SCREEN", -1, 0},
    {"Esc", "Main Menu", C_NONE, 0},
    {"F1", "Help", C_HELP, 0},
    {"F5", "Underline", C_NONE, 0},
    {"F6", "Boldface", C_NONE, 0},
    {"F7", "Search", C_FIND, 0},
    {"F8", "Search again", C_AGAIN, 0},
    {"F10", "Save", C_SAVE, 0},
    {"Ctrl+Y", "Delete line", C_DELLINE, 0},
    {"Alt-R", "Replace", C_REPLACE, 'R'},
    {nullptr, "BLOCKS", -1, 0},
    {"Shift+keys", "Highlight text", C_NONE, 0},
    {"Shift+Del", "Cut", C_CUT, 0},
    {"Ctrl+Ins", "Copy", C_COPY, 0},
    {"Shift+Ins", "Paste", C_PASTE, 0},
    {"Alt-S", "Spell check", C_SPELL, 'S'},
    {"Alt-T", "Thesaurus", C_THES, 'T'},
    {"Alt-G", "Go to line", C_GOTO, 'G'},
    {"Alt-U", "Undo", C_UNDO, 'U'},
};

const Brand kPfsBrand = {K_PFS, "pfs.", kPfsHelp, (int)(sizeof(kPfsHelp) / sizeof(kPfsHelp[0])), "PFS:WRITE HELP", "PFS:WRITE",
                         "Press Esc for the Main Menu, F1 for help", "PFS:WRITE - look",
                         "after Software Publishing Corporation's PFS:Write (1983)", "PFS:WRITE", nullptr};

class PfsTheme : public MenuLook {
public:
    explicit PfsTheme(App& a) : MenuLook(a, kPfsBrand) { menu = 0; }
    const wchar_t* name() const override { return L"PFS:Write"; }

    void draw(Screen& s) override {
        MenuLook::draw(s);
        if (menu) drawMain(s);
    }
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (menu) {
            mainKey(k);
            return;
        }
        if (modal == MD_NONE && pr.type == Prompt::NONE && !k.alt && !k.ctrl) {
            Editor& e = E();
            if (k.vk == VK_ESCAPE) {
                if (e.selOn) e.endSel();
                else openMain(0);
                eatChar = true;
                return;
            }
            if (k.vk == FK(5) || k.vk == FK(6)) {
                e.toggleAttr(k.vk == FK(5) ? A_UNDER : A_BOLD);
                return;
            }
        }
        if (modal == MD_NONE && pr.type == Prompt::NONE && k.ctrl && !k.alt && (k.vk == 'B' || k.vk == 'U')) {
            E().toggleAttr(k.vk == 'B' ? A_BOLD : A_UNDER);
            return;
        }
        MenuLook::onKey(k);
    }
    void onChar(char32_t c) override {
        if (menu) {
            if (eatChar) {
                eatChar = false;
                return;
            }
            if (c >= U'1' && c <= U'9') choose((int)(c - U'0'));
            return;
        }
        MenuLook::onChar(c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (menu) {
            if (ev == ME_DOWN)
                for (int i = 0; i < (int)items().size(); ++i)
                    if (y == itemY0 + i * 2) {
                        sel = i;
                        choose(i + 1);
                        return;
                    }
            return;
        }
        MenuLook::onMouse(x, y, ev);
    }

protected:
    int menu = 0;  // 0 typing, 1 Main Menu, 2 Get/Save/Remove
    int sel = 0, itemY0 = 0;
    bool busy() const override { return menu != 0 || MenuLook::busy(); }

    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = 0;
        w = W;
        h = H - 2;
    }
    void drawChrome(Screen& s) override { s.clear(P.text); }
    bool fkey(int n, const Key& k) override {
        switch (n) {
            case 7: run(C_FIND); return true;
            case 8: run(C_AGAIN); return true;
            case 10: run(C_SAVE); return true;
            case 3: return true;  // not Open here: files come from the Main Menu
            default: return false;
        }
    }
    void drawStatus(Screen& s) override {
        int y = H - 2;
        s.fill(0, y, W, 2, U' ', P.text);
        const char* keys[][2] = {{"F1", "Help"}, {"F5", "Underline"}, {"F6", "Bold"}, {"F7", "Search"}, {"F10", "Save"}, {"Esc", "Main Menu"}};
        int x = 0;
        for (auto& k : keys) {
            x += s.text(x, y, k[0], P.status);
            x += s.text(x, y, U("-") + U(k[1]), P.text) + 2;
        }
        y = H - 1;
        s.fill(0, y, W, 1, U' ', P.status);
        if (!msg.empty()) {
            s.text(1, y, fitMsg(msg, W - 2), P.status, W - 2);
            return;
        }
        Editor& e = E();
        e.ensureLayout();
        int line = e.lay.lineOf(e.cur) + 1;
        int page = (line - 1) / 54 + 1;
        std::u32string t = U("Document: ") + upper(docName(e)) + (e.doc->dirty ? U(" *") : U("")) + U("    Page ") + itou(page) +
                           U("   Line ") + itou((line - 1) % 54 + 1) + U("   Col ") + itou(e.curCol() + 1);
        s.text(1, y, t, P.status, W - 12);
        uint8_t a = e.attrAtCursor();
        std::u32string r = (a & A_BOLD ? U("BOLD ") : U("")) + (a & A_UNDER ? U("UNDL ") : U("")) + (e.overwrite ? U("OVR") : U("INS"));
        s.text(W - (int)r.size() - 1, y, r, P.status);
    }

    std::vector<std::u32string> items() const {
        if (menu == 2) return {U("Get file"), U("Save file"), U("Remove file"), U("List files")};
        return {U("Type/Edit"), U("Define page"), U("Print"), U("Get/Save/Remove"), U("Clear"), U("Exit")};
    }
    void openMain(int which) {
        menu = which ? which : 1;
        sel = 0;
    }
    void drawMain(Screen& s) {
        s.clear(P.text);
        int cx = W / 2;
        const char* title = menu == 2 ? "GET/SAVE/REMOVE MENU" : "MAIN MENU";
        s.text(cx - 5, 2, "PFS:WRITE", P.bold);
        s.text(cx - (int)std::strlen(title) / 2, 4, title, P.bold);
        auto it = items();
        itemY0 = 7;
        int x0 = cx - 14;
        for (int i = 0; i < (int)it.size(); ++i) {
            std::u32string line = itou(i + 1) + U(". ") + it[i];
            s.text(x0, itemY0 + i * 2, pad(line, 28), i == sel ? P.sel : P.text);
        }
        int yq = itemY0 + (int)it.size() * 2 + 1;
        s.text(x0, yq, U("Selection: ") + itou(sel + 1), P.text);
        s.curX = x0 + 11;
        s.curY = yq;
        s.curOn = true;
        s.curBlock = false;
        s.fill(0, H - 1, W, 1, U' ', P.status);
        s.text(1, H - 1, menu == 2 ? "Type a number and press Enter.   Esc-Main Menu" : "Type a number and press Enter.   F1-Help",
               P.status, W - 2);
        s.text(W - 22, H - 1, U("Document: ") + upper(docName(E())), P.status, 21);
    }
    void mainKey(const Key& k) {
        eatChar = true;
        int n = (int)items().size();
        switch (k.vk) {
            case VK_UP: sel = (sel + n - 1) % n; return;
            case VK_DOWN: sel = (sel + 1) % n; return;
            case VK_RETURN: choose(sel + 1); return;
            case VK_ESCAPE:
                if (menu == 2) menu = 1;
                else menu = 0;  // back to typing
                return;
            case FK(1):
                menu = 0;
                run(C_HELP);
                return;
            default: break;
        }
        eatChar = false;  // digits arrive as characters
    }
    void choose(int i) {
        if (menu == 2) {
            menu = 0;
            switch (i) {
                case 1: run(C_OPEN); break;
                case 2: run(C_SAVEAS); break;
                case 3:
                    askFile(U("Remove (delete) file: "), [this](const std::wstring& p) {
                        askYN(fromW(fileNameOf(p)) + U(" will be deleted from the disk.  Delete it (Y/N)? "), [this, p](bool y) {
                            if (!y) return;
                            if (deleteFileW(p)) say(U("Removed ") + fromW(fileNameOf(p)));
                            else error("That file could not be removed.");
                        });
                    });
                    break;
                case 4: run(C_DIR); break;
                default: menu = 2; break;
            }
            return;
        }
        switch (i) {
            case 1: menu = 0; break;
            case 2:
                menu = 0;
                run(C_OPTIONS);
                break;
            case 3:
                menu = 0;
                run(C_PRINT);
                break;
            case 4:
                menu = 2;
                sel = 0;
                break;
            case 5:
                menu = 0;
                closeCurrent();  // asks to save first
                break;
            case 6:
                menu = 0;
                run(C_EXIT);
                break;
            default: break;
        }
    }
};

}  // namespace

Theme* makePfsWriteTheme(App& a) { return new PfsTheme(a); }
