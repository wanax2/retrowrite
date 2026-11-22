// pmsheet.cpp - a worksheet on an OS/2 canvas (see pmsheet.h).
#include <windows.h>
#include "pmsheet.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include "util.h"

namespace pmsheet {

using sheet::Range;
using sheet::Sheet;

static std::u32string U8(const std::string& s) { return fromUtf8(s); }
static std::string S8(const std::u32string& s) { return toUtf8(s); }
static const uint32_t kSeries[6] = {0x0000C0, 0xC00000, 0x008000, 0xC000C0, 0x00A0A0, 0x806000};

// ================================================================ Works formulas
std::string fromWorks(const std::string& t) {
    if (t.empty() || t[0] != '=') return t;
    std::string in = t.substr(1), out;
    bool q = false;
    for (size_t i = 0; i < in.size(); ++i) {
        char c = in[i];
        if (c == '"') q = !q;
        if (!q && c == ':') {
            out += "..";
            continue;
        }
        if (!q && std::isalpha((unsigned char)c) && (i == 0 || !(std::isalnum((unsigned char)in[i - 1]) || in[i - 1] == '@' || in[i - 1] == '$'))) {
            size_t j = i;
            while (j < in.size() && std::isalnum((unsigned char)in[j])) ++j;
            if (j < in.size() && in[j] == '(') {
                std::string name = in.substr(i, j - i);
                for (auto& ch : name) ch = (char)std::toupper((unsigned char)ch);
                if (sheet::findFunction(name) >= 0) out += '@';
            }
        }
        out += c;
    }
    if (out.empty()) return t;
    char f = out[0];
    if (!(f == '@' || f == '+' || f == '-' || f == '(' || f == '.' || std::isdigit((unsigned char)f) || f == '"')) out = "+" + out;
    return out;
}
std::string toWorks(const std::string& l) {
    std::string out = "=";
    bool q = false;
    for (size_t i = 0; i < l.size(); ++i) {
        char c = l[i];
        if (c == '"') q = !q;
        if (!q && c == '@') continue;
        if (!q && c == '.' && i + 1 < l.size() && l[i + 1] == '.') {
            out += ':';
            ++i;
            continue;
        }
        out += c;
    }
    if (out.size() > 1 && out[1] == '+') out.erase(1, 1);
    return out;
}

// ================================================================ the view
Range View::selection() const {
    if (sel) return Range(ancC, ancR, curC, curR);
    return Range(curC, curR, curC, curR);
}
std::string View::selText() const {
    std::string t = sheet::rangeName(selection());
    if (worksStyle) {
        size_t p = t.find("..");
        if (p != std::string::npos) t.replace(p, 2, ":");
    }
    return t;
}
std::u32string View::contents(const Sheet& s) const {
    const sheet::Cell* cell = s.get(curC, curR);
    if (!cell) return U"";
    std::u32string t;
    std::string tag = sheet::formatTag(cell->fmt);
    if (!worksStyle && cell->kind != sheet::C_LABEL && !tag.empty() && (cell->fmt & 0x7F) != sheet::F_DEFAULT) t = U8(tag) + U" ";
    if (!(cell->fmt & sheet::F_PROT) && s.protect) t += U"U ";
    std::string c = s.contents(curC, curR);
    if (worksStyle) {
        if (cell->kind == sheet::C_FORMULA) c = toWorks(c);
        else if (cell->kind == sheet::C_LABEL && !c.empty() && c[0] == '\'') c = c.substr(1);
    }
    return t + U8(c);
}

static int charW(Canvas& c) { return std::max(1, c.textWidth(U"0", PMF_SYSTEM)); }
static int colPx(Canvas& c, const Sheet& s, int col) {
    int cw = s.colWidth(col);
    return cw ? cw * charW(c) + c.S(4) : 0;
}

void View::draw(Canvas& c, const Sheet& s, PmRect cl, bool isActive) {
    client = cl;
    int sb = c.S(16);
    rowH = c.fontHeight(PMF_SYSTEM) + c.S(4);
    headW = c.textWidth(U"8888", PMF_SYSTEM) + c.S(10);
    colHead = {cl.x + headW, cl.y, cl.w - headW - sb, rowH};
    rowHead = {cl.x, cl.y + rowH, headW, cl.h - rowH - sb};
    grid = {colHead.x, rowHead.y, colHead.w, rowHead.h};
    rows = std::max(1, grid.h / rowH);
    // keep the pointer in view
    if (curR < topR) topR = curR;
    if (curR >= topR + rows) topR = curR - rows + 1;
    if (curC < leftC) leftC = curC;
    for (;;) {
        int x = 0;
        bool fits = false;
        for (int col = leftC; col < sheet::MAXCOL; ++col) {
            x += colPx(c, s, col);
            if (col == curC) {
                fits = x <= grid.w || col == leftC;
                break;
            }
        }
        if (fits || leftC >= curC) break;
        ++leftC;
    }
    c.fill(cl.x, cl.y, cl.w, cl.h, PM_WHITE);
    c.fill(cl.x, cl.y, headW, rowH, PM_PALEGRAY);
    c.bevel(cl.x, cl.y, headW, rowH, true);
    if (!worksStyle) c.textCentered(cl.x, cl.y + c.S(2), headW, U"A", PMF_SMALL, PM_BLACK);
    Range sl = selection();
    colX.clear();
    int x = grid.x;
    for (int col = leftC; col < sheet::MAXCOL && x < grid.x + grid.w; ++col) {
        int cw = colPx(c, s, col);
        if (!cw) continue;
        colX.push_back({col, x});
        bool inSel = sel && col >= sl.c1 && col <= sl.c2;
        c.fill(x, cl.y, cw, rowH, inSel ? 0xA8A8A8 : PM_PALEGRAY);
        c.bevel(x, cl.y, cw, rowH, true);
        c.textCentered(x, cl.y + c.S(2), cw, U8(sheet::colName(col)), PMF_SYSTEM, PM_BLACK);
        x += cw;
    }
    for (int i = 0; i < rows + 1; ++i) {
        int row = topR + i, y = grid.y + i * rowH;
        if (y >= grid.y + grid.h) break;
        bool inSel = sel && row >= sl.r1 && row <= sl.r2;
        c.fill(cl.x, y, headW, rowH, inSel ? 0xA8A8A8 : PM_PALEGRAY);
        c.bevel(cl.x, y, headW, rowH, true);
        c.textCentered(cl.x, y + c.S(2), headW, itou(row + 1), PMF_SYSTEM, PM_BLACK);
    }
    c.clip(grid.x, grid.y, grid.w, grid.h);
    int right = grid.x + grid.w;
    for (int i = 0; i < rows + 1; ++i) {
        int row = topR + i, y = grid.y + i * rowH;
        if (row >= sheet::MAXROW) break;
        c.fill(grid.x, y + rowH - 1, grid.w, 1, 0xD8D8D8);
        for (size_t k = 0; k < colX.size(); ++k) {
            int col = colX[k].first, cx = colX[k].second, cw = colPx(c, s, col);
            c.fill(cx + cw - 1, y, 1, rowH, 0xD8D8D8);
            if (sel && sl.contains(col, row)) c.fill(cx, y, cw - 1, rowH - 1, 0x000080);
        }
        for (size_t k = 0; k < colX.size(); ++k) {
            int col = colX[k].first, cx = colX[k].second, cw = colPx(c, s, col);
            const sheet::Cell* cell = s.get(col, row);
            if (!cell || cell->kind == sheet::C_EMPTY) continue;
            int align = 0;
            std::string d = s.display(col, row, s.colWidth(col), &align);
            bool isNum = cell->kind == sheet::C_NUM || (cell->kind == sheet::C_FORMULA && cell->val.t != sheet::V_STR);
            std::u32string t = U8(d);
            uint32_t fg = sel && sl.contains(col, row) ? PM_WHITE : PM_BLACK;
            int ty = y + c.S(2);
            if (isNum) {
                size_t a = t.find_first_not_of(U' ');
                t = a == std::u32string::npos ? U"" : t.substr(a);
                while (!t.empty() && t.back() == U' ') t.pop_back();
                int tw = c.textWidth(t, PMF_SYSTEM);
                if (tw > cw - c.S(4)) {
                    t.assign(std::max(1, (cw - c.S(4)) / std::max(1, c.textWidth(U"*", PMF_SYSTEM))), U'*');
                    tw = c.textWidth(t, PMF_SYSTEM);
                }
                c.text(cx + cw - c.S(3) - tw, ty, t, PMF_SYSTEM, fg);
                continue;
            }
            int avail = cw;
            for (size_t k2 = k + 1; k2 < colX.size(); ++k2) {
                const sheet::Cell* n = s.get(colX[k2].first, row);
                if (n && n->kind != sheet::C_EMPTY) break;
                avail += colPx(c, s, colX[k2].first);
            }
            if (align == 3) {
                std::u32string rep;
                while (!t.empty() && c.textWidth(rep + t, PMF_SYSTEM) <= cw - c.S(2)) rep += t;
                t = rep;
                avail = cw;
            }
            int tw = c.textWidth(t, PMF_SYSTEM);
            int tx = align == 1 ? cx + cw - c.S(3) - tw : align == 2 ? cx + (cw - tw) / 2 : cx + c.S(3);
            c.clip(std::max(grid.x, cx), grid.y, std::min(right, cx + avail) - std::max(grid.x, cx), grid.h);
            c.text(tx, ty, t, PMF_SYSTEM, fg);
            c.clip(grid.x, grid.y, grid.w, grid.h);
        }
    }
    for (auto& cx : colX)
        if (cx.first == curC && curR >= topR && curR < topR + rows + 1) {
            int y = grid.y + (curR - topR) * rowH, cw = colPx(c, s, curC);
            c.frame(cx.second - 1, y - 1, cw + 1, rowH + 1, isActive ? PM_BLACK : PM_GRAY, std::max(2, c.S(2)));
        }
    if (isActive && mode == M_POINT) {
        Range pr = pointAnchored ? Range(pointAncC, pointAncR, pointC, pointR) : Range(pointC, pointR, pointC, pointR);
        for (auto& cx : colX)
            if (cx.first >= pr.c1 && cx.first <= pr.c2)
                for (int row = std::max(pr.r1, topR); row <= pr.r2 && row < topR + rows + 1; ++row) {
                    int y = grid.y + (row - topR) * rowH;
                    c.frame(cx.second, y, colPx(c, s, cx.first) - 1, rowH - 1, 0x008000, std::max(1, c.S(1)));
                }
    }
    c.unclip();
    vs.vertical = true;
    vs.r = {cl.x + cl.w - sb, cl.y, sb, cl.h - sb};
    vs.range = std::max(sheet::MAXROW / 64, topR + rows * 2);
    vs.page = rows;
    vs.pos = topR;
    hs.vertical = false;
    hs.r = {cl.x, cl.y + cl.h - sb, cl.w - sb, sb};
    hs.range = std::max(26, leftC + 20);
    hs.page = (int)colX.size();
    hs.pos = leftC;
    pmDrawScroll(c, vs);
    pmDrawScroll(c, hs);
    c.fill(cl.x + cl.w - sb, cl.y + cl.h - sb, sb, sb, PM_PALEGRAY);
}

// ---------------------------------------------------------------- moving
void View::moveBy(int dc, int dr, bool extend) {
    if (extend && !sel) {
        sel = true;
        ancC = curC;
        ancR = curR;
    } else if (!extend)
        sel = false;
    curC = std::clamp(curC + dc, 0, sheet::MAXCOL - 1);
    curR = std::clamp(curR + dr, 0, sheet::MAXROW - 1);
}
void View::endMove(const Sheet& s, int dc, int dr, bool extend) {
    auto filled = [&](int c, int r) {
        const sheet::Cell* cl = s.get(c, r);
        return cl && cl->kind != sheet::C_EMPTY;
    };
    auto inside = [](int c, int r) { return c >= 0 && c < sheet::MAXCOL && r >= 0 && r < sheet::MAXROW; };
    int c = curC, r = curR;
    if (filled(c, r) && inside(c + dc, r + dr) && filled(c + dc, r + dr)) {
        while (inside(c + dc, r + dr) && filled(c + dc, r + dr)) c += dc, r += dr;
    } else {
        c += dc, r += dr;
        while (inside(c, r) && !filled(c, r)) c += dc, r += dr;
        c = std::clamp(c, 0, sheet::MAXCOL - 1);
        r = std::clamp(r, 0, sheet::MAXROW - 1);
    }
    moveBy(c - curC, r - curR, extend);
}

// ---------------------------------------------------------------- entries
void View::cancel() {
    mode = M_READY;
    buf.clear();
    caret = 0;
    pointAt = -1;
}
bool View::commit(Sheet& s, std::u32string& msg, bool& changed) {
    std::string text = S8(buf);
    if (mode == M_READY) return true;
    if (text.empty()) {
        cancel();
        return true;
    }
    if (s.protect) {
        const sheet::Cell* cl = s.get(curC, curR);
        if (!cl || (cl->fmt & sheet::F_PROT)) {
            msg = U"Protected cell";
            return false;
        }
    }
    if (worksStyle) text = fromWorks(text);
    std::string err;
    if (!s.enter(curC, curR, text, err)) {
        msg = U8(err.empty() ? "Invalid cell entry" : err);
        mode = M_EDIT;
        caret = (int)buf.size();
        return false;
    }
    changed = true;
    cancel();
    return true;
}
bool View::pointable() const {
    if (mode != M_VALUE && mode != M_POINT) return false;
    if (mode == M_POINT) return true;
    if (caret != (int)buf.size()) return false;
    if (buf.empty()) return true;
    char32_t last = buf.back();
    return std::u32string(U"+-*/^(,=<>&:").find(last) != std::u32string::npos || (buf.size() >= 2 && buf.substr(buf.size() - 2) == U"..");
}
void View::startPoint() {
    if (mode != M_POINT) {
        mode = M_POINT;
        pointAt = caret;
        pointC = curC;
        pointR = curR;
        pointAnchored = false;
    }
}
void View::updatePoint() {
    std::string ref = pointAnchored ? sheet::rangeName(Range(pointAncC, pointAncR, pointC, pointR)) : sheet::cellName(pointC, pointR);
    if (worksStyle) {
        size_t p = ref.find("..");
        if (p != std::string::npos) ref.replace(p, 2, ":");
    }
    buf = buf.substr(0, pointAt) + U8(ref);
    caret = (int)buf.size();
}
void View::cycleAbsolute() {
    int e = caret, b = e;
    while (b > 0 && ((buf[b - 1] < 128 && std::isalnum((int)buf[b - 1])) || buf[b - 1] == U'$')) --b;
    std::string ref = S8(buf.substr(b, e - b));
    size_t pos = 0;
    sheet::Ref r;
    if (ref.empty() || !sheet::parseRef(ref, pos, r) || pos != ref.size()) return;
    bool ac = r.absC, ar = r.absR;
    if (!ac && !ar) ac = ar = true;
    else if (ac && ar) ac = false;
    else if (!ac && ar) ac = true, ar = false;
    else ac = ar = false;
    std::u32string nr = U8(sheet::cellName(r.col, r.row, ac, ar));
    buf = buf.substr(0, b) + nr + buf.substr(e);
    caret = b + (int)nr.size();
}

bool View::key(const Key& k, Sheet& s, std::u32string& msg, bool& changed) {
    bool arrow = k.vk == VK_LEFT || k.vk == VK_RIGHT || k.vk == VK_UP || k.vk == VK_DOWN;
    int page = std::max(1, rows - 1);
    if (mode == M_READY) {
        bool sh = k.shift;
        if (k.ctrl) {
            switch (k.vk) {
                case VK_LEFT: moveBy(-5, 0, sh); return true;
                case VK_RIGHT: moveBy(5, 0, sh); return true;
                case VK_HOME: moveBy(-curC, -curR, sh); return true;
            }
            return false;
        }
        if (k.alt) return false;
        if (endMode && (arrow || k.vk == VK_HOME)) {
            endMode = false;
            if (k.vk == VK_HOME) {
                Range e = s.extent();
                moveBy(e.c2 - curC, e.r2 - curR, sh);
                return true;
            }
            endMove(s, k.vk == VK_LEFT ? -1 : k.vk == VK_RIGHT ? 1 : 0, k.vk == VK_UP ? -1 : k.vk == VK_DOWN ? 1 : 0, sh);
            return true;
        }
        switch (k.vk) {
            case VK_LEFT: moveBy(-1, 0, sh); return true;
            case VK_RIGHT: moveBy(1, 0, sh); return true;
            case VK_UP: moveBy(0, -1, sh); return true;
            case VK_DOWN: moveBy(0, 1, sh); return true;
            case VK_PRIOR: moveBy(0, -page, sh); topR = std::max(0, topR - page); return true;
            case VK_NEXT: moveBy(0, page, sh); topR = std::min(sheet::MAXROW - 1, topR + page); return true;
            case VK_TAB: moveBy(sh ? -5 : 5, 0, false); return true;
            case VK_HOME: moveBy(-curC, -curR, sh); return true;
            case VK_END: endMode = !endMode; return true;
            case VK_ESCAPE: sel = false; return true;
            case VK_DELETE:
                if (sh) return false;
                s.eraseRange(selection());
                changed = true;
                return true;
            case VK_F2: {
                std::string c = s.contents(curC, curR);
                const sheet::Cell* cell = s.get(curC, curR);
                if (worksStyle && cell) {
                    if (cell->kind == sheet::C_FORMULA) c = toWorks(c);
                    else if (cell->kind == sheet::C_LABEL && !c.empty() && c[0] == '\'') c = c.substr(1);
                }
                buf = U8(c);
                caret = (int)buf.size();
                mode = M_EDIT;
                return true;
            }
            case VK_F9:
                s.recalc();
                s.needCalc = false;
                return true;
        }
        return false;
    }
    // an entry is being typed
    if (arrow && pointable()) {
        startPoint();
        pointC = std::clamp(pointC + (k.vk == VK_LEFT ? -1 : k.vk == VK_RIGHT ? 1 : 0), 0, sheet::MAXCOL - 1);
        pointR = std::clamp(pointR + (k.vk == VK_UP ? -1 : k.vk == VK_DOWN ? 1 : 0), 0, sheet::MAXROW - 1);
        updatePoint();
        return true;
    }
    if (mode == M_POINT) {
        if (k.vk == VK_OEM_PERIOD || k.vk == VK_DECIMAL || (worksStyle && k.vk == VK_OEM_1 && k.shift)) {
            eatChar = true;
            if (!pointAnchored) {
                pointAnchored = true;
                pointAncC = pointC;
                pointAncR = pointR;
                updatePoint();
            }
            return true;
        }
        if (k.vk == VK_ESCAPE) {
            if (pointAnchored) {
                pointAnchored = false;
                updatePoint();
            } else {
                buf = buf.substr(0, pointAt);
                caret = (int)buf.size();
                mode = M_VALUE;
            }
            return true;
        }
        if (k.vk == VK_RETURN) {
            commit(s, msg, changed);
            return true;
        }
        if (k.vk == VK_F2) {
            mode = M_EDIT;
            return true;
        }
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return true;
        mode = M_VALUE;
        pointAt = -1;
        if (k.vk != VK_BACK) return true;   // the character arrives through ch()
    }
    switch (k.vk) {
        case VK_RETURN: commit(s, msg, changed); return true;
        case VK_ESCAPE: cancel(); return true;
        case VK_BACK:
            if (caret > 0) buf.erase(--caret, 1);
            if (buf.empty() && mode != M_EDIT) cancel();
            return true;
        case VK_DELETE:
            if (caret < (int)buf.size()) buf.erase(caret, 1);
            return true;
        case VK_F2:
            mode = mode == M_EDIT ? (buf.empty() || std::u32string(U"+-.(@#$=0123456789").find(buf[0]) != std::u32string::npos ? M_VALUE : M_LABEL) : M_EDIT;
            return true;
        case VK_HOME:
            if (mode == M_EDIT) caret = 0;
            return true;
        case VK_END:
            if (mode == M_EDIT) caret = (int)buf.size();
            return true;
        case VK_F4:
            cycleAbsolute();
            return true;
    }
    if (arrow) {
        if (mode == M_EDIT && (k.vk == VK_LEFT || k.vk == VK_RIGHT)) {
            caret = std::clamp(caret + (k.vk == VK_LEFT ? -1 : 1), 0, (int)buf.size());
            return true;
        }
        if (commit(s, msg, changed)) moveBy(k.vk == VK_LEFT ? -1 : k.vk == VK_RIGHT ? 1 : 0, k.vk == VK_UP ? -1 : k.vk == VK_DOWN ? 1 : 0, false);
        return true;
    }
    if (k.vk == VK_PRIOR || k.vk == VK_NEXT || k.vk == VK_TAB) {
        if (commit(s, msg, changed)) {
            if (k.vk == VK_TAB) moveBy(k.shift ? -1 : 1, 0, false);
            else moveBy(0, k.vk == VK_PRIOR ? -page : page, false);
        }
        return true;
    }
    return true;   // other keys while typing do nothing
}
bool View::ch(char32_t c, Sheet& s) {
    (void)s;
    if (c < 32) return false;
    if (eatChar) {
        eatChar = false;
        return true;
    }
    if (mode == M_READY) {
        if (c == U'/' && !worksStyle) return false;
        bool value = (c >= U'0' && c <= U'9') || std::u32string(worksStyle ? U"+-.(@#$=" : U"+-.(@#$").find(c) != std::u32string::npos;
        mode = value ? M_VALUE : M_LABEL;
        buf.clear();
        caret = 0;
    }
    if (mode == M_POINT) {
        mode = M_VALUE;
        pointAt = -1;
    }
    buf.insert(buf.begin() + caret, c);
    ++caret;
    return true;
}
bool View::hitCell(int x, int y, int& col, int& row) const {
    if (!grid.in(x, y)) return false;
    row = std::min(sheet::MAXROW - 1, topR + (y - grid.y) / std::max(1, rowH));
    col = -1;
    for (auto& cx : colX)
        if (x >= cx.second) col = cx.first;
    return col >= 0;
}
bool View::mouse(int x, int y, bool drag, Sheet& s, std::u32string& msg, bool& changed) {
    int col, row;
    if (!hitCell(x, y, col, row)) return false;
    if (!drag && (mode == M_VALUE || mode == M_POINT)) {
        startPoint();
        pointC = col;
        pointR = row;
        updatePoint();
        return true;
    }
    if (drag) {
        if (mode != M_READY) return true;
        if (!sel) {
            sel = true;
            ancC = curC;
            ancR = curR;
        }
        curC = col;
        curR = row;
        if (ancC == curC && ancR == curR) sel = false;
        return true;
    }
    if (mode != M_READY && !commit(s, msg, changed)) return true;
    sel = false;
    curC = col;
    curR = row;
    return true;
}
bool View::wheel(int lines) {
    topR = std::clamp(topR - lines * 3, 0, sheet::MAXROW - 1);
    if (curR < topR) curR = topR;
    return true;
}
bool View::scrollHit(Canvas& c, int x, int y) {
    for (PmScroll* s : {&vs, &hs}) {
        int h = pmScrollHit(c, *s, x, y);
        if (!h) continue;
        if (s->vertical) topR = std::clamp(topR + (h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -rows : h == 1 ? rows : 0), 0, sheet::MAXROW - 1);
        else leftC = std::clamp(leftC + (h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -5 : h == 1 ? 5 : 0), 0, sheet::MAXCOL - 1);
        curR = std::clamp(curR, topR, topR + rows - 1);
        curC = std::max(curC, leftC);
        return true;
    }
    return false;
}

// ================================================================ charts
bool graphData(const Sheet& s, std::vector<std::vector<double>>& ser, std::vector<std::u32string>& xl,
               std::vector<std::u32string>& legend, std::vector<int>& which) {
    const sheet::GraphSet& gs = s.graph;
    ser.clear();
    xl.clear();
    legend.clear();
    which.clear();
    for (int k = 0; k < 6; ++k) {
        if (!gs.has[k]) continue;
        std::vector<double> v;
        const Range& r = gs.ser[k];
        for (int row = r.r1; row <= r.r2; ++row)
            for (int col = r.c1; col <= r.c2; ++col) {
                sheet::Value x = s.value(col, row);
                v.push_back(x.t == sheet::V_NUM ? x.n : 0);
            }
        ser.push_back(v);
        legend.push_back(U8(gs.legend[k]));
        which.push_back(k);
    }
    if (gs.hasX) {
        const Range& r = gs.x;
        for (int row = r.r1; row <= r.r2; ++row)
            for (int col = r.c1; col <= r.c2; ++col) {
                sheet::Value x = s.value(col, row);
                std::string d = x.t == sheet::V_STR ? x.s : s.display(col, row, s.colWidth(col) ? s.colWidth(col) : 9);
                size_t a = d.find_first_not_of(' ');
                xl.push_back(U8(a == std::string::npos ? "" : d.substr(a)));
            }
    }
    return !ser.empty();
}

void drawChart(Canvas& c, const Sheet& s, PmRect r) {
    c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
    std::vector<std::vector<double>> ser;
    std::vector<std::u32string> xl, legend;
    std::vector<int> which;
    const sheet::GraphSet& gs = s.graph;
    if (!graphData(s, ser, xl, legend, which)) {
        c.textCentered(r.x, r.y + r.h / 2 - c.S(8), r.w, U"No chart data: select the data first", PMF_SYSTEM, PM_GRAY);
        return;
    }
    int fh = c.fontHeight(PMF_SYSTEM);
    int top = r.y + c.S(8);
    if (!gs.title1.empty()) {
        c.textCentered(r.x, top, r.w, U8(gs.title1), PMF_SYSTEM_BOLD, PM_BLACK);
        top += fh + c.S(2);
    }
    if (!gs.title2.empty()) {
        c.textCentered(r.x, top, r.w, U8(gs.title2), PMF_SYSTEM, PM_BLACK);
        top += fh + c.S(2);
    }
    bool anyLegend = false;
    for (auto& l : legend) anyLegend = anyLegend || !l.empty();
    int legendH = anyLegend ? fh + c.S(8) : 0;
    int bottom = r.y + r.h - c.S(8) - legendH - (gs.xtitle.empty() ? 0 : fh + c.S(2));
    if (gs.type == sheet::G_PIE) {
        const auto& v = ser[0];
        double total = 0;
        for (double d : v) total += std::max(0.0, d);
        int cx = r.x + r.w / 2, cy = (top + bottom) / 2, rad = std::max(10, std::min(r.w, bottom - top) / 2 - c.S(30));
        if (total <= 0) return;
        double a0 = -3.14159265 / 2;
        for (size_t i = 0; i < v.size(); ++i) {
            double a1 = a0 + 2 * 3.14159265 * std::max(0.0, v[i]) / total;
            uint32_t col = kSeries[i % 6];
            int steps = std::max(2, (int)((a1 - a0) * rad));
            for (int k = 0; k <= steps; ++k) {
                double a = a0 + (a1 - a0) * k / steps;
                c.line(cx, cy, cx + (int)(rad * std::cos(a)), cy + (int)(rad * std::sin(a)), col);
            }
            double am = (a0 + a1) / 2;
            std::u32string lab = i < xl.size() ? xl[i] : itou((int)i + 1);
            char pct[16];
            std::snprintf(pct, sizeof pct, " %.1f%%", 100 * std::max(0.0, v[i]) / total);
            lab += U8(pct);
            int lx = cx + (int)((rad + c.S(14)) * std::cos(am)), ly = cy + (int)((rad + c.S(10)) * std::sin(am)) - fh / 2;
            int tw = c.textWidth(lab, PMF_SMALL);
            c.text(std::cos(am) < 0 ? lx - tw : lx, ly, lab, PMF_SMALL, PM_BLACK);
            a0 = a1;
        }
        return;
    }
    double mx = 0, mn = 0;
    size_t n = 0;
    bool stacked = gs.type == sheet::G_STACKED;
    for (auto& v : ser) n = std::max(n, v.size());
    for (size_t i = 0; i < n; ++i) {
        double sum = 0, neg = 0;
        for (auto& v : ser) {
            if (i >= v.size()) continue;
            if (stacked) {
                if (v[i] >= 0) sum += v[i];
                else neg += v[i];
            } else {
                mx = std::max(mx, v[i]);
                mn = std::min(mn, v[i]);
            }
        }
        if (stacked) mx = std::max(mx, sum), mn = std::min(mn, neg);
    }
    if (mx - mn <= 0) mx = mn + 1;
    double span = mx - mn, step = std::pow(10, std::floor(std::log10(span / 5)));
    if (span / step > 10) step *= 2;
    if (span / step > 10) step *= 2.5;
    mx = std::ceil(mx / step) * step;
    mn = std::floor(mn / step) * step;
    int labW = c.S(8);
    for (double v = mn; v <= mx + step / 2; v += step) {
        char b[32];
        std::snprintf(b, sizeof b, "%g", v);
        labW = std::max(labW, c.textWidth(U8(b), PMF_SMALL));
    }
    int left = r.x + c.S(12) + labW + (gs.ytitle.empty() ? 0 : fh), rightX = r.x + r.w - c.S(16);
    int axisBottom = bottom - fh - c.S(4);
    auto yOf = [&](double v) { return axisBottom - (int)((v - mn) / (mx - mn) * (axisBottom - top)); };
    for (double v = mn; v <= mx + step / 2; v += step) {
        int y = yOf(v);
        if (gs.gridH) c.fill(left, y, rightX - left, 1, 0xD0D0D0);
        c.fill(left - c.S(4), y, c.S(4), 1, PM_BLACK);
        char b[32];
        std::snprintf(b, sizeof b, "%g", v);
        std::u32string t = U8(b);
        c.text(left - c.S(6) - c.textWidth(t, PMF_SMALL), y - c.fontHeight(PMF_SMALL) / 2, t, PMF_SMALL, PM_BLACK);
    }
    c.fill(left, top, 1, axisBottom - top + 1, PM_BLACK);
    c.fill(left, yOf(std::max(0.0, mn)), rightX - left, 1, PM_BLACK);
    if (!gs.ytitle.empty()) c.text(r.x + c.S(4), (top + axisBottom) / 2, U8(gs.ytitle).substr(0, 1), PMF_SMALL, PM_BLACK);
    if (n == 0) return;
    double slot = (double)(rightX - left) / n;
    for (size_t i = 0; i < n; ++i) {
        int sx = left + (int)(slot * i);
        if (gs.gridV) c.fill(sx, top, 1, axisBottom - top, 0xD0D0D0);
        std::u32string lab = i < xl.size() ? xl[i] : U"";
        int tw = c.textWidth(lab, PMF_SMALL);
        if (tw > slot - c.S(2)) lab = lab.substr(0, std::max<size_t>(1, (size_t)(lab.size() * (slot - c.S(2)) / std::max(1, tw))));
        c.textCentered(sx, axisBottom + c.S(4), (int)slot, lab, PMF_SMALL, PM_BLACK);
    }
    if (!gs.xtitle.empty()) c.textCentered(left, bottom + c.S(2), rightX - left, U8(gs.xtitle), PMF_SMALL, PM_BLACK);
    int ns = (int)ser.size();
    if (gs.type == sheet::G_BAR || stacked) {
        int bw = std::max(2, (int)(slot * 0.7 / (stacked ? 1 : ns)));
        for (size_t i = 0; i < n; ++i) {
            double basePos = 0, baseNeg = 0;
            for (int k = 0; k < ns; ++k) {
                if (i >= ser[k].size()) continue;
                double v = ser[k][i];
                int bx = left + (int)(slot * i + slot * 0.15) + (stacked ? 0 : k * bw);
                int y0, y1;
                if (stacked) {
                    double& base = v >= 0 ? basePos : baseNeg;
                    y0 = yOf(base);
                    y1 = yOf(base + v);
                    base += v;
                } else {
                    y0 = yOf(0);
                    y1 = yOf(v);
                }
                c.fill(bx, std::min(y0, y1), bw, std::abs(y1 - y0) + 1, kSeries[which[k] % 6]);
                c.frame(bx, std::min(y0, y1), bw, std::abs(y1 - y0) + 1, PM_BLACK);
            }
        }
    } else {
        for (int k = 0; k < ns; ++k) {
            uint32_t col = kSeries[which[k] % 6];
            int px = -1, py = -1;
            for (size_t i = 0; i < ser[k].size(); ++i) {
                int x = left + (int)(slot * i + slot / 2), y = yOf(ser[k][i]);
                if (px >= 0)
                    for (int t = 0; t < std::max(1, c.S(2)); ++t) c.line(px, py + t, x, y + t, col);
                c.fill(x - c.S(3), y - c.S(3), c.S(6) + 1, c.S(6) + 1, col);
                px = x;
                py = y;
            }
        }
    }
    if (anyLegend) {
        int lx = left, ly = r.y + r.h - c.S(6) - fh;
        for (int k = 0; k < ns; ++k) {
            if (legend[k].empty()) continue;
            c.fill(lx, ly + c.S(3), c.S(12), fh - c.S(6), kSeries[which[k] % 6]);
            lx += c.S(16);
            lx += c.text(lx, ly, legend[k], PMF_SMALL, PM_BLACK) + c.S(14);
        }
    }
}

bool autoGraph(Sheet& s, const Range& r) {
    if (r.cols() < 2 && r.rows() < 2) return false;
    sheet::GraphSet& g = s.graph;
    int firstRow = r.r1;
    bool header = true;
    for (int col = r.c1 + 1; col <= r.c2; ++col)
        if (s.value(col, r.r1).t == sheet::V_NUM) header = false;
    if (header && r.rows() > 1) firstRow = r.r1 + 1;
    for (int k = 0; k < 6; ++k) g.has[k] = false;
    g.hasX = true;
    g.x = Range(r.c1, firstRow, r.c1, r.r2);
    int k = 0;
    for (int col = r.c1 + 1; col <= r.c2 && k < 6; ++col, ++k) {
        g.has[k] = true;
        g.ser[k] = Range(col, firstRow, col, r.r2);
        if (header) {
            sheet::Value v = s.value(col, r.r1);
            g.legend[k] = v.t == sheet::V_STR ? v.s : "";
        }
    }
    if (r.cols() == 1) {
        g.hasX = false;
        g.has[0] = true;
        g.ser[0] = Range(r.c1, firstRow, r.c1, r.r2);
    }
    g.type = sheet::G_BAR;
    return true;
}

}  // namespace pmsheet
