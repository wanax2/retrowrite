// pcoutline.cpp - PC-Outline (Brown Bag Software, 1986), the outliner for DOS that could also pop
// up over other programs: headlines indented under one another, a + in front of a headline whose
// children are folded away, and keys to promote, demote, move and collapse whole branches.
//
// The outline is the open RetroWrite document: each paragraph is a headline and the tabs at its
// start are its level, so the outline saves as an indented text file that every other look (and
// any editor) reads, and a document written elsewhere opens as an outline. Built from memory of
// the program, "after" PC-Outline.
#include <windows.h>
#include <set>
#include "look.h"

using namespace look;

namespace {

const uint8_t cText = AT(LIGHTGRAY, BLUE), cHead = AT(WHITE, BLUE), cCur = AT(BLACK, CYAN), cMark = AT(YELLOW, BLUE),
              cBar = AT(BLACK, LIGHTGRAY), cKey = AT(RED, LIGHTGRAY), cTitle = AT(WHITE, CYAN);

class OutlineTheme : public LookBase {
public:
    explicit OutlineTheme(App& a) : LookBase(a) {}
    const wchar_t* name() const override { return L"PC-Outline"; }
    void onActivate() override {
        Editor& e = E();
        cur = std::clamp(e.cur.p, 0, (int)doc().paras.size() - 1);
        col = 0;
        collapsed.clear();
        lastCount = (int)doc().paras.size();
    }

    // ================================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        sync();
        s.clear(cText);
        s.curOn = false;
        Document& d = doc();
        // the title line
        s.fill(0, 0, W, 1, U' ', cTitle);
        std::u32string nm = d.path.empty() ? U"NONAME.OUT" : upper(fromW(fileNameOf(d.path)));
        s.text(1, 0, U"PC-Outline", cTitle);
        s.text(14, 0, nm + (d.dirty ? U" *" : U""), cTitle, W - 40);
        std::u32string info = U"Level " + itou(level(cur) + 1) + U"   " + itou((long long)d.paras.size()) + U" headlines";
        s.text(W - (int)info.size() - 1, 0, info, cTitle);
        // the outline
        std::vector<int> vis = visible();
        int rows = H - 3;
        int ci = (int)(std::find(vis.begin(), vis.end(), cur) - vis.begin());
        if (ci >= (int)vis.size()) ci = 0;
        if (ci < top) top = ci;
        if (ci >= top + rows) top = ci - rows + 1;
        top = std::clamp(top, 0, std::max(0, (int)vis.size() - rows));
        for (int i = 0; i < rows && top + i < (int)vis.size(); ++i) {
            int p = vis[top + i], y = 2 + i, lv = level(p);
            int x = 1 + lv * 4;
            bool kids = hasKids(p);
            char32_t mark = !kids ? U'\x00B7' : collapsed.count(p) ? U'+' : U'-';
            s.put(x, y, mark, cMark);
            std::u32string t = text(p);
            int tx = x + 2, room = std::max(1, W - tx - 1);
            int scroll = p == cur ? std::max(0, col - room + 1) : 0;
            uint8_t a = lv == 0 ? cHead : cText;
            if (p == cur) {
                s.fill(tx - 1, y, std::min(room + 1, std::max(2, (int)t.size() - scroll + 2)), 1, U' ', cCur);
                a = cCur;
            }
            s.text(tx, y, t.substr(std::min((size_t)scroll, t.size())), a, room);
            if (p == cur && pr.type == Prompt::NONE) {
                s.curX = tx + col - scroll;
                s.curY = y;
                s.curOn = true;
            }
        }
        // the key line (or a prompt, or a message)
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cBar);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 1, y, cBar, cBar, W - 2);
            s.curY = y;
            s.curOn = true;
        } else if (!msg.empty())
            s.text(1, y, msg, cBar, W - 2);
        else {
            static const char* keys[][2] = {{"F1", "Help"}, {"F2", "Save"}, {"F3", "Load"}, {"F4", "Fold"}, {"F5", "Unfold"},
                                            {"F6", "Print"}, {"F9", "All"}, {"F10", "Quit"}};
            int x = 1;
            for (auto& k : keys) {
                x += s.text(x, y, U(k[0]), cKey);
                x += s.text(x, y, U(k[1]), cBar) + 2;
            }
        }
    }

    // ================================================================ keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) {
            eatChar = true;
            return;
        }
        msg.clear();
        sync();
        std::vector<int> vis = visible();
        int ci = (int)(std::find(vis.begin(), vis.end(), cur) - vis.begin());
        std::u32string t = text(cur);
        col = std::clamp(col, 0, (int)t.size());
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_UP: moveBranch(-1); return;
                case VK_DOWN: moveBranch(1); return;
                case 'Y': deleteBranch(); eatChar = true; return;
                case 'Z': E().undo(); onActivate(); eatChar = true; return;
                case VK_HOME: cur = vis.empty() ? 0 : vis.front(); col = 0; return;
                case VK_END: cur = vis.empty() ? 0 : vis.back(); col = 0; return;
                case VK_LEFT: case VK_RIGHT: wordMove(k.vk == VK_RIGHT); return;
                case 'S': run(F_SAVE); eatChar = true; return;
            }
            return;
        }
        if (k.alt && !k.ctrl) {
            if (k.vk == VK_RIGHT) setFold(cur, false);
            else if (k.vk == VK_LEFT) setFold(cur, true);
            eatChar = true;
            return;
        }
        switch (k.vk) {
            case VK_UP: if (ci > 0) { cur = vis[ci - 1]; col = std::min(col, (int)text(cur).size()); } return;
            case VK_DOWN: if (ci + 1 < (int)vis.size()) { cur = vis[ci + 1]; col = std::min(col, (int)text(cur).size()); } return;
            case VK_PRIOR: cur = vis[std::max(0, ci - (H - 4))]; col = 0; return;
            case VK_NEXT: cur = vis[std::min((int)vis.size() - 1, ci + (H - 4))]; col = 0; return;
            case VK_LEFT: col = std::max(0, col - 1); return;
            case VK_RIGHT: col = std::min((int)t.size(), col + 1); return;
            case VK_HOME: col = 0; return;
            case VK_END: col = (int)t.size(); return;
            case VK_ADD: setFold(cur, false); eatChar = true; return;
            case VK_SUBTRACT: setFold(cur, true); eatChar = true; return;
            case VK_TAB: eatChar = true; shiftBranch(k.shift ? -1 : 1); return;
            case VK_RETURN: eatChar = true; newHeadline(); return;
            case VK_BACK:
                eatChar = true;
                if (col > 0) {
                    edit([&](std::u32string& s) { s.erase(col - 1, 1); });
                    --col;
                } else if (t.empty() && !hasKids(cur) && doc().paras.size() > 1) {
                    int prev = ci > 0 ? vis[ci - 1] : -1;
                    deleteBranch();
                    if (prev >= 0) {
                        cur = prev;
                        col = (int)text(cur).size();
                    }
                } else if (col == 0 && level(cur) > 0)
                    shiftBranch(-1);
                return;
            case VK_DELETE:
                if (col < (int)t.size()) edit([&](std::u32string& s) { s.erase(col, 1); });
                return;
            case VK_F1:
                say(U"Enter new headline  Tab / Shift+Tab demote / promote  Ctrl+Up/Down move  Gray+/- or F5/F4 unfold/fold  Ctrl+Y delete");
                return;
            case VK_F2: run(F_SAVE); return;
            case VK_F3: run(F_LOAD); return;
            case VK_F4: setFold(cur, true); return;
            case VK_F5: setFold(cur, false); return;
            case VK_F6: run(F_PRINT); return;
            case VK_F9: run(F_ALL); return;
            case VK_F10: exitCheck(); return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32 || c == U'\t') return;
        sync();
        col = std::clamp(col, 0, (int)text(cur).size());
        edit([&](std::u32string& s) { s.insert(s.begin() + col, c); });
        ++col;
    }
    void onWheel(int lines) override {
        std::vector<int> vis = visible();
        int ci = (int)(std::find(vis.begin(), vis.end(), cur) - vis.begin());
        ci = std::clamp(ci + lines, 0, std::max(0, (int)vis.size() - 1));
        if (!vis.empty()) cur = vis[ci];
    }

private:
    enum { F_SAVE, F_LOAD, F_PRINT, F_ALL };
    int cur = 0, col = 0, top = 0;
    std::set<int> collapsed;   // paragraphs whose children are folded away
    int lastCount = -1;
    bool allFolded = false;

    Document& doc() { return *E().doc; }
    int level(int p) {
        const Para& pa = doc().paras[p];
        int n = 0;
        while (n < (int)pa.t.size() && pa.t[n].c == U'\t') ++n;
        return n;
    }
    std::u32string text(int p) {
        const Para& pa = doc().paras[p];
        std::u32string s;
        int lv = level(p);
        for (int i = lv; i < (int)pa.t.size(); ++i) s += (char32_t)pa.t[i].c;
        return s;
    }
    // the paragraphs after p that belong to it (deeper than it), as [p+1, end)
    int branchEnd(int p) {
        int lv = level(p), n = (int)doc().paras.size(), q = p + 1;
        while (q < n && level(q) > lv) ++q;
        return q;
    }
    bool hasKids(int p) { return p + 1 < (int)doc().paras.size() && level(p + 1) > level(p); }
    std::vector<int> visible() {
        std::vector<int> v;
        int n = (int)doc().paras.size();
        for (int p = 0; p < n;) {
            v.push_back(p);
            p = collapsed.count(p) ? branchEnd(p) : p + 1;
        }
        return v;
    }
    // another look (or a reload) changed the document: start over with nothing folded
    void sync() {
        int n = (int)doc().paras.size();
        if (n != lastCount) {
            collapsed.clear();
            lastCount = n;
        }
        cur = std::clamp(cur, 0, n - 1);
        // the current headline is never hidden inside a folded branch
        for (int p = cur - 1; p >= 0; --p)
            if (collapsed.count(p) && branchEnd(p) > cur) collapsed.erase(p);
    }
    // replace the headline's text (its level stays)
    template <class F>
    void edit(F f) {
        Editor& e = E();
        e.beginEdit(1, cur, cur);
        int lv = level(cur);
        std::u32string s = text(cur);
        f(s);
        Para& pa = doc().paras[cur];
        uint8_t at = pa.t.empty() ? 0 : (uint8_t)pa.t.back().a;
        pa.t.clear();
        for (int i = 0; i < lv; ++i) pa.t.push_back(Ch(U'\t', 0));
        for (char32_t c : s) pa.t.push_back(Ch(c, at));
        doc().touchParas(cur, cur);
        e.cur = Pos{cur, (int)pa.t.size()};
    }
    void setLevel(int p, int lv) {
        Para& pa = doc().paras[p];
        int old = level(p);
        pa.t.erase(pa.t.begin(), pa.t.begin() + old);
        pa.t.insert(pa.t.begin(), (size_t)std::max(0, lv), Ch(U'\t', 0));
    }
    void shiftBranch(int d) {
        int lv = level(cur);
        if (d < 0 && lv == 0) return;
        if (d > 0) {  // only one deeper than the headline above
            int above = cur > 0 ? level(cur - 1) : -1;
            if (lv + 1 > above + 1) {
                say(U"A headline can only be one level below the one above it");
                return;
            }
        }
        int end = branchEnd(cur);
        Editor& e = E();
        e.beginEdit(0, cur, end - 1);
        for (int p = cur; p < end; ++p) setLevel(p, level(p) + d);
        doc().touchParas(cur, end - 1);
    }
    void newHeadline() {
        int lv = level(cur);
        // splitting: the text after the cursor goes to the new headline
        std::u32string t = text(cur), rest = t.substr(std::min((size_t)col, t.size()));
        int at = col >= (int)t.size() && collapsed.count(cur) ? branchEnd(cur) : cur + 1;
        // at the end of a headline whose children show, the new one is its first child
        if (col >= (int)t.size() && !collapsed.count(cur) && hasKids(cur)) ++lv;
        if (col < (int)t.size()) edit([&](std::u32string& s) { s.resize(col); });
        Editor& e = E();
        e.beginEdit(0);
        Para np;
        np.t.assign((size_t)lv, Ch(U'\t', 0));
        for (char32_t c : rest) np.t.push_back(Ch(c, 0));
        doc().paras.insert(doc().paras.begin() + at, np);
        doc().touch();
        shiftFolds(at, 1);
        lastCount = (int)doc().paras.size();
        cur = at;
        col = 0;
    }
    void deleteBranch() {
        if (doc().paras.size() <= 1) {
            edit([](std::u32string& s) { s.clear(); });
            col = 0;
            return;
        }
        int end = branchEnd(cur), n = end - cur;
        if (end - cur >= (int)doc().paras.size()) {
            say(U"The outline needs one headline");
            return;
        }
        Editor& e = E();
        e.beginEdit(0);
        doc().paras.erase(doc().paras.begin() + cur, doc().paras.begin() + end);
        doc().touch();
        std::set<int> nc;
        for (int p : collapsed)
            if (p < cur) nc.insert(p);
            else if (p >= end) nc.insert(p - n);
        collapsed = nc;
        lastCount = (int)doc().paras.size();
        cur = std::min(cur, (int)doc().paras.size() - 1);
        col = 0;
        e.cur = Pos{cur, 0};
        say(itou(n) + U" headline(s) deleted   Ctrl+Z brings them back");
    }
    void shiftFolds(int from, int by) {
        std::set<int> nc;
        for (int p : collapsed) nc.insert(p >= from ? p + by : p);
        collapsed = nc;
    }
    // swap the branch with the sibling branch above or below
    void moveBranch(int d) {
        int lv = level(cur), end = branchEnd(cur);
        int a0, a1, b0, b1;  // [a0, a1) then [b0, b1) become [b0, b1) then [a0, a1)
        if (d < 0) {
            int p = cur - 1;
            while (p >= 0 && level(p) > lv) --p;
            if (p < 0 || level(p) != lv) return;
            a0 = p;
            a1 = cur;
            b0 = cur;
            b1 = end;
        } else {
            if (end >= (int)doc().paras.size() || level(end) != lv) return;
            a0 = cur;
            a1 = end;
            b0 = end;
            b1 = branchEnd(end);
        }
        bool foldA = collapsed.count(a0) != 0, foldB = collapsed.count(b0) != 0;
        Editor& e = E();
        e.beginEdit(0);
        std::vector<Para> A_(doc().paras.begin() + a0, doc().paras.begin() + a1), B_(doc().paras.begin() + b0, doc().paras.begin() + b1);
        std::vector<Para> both = B_;
        both.insert(both.end(), A_.begin(), A_.end());
        std::copy(both.begin(), both.end(), doc().paras.begin() + a0);
        doc().touch();
        collapsed.erase(a0);
        collapsed.erase(b0);
        int newA = a0 + (b1 - b0), newB = a0;
        if (foldA) collapsed.insert(newA);
        if (foldB) collapsed.insert(newB);
        cur = d < 0 ? newB : newA;  // the moved branch: first when it went up, after the other when it went down
    }
    void setFold(int p, bool fold) {
        if (!hasKids(p)) return;
        if (fold) collapsed.insert(p);
        else collapsed.erase(p);
    }
    void wordMove(bool right) {
        std::u32string t = text(cur);
        if (right) {
            while (col < (int)t.size() && t[col] != U' ') ++col;
            while (col < (int)t.size() && t[col] == U' ') ++col;
        } else {
            while (col > 0 && t[col - 1] == U' ') --col;
            while (col > 0 && t[col - 1] != U' ') --col;
        }
    }
    void run(int c) {
        switch (c) {
            case F_SAVE:
                saveCurrent([this]() { say(U"Saved " + fromW(fileNameOf(doc().path))); });
                return;
            case F_LOAD:
                ask(U"Load outline: ", U"", [this](const std::u32string& t) {
                    if (t.empty()) return;
                    std::wstring err;
                    if (!A.open(toW(t), 0, err)) error(err);
                    else onActivate();
                });
                return;
            case F_PRINT: {
                std::wstring err;
                if (!A.print(E(), 0, 0, true, err) && !err.empty()) error(err);
                return;
            }
            case F_ALL: {  // fold every branch, or unfold them all
                allFolded = !allFolded;
                collapsed.clear();
                if (allFolded) {
                    for (int p = 0; p < (int)doc().paras.size(); ++p)
                        if (hasKids(p)) collapsed.insert(p);
                    while (cur > 0 && level(cur) > 0) --cur;
                    col = 0;
                }
                say(allFolded ? U"Every branch folded (F9 unfolds them)" : U"Every branch unfolded");
                return;
            }
        }
    }
};

}  // namespace

Theme* makeOutlineTheme(App& a) { return new OutlineTheme(a); }
