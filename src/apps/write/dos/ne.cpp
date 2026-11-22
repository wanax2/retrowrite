// ne.cpp - the Norton Editor (Peter Norton Computing, 1990): Stephen Ross's small, fast
// programmer's editor. A blue screen with one reversed status line at the top (the file, line and
// column, Insert / Overwrite), F3 as the prefix of the file commands (F3 E saves and exits, F3 Q
// quits, F3 S saves ...), F4 marking whole lines, pull-down menus on F10, and the condensed display
// (F8): only the lines that start in column 1 - the procedure headings of a program - so you can
// move through the outline and drop back into the full text at the line you want.
#include <cwctype>
#include "menulook.h"

using namespace menulook;

namespace {

enum {
    NE_CONDENSE = 200, NE_WRITEBLOCK, NE_SAVEEXIT, NE_QUIT, NE_F3, NE_COPYBLOCK, NE_MOVEBLOCK, NE_DELBLOCK, NE_CASE,
};

const std::vector<MMenu>& neMenus() {
    static const std::vector<MMenu> m = {
        {"~F~ile", {{"~L~oad file...", "F3 L", C_OPEN}, {"~N~ew file", "F3 N", C_NEW}, {"~S~ave", "F3 S", C_SAVE},
                    {"Save ~a~s...", "", C_SAVEAS}, {"~R~ead file in...", "F3 R", C_INSERTFILE},
                    {"~W~rite block...", "F3 W", NE_WRITEBLOCK}, {nullptr, nullptr, 0}, {"~P~rint...", "F3 P", C_PRINT},
                    {nullptr, nullptr, 0}, {"Save and ~e~xit", "F3 E", NE_SAVEEXIT}, {"~Q~uit", "F3 Q", NE_QUIT}}},
        {"~E~dit", {{"~M~ark lines", "F4", C_MARK}, {"~C~opy block", "Alt+C", NE_COPYBLOCK},
                    {"Mo~v~e block", "Alt+M", NE_MOVEBLOCK}, {"~D~elete block", "Alt+D", NE_DELBLOCK},
                    {nullptr, nullptr, 0}, {"Delete ~l~ine", "Ctrl+Y", C_DELLINE}, {"Change c~a~se", "F9", NE_CASE},
                    {"~U~ndo", "Ctrl+U", C_UNDO}}},
        {"~S~earch", {{"~F~ind...", "F5", C_FIND}, {"Find ~n~ext", "Shift+F5", C_AGAIN}, {"~R~eplace...", "F6", C_REPLACE},
                      {"~G~o to line...", "Ctrl+G", C_GOTO}}},
        {"~V~iew", {{"~C~ondensed display", "F8", NE_CONDENSE}, {"~N~ext file", "F7", C_NEXTFILE},
                    {"~F~iles open...", "", C_FILES}}},
        {"~O~ptions", {{"~A~uto indent", "", C_INDENT}, {"~W~ord wrap", "", C_WRAP}, {"~T~ab size...", "", C_TABS},
                       {"~C~olors", "", C_COLORS}}},
        {"~H~elp", {{"~K~eys", "F1", C_HELP}, {"~A~bout...", "", C_INFO}}},
    };
    return m;
}

const HelpItem kNeHelp[] = {
    {nullptr, "FILE COMMANDS (F3, then the letter)", -1, 0},
    {"F3 E", "Save the file and exit", NE_SAVEEXIT, 0},
    {"F3 Q", "Quit (asks to save)", NE_QUIT, 0},
    {"F3 S", "Save the file", C_SAVE, 0},
    {"F3 L / F3 N", "Load a file / new file", C_OPEN, 0},
    {"F3 R / F3 W", "Read in a file / write the block", C_INSERTFILE, 0},
    {"F3 P", "Print", C_PRINT, 0},
    {nullptr, "BLOCKS", -1, 0},
    {"F4", "Mark lines (again: end the block)", C_MARK, 0},
    {"Alt+C / Alt+M", "Copy / move the block here", NE_COPYBLOCK, 'C'},
    {"Alt+D", "Delete the block", NE_DELBLOCK, 'D'},
    {nullptr, "SEARCH AND VIEW", -1, 0},
    {"F5 / Shift+F5", "Find / find next", C_FIND, 0},
    {"F6", "Find and replace", C_REPLACE, 0},
    {"F8", "Condensed display", NE_CONDENSE, 0},
    {"F9", "Change the case of a word", NE_CASE, 0},
    {"Ctrl+Y / Ctrl+U", "Delete line / undo", C_DELLINE, 0},
    {"F10 or Alt", "The menus", C_MENU, 0},
};

const Brand kNeBrand = {K_NE, "ne.", kNeHelp, (int)(sizeof(kNeHelp) / sizeof(kNeHelp[0])),
                        "Norton Editor keys", "The Norton Editor", "F1 Help  F3 File  F4 Mark  F5 Find  F8 Condense  F10 Menu",
                        "The Norton Editor - look", "after the Norton Editor 2 (Peter Norton Computing, 1990)", "About",
                        &neMenus()};

class NortonEditorTheme : public MenuLook {
public:
    explicit NortonEditorTheme(App& a) : MenuLook(a, kNeBrand) { msg.clear(); }
    const wchar_t* name() const override { return L"The Norton Editor"; }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (f3 && modal == MD_NONE && pr.type == Prompt::NONE) {
            f3 = false;
            eatChar = true;
            int c = 0;
            switch (k.vk) {
                case 'E': c = NE_SAVEEXIT; break;
                case 'Q': c = NE_QUIT; break;
                case 'S': c = C_SAVE; break;
                case 'L': c = C_OPEN; break;
                case 'N': c = C_NEW; break;
                case 'R': c = C_INSERTFILE; break;
                case 'W': c = NE_WRITEBLOCK; break;
                case 'P': c = C_PRINT; break;
                case 'A': c = C_SAVEAS; break;
                default: say(U("F3: E exit, Q quit, S save, L load, N new, R read, W write block, P print")); return;
            }
            msg.clear();
            run(c);
            return;
        }
        if (condensed && modal == MD_NONE && pr.type == Prompt::NONE) {
            condKey(k);
            return;
        }
        MenuLook::onKey(k);
    }
    void onChar(char32_t c) override {
        if (condensed && modal == MD_NONE && pr.type == Prompt::NONE) return;
        MenuLook::onChar(c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (condensed && modal == MD_NONE && pr.type == Prompt::NONE) {
            if ((ev == ME_DOWN || ev == ME_DBL) && y >= ty && y < ty + th) {
                int i = condTop + (y - ty);
                if (i < (int)cond.size()) {
                    condSel = i;
                    if (ev == ME_DBL) leaveCondensed(true);
                }
            }
            return;
        }
        MenuLook::onMouse(x, y, ev);
    }
    void onWheel(int lines) override {
        if (condensed && modal == MD_NONE) {
            condSel = std::clamp(condSel + lines, 0, std::max(0, (int)cond.size() - 1));
            return;
        }
        MenuLook::onWheel(lines);
    }

protected:
    bool f3 = false, condensed = false, marking = false;
    int blkA = -1, blkB = -1, markFrom = 0;  // the marked lines (paragraphs)

    bool haveBlock() {
        int np = (int)E().doc->paras.size();
        if (blkA < 0 || blkA >= np) {
            say(U("No block marked: F4 on the first line, F4 on the last."));
            blkA = blkB = -1;
            return false;
        }
        blkB = std::min(blkB, np - 1);
        return true;
    }
    std::u32string blockText() {
        Editor& e = E();
        std::u32string t;
        for (int p = blkA; p <= blkB; ++p) {
            for (const Ch& c : e.doc->paras[p].t) t += (char32_t)c.c;
            t += U'\n';
        }
        return t;
    }
    void eraseLines(int a, int b) {
        Editor& e = E();
        int np = (int)e.doc->paras.size();
        if (b + 1 < np) {
            e.moveTo(Pos{a, 0}, false);
            e.moveTo(Pos{b + 1, 0}, true);
        } else if (a > 0) {
            e.moveTo(Pos{a - 1, (int)e.doc->paras[a - 1].t.size()}, false);
            e.moveTo(Pos{b, (int)e.doc->paras[b].t.size()}, true);
        } else {
            e.moveTo(Pos{0, 0}, false);
            e.moveTo(Pos{b, (int)e.doc->paras[b].t.size()}, true);
        }
        e.deleteSel();
    }
    std::vector<int> cond;  // the paragraphs shown condensed
    int condSel = 0, condTop = 0;

    static bool isHeading(const Para& p) {
        if (p.t.empty()) return false;
        char32_t c = p.t[0].c;
        return c != U' ' && c != U'\t' && c != U'{' && c != U'}';
    }
    void enterCondensed() {
        Editor& e = E();
        cond.clear();
        condSel = 0;
        for (int i = 0; i < (int)e.doc->paras.size(); ++i)
            if (isHeading(e.doc->paras[i])) {
                if (i <= e.cur.p) condSel = (int)cond.size();
                cond.push_back(i);
            }
        if (cond.empty()) {
            say(U("No lines start in column 1: nothing to condense."));
            return;
        }
        condensed = true;
        condTop = std::max(0, condSel - th / 2);
    }
    void leaveCondensed(bool go) {
        condensed = false;
        if (go && condSel < (int)cond.size()) {
            Editor& e = E();
            e.endSel();
            e.moveTo(Pos{cond[condSel], 0}, false);
        }
    }
    void condKey(const Key& k) {
        int n = (int)cond.size();
        eatChar = true;
        switch (k.vk) {
            case VK_UP: condSel = std::max(0, condSel - 1); return;
            case VK_DOWN: condSel = std::min(n - 1, condSel + 1); return;
            case VK_PRIOR: condSel = std::max(0, condSel - (th - 1)); return;
            case VK_NEXT: condSel = std::min(n - 1, condSel + (th - 1)); return;
            case VK_HOME: condSel = 0; return;
            case VK_END: condSel = n - 1; return;
            case VK_RETURN: case FK(8): leaveCondensed(true); return;
            case VK_ESCAPE: leaveCondensed(false); return;
            case FK(1): run(C_HELP); return;
            case FK(10): openMenu(menuSel); return;
            default: break;
        }
        if (k.alt && menuByLetter(k.vk)) return;
        say(U("Condensed display: \x18\x19 move, Enter or F8 expands at the line, Esc returns."));
    }

    bool lookCmd(int cmd) override {
        Editor& e = E();
        switch (cmd) {
            case NE_CONDENSE:
                if (condensed) leaveCondensed(true);
                else enterCondensed();
                return true;
            case NE_SAVEEXIT:
                if (e.doc->dirty) saveCurrent([this]() { exitCheck(); });
                else exitCheck();
                return true;
            case NE_QUIT: exitCheck(); return true;
            case NE_WRITEBLOCK: {
                if (!haveBlock()) return true;
                std::u32string t = blockText();
                askFile(U("Write block to file: "), [this, t](const std::wstring& p) {
                    std::string out;
                    for (char32_t c : t) {
                        if (c == U'\n') out += "\r\n";
                        else out += toUtf8(std::u32string(1, c));
                    }
                    if (writeFileBytes(p, out)) say(U("Block written to ") + fromW(fileNameOf(p)));
                    else error(L"Can't write " + p);
                });
                return true;
            }
            case NE_COPYBLOCK:
            case NE_MOVEBLOCK: {
                if (!haveBlock()) return true;
                int at = e.cur.p, n = blkB - blkA + 1;
                if (cmd == NE_MOVEBLOCK && at > blkA && at <= blkB) {
                    say(U("The cursor is inside the block."));
                    return true;
                }
                std::u32string t = blockText();
                e.endSel();
                e.moveTo(Pos{at, 0}, false);
                e.insertText(t);
                if (cmd == NE_MOVEBLOCK) {
                    if (at <= blkA) {
                        blkA += n;
                        blkB += n;
                    }
                    eraseLines(blkA, blkB);
                    int dst = at <= blkA - n ? at : at - n;
                    e.moveTo(Pos{std::max(0, dst), 0}, false);
                    blkA = blkB = -1;
                    say(U("Block moved."));
                } else {
                    if (at <= blkA) {
                        blkA += n;
                        blkB += n;
                    }
                    e.moveTo(Pos{at, 0}, false);
                    say(U("Block copied."));
                }
                return true;
            }
            case NE_DELBLOCK:
                if (!haveBlock()) return true;
                eraseLines(blkA, blkB);
                e.moveTo(Pos{std::min(blkA, (int)e.doc->paras.size() - 1), 0}, false);
                blkA = blkB = -1;
                say(U("Block deleted."));
                return true;
            case NE_CASE: {
                Pos a, b;
                if (!e.wordAt(a, b)) return true;
                std::u32string w = e.doc->text(a, b);
                bool allUp = upper(w) == w;
                std::u32string r;
                for (char32_t c : w) r += allUp ? (char32_t)std::towlower((wint_t)c) : upc(c);
                e.moveTo(a, false);
                e.moveTo(b, true);
                e.deleteSel();
                for (char32_t c : r) e.typeChar(c);
                return true;
            }
            case C_MARK:
                // F4: the first line of the block, then the last; a third F4 unmarks
                if (marking) {
                    marking = false;
                    blkA = std::min(markFrom, e.cur.p);
                    blkB = std::max(markFrom, e.cur.p);
                    say(itou(blkB - blkA + 1) + U(" line(s) marked: Alt+C copy, Alt+M move, Alt+D delete, F3 W write, F4 unmarks."));
                } else if (blkA >= 0) {
                    blkA = blkB = -1;
                    say(U("Block unmarked."));
                } else {
                    marking = true;
                    markFrom = e.cur.p;
                    say(U("Marking lines: move to the last line, then F4 again."));
                }
                return true;
            default: return false;
        }
    }

    void textRect(int& x, int& y, int& w, int& h) override {
        x = 0;
        y = 1;
        w = W;
        h = H - 1;
    }
    bool altLetter(int vk) override {
        if (vk == 'C') { run(NE_COPYBLOCK); return true; }
        if (vk == 'M') { run(NE_MOVEBLOCK); return true; }
        if (vk == 'D') { run(NE_DELBLOCK); return true; }
        return menuByLetter(vk);
    }
    bool fkey(int n, const Key& k) override {
        switch (n) {
            case 3:
                f3 = true;
                say(U("File: E exit  Q quit  S save  L load  N new  R read  W write block  P print"));
                return true;
            case 4: run(C_MARK); return true;
            case 5: run(k.shift ? C_AGAIN : C_FIND); return true;
            case 6: run(C_REPLACE); return true;
            case 7: run(C_NEXTFILE); return true;
            case 8: run(NE_CONDENSE); return true;
            case 9: run(NE_CASE); return true;
            case 2: run(C_SAVE); return true;
            default: return false;
        }
    }
    void drawChrome(Screen& s) override {
        s.clear(P.text);
        if (modal == MD_MENU) drawMenuBar(s, true);
    }
    void drawFrameExtras(Screen& s) override {
        if (!condensed) {
            Editor& e = E();
            int a = blkA, b = blkB;
            if (marking) {
                a = std::min(markFrom, e.cur.p);
                b = std::max(markFrom, e.cur.p);
            }
            if (a < 0) return;
            for (int r = 0; r < th; ++r) {
                int li = e.top + r;
                if (li >= (int)e.lay.lines.size()) break;
                int p = e.lay.lines[li].p;
                if (p >= a && p <= b)
                    for (int x = tx; x < tx + tw; ++x) s.attr(x, ty + r, P.sel);
            }
            return;
        }
        Editor& e = E();
        s.fill(tx, ty, tw, th, U' ', P.text);
        if (condSel < condTop) condTop = condSel;
        if (condSel >= condTop + th) condTop = condSel - th + 1;
        for (int r = 0; r < th && condTop + r < (int)cond.size(); ++r) {
            int i = condTop + r;
            const Para& p = e.doc->paras[cond[i]];
            std::u32string line;
            for (const Ch& c : p.t) {
                if ((int)line.size() >= tw) break;
                line += c.c == U'\t' ? U' ' : (char32_t)c.c;
            }
            uint8_t at = i == condSel ? P.sel : P.text;
            if (i == condSel) s.fill(tx, ty + r, tw, 1, U' ', at);
            s.text(tx, ty + r, line, at, tw);
        }
    }
    void drawStatus(Screen& s) override {
        if (modal == MD_MENU) return;
        Editor& e = E();
        uint8_t a = P.bar;
        s.fill(0, 0, W, 1, U' ', a);
        std::u32string file = e.doc->path.empty() ? std::u32string(U"NONAME") : upper(fromW(e.doc->path));
        std::u32string left = U" " + file + (e.doc->dirty ? U" *" : U"") + U"   ";
        char pos[48];
        if (condensed)
            std::snprintf(pos, sizeof pos, "CONDENSED  %d/%d ", condSel + 1, (int)cond.size());
        else
            std::snprintf(pos, sizeof pos, "Line %-5d Col %-3d %s ", e.cur.p + 1, e.curCol() + 1,
                          e.overwrite ? "Overwrite" : "Insert   ");
        std::u32string right = U(pos);
        int room = W - (int)right.size() - 1;
        if (!msg.empty()) left += msg;
        else if (f3) left = U" F3: E exit  Q quit  S save  L load  N new  R read  W write  P print";
        else if ((int)(left.size() + std::strlen(B->welcome)) < room) left += U(B->welcome);
        s.text(0, 0, left, a, room);
        s.text(W - (int)right.size(), 0, right, a);
    }
    bool chromeClick(int x, int y) override {
        if (y == 0) {
            openMenu(0);
            return true;
        }
        return false;
    }
};

}  // namespace

Theme* makeNortonEditorTheme(App& a) { return new NortonEditorTheme(a); }
