// hostedit.cpp - two DOS editors that brought the IBM mainframe's editors to the PC:
//   KEDIT 5 (Mansfield Software Group, 1990), after VM/CMS's XEDIT: the file id line at the top,
//     the current line held in the middle of the screen, the "=====" prefix area, "* * * Top of
//     File * * *", the "====>" command line and a status line at the bottom.
//   SPF/PC 2 (Command Technology Corporation, 1987), after MVS's ISPF editor: "EDIT ---- file ----
//     COLUMNS 001 072", "COMMAND ===>  SCROLL ===> PAGE", six-digit line numbers, TOP OF DATA and
//     BOTTOM OF DATA, PF keys (F3 END, F7/F8 UP/DOWN, F5 RFIND, F6 RCHANGE).
// Both edit the open document a line per paragraph: commands typed on the command line (LOCATE,
// CHANGE, FIND, SORT, FILE, SAVE ...) and prefix (line) commands typed over the prefix area
// (I, D, DD, C/CC and M/MM with F/P or A/B, " or R to repeat, / for the current line), which run
// when Enter is pressed. Built from what is remembered of the programs, "after" them.
#include <algorithm>
#include <windows.h>
#include <map>
#include "look.h"

using namespace look;

namespace {

enum Variant { V_KEDIT, V_SPF };
enum Focus { F_CMD, F_TEXT, F_PREFIX };

std::u32string upperS(std::u32string s) {
    for (auto& c : s) c = upc(c);
    return s;
}
std::u32string trimS(const std::u32string& s) {
    size_t a = s.find_first_not_of(U' ');
    if (a == std::u32string::npos) return U"";
    size_t b = s.find_last_not_of(U' ');
    return s.substr(a, b - a + 1);
}
std::u32string paraText(const Para& p) {
    std::u32string s;
    for (const Ch& c : p.t) s += c.c;
    return s;
}
Para makePara(const std::u32string& s) {
    Para p;
    for (char32_t c : s) p.t.push_back(Ch(c, 0));
    return p;
}
// "Abbrev" matches a command whose first min letters are given (LOCATE: L, LO, LOC ...)
bool isCmd(const std::u32string& w, const char* name, int min) {
    std::u32string n = U(name);
    return (int)w.size() >= min && w.size() <= n.size() && n.compare(0, w.size(), w) == 0;
}

class HostEditTheme : public LookBase {
public:
    HostEditTheme(App& a, Variant v) : LookBase(a), var(v) {}
    const wchar_t* name() const override { return var == V_KEDIT ? L"KEDIT" : L"SPF/PC"; }

    void onActivate() override {
        focus = F_CMD;
        prefix.clear();
        curL = std::min(E().cur.p, (int)E().doc->paras.size() - 1);
        topL = std::max(-1, curL - 3);
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        Editor& e = E();
        setLayout(e, false, 100000, 8, 0, false);
        e.ensureLayout();
        int n = (int)e.doc->paras.size();
        curL = std::clamp(curL, -1, n - 1);
        if (focus != F_CMD) curL = std::clamp(e.cur.p, 0, n - 1);
        s.clear(var == V_KEDIT ? cText() : AT(LIGHTGRAY, BLACK));
        s.curOn = false;
        if (var == V_KEDIT) drawKedit(s);
        else drawSpf(s);
        if (pr.type != Prompt::NONE) {
            int y = var == V_KEDIT ? H - 1 : 1;
            s.fill(0, y, W, 1, U' ', cMsg());
            drawPrompt(s, 0, y, cMsg(), cMsg());
        }
    }

    // ============================================================ input
    void onKey(const Key& k) override {
        eatChar = false;
        if (pr.type != Prompt::NONE) {
            if (promptKey(k)) eatChar = true;
            return;
        }
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        msg.clear();
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        // function keys (PF keys)
        if (k.vk >= VK_F1 && k.vk <= VK_F12 && !k.ctrl && !k.alt) {
            eatChar = true;
            pfKey(k.vk - VK_F1 + 1, k.shift);
            return;
        }
        if (k.vk == VK_HOME && !k.ctrl && (var == V_SPF || focus != F_TEXT || e.curCol() == 0)) {
            // KEDIT's Home and SPF's Home: between the command line and the text
            if (focus == F_CMD) {
                focus = F_TEXT;
                e.moveTo(Pos{std::clamp(curL < 0 ? 0 : curL, 0, n - 1), 0}, false);
            } else focus = F_CMD;
            return;
        }
        if (k.vk == VK_RETURN) {
            eatChar = true;
            enterKey();
            return;
        }
        if (k.vk == VK_PRIOR || k.vk == VK_NEXT) {
            page(k.vk == VK_NEXT ? 1 : -1);
            return;
        }
        if (k.ctrl && !k.alt && k.vk == 'Z') { e.undo(); return; }
        if (k.ctrl && !k.alt && k.vk == 'Y') { e.redo(); return; }
        if (k.vk == VK_INSERT) {
            e.overwrite = !e.overwrite;
            return;
        }
        if (focus == F_CMD) cmdKey(k);
        else if (focus == F_PREFIX) prefixKey(k);
        else textKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (pr.type != Prompt::NONE) {
            promptChar(c);
            return;
        }
        if (c < 32) return;
        Editor& e = E();
        if (focus == F_CMD) {
            if (overCmd && ccur < (int)cmd.size()) cmd[ccur] = c;
            else cmd.insert(cmd.begin() + ccur, c);
            ++ccur;
        } else if (focus == F_PREFIX) {
            std::u32string& p = prefix[e.cur.p];
            if (p.empty()) pcur = 0;
            if (pcur < (int)p.size()) p[pcur] = c;
            else p += c;
            pcur = std::min(pcur + 1, pw() - 1);
            if (pcur >= pw() - 1 && (int)p.size() >= pw()) {  // typed past the prefix area: into the text
                focus = F_TEXT;
                e.moveTo(Pos{e.cur.p, 0}, false);
            }
        } else {
            e.typeChar(c);
            if (var == V_KEDIT) curL = e.cur.p;
        }
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (pr.type != Prompt::NONE) return;
        Editor& e = E();
        if (y == cmdRow()) {
            focus = F_CMD;
            ccur = std::clamp(x - cmdX(), 0, (int)cmd.size());
            return;
        }
        int L = lineAtRow(y);
        if (L < 0 || L >= (int)e.doc->paras.size() || y < fileTop() || y > fileBottom()) return;
        if (x < pw()) {
            focus = F_PREFIX;
            pcur = std::min(x, pw() - 1);
            e.moveTo(Pos{L, 0}, false);
        } else {
            focus = F_TEXT;
            int col = x - pw() - 1 + hcol;
            e.moveTo(Pos{L, std::clamp(col, 0, (int)e.doc->paras[L].t.size())}, false);
        }
        if (var == V_KEDIT) curL = L;
    }
    void onWheel(int lines) override {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        if (var == V_KEDIT) curL = std::clamp(curL + lines, -1, n - 1);
        else topL = std::clamp(topL + lines, -1, n);
        if (focus != F_CMD) focus = F_CMD;
    }

private:
    Variant var;
    Focus focus = F_CMD;
    std::u32string cmd, lastCmd;
    std::vector<std::u32string> history;
    int ccur = 0, histPos = -1;
    bool overCmd = false;
    std::map<int, std::u32string> prefix;  // line -> prefix command typed over its prefix area
    int pcur = 0;
    int curL = 0;     // KEDIT: the current line (-1 = Top of File)
    int topL = -1;    // SPF: the first line shown (-1 = TOP OF DATA)
    int hcol = 0;     // the first text column shown
    bool numbers = false;  // KEDIT: SET NUMBER ON shows line numbers in the prefix area
    std::u32string findStr, chFrom, chTo;
    bool findBack = false;
    int saves = 0, alt = 0;  // KEDIT's Alt= count (changes since the last save)
    int lastVersion = -1;

    // ---- colours
    uint8_t cText() const { return var == V_KEDIT ? AT(WHITE, BLUE) : AT(LIGHTGREEN, BLACK); }
    uint8_t cCur() const { return var == V_KEDIT ? AT(YELLOW, BLUE) : AT(LIGHTGREEN, BLACK); }
    uint8_t cPrefix() const { return var == V_KEDIT ? AT(LIGHTCYAN, BLUE) : AT(LIGHTCYAN, BLACK); }
    uint8_t cMark() const { return var == V_KEDIT ? AT(LIGHTCYAN, BLUE) : AT(LIGHTCYAN, BLACK); }
    uint8_t cId() const { return var == V_KEDIT ? AT(BLACK, CYAN) : AT(WHITE, BLACK); }
    uint8_t cCmd() const { return var == V_KEDIT ? AT(WHITE, BLACK) : AT(LIGHTGREEN, BLACK); }
    uint8_t cInput() const { return var == V_KEDIT ? AT(WHITE, BLACK) : AT(LIGHTCYAN, BLACK); }
    uint8_t cMsg() const { return var == V_KEDIT ? AT(BLACK, CYAN) : AT(WHITE, BLACK); }
    uint8_t cBlock() const { return var == V_KEDIT ? AT(BLUE, LIGHTGRAY) : AT(BLACK, LIGHTGREEN); }

    // ---- geometry
    int pw() const { return var == V_KEDIT ? 5 : 6; }  // prefix area width (a blank column follows)
    int fileTop() const { return var == V_KEDIT ? 1 : 2; }
    int fileBottom() const { return var == V_KEDIT ? H - 3 : H - 1; }
    int cmdRow() const { return var == V_KEDIT ? H - 2 : 1; }
    int cmdX() const { return var == V_KEDIT ? 6 : 14; }
    int midRow() const { return fileTop() + (fileBottom() - fileTop()) / 2; }
    int textW() const { return std::max(10, W - pw() - 1); }
    // the line shown on a screen row: -1 = Top of File, n = End of File
    int lineAtRow(int y) const {
        if (var == V_KEDIT) return curL + (y - midRow());
        return topL + (y - fileTop());
    }
    int rowOfLine(int L) const {
        if (var == V_KEDIT) return midRow() + (L - curL);
        return fileTop() + (L - topL);
    }
    void keepVisible() {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        if (var == V_KEDIT) {
            curL = std::clamp(e.cur.p, 0, n - 1);
        } else {
            int rows = fileBottom() - fileTop() + 1;
            if (e.cur.p < topL) topL = e.cur.p;
            if (e.cur.p > topL + rows - 1) topL = e.cur.p - rows + 1;
        }
        int col = e.curCol();
        if (col < hcol) hcol = col;
        if (col >= hcol + textW()) hcol = col - textW() + 1;
    }

    void drawLine(Screen& s, int y, int L, int n) {
        Editor& e = E();
        int tw = textW();
        bool isCur = var == V_KEDIT && L == curL;
        if (L < -1 || L > n) return;
        if (L == -1 || L == n) {
            if (var == V_KEDIT) {
                s.text(0, y, U"=====", cPrefix());
                std::u32string m = L == -1 ? U"* * * Top of File * * *" : U"* * * End of File * * *";
                s.text(pw() + 1, y, m, isCur ? cCur() : cMark(), tw);
            } else {
                s.text(0, y, U"******", cMark());
                std::u32string m = L == -1 ? U" TOP OF DATA " : U" BOTTOM OF DATA ";
                int stars = std::max(0, tw - (int)m.size());
                std::u32string line = std::u32string(stars / 2, U'*') + m + std::u32string(stars - stars / 2, U'*');
                s.text(pw() + 1, y, line, cMark(), tw);
            }
            auto it = prefix.find(L);
            if (it != prefix.end() && L == -1) s.text(0, y, it->second, cInput(), pw());
            return;
        }
        // prefix area
        auto it = prefix.find(L);
        std::u32string pf;
        if (it != prefix.end()) pf = it->second;
        else if (var == V_SPF) {
            char b[16];
            std::snprintf(b, sizeof b, "%06d", std::min(999999, (L + 1) * 100));
            pf = U(b);
        } else if (numbers) {
            char b[16];
            std::snprintf(b, sizeof b, "%5d", L + 1);
            pf = U(b);
        } else pf = U"=====";
        while ((int)pf.size() < pw()) pf += U' ';
        s.text(0, y, pf, it != prefix.end() ? cInput() : cPrefix(), pw());
        // text
        const Para& P = e.doc->paras[L];
        Pos a, b;
        bool sel = e.hasSel() && (e.selRange(a, b), true);
        uint8_t base = isCur ? cCur() : cText();
        if (isCur && var == V_KEDIT) s.fill(pw() + 1, y, tw, 1, U' ', base);
        for (int c = 0; c < tw; ++c) {
            int i = c + hcol;
            if (i >= (int)P.t.size()) break;
            char32_t ch = P.t[i].c;
            if (ch < 32) ch = U' ';
            bool in = sel && Pos{L, i} >= a && Pos{L, i} < b;
            uint8_t at = in ? cBlock() : base;
            if (var == V_SPF && (P.t[i].a & A_BOLD)) at = AT(WHITE, BLACK);
            s.put(pw() + 1 + c, y, ch, at);
        }
    }

    void drawFileArea(Screen& s) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        for (int y = fileTop(); y <= fileBottom(); ++y) drawLine(s, y, lineAtRow(y), n);
        if (focus == F_TEXT || focus == F_PREFIX) {
            keepVisible();
            int y = rowOfLine(e.cur.p);
            s.curOn = y >= fileTop() && y <= fileBottom();
            s.curY = y;
            s.curX = focus == F_PREFIX ? std::min(pcur, pw() - 1) : pw() + 1 + e.curCol() - hcol;
            s.curBlock = e.overwrite;
        }
    }

    void drawCmdLine(Screen& s, const std::u32string& label) {
        int y = cmdRow();
        s.fill(0, y, W, 1, U' ', var == V_KEDIT ? cCmd() : AT(LIGHTGRAY, BLACK));
        s.text(0, y, label, cCmd());
        int room = W - cmdX() - (var == V_SPF ? 20 : 1);
        int scroll = std::max(0, ccur - room + 1);
        s.text(cmdX(), y, cmd.substr(std::min((size_t)scroll, cmd.size())), cInput(), room);
        if (var == V_SPF) {
            for (int x = cmdX() + (int)cmd.size(); x < cmdX() + room; ++x) s.put(x, y, U'_', cInput());
            s.text(W - 19, y, U"SCROLL ===> PAGE", cCmd());
        }
        if (focus == F_CMD) {
            s.curOn = true;
            s.curX = cmdX() + ccur - scroll;
            s.curY = y;
            s.curBlock = overCmd;
        }
    }

    void drawKedit(Screen& s) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        if (e.doc->version != lastVersion) {
            if (lastVersion >= 0 && e.doc->dirty) ++alt;
            lastVersion = e.doc->version;
        }
        if (!e.doc->dirty) alt = 0;
        // the id line
        s.fill(0, 0, W, 1, U' ', cId());
        std::u32string id = e.doc->path.empty() ? U"UNTITLED" : upperS(fromW(e.doc->path));
        int line = focus == F_CMD ? curL + 1 : e.cur.p + 1;
        std::u32string info = U"Size=" + itou(n) + U" Line=" + itou(line) + U" Col=" + itou(e.curCol() + 1) +
                              U" Alt=" + itou(alt);
        s.text(1, 0, id, cId(), std::max(10, W - (int)info.size() - 4));
        s.text(W - (int)info.size() - 1, 0, info, cId());
        drawFileArea(s);
        drawCmdLine(s, U"====>");
        // the status line
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cMsg());
        if (!msg.empty()) s.text(1, y, fitMsg(msg, W - 30), cMsg(), W - 30);
        std::u32string st = U"Files=" + itou((int)A.eds.size()) + U"  " + (e.overwrite ? U"Overtype" : U"Insert  ") +
                            U"  KEDIT";
        s.text(W - (int)st.size() - 1, y, st, cMsg());
    }

    void drawSpf(Screen& s) {
        Editor& e = E();
        // the title line
        s.fill(0, 0, W, 1, U' ', AT(LIGHTGRAY, BLACK));
        std::u32string name = e.doc->path.empty() ? U"UNTITLED" : upperS(fromW(e.doc->path));
        std::u32string t = U"EDIT ---- " + name + U" ";
        char cols[32];
        std::snprintf(cols, sizeof cols, " COLUMNS %03d %03d", hcol + 1, hcol + textW());
        std::u32string right = !msg.empty() ? U" " + upperS(msg) : U(cols);
        int dashes = std::max(1, W - (int)t.size() - (int)right.size());
        t += std::u32string(dashes, U'-');
        s.text(0, 0, t, cId(), W);
        s.text(W - (int)right.size(), 0, right, msg.empty() ? cId() : AT(WHITE, BLACK));
        drawCmdLine(s, U"COMMAND ===> ");
        drawFileArea(s);
    }

    // ============================================================ keys
    void cmdKey(const Key& k) {
        switch (k.vk) {
            case VK_LEFT: if (ccur > 0) --ccur; return;
            case VK_RIGHT: if (ccur < (int)cmd.size()) ++ccur; return;
            case VK_END: ccur = (int)cmd.size(); return;
            case VK_BACK: eatChar = true; if (ccur > 0) cmd.erase(--ccur, 1); return;
            case VK_DELETE: if (ccur < (int)cmd.size()) cmd.erase(ccur, 1); return;
            case VK_ESCAPE: eatChar = true; cmd.clear(); ccur = 0; return;
            case VK_UP:
            case VK_DOWN: {
                if (var == V_SPF || k.ctrl) {  // SPF: to the line command field of the first line; KEDIT: Ctrl+arrows
                    focus = var == V_SPF ? F_PREFIX : F_TEXT;
                    pcur = 0;
                    Editor& e = E();
                    int L = lineAtRow(k.vk == VK_UP ? fileBottom() : fileTop());
                    if (L < 0) L = 0;
                    L = std::min(L, (int)e.doc->paras.size() - 1);
                    e.moveTo(Pos{L, 0}, false);
                    return;
                }
                int n = (int)E().doc->paras.size();
                curL = std::clamp(curL + (k.vk == VK_UP ? -1 : 1), -1, n - 1);  // KEDIT: move the current line
                return;
            }
            default: break;
        }
    }
    void prefixKey(const Key& k) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        std::u32string& p = prefix[e.cur.p];
        switch (k.vk) {
            case VK_LEFT: if (pcur > 0) --pcur; break;
            case VK_RIGHT:
                if (pcur < pw() - 1) ++pcur;
                else { focus = F_TEXT; e.moveTo(Pos{e.cur.p, 0}, false); }
                break;
            case VK_UP: case VK_DOWN: {
                int L = std::clamp(e.cur.p + (k.vk == VK_UP ? -1 : 1), 0, n - 1);
                e.moveTo(Pos{L, 0}, false);
                pcur = 0;
                break;
            }
            case VK_BACK: eatChar = true; if (pcur > 0 && pcur <= (int)p.size()) p.erase(--pcur, 1); break;
            case VK_DELETE: if (pcur < (int)p.size()) p.erase(pcur, 1); break;
            case VK_ESCAPE: eatChar = true; prefix.erase(e.cur.p); break;
            case VK_TAB: focus = F_TEXT; e.moveTo(Pos{e.cur.p, 0}, false); eatChar = true; break;
            default: break;
        }
        if (prefix.count(e.cur.p) && trimS(prefix[e.cur.p]).empty()) prefix.erase(e.cur.p);
    }
    void textKey(const Key& k) {
        Editor& e = E();
        bool sh = k.shift;
        switch (k.vk) {
            case VK_LEFT:
                if (e.cur.o == 0 && !sh) { focus = F_PREFIX; pcur = pw() - 1; return; }
                if (k.ctrl) e.wordLeft(sh); else e.left(sh);
                break;
            case VK_RIGHT:
                if (k.ctrl) e.wordRight(sh);
                else if (e.cur.o < (int)e.doc->paras[e.cur.p].t.size()) e.right(sh);
                break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_BACK: eatChar = true; e.backspace(); break;
            case VK_DELETE: e.del(); break;
            case VK_TAB: eatChar = true; focus = F_PREFIX; pcur = 0; e.moveTo(Pos{std::min(e.cur.p + 1, (int)e.doc->paras.size() - 1), 0}, false); break;
            case VK_ESCAPE: eatChar = true; if (e.selOn) e.endSel(); else focus = F_CMD; break;
            default:
                if (k.ctrl && k.vk == 'C') { A.copy(e); return; }
                if (k.ctrl && k.vk == 'V') { A.paste(e); return; }
                if (k.ctrl && k.vk == 'X') { A.cut(e); return; }
                break;
        }
        if (var == V_KEDIT) curL = e.cur.p;
    }

    void pfKey(int n, bool shift) {
        Editor& e = E();
        if (var == V_KEDIT) {
            switch (n) {
                case 1: A.openHelp(); return;
                case 2: doCommand(U"ADD"); return;
                case 3: doCommand(U"QUIT"); return;
                case 4: focus = focus == F_TEXT ? F_PREFIX : F_TEXT; return;
                case 6: retrieve(); return;
                case 7: page(-1); return;
                case 8: page(1); return;
                case 9: doCommand(U"="); return;
                case 10: msg = U"F10 is not defined"; return;
                case 11: splitJoin(); return;
                case 12: focus = focus == F_CMD ? F_TEXT : F_CMD; return;
                default: return;
            }
        }
        switch (n) {
            case 1: A.openHelp(); return;
            case 2: splitJoin(); return;
            case 3: doCommand(U"END"); return;
            case 5: doCommand(U"RFIND"); return;
            case 6: doCommand(U"RCHANGE"); return;
            case 7: page(-1); return;
            case 8: page(1); return;
            case 10: hcol = std::max(0, hcol - textW() / 2); return;
            case 11: hcol += textW() / 2; return;
            case 12: retrieve(); return;
            default: (void)shift; (void)e; return;
        }
    }
    void retrieve() {
        if (history.empty()) return;
        if (histPos < 0) histPos = (int)history.size();
        histPos = (histPos + (int)history.size() - 1) % (int)history.size();
        cmd = history[histPos];
        ccur = (int)cmd.size();
        focus = F_CMD;
    }
    void page(int dir) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        int rows = std::max(1, fileBottom() - fileTop());
        if (var == V_KEDIT) curL = std::clamp(curL + dir * rows, -1, n - 1);
        else topL = std::clamp(topL + dir * rows, -1, n);
        if (focus != F_CMD) {
            int L = var == V_KEDIT ? std::max(0, curL) : std::clamp(topL, 0, n - 1);
            e.moveTo(Pos{L, 0}, false);
        }
    }
    // SPLTJOIN: split the line at the cursor, or join the next line to it at the end
    void splitJoin() {
        Editor& e = E();
        if (focus != F_TEXT) return;
        int p = e.cur.p;
        if (e.cur.o >= (int)e.doc->paras[p].t.size()) {
            if (p + 1 >= (int)e.doc->paras.size()) return;
            Pos at = e.cur;
            e.lineEnd(false);
            e.del();
            e.moveTo(at, false);
        } else {
            Pos at = e.cur;
            e.newline();
            e.moveTo(at, false);
        }
    }

    void enterKey() {
        Editor& e = E();
        bool hadPrefix = !prefix.empty();
        if (hadPrefix) runPrefix();
        if (focus == F_CMD) {
            std::u32string c = trimS(cmd);
            cmd.clear();
            ccur = 0;
            histPos = -1;
            if (!c.empty()) {
                if (c != U"?" && c != U"=") {
                    history.push_back(c);
                    if (history.size() > 40) history.erase(history.begin());
                }
                doCommand(c);
            }
            return;
        }
        if (hadPrefix) return;
        // in the text: to the start of the next line (KEDIT adds one at the end of the file)
        int n = (int)e.doc->paras.size();
        if (e.cur.p + 1 < n) e.moveTo(Pos{e.cur.p + 1, 0}, false);
        else if (var == V_KEDIT) {
            e.lineEnd(false);
            e.newline();
        }
        if (var == V_KEDIT) curL = e.cur.p;
        focus = focus == F_PREFIX ? F_TEXT : focus;
    }

    // ============================================================ prefix / line commands
    struct POp { int line; std::u32string op; int n; };
    static bool splitOp(const std::u32string& raw, std::u32string& op, int& n) {
        std::u32string t = upperS(trimS(raw));
        // remove the filler the prefix area showed ("=====", "000100")
        while (!t.empty() && (t.back() == U'=' || (t.back() >= U'0' && t.back() <= U'9' && t.find_first_not_of(U"0123456789") == std::u32string::npos))) t.pop_back();
        t = trimS(t);
        size_t i = 0;
        while (i < t.size() && !(t[i] >= U'0' && t[i] <= U'9')) ++i;
        op = trimS(t.substr(0, i));
        std::u32string num = t.substr(i);
        while (!op.empty() && op.back() == U'=') op.pop_back();
        while (!op.empty() && op[0] == U'=') op.erase(0, 1);
        n = 1;
        if (!num.empty()) {
            n = std::atoi(toUtf8(num).c_str());
            if (n < 1) n = 1;
        }
        return !op.empty();
    }
    void runPrefix() {
        Editor& e = E();
        int nl = (int)e.doc->paras.size();
        std::vector<POp> ops;
        for (auto& kv : prefix) {
            std::u32string op;
            int n;
            if (splitOp(kv.second, op, n)) ops.push_back({kv.first, op, n});
        }
        prefix.clear();
        if (ops.empty()) return;
        std::vector<bool> del(nl, false), src(nl, false), mov(nl, false);
        std::vector<int> ins(nl + 1, 0), rep(nl, 0), caseOp(nl, 0);
        int destAfter = -2, destBefore = -2;  // a line index; -1 for the Top of File line
        bool isMove = false, anySrc = false;
        std::vector<std::pair<int, std::u32string>> pending;  // unmatched block ends
        std::map<std::u32string, int> openBlock;
        bool kedit = var == V_KEDIT;
        for (const POp& o : ops) {
            int L = o.line;
            const std::u32string& op = o.op;
            auto range = [&](int a, int b, std::vector<bool>& v) {
                for (int i = std::max(0, a); i <= std::min(nl - 1, b); ++i) v[i] = true;
            };
            if (op == U"I" || op == U"A" || op == U"IN" || op == U"SI") {
                ins[L + 1] += o.n;  // L = -1 (Top of File) inserts before the first line
            } else if (L < 0 || L >= nl) {
                if ((kedit && (op == U"F" || op == U"P")) || (!kedit && (op == U"A" || op == U"B"))) {
                    if (op == U"F" || op == U"A") destBefore = 0;
                }
                continue;
            } else if (op == U"D") {
                range(L, L + o.n - 1, del);
            } else if (op == U"DD" || op == U"CC" || op == U"MM" || op == U"RR" || op == U"\"\"") {
                auto it = openBlock.find(op);
                if (it == openBlock.end()) openBlock[op] = L;
                else {
                    int a = std::min(it->second, L), b = std::max(it->second, L);
                    if (op == U"DD") range(a, b, del);
                    else if (op == U"RR" || op == U"\"\"") {
                    } else {
                        range(a, b, src);
                        anySrc = true;
                        if (op == U"MM") { range(a, b, mov); isMove = true; }
                    }
                    if (op == U"RR" || op == U"\"\"") {  // repeat the whole block after its last line
                        blockRepeat.push_back({a, b});
                    }
                    openBlock.erase(it);
                }
            } else if (op == U"C" || op == U"M") {
                range(L, L + o.n - 1, src);
                anySrc = true;
                if (op == U"M") { range(L, L + o.n - 1, mov); isMove = true; }
            } else if ((kedit && op == U"\"") || (!kedit && op == U"R")) {
                rep[L] += o.n;
            } else if ((kedit && op == U"F") || (!kedit && op == U"A")) {
                destAfter = L;
            } else if ((kedit && op == U"P") || (!kedit && op == U"B")) {
                destBefore = L;
            } else if (op == U"UC" || op == U"LC") {
                for (int i = L; i < std::min(nl, L + o.n); ++i) caseOp[i] = op == U"UC" ? 1 : 2;
            } else if (kedit && op == U"/") {
                curL = L;
            } else if (op == U">" || op == U"<" || op == U")" || op == U"(") {
                for (int i = L; i < std::min(nl, L + o.n); ++i) caseOp[i] = (op == U">" || op == U")") ? 3 : 4;
            } else {
                msg = U"Invalid prefix command: " + op;
                prefix[L] = op;
                return;
            }
        }
        for (auto& b : openBlock) prefix[b.second] = b.first;  // still waiting for the other end
        bool needDest = anySrc && destAfter == -2 && destBefore == -2;
        if (needDest) {
            for (int i = 0; i < nl; ++i)
                if (src[i]) prefix[i] = mov[i] ? (isMove ? U"M" : U"C") : U"C";
            msg = kedit ? U"Use F (following) or P (preceding) to say where" : U"MOVE/COPY PENDING";
            blockRepeat.clear();
            return;
        }
        if (!openBlock.empty()) msg = kedit ? U"Block incomplete" : U"BLOCK COMMAND PENDING";
        // the lines to copy or move
        std::vector<Para> moving;
        for (int i = 0; i < nl; ++i)
            if (src[i]) moving.push_back(e.doc->paras[i]);
        std::vector<Para> out;
        auto emitShifted = [&](const Para& p, int how) {
            Para q = p;
            if (how == 1 || how == 2)
                for (Ch& c : q.t) c.c = how == 1 ? upc(c.c) : (char32_t)towlower((wint_t)c.c);
            if (how == 3) q.t.insert(q.t.begin(), Ch(U' ', 0));
            if (how == 4 && !q.t.empty() && q.t[0].c == U' ') q.t.erase(q.t.begin());
            out.push_back(q);
        };
        int firstIns = -1;
        auto blank = [&]() {
            if (firstIns < 0) firstIns = (int)out.size();
            out.push_back(Para{});
        };
        for (int k = 0; k < ins[0]; ++k) blank();
        if (destBefore == 0 && anySrc) out.insert(out.end(), moving.begin(), moving.end());
        for (int i = 0; i < nl; ++i) {
            if (anySrc && destBefore == i && i != 0) out.insert(out.end(), moving.begin(), moving.end());
            bool gone = del[i] || (mov[i] && anySrc);
            if (!gone) emitShifted(e.doc->paras[i], caseOp[i]);
            if (!gone)
                for (int r = 0; r < rep[i]; ++r) emitShifted(e.doc->paras[i], caseOp[i]);
            for (auto& br : blockRepeat)
                if (br.second == i)
                    for (int j = br.first; j <= br.second; ++j) out.push_back(e.doc->paras[j]);
            for (int k = 0; k < ins[i + 1]; ++k) blank();
            if (anySrc && destAfter == i) out.insert(out.end(), moving.begin(), moving.end());
        }
        blockRepeat.clear();
        if (out.empty()) out.push_back(Para{});
        replaceAll(out);
        // the cursor on the first inserted line, if any
        Editor& e2 = E();
        int n2 = (int)e2.doc->paras.size();
        if (firstIns >= 0) {
            e2.moveTo(Pos{std::min(firstIns, n2 - 1), 0}, false);
            focus = F_TEXT;
            if (var == V_KEDIT) curL = e2.cur.p;
        } else e2.moveTo(e2.doc->clamp(e2.cur), false);
        curL = std::clamp(curL, -1, n2 - 1);
    }
    std::vector<std::pair<int, int>> blockRepeat;

    // replace every line of the document (one undo step)
    void replaceAll(const std::vector<Para>& ps) {
        Editor& e = E();
        int old = (int)e.doc->paras.size();
        e.beginEdit(0, 0, -1);
        e.doc->insertParas(0, ps);
        e.doc->eraseParas((int)ps.size(), old);
        e.cur = e.doc->clamp(e.cur);
        e.endSel();
        e.doc->dirty = true;
    }

    // ============================================================ commands
    // a "target": n, *, :n, /string/, -/string/; returns the line count or the line to go to
    void say2(const char* k, const char* s) { msg = U(var == V_KEDIT ? k : s); }

    void doCommand(std::u32string c) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        if (c == U"=") {
            if (lastCmd.empty()) return;
            c = lastCmd;
        } else if (c == U"?") {
            retrieve();
            return;
        } else lastCmd = c;
        std::u32string u = upperS(c);
        // a number alone: KEDIT moves down that many lines; SPF goes to that line (LOCATE)
        if (!u.empty() && (u[0] == U':' || (u[0] >= U'0' && u[0] <= U'9') || u[0] == U'+' || u[0] == U'-') &&
            u.find_first_not_of(U"0123456789+-:") == std::u32string::npos) {
            int v = std::atoi(toUtf8(u.substr(u[0] == U':' ? 1 : 0)).c_str());
            if (u[0] == U':' || var == V_SPF) gotoLine(v - 1);
            else gotoLine(curL + v);
            return;
        }
        if (!u.empty() && (u[0] == U'/' || (u.size() > 1 && u[0] == U'-' && u[1] == U'/'))) {
            bool back = u[0] == U'-';
            std::u32string s = c.substr(back ? 2 : 1);
            if (!s.empty() && s.back() == U'/') s.pop_back();
            locate(s, back);
            return;
        }
        size_t sp = u.find(U' ');
        std::u32string w = u.substr(0, sp), rest = sp == std::u32string::npos ? U"" : trimS(c.substr(sp + 1));
        // CHANGE written C/a/b/ without a space
        if (w.size() > 1 && (w[0] == U'C') && (w[1] == U'/' || w[1] == U'\'')) {
            rest = c.substr(1);
            w = U"C";
        }
        if (w.size() > 1 && w[0] == U'L' && w[1] == U'/') {
            rest = c.substr(1);
            w = U"L";
        }
        int num = rest.empty() ? 1 : (upperS(rest) == U"*" ? 1000000 : std::max(1, std::atoi(toUtf8(rest).c_str())));
        bool sv = var == V_SPF;

        if (isCmd(w, "FILE", 4) || (sv && isCmd(w, "END", 3))) {
            std::wstring p = rest.empty() ? L"" : A.fullPath(toW(rest));
            if (sv && !e.doc->dirty) { closeOrQuit(); return; }
            if (e.doc->path.empty() && p.empty()) { msg = sv ? U"ENTER A DATA SET NAME: SAVE name" : U"Specify a file name: FILE name"; return; }
            if (saveTo(p)) closeOrQuit();
            return;
        }
        if (isCmd(w, "FFILE", 5)) {
            if (saveTo(rest.empty() ? L"" : A.fullPath(toW(rest)))) closeOrQuit();
            return;
        }
        if (isCmd(w, "SAVE", 4) || isCmd(w, "SSAVE", 5)) {
            std::wstring p = rest.empty() ? L"" : A.fullPath(toW(rest));
            if (e.doc->path.empty() && p.empty()) { msg = U"Specify a file name: SAVE name"; return; }
            if (saveTo(p)) {
                alt = 0;
                msg = sv ? U"DATA SET SAVED" : U"File saved";
            }
            return;
        }
        if ((!sv && (isCmd(w, "QUIT", 4) || isCmd(w, "QQUIT", 2))) || (sv && isCmd(w, "CANCEL", 3))) {
            if (!sv && w.rfind(U"QQ", 0) != 0 && w != U"QQUIT" && e.doc->dirty) {
                msg = U"File has been changed - use QQUIT to quit anyway";
                return;
            }
            e.doc->dirty = false;
            closeOrQuit();
            return;
        }
        if (isCmd(w, "KEDIT", 1) || isCmd(w, "XEDIT", 1) || isCmd(w, "EDIT", 2)) {
            if (rest.empty()) { if (A.eds.size() > 1) A.selectDoc((A.curEd + 1) % (int)A.eds.size()); return; }
            openPath(A.fullPath(toW(rest)));
            onActivate();
            return;
        }
        if (isCmd(w, "GET", 3) || (sv && isCmd(w, "COPY", 4))) {
            getFile(rest);
            return;
        }
        if (isCmd(w, "TOP", 3)) { gotoLine(-1); return; }
        if (isCmd(w, "BOTTOM", 3)) { gotoLine(n - 1); return; }
        if (isCmd(w, "UP", 1)) { gotoLine((sv ? topL : curL) - num); return; }
        if (isCmd(w, "DOWN", 1) || isCmd(w, "NEXT", 1)) { gotoLine((sv ? topL : curL) + num); return; }
        if (isCmd(w, "FORWARD", 2)) { for (int i = 0; i < num && i < 1000; ++i) page(1); return; }
        if (isCmd(w, "BACKWARD", 2)) { for (int i = 0; i < num && i < 1000; ++i) page(-1); return; }
        if (isCmd(w, "LOCATE", 1)) {
            if (sv) { gotoLine(std::atoi(toUtf8(rest).c_str()) / (rest.size() > 2 ? 100 : 1) - 1); return; }
            std::u32string s = rest;
            if (!s.empty() && s[0] == U'/') s.erase(0, 1);
            if (!s.empty() && s.back() == U'/') s.pop_back();
            locate(s, false);
            return;
        }
        if (sv && isCmd(w, "FIND", 1)) { spfFind(rest); return; }
        if (sv && isCmd(w, "RFIND", 5)) { if (findStr.empty()) msg = U"NO PREVIOUS FIND"; else locate(findStr, findBack); return; }
        if (isCmd(w, "CHANGE", 1)) { change(rest); return; }
        if (sv && isCmd(w, "RCHANGE", 7)) { if (chFrom.empty()) msg = U"NO PREVIOUS CHANGE"; else changeOnce(chFrom, chTo, false, sv ? std::max(0, e.cur.p) : curL, 1, false); return; }
        if (!sv && (isCmd(w, "ADD", 1) || isCmd(w, "INPUT", 1))) {
            int at = std::clamp(curL + 1, 0, n);
            std::vector<Para> ps;
            if (isCmd(w, "INPUT", 1) && !rest.empty()) ps.push_back(makePara(rest));
            else for (int i = 0; i < num && i < 1000; ++i) ps.push_back(Para{});
            e.beginEdit(0, 0, -1);
            e.doc->insertParas(at, ps);
            e.moveTo(Pos{at, 0}, false);
            curL = at;
            focus = F_TEXT;
            return;
        }
        if (!sv && (isCmd(w, "DELETE", 3))) {
            if (curL < 0) { msg = U"Top of File: nothing to delete"; return; }
            int cnt = std::min(num, n - curL);
            e.beginEdit(0, 0, -1);
            e.doc->eraseParas(curL, cnt);
            curL = std::min(curL, (int)e.doc->paras.size() - 1);
            e.moveTo(Pos{std::max(0, curL), 0}, false);
            msg = itou(cnt) + U" line(s) deleted";
            return;
        }
        if (!sv && isCmd(w, "DUPLICATE", 3)) {
            if (curL < 0) return;
            std::vector<Para> ps(num > 1000 ? 1 : num, e.doc->paras[curL]);
            e.beginEdit(0, 0, -1);
            e.doc->insertParas(curL + 1, ps);
            return;
        }
        if (isCmd(w, "UPPERCASE", 3) || isCmd(w, "LOWERCASE", 3) || (sv && (w == U"UC" || w == U"LC"))) {
            bool up = w[0] == U'U';
            int from = sv ? std::max(0, e.cur.p) : std::max(0, curL);
            int cnt = std::min(sv && rest.empty() ? 1 : num, n - from);
            e.beginEdit(0, from, from + cnt - 1);
            for (int i = from; i < from + cnt; ++i)
                for (Ch& ch : e.doc->paras[i].t) ch.c = up ? upc(ch.c) : (char32_t)towlower((wint_t)ch.c);
            e.doc->touchParas(from, from + cnt - 1);
            return;
        }
        if (isCmd(w, "SORT", 4)) {
            bool desc = upperS(rest).find(U'D') != std::u32string::npos;
            std::vector<Para> ps = e.doc->paras;
            std::stable_sort(ps.begin(), ps.end(), [desc](const Para& a, const Para& b) {
                std::u32string x = paraText(a), y = paraText(b);
                return desc ? y < x : x < y;
            });
            replaceAll(ps);
            msg = itou((int)ps.size()) + (sv ? U" LINES SORTED" : U" lines sorted");
            return;
        }
        if (isCmd(w, "RESET", 3)) { prefix.clear(); msg.clear(); return; }
        if (!sv && isCmd(w, "SET", 3)) {
            std::u32string r = upperS(rest);
            if (r.rfind(U"NUM", 0) == 0) { numbers = r.find(U"ON") != std::u32string::npos; return; }
            msg = U"SET options: NUMBER ON|OFF";
            return;
        }
        if (isCmd(w, "PRINT", 2)) { printDoc(); return; }
        if (isCmd(w, "HELP", 1)) { A.openHelp(); return; }
        if (isCmd(w, "DOS", 3) || isCmd(w, "DOSNOWAIT", 4)) {
            if (rest.empty()) A.minimize();
            else A.runCommand(toW(rest));
            return;
        }
        if (isCmd(w, "SPELL", 2)) { msg = U"Spelling: misspelled words are underlined in the other looks"; return; }
        msg = sv ? U"INVALID COMMAND" : U"Unknown command: " + w;
        A.beep();
    }

    void closeOrQuit() {
        if (A.extFinish()) return;
        if (A.eds.size() > 1) {
            A.closeDoc(A.curEd);
            onActivate();
        } else exitCheck();
    }

    void gotoLine(int L) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        L = std::clamp(L, -1, n - 1);
        if (var == V_KEDIT) curL = L;
        else topL = L;
        if (L >= 0) e.moveTo(Pos{L, 0}, false);
    }

    void getFile(const std::u32string& name) {
        if (name.empty()) { msg = U"Specify the file to read in"; return; }
        Document d;
        std::wstring err;
        if (!loadDocument(A.fullPath(toW(name)), d, err)) {
            error(err);
            return;
        }
        Editor& e = E();
        int at = var == V_KEDIT ? curL + 1 : e.cur.p + 1;
        at = std::clamp(at, 0, (int)e.doc->paras.size());
        e.beginEdit(0, 0, -1);
        e.doc->adopt(d, d.paras);
        e.doc->insertParas(at, d.paras);
        msg = itou((int)d.paras.size()) + U" line(s) read";
    }

    // LOCATE / FIND: the next (or previous) occurrence of s, case-insensitive. KEDIT searches
    // from the current line; SPF from the cursor, or from the top of the screen
    bool locate(const std::u32string& s0, bool back, int fromLine = -2, int fromCol = -1) {
        Editor& e = E();
        int n = (int)e.doc->paras.size();
        if (s0.empty()) return false;
        findStr = s0;
        findBack = back;
        std::u32string s = upperS(s0);
        if (fromLine == -2) {
            if (var == V_KEDIT) { fromLine = curL; fromCol = -1; }
            else if (focus == F_CMD) { fromLine = topL; fromCol = -1; }
            else { fromLine = e.cur.p; fromCol = e.cur.o; }
        }
        int foundL = -1, foundC = -1;
        if (!back) {
            for (int L = std::max(0, fromLine); L < n && foundL < 0; ++L) {
                if (L == fromLine && var == V_KEDIT) continue;  // KEDIT: from the next line
                std::u32string t = upperS(paraText(e.doc->paras[L]));
                size_t start = (L == fromLine && fromCol >= 0) ? (size_t)fromCol + 1 : 0;
                if (start > t.size()) continue;
                size_t at = t.find(s, start);
                if (at != std::u32string::npos) { foundL = L; foundC = (int)at; }
            }
        } else {
            for (int L = std::min(n - 1, fromLine); L >= 0 && foundL < 0; --L) {
                if (L == fromLine && var == V_KEDIT) continue;
                std::u32string t = upperS(paraText(e.doc->paras[L]));
                size_t at;
                if (L == fromLine && fromCol >= 0) at = fromCol > 0 ? t.rfind(s, (size_t)fromCol - 1) : std::u32string::npos;
                else at = t.rfind(s);
                if (at != std::u32string::npos) { foundL = L; foundC = (int)at; }
            }
        }
        if (foundL < 0) {
            msg = var == V_KEDIT ? U"Target not found" : (back ? U"* TOP OF DATA REACHED *" : U"* BOTTOM OF DATA REACHED *");
            A.beep();
            return false;
        }
        e.moveTo(Pos{foundL, foundC}, false);
        if (var == V_KEDIT) curL = foundL;
        else {
            int rows = fileBottom() - fileTop() + 1;
            if (foundL < topL || foundL >= topL + rows) topL = std::max(-1, foundL - 2);
            focus = F_TEXT;
            msg = U"CHARS '" + s0 + U"' FOUND";
        }
        return true;
    }
    void spfFind(const std::u32string& rest) {
        // FIND string [NEXT|PREV|FIRST|LAST|ALL]; quotes allow blanks
        std::u32string s = rest, opt;
        if (!s.empty() && (s[0] == U'\'' || s[0] == U'"')) {
            size_t e = s.find(s[0], 1);
            opt = upperS(trimS(e == std::u32string::npos ? U"" : s.substr(e + 1)));
            s = s.substr(1, e == std::u32string::npos ? std::u32string::npos : e - 1);
        } else {
            size_t sp = s.find(U' ');
            if (sp != std::u32string::npos) {
                opt = upperS(trimS(s.substr(sp + 1)));
                s = s.substr(0, sp);
            }
        }
        if (s.empty()) { msg = U"ENTER A FIND STRING"; return; }
        Editor& e = E();
        if (opt == U"ALL") {
            std::u32string u = upperS(s);
            int count = 0, lines = 0, first = -1;
            for (int L = 0; L < (int)e.doc->paras.size(); ++L) {
                std::u32string t = upperS(paraText(e.doc->paras[L]));
                int c = 0;
                for (size_t at = t.find(u); at != std::u32string::npos; at = t.find(u, at + u.size())) ++c;
                if (c) { count += c; ++lines; if (first < 0) first = L; }
            }
            findStr = s;
            findBack = false;
            if (first >= 0) { gotoLine(first); e.moveTo(Pos{first, 0}, false); }
            msg = count ? U"CHARS '" + s + U"' - " + itou(count) + U" FOUND" : U"NO CHARS '" + s + U"' FOUND";
            return;
        }
        if (opt == U"FIRST") { locate(s, false, 0, -1); return; }
        if (opt == U"LAST") {
            int n = (int)e.doc->paras.size();
            locate(s, true, n - 1, (int)e.doc->paras[n - 1].t.size() + 1);
            return;
        }
        locate(s, opt == U"PREV");
    }

    // CHANGE /from/to/ [target [count]] (KEDIT) or CHANGE from to [ALL] (SPF)
    void change(const std::u32string& rest) {
        Editor& e = E();
        std::u32string from, to, tail;
        if (!rest.empty() && (rest[0] == U'/' || rest[0] == U'\'' || rest[0] == U'"') && var == V_KEDIT) {
            char32_t d = rest[0];
            size_t a = rest.find(d, 1);
            size_t b = a == std::u32string::npos ? std::u32string::npos : rest.find(d, a + 1);
            if (a == std::u32string::npos) { msg = U"Invalid CHANGE: use C /old/new/"; return; }
            from = rest.substr(1, a - 1);
            to = rest.substr(a + 1, b == std::u32string::npos ? std::u32string::npos : b - a - 1);
            tail = b == std::u32string::npos ? U"" : upperS(trimS(rest.substr(b + 1)));
            int lines = 1, per = 1;
            if (!tail.empty()) {
                size_t sp = tail.find(U' ');
                std::u32string t1 = tail.substr(0, sp), t2 = sp == std::u32string::npos ? U"" : trimS(tail.substr(sp + 1));
                lines = t1 == U"*" ? 1000000 : std::max(1, std::atoi(toUtf8(t1).c_str()));
                per = t2.empty() ? 1 : (t2 == U"*" ? 1000000 : std::max(1, std::atoi(toUtf8(t2).c_str())));
            }
            chFrom = from;
            chTo = to;
            int n = changeOnce(from, to, false, std::max(0, curL), lines, per > 1);
            msg = n ? itou(n) + U" occurrence(s) changed" : U"No occurrences found";
            return;
        }
        // SPF: CHANGE from to [ALL]; quoted strings may hold blanks
        std::vector<std::u32string> parts;
        std::u32string r = rest;
        while (!trimS(r).empty()) {
            r = trimS(r);
            if (r[0] == U'\'' || r[0] == U'"') {
                size_t e2 = r.find(r[0], 1);
                parts.push_back(r.substr(1, e2 == std::u32string::npos ? std::u32string::npos : e2 - 1));
                r = e2 == std::u32string::npos ? U"" : r.substr(e2 + 1);
            } else {
                size_t sp = r.find(U' ');
                parts.push_back(r.substr(0, sp));
                r = sp == std::u32string::npos ? U"" : r.substr(sp);
            }
        }
        if (parts.size() < 2) { msg = U"ENTER CHANGE STRINGS: C old new [ALL]"; return; }
        bool all = parts.size() > 2 && upperS(parts[2]) == U"ALL";
        chFrom = parts[0];
        chTo = parts[1];
        int n = changeOnce(parts[0], parts[1], all, all ? 0 : std::max(0, e.cur.p), all ? 1000000 : (int)e.doc->paras.size(), all);
        msg = n ? U"CHARS '" + parts[0] + U"' CHANGED " + itou(n) + U" TIMES" : U"NO CHARS '" + parts[0] + U"' FOUND";
    }
    // change in up to `lines` lines from line `from`; every occurrence per line if `allInLine`
    int changeOnce(const std::u32string& from, const std::u32string& to, bool /*all*/, int start, int lines, bool allInLine) {
        Editor& e = E();
        int n = (int)e.doc->paras.size(), count = 0;
        if (from.empty()) return 0;
        std::u32string uf = upperS(from);
        int end = std::min(n, start + lines);
        if (start >= n) return 0;
        e.beginEdit(0, start, end - 1);
        for (int L = start; L < end; ++L) {
            Para& P = e.doc->paras[L];
            std::u32string t = paraText(P);
            std::u32string u = upperS(t);
            size_t at = u.find(uf);
            bool changed = false;
            while (at != std::u32string::npos) {
                std::vector<Ch> rep;
                uint8_t a = at < P.t.size() ? P.t[at].a : 0;
                for (char32_t c : to) rep.push_back(Ch(c, a));
                P.t.erase(P.t.begin() + at, P.t.begin() + at + from.size());
                P.t.insert(P.t.begin() + at, rep.begin(), rep.end());
                ++count;
                changed = true;
                if (!allInLine) break;
                t = paraText(P);
                u = upperS(t);
                at = u.find(uf, at + to.size());
            }
            if (changed) e.doc->touchParas(L, L);
            if (count && lines == 1 && var == V_SPF && !allInLine) break;
        }
        e.cur = e.doc->clamp(e.cur);
        return count;
    }
};

}  // namespace

Theme* makeKeditTheme(App& a) { return new HostEditTheme(a, V_KEDIT); }
Theme* makeSpfTheme(App& a) { return new HostEditTheme(a, V_SPF); }
