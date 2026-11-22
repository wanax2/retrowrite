// outline.cpp - global overlays: the outline navigator (Ctrl-Shift-J) and page setup with headers,
// footers and page numbers (Ctrl-Shift-H). Every look can open them (App::openOutline,
// App::openPageSetup); looks with their own period UI for these features use the Editor API.
#include <algorithm>
#include "app.h"
#include "util.h"

#ifndef _WIN32
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_DELETE 0x2E
#define VK_ADD 0x6B
#define VK_SUBTRACT 0x6D
#define VK_OEM_PLUS 0xBB
#define VK_OEM_MINUS 0xBD
#else
#include <windows.h>
#endif

namespace {

const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE);
const uint8_t cInput = AT(BLACK, CYAN), cHot = AT(YELLOW, BLUE), cHead = AT(WHITE, BLUE);

void frame(Screen& s, int x, int y, int w, int h, const char* title) {
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    std::u32string t = U(" ") + U(title) + U(" ");
    s.text(x + (w - (int)t.size()) / 2, y, t, cFrame);
    for (int j = y + 1; j <= y + h && j < s.h; ++j)
        for (int i = x + w; i < x + w + 2 && i < s.w; ++i) s.attr(i, j, AT(DARKGRAY, BLACK));
    for (int i = x + 2; i < x + w && i < s.w; ++i)
        if (y + h < s.h) s.attr(i, y + h, AT(DARKGRAY, BLACK));
}

bool printable(const Key& k) { return !k.ctrl && !k.alt && k.vk >= 0x20 && k.vk != VK_DELETE && (k.vk < VK_PRIOR || k.vk > VK_DOWN); }

// ================================================================ outline navigator
bool oOpen = false;
int oSel = 0, oTop = 0, oMaxLevel = 9;
std::u32string oMsg;

std::vector<Editor::OutlineItem> visibleItems() {
    std::vector<Editor::OutlineItem> v;
    for (auto& it : gApp->ed().outline())
        if (it.level <= oMaxLevel) v.push_back(it);
    return v;
}

// select the heading that holds the cursor
void selectCursorHeading() {
    auto v = visibleItems();
    int p = gApp->ed().cur.p;
    oSel = 0;
    for (int i = 0; i < (int)v.size(); ++i)
        if (v[i].p <= p) oSel = i;
}

void selectPara(int p) {
    auto v = visibleItems();
    for (int i = 0; i < (int)v.size(); ++i)
        if (v[i].p == p) oSel = i;
}

bool oActive() { return oOpen; }

void oDraw(Screen& s) {
    Editor& e = gApp->ed();
    auto v = visibleItems();
    int w = std::min(s.w - 4, 72), rows = std::max(4, std::min(s.h - 9, 18)), h = rows + 7;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Outline");
    s.curOn = false;
    if (oSel >= (int)v.size()) oSel = std::max(0, (int)v.size() - 1);
    if (oSel < oTop) oTop = oSel;
    if (oSel >= oTop + rows) oTop = oSel - rows + 1;
    oTop = std::max(0, std::min(oTop, std::max(0, (int)v.size() - rows)));
    if (v.empty()) {
        s.text(x + 3, y + 2, "No headings yet.", cText);
        s.text(x + 3, y + 4, "Press 1-4 to make the paragraph at the cursor a heading,", cText, w - 5);
        s.text(x + 3, y + 5, "T for a title, 0 for body text.", cText, w - 5);
    }
    for (int r = 0; r < rows && oTop + r < (int)v.size(); ++r) {
        const auto& it = v[oTop + r];
        bool sel = oTop + r == oSel;
        std::u32string l = std::u32string((size_t)(it.level - 1) * 2, U' ');
        l += it.level == 1 ? U"■ " : U"• ";
        l += it.text.empty() ? U"(empty heading)" : it.text;
        std::u32string tag = U" H" + itou(it.level);
        int room = w - 4 - (int)tag.size();
        if ((int)l.size() > room) l = l.substr(0, (size_t)std::max(0, room - 1)) + U"…";
        while ((int)l.size() < room) l += U' ';
        l += tag;
        s.text(x + 2, y + 2 + r, l, sel ? cHi : (it.level == 1 ? cHead : cText), w - 4);
    }
    if (oTop > 0) s.put(x + w - 2, y + 2, 0x25B2, cDim);
    if (oTop + rows < (int)v.size()) s.put(x + w - 2, y + 1 + rows, 0x25BC, cDim);
    std::u32string info = U"Levels shown: " + (oMaxLevel >= 9 ? std::u32string(U"all") : itou(oMaxLevel)) +
                          U"   Cursor paragraph: " + e.doc->styles[e.styleAt()].name;
    s.text(x + 2, y + h - 4, info, cDim, w - 4);
    if (!oMsg.empty()) s.text(x + 2, y + h - 4, oMsg + std::u32string((size_t)std::max(0, w - 4 - (int)oMsg.size()), U' '), cHot, w - 4);
    s.text(x + 2, y + h - 3, "Enter go to  Alt+Up/Down move section  Tab/Shift+Tab demote/promote", cDim, w - 4);
    s.text(x + 2, y + h - 2, "N number  X unnumber  1-4 T 0 style cursor para  +/- levels  Esc", cDim, w - 4);
}

int oKey(const Key& k) {
    if (!oOpen) {
        if (k.ctrl && k.shift && !k.alt && k.vk == 'J') {
            gApp->openOutline(gApp->ed());
            return 1;
        }
        return 0;
    }
    Editor& e = gApp->ed();
    auto v = visibleItems();
    int n = (int)v.size();
    oMsg.clear();
    auto at = [&]() { return n ? v[std::min(oSel, n - 1)].p : -1; };
    auto cursorTo = [&](int p) {
        e.selOn = false;
        e.moveTo(Pos{p, 0}, false);
    };
    if (k.ctrl && k.shift && !k.alt && k.vk == 'J') {
        oOpen = false;
        return 1;
    }
    if ((k.alt || k.ctrl) && (k.vk == VK_UP || k.vk == VK_DOWN)) {  // move the heading with its section
        if (at() < 0) return 1;
        cursorTo(at());
        if (e.outlineMove(k.vk == VK_UP ? -1 : 1)) selectPara(e.cur.p);
        else oMsg = U"Can't move it further (or a table is in the way).";
        return 1;
    }
    switch (k.vk) {
        case VK_ESCAPE: oOpen = false; return 1;
        case VK_UP: if (oSel > 0) --oSel; return 1;
        case VK_DOWN: if (oSel + 1 < n) ++oSel; return 1;
        case VK_PRIOR: oSel = std::max(0, oSel - 10); return 1;
        case VK_NEXT: oSel = std::max(0, std::min(n - 1, oSel + 10)); return 1;
        case VK_HOME: oSel = 0; return 1;
        case VK_END: oSel = std::max(0, n - 1); return 1;
        case VK_RETURN:
            if (at() >= 0) cursorTo(at());
            oOpen = false;
            return 1;
        case VK_TAB:
        case VK_RIGHT:
        case VK_LEFT: {
            if (at() < 0) return 1;
            int p = at();
            cursorTo(p);
            bool up = k.vk == VK_LEFT || (k.vk == VK_TAB && k.shift);
            if (!e.outlineLevel(up ? -1 : 1)) oMsg = U"Not a heading.";
            selectPara(p);
            return 1;
        }
        case VK_ADD:
        case VK_OEM_PLUS: oMaxLevel = oMaxLevel >= 9 ? 9 : oMaxLevel + 1; if (oMaxLevel > 4) oMaxLevel = 9; return 1;
        case VK_SUBTRACT:
        case VK_OEM_MINUS: oMaxLevel = oMaxLevel >= 9 ? 4 : std::max(1, oMaxLevel - 1); return 1;
        default: break;
    }
    if (k.ctrl || k.alt) return 1;
    if (k.vk == 'N' || k.vk == 'X') {
        int c = e.renumberHeadings(k.vk == 'N');
        oMsg = k.vk == 'N' ? itou(c) + U" headings numbered." : U"Heading numbers removed.";
        return 1;
    }
    int style = -1;
    if (k.vk >= '1' && k.vk <= '4') style = STY_HEADING1 + (k.vk - '1');
    else if (k.vk == '0') style = STY_NORMAL;
    else if (k.vk == 'T') style = STY_TITLE;
    else if (k.vk == 'Q') style = STY_QUOTE;
    if (style >= 0) {  // the paragraph at the cursor in the document (not the list)
        int p = e.cur.p;
        e.setStyle(style);
        selectPara(p);
        oMsg = U"Paragraph is now " + e.doc->styles[style].name + U".";
    }
    return 1;  // everything else is swallowed while the outline is open
}

bool oChar(char32_t) { return true; }

OverlayReg regOutline({oActive, oKey, oChar, oDraw});

// ================================================================ page setup
bool pOpen = false;
int pFocus = 0;
struct PField {
    std::u32string v;
    int cur = 0;
};
PField pHeader, pFooter, pStart;
int pHAlign = 0, pFAlign = 1, pPos = 0, pFmt = 0;
bool pSkip = false;
std::u32string pMsg;

enum { F_HEADER, F_HALIGN, F_FOOTER, F_FALIGN, F_POS, F_START, F_FMT, F_SKIP, F_OK, F_CANCEL, F_COUNT };

const char* kPos[] = {"None", "Top left", "Top centre", "Top right", "Top, alternating", "Bottom left", "Bottom centre",
                      "Bottom right", "Bottom, alternating"};
const char* kAlign[] = {"Left", "Centre", "Right"};
const char* kFmt[] = {"1 2 3", "i ii iii", "I II III"};

// header paragraphs <-> one line of text: | between lines, # page number, ## number of pages
std::u32string toLine(const std::vector<Para>& ps, int& align) {
    std::u32string o;
    align = ps.empty() ? align : (ps[0].align == AL_CENTER ? 1 : ps[0].align == AL_RIGHT ? 2 : 0);
    for (size_t k = 0; k < ps.size(); ++k) {
        if (k) o += U'|';
        for (const Ch& c : ps[k].t) {
            if (c.c == FIELD_PAGE) o += U'#';
            else if (c.c == FIELD_PAGES) o += U"##";
            else if (!isSpecialChar(c.c)) o += c.c == U'\t' ? U' ' : (char32_t)c.c;
        }
    }
    return o;
}

Frag fromLine(const std::u32string& s, int align) {
    Frag f(1);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == U'|') {
            f.emplace_back();
            continue;
        }
        if (s[i] == U'#') {
            bool two = i + 1 < s.size() && s[i + 1] == U'#';
            f.back().t.push_back(Ch{two ? FIELD_PAGES : FIELD_PAGE, 0});
            if (two) ++i;
            continue;
        }
        f.back().t.push_back(Ch{s[i], 0});
    }
    for (Para& P : f) P.align = align == 1 ? AL_CENTER : align == 2 ? AL_RIGHT : AL_LEFT;
    bool empty = true;
    for (const Para& P : f)
        if (!P.t.empty()) empty = false;
    if (empty) f.clear();
    return f;
}

void loadFromDoc() {
    const DocSettings& st = gApp->ed().doc->set;
    pHAlign = 0;
    pFAlign = 1;
    pHeader.v = toLine(st.header, pHAlign);
    pFooter.v = toLine(st.footer, pFAlign);
    pHeader.cur = (int)pHeader.v.size();
    pFooter.cur = (int)pFooter.v.size();
    pStart.v = itou(st.pageNumStart);
    pStart.cur = (int)pStart.v.size();
    pPos = st.pageNumPos;
    pFmt = st.pageNumFmt;
    pSkip = st.hfSkipFirst;
}

void apply() {
    Editor& e = gApp->ed();
    DocSettings& st = e.doc->set;
    int start = (int)wcstol(toW(pStart.v).c_str(), nullptr, 10);
    if (start <= 0) start = 1;
    int ha = pHAlign, fa = pFAlign;
    if (toLine(st.header, ha) != pHeader.v || ha != pHAlign || (st.header.empty() != pHeader.v.empty()))
        e.setHeader(false, fromLine(pHeader.v, pHAlign));
    if (toLine(st.footer, fa) != pFooter.v || fa != pFAlign || (st.footer.empty() != pFooter.v.empty()))
        e.setHeader(true, fromLine(pFooter.v, pFAlign));
    if (st.pageNumPos != pPos || st.pageNumStart != start || st.pageNumFmt != pFmt) e.setPageNumbers(pPos, start, pFmt);
    if (st.hfSkipFirst != pSkip) e.setSkipFirstPage(pSkip);
}

bool editText(PField& f, const Key& k, bool digitsOnly) {
    switch (k.vk) {
        case VK_LEFT: if (f.cur > 0) --f.cur; return true;
        case VK_RIGHT: if (f.cur < (int)f.v.size()) ++f.cur; return true;
        case VK_HOME: f.cur = 0; return true;
        case VK_END: f.cur = (int)f.v.size(); return true;
        case VK_BACK: if (f.cur > 0) f.v.erase((size_t)--f.cur, 1); return true;
        case VK_DELETE: if (f.cur < (int)f.v.size()) f.v.erase((size_t)f.cur, 1); return true;
        default: break;
    }
    if (k.ctrl && k.vk == 'Y') {
        f.v.clear();
        f.cur = 0;
        return true;
    }
    (void)digitsOnly;
    return false;
}

PField* textField() { return pFocus == F_HEADER ? &pHeader : pFocus == F_FOOTER ? &pFooter : pFocus == F_START ? &pStart : nullptr; }

bool pActive() { return pOpen; }

void pDraw(Screen& s) {
    int w = std::min(s.w - 4, 72), h = 19;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Page Setup - Headers, Footers, Page Numbers");
    s.curOn = false;
    const int lx = x + 3, vx = x + 24, fw = w - 27;
    auto label = [&](int row, int f, const char* t) { s.text(lx, y + row, t, pFocus == f ? cHot : cText); };
    auto input = [&](int row, int f, PField& pf, int width) {
        s.fill(vx, y + row, width, 1, U' ', cInput);
        int scroll = std::max(0, pf.cur - width + 1);
        s.text(vx, y + row, pf.v.substr(std::min((size_t)scroll, pf.v.size())), cInput, width);
        if (pFocus == f) {
            s.curX = vx + pf.cur - scroll;
            s.curY = y + row;
            s.curOn = true;
            s.curBlock = false;
        }
    };
    auto choice = [&](int row, int f, const std::u32string& v) {
        std::u32string t = U"◄ " + v + U" ►";
        s.text(vx, y + row, t, pFocus == f ? cHi : cText);
    };
    label(2, F_HEADER, "Header:");
    input(2, F_HEADER, pHeader, fw);
    label(3, F_HALIGN, "  alignment:");
    choice(3, F_HALIGN, U(kAlign[pHAlign]));
    label(5, F_FOOTER, "Footer:");
    input(5, F_FOOTER, pFooter, fw);
    label(6, F_FALIGN, "  alignment:");
    choice(6, F_FALIGN, U(kAlign[pFAlign]));
    label(8, F_POS, "Page number:");
    choice(8, F_POS, U(kPos[pPos]));
    label(9, F_START, "First page number:");
    input(9, F_START, pStart, 6);
    label(10, F_FMT, "Number style:");
    choice(10, F_FMT, U(kFmt[pFmt]));
    label(11, F_SKIP, "Skip the first page:");
    choice(11, F_SKIP, pSkip ? U"Yes" : U"No");
    s.text(lx, y + 13, "Text: # page number   ## number of pages   | new line", cDim, w - 6);
    // a preview of page 2
    DocSettings prev = gApp->ed().doc->set;
    prev.pageNumStart = std::max(1, (int)wcstol(toW(pStart.v).c_str(), nullptr, 10));
    prev.pageNumFmt = (uint8_t)pFmt;
    std::u32string pv;
    for (char32_t c : pHeader.v.substr(0, std::min<size_t>(pHeader.v.size(), 24))) pv += c == U'#' ? U'•' : c;
    std::u32string sample = U"Page 2 would read: " + pageNumberText(prev, 2);
    s.text(lx, y + 14, sample, cDim, w - 6);
    if (!pMsg.empty()) s.text(lx, y + 15, pMsg, cHot, w - 6);
    std::u32string ok = U"  OK  ", cancel = U" Cancel ";
    int bx = x + (w - 20) / 2;
    s.text(bx, y + h - 2, ok, pFocus == F_OK ? AT(WHITE, GREEN) : AT(BLACK, GREEN));
    s.text(bx + 10, y + h - 2, cancel, pFocus == F_CANCEL ? AT(WHITE, GREEN) : AT(BLACK, GREEN));
}

int pKey(const Key& k) {
    if (!pOpen) {
        if (k.ctrl && k.shift && !k.alt && k.vk == 'H') {
            gApp->openPageSetup(gApp->ed());
            return 1;
        }
        return 0;
    }
    pMsg.clear();
    if (k.ctrl && k.shift && !k.alt && k.vk == 'H') {
        pOpen = false;
        return 1;
    }
    if (k.vk == VK_ESCAPE) {
        pOpen = false;
        return 1;
    }
    if (k.vk == VK_TAB || k.vk == VK_DOWN || k.vk == VK_UP) {
        bool back = (k.vk == VK_TAB && k.shift) || k.vk == VK_UP;
        pFocus = (pFocus + (back ? F_COUNT - 1 : 1)) % F_COUNT;
        return 1;
    }
    if (k.vk == VK_RETURN) {
        if (pFocus != F_CANCEL) {
            apply();
            gApp->notice = U"Page setup changed.";
        }
        pOpen = false;
        return 1;
    }
    if (PField* f = textField()) {
        if (editText(*f, k, pFocus == F_START)) return 1;
        if (printable(k)) return 2;  // the character arrives through pChar
        return 1;
    }
    int d = (k.vk == VK_LEFT) ? -1 : (k.vk == VK_RIGHT || k.vk == VK_SPACE) ? 1 : 0;
    if (!d) return 1;
    switch (pFocus) {
        case F_HALIGN: pHAlign = (pHAlign + 3 + d) % 3; break;
        case F_FALIGN: pFAlign = (pFAlign + 3 + d) % 3; break;
        case F_POS: pPos = (pPos + 9 + d) % 9; break;
        case F_FMT: pFmt = (pFmt + 3 + d) % 3; break;
        case F_SKIP: pSkip = !pSkip; break;
        case F_OK:
        case F_CANCEL: pFocus = pFocus == F_OK ? F_CANCEL : F_OK; break;
        default: break;
    }
    return 1;
}

bool pChar(char32_t c) {
    PField* f = textField();
    if (!f || c < 32) return true;
    if (pFocus == F_START && (c < U'0' || c > U'9' || f->v.size() >= 5)) return true;
    f->v.insert((size_t)f->cur++, 1, c);
    return true;
}

OverlayReg regPage({pActive, pKey, pChar, pDraw});

}  // namespace

void App::openOutline(Editor&) {
    oOpen = true;
    oMsg.clear();
    oTop = 0;
    selectCursorHeading();
}

void App::openPageSetup(Editor&) {
    pOpen = true;
    pFocus = F_HEADER;
    pMsg.clear();
    loadFromDoc();
}
