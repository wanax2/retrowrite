// pmui.cpp - OS/2 Presentation Manager style controls (see pmui.h)
#include "pmui.h"
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#else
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
#define VK_F10 0x79
#endif

namespace {

// "~File" -> "File", mnemonic index 0 ('F'); -1 if none
std::u32string plain(const std::u32string& s, int* mn = nullptr) {
    std::u32string o;
    if (mn) *mn = -1;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == U'~' && i + 1 < s.size()) {
            if (mn) *mn = (int)o.size();
            continue;
        }
        o += s[i];
    }
    return o;
}

char32_t upper(char32_t c) { return (c >= U'a' && c <= U'z') ? c - 32 : c; }

// text with its mnemonic underlined
int drawMnemonic(Canvas& c, int x, int y, const std::u32string& label, int font, uint32_t col) {
    int mn;
    std::u32string t = plain(label, &mn);
    int adv = c.text(x, y, t, font, col);
    if (mn >= 0) {
        int x0 = x + c.textWidth(t.substr(0, mn), font), x1 = x + c.textWidth(t.substr(0, mn + 1), font);
        int uy = y + c.fontAscent(font) + 1;
        c.fill(x0, uy, std::max(1, x1 - x0), 1, col);
    }
    return adv;
}

int mnemonicOf(const std::u32string& label) {
    int mn;
    std::u32string t = plain(label, &mn);
    return mn >= 0 ? (int)upper(t[mn]) : 0;
}

// small glyphs drawn with rectangles (no bitmaps from IBM)
void glyphArrow(Canvas& c, PmRect r, int dir, uint32_t col) {  // dir 0 up 1 down 2 left 3 right
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, n = std::max(2, std::min(r.w, r.h) / 4);
    for (int i = 0; i < n; ++i) {
        int len = 2 * i + 1;
        switch (dir) {
            case 0: c.fill(cx - i, cy - n / 2 + i, len, 1, col); break;
            case 1: c.fill(cx - i, cy + n / 2 - i, len, 1, col); break;
            case 2: c.fill(cx - n / 2 + i, cy - i, 1, len, col); break;
            default: c.fill(cx + n / 2 - i, cy - i, 1, len, col); break;
        }
    }
}

}  // namespace

int pmStyle = PMS_OS2;

// ================================================================ frame window
// Windows 3.1: a black-outlined grey sizing border with notches at the corners, the system menu
// box with its bar, the title in the middle, minimize and maximize buttons with arrows
static PmFrame winDrawFrame(Canvas& c, PmRect r, const std::u32string& title, bool active) {
    PmFrame f;
    int b = c.S(4), th = std::max(c.S(20), c.fontHeight(PMF_SYSTEM) + c.S(4));
    c.fill(r.x, r.y, r.w, r.h, active ? 0xC0C0C0 : 0xC0C0C0);
    c.frame(r.x, r.y, r.w, r.h, PM_BLACK);
    c.frame(r.x + b - 1, r.y + b - 1, r.w - 2 * b + 2, r.h - 2 * b + 2, PM_BLACK);
    // the corner notches of the sizing border
    int n = th + b;
    for (int k : {n, r.w - n})
        if (k > 0 && k < r.w) {
            c.fill(r.x + k, r.y, 1, b, PM_BLACK);
            c.fill(r.x + k, r.y + r.h - b, 1, b, PM_BLACK);
        }
    for (int k : {n, r.h - n})
        if (k > 0 && k < r.h) {
            c.fill(r.x, r.y + k, b, 1, PM_BLACK);
            c.fill(r.x + r.w - b, r.y + k, b, 1, PM_BLACK);
        }
    int ix = r.x + b, iy = r.y + b, iw = r.w - 2 * b;
    f.sysMenu = {ix, iy, th, th};
    f.maxBtn = {ix + iw - th, iy, th, th};
    f.minBtn = {ix + iw - 2 * th, iy, th, th};
    f.title = {ix + th, iy, iw - 3 * th, th};
    c.fill(f.title.x, f.title.y, f.title.w, th, active ? 0x000080 : PM_WHITE);
    c.textCentered(f.title.x, iy + (th - c.fontHeight(PMF_SYSTEM)) / 2, f.title.w, title, PMF_SYSTEM_BOLD, active ? PM_WHITE : PM_BLACK);
    c.fill(f.title.x, iy + th - 1, f.title.w + 2 * th, 1, PM_BLACK);
    // the system menu box: grey, with the white bar and its shadow
    c.fill(f.sysMenu.x, f.sysMenu.y, th, th, 0xC0C0C0);
    c.fill(f.sysMenu.x + th - 1, f.sysMenu.y, 1, th, PM_BLACK);
    c.fill(f.sysMenu.x + th / 5, f.sysMenu.y + th / 2 - c.S(1), th * 3 / 5, c.S(3), PM_WHITE);
    c.frame(f.sysMenu.x + th / 5, f.sysMenu.y + th / 2 - c.S(1), th * 3 / 5, c.S(3), PM_BLACK);
    c.fill(f.sysMenu.x + th / 5 + c.S(1), f.sysMenu.y + th / 2 + c.S(2), th * 3 / 5, c.S(1), 0x808080);
    for (PmRect* q : {&f.minBtn, &f.maxBtn}) {
        c.fill(q->x, q->y, q->w, q->h, 0xC0C0C0);
        c.frame(q->x, q->y, q->w, q->h, PM_BLACK);
        c.bevel(q->x + 1, q->y + 1, q->w - 2, q->h - 3, true, std::max(1, c.S(1.5)));
    }
    glyphArrow(c, {f.minBtn.x, f.minBtn.y, f.minBtn.w, f.minBtn.h - 1}, 1, PM_BLACK);
    glyphArrow(c, {f.maxBtn.x, f.maxBtn.y, f.maxBtn.w, f.maxBtn.h - 1}, 0, PM_BLACK);
    f.client = {ix, iy + th, iw, r.h - 2 * b - th};
    return f;
}

PmFrame pmDrawFrame(Canvas& c, PmRect r, const std::u32string& title, bool active) {
    if (pmStyle == PMS_WIN31) return winDrawFrame(c, r, title, active);
    PmFrame f;
    int b = c.S(4), th = std::max(c.S(20), c.fontHeight(PMF_SYSTEM) + c.S(6));
    // sizing border: pale grey with a dark outline
    c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
    c.frame(r.x, r.y, r.w, r.h, PM_BLACK);
    c.bevel(r.x + 1, r.y + 1, r.w - 2, r.h - 2, true, 1);
    c.frame(r.x + b - 1, r.y + b - 1, r.w - 2 * b + 2, r.h - 2 * b + 2, PM_GRAY);
    int ix = r.x + b, iy = r.y + b, iw = r.w - 2 * b;
    // title bar: system menu box, title, minimize and maximize buttons
    f.sysMenu = {ix, iy, th, th};
    f.maxBtn = {ix + iw - th, iy, th, th};
    f.minBtn = {ix + iw - 2 * th, iy, th, th};
    f.title = {ix + th, iy, iw - 3 * th, th};
    c.fill(f.title.x, f.title.y, f.title.w, th, active ? PM_ACTIVETITLE : PM_INACTIVETITLE);
    c.textCentered(f.title.x, iy + (th - c.fontHeight(PMF_SYSTEM)) / 2, f.title.w, title, PMF_SYSTEM, PM_WHITE);
    for (PmRect* q : {&f.sysMenu, &f.minBtn, &f.maxBtn}) {
        c.fill(q->x, q->y, q->w, q->h, PM_PALEGRAY);
        c.bevel(q->x, q->y, q->w, q->h, true, 1);
    }
    // system menu: a short bar; minimize: a small square; maximize: a large square
    c.fill(f.sysMenu.x + th / 4, f.sysMenu.y + th / 2 - c.S(1), th / 2, c.S(3), PM_BLACK);
    c.frame(f.minBtn.x + th / 2 - c.S(2), f.minBtn.y + th / 2 - c.S(2), c.S(4), c.S(4), PM_BLACK);
    c.frame(f.maxBtn.x + th / 4, f.maxBtn.y + th / 4, th / 2, th / 2, PM_BLACK);
    c.fill(f.maxBtn.x + th / 4, f.maxBtn.y + th / 4, th / 2, c.S(2), PM_BLACK);
    f.client = {ix, iy + th, iw, r.h - 2 * b - th};
    return f;
}

// ================================================================ menu bar
int PmMenuBar::height(Canvas& c) { return c.fontHeight(PMF_SYSTEM) + c.S(6); }

void PmMenuBar::draw(Canvas& c, PmRect bar) {
    bool win = pmStyle == PMS_WIN31;
    c.fill(bar.x, bar.y, bar.w, bar.h, win ? PM_WHITE : PM_MENU);
    c.fill(bar.x, bar.y + bar.h - 1, bar.w, 1, win ? PM_BLACK : PM_GRAY);
    barRects.clear();
    int x = bar.x + c.S(6), ty = bar.y + (bar.h - c.fontHeight(PMF_SYSTEM)) / 2;
    for (int i = 0; i < (int)menus.size(); ++i) {
        std::u32string t = plain(menus[i].label);
        int tw = c.textWidth(t, PMF_SYSTEM) + c.S(14);
        PmRect rr{x, bar.y, tw, bar.h - 1};
        barRects.push_back(rr);
        bool hi = (open == i) || (focus && sel == i && open < 0);
        if (hi) c.fill(rr.x, rr.y, rr.w, rr.h, PM_MENUHILITE);
        drawMnemonic(c, x + c.S(7), ty, menus[i].label, PMF_SYSTEM, hi ? PM_WHITE : PM_BLACK);
        x += tw;
    }
    itemRects.clear();
    if (open < 0 || open >= (int)menus.size()) return;
    // the pull-down under its title
    const PmMenu& m = menus[open];
    int lh = c.fontHeight(PMF_SYSTEM) + c.S(6), sh = c.S(8), w0 = 0, wa = 0;
    for (const PmMenuItem& it : m.items) {
        w0 = std::max(w0, c.textWidth(plain(it.label), PMF_SYSTEM));
        wa = std::max(wa, c.textWidth(it.accel, PMF_SYSTEM));
    }
    int pw = w0 + (wa ? wa + c.S(30) : 0) + c.S(34), ph = c.S(4);
    for (const PmMenuItem& it : m.items) ph += it.sep ? sh : lh;
    pull = {barRects[open].x, bar.y + bar.h, pw, ph};
    if (pull.x + pull.w > c.w) pull.x = std::max(0, c.w - pull.w);
    if (win) {  // Windows 3.1: a white menu, a black line round it, a thin shadow
        c.fill(pull.x + c.S(2), pull.y + c.S(2), pull.w, pull.h, PM_BLACK);
        c.fill(pull.x, pull.y, pull.w, pull.h, PM_WHITE);
        c.frame(pull.x, pull.y, pull.w, pull.h, PM_BLACK);
    } else {
        c.fill(pull.x + c.S(3), pull.y + c.S(3), pull.w, pull.h, PM_DARKGRAY);  // shadow
        c.fill(pull.x, pull.y, pull.w, pull.h, PM_MENU);
        c.frame(pull.x, pull.y, pull.w, pull.h, PM_BLACK);
        c.bevel(pull.x + 1, pull.y + 1, pull.w - 2, pull.h - 2, true, 1);
    }
    int y = pull.y + c.S(2);
    for (int i = 0; i < (int)m.items.size(); ++i) {
        const PmMenuItem& it = m.items[i];
        if (it.sep) {
            c.fill(pull.x + c.S(1), y + sh / 2, pull.w - c.S(2), 1, win ? PM_BLACK : PM_GRAY);
            if (!win) c.fill(pull.x + c.S(4), y + sh / 2 + 1, pull.w - c.S(8), 1, PM_WHITE);
            itemRects.push_back({0, 0, 0, 0});
            y += sh;
            continue;
        }
        PmRect ir{pull.x + c.S(2), y, pull.w - c.S(4), lh};
        itemRects.push_back(ir);
        bool hi = i == sel;
        if (hi) c.fill(ir.x, ir.y, ir.w, ir.h, PM_MENUHILITE);
        uint32_t col = it.disabled ? PM_GRAY : hi ? PM_WHITE : PM_BLACK;
        int ty2 = y + (lh - c.fontHeight(PMF_SYSTEM)) / 2;
        if (it.checked) {  // a check mark drawn with lines
            int cx = ir.x + c.S(6), cy = ty2 + c.fontHeight(PMF_SYSTEM) / 2;
            for (int k = 0; k < c.S(2); ++k) {
                c.line(cx, cy + k, cx + c.S(3), cy + c.S(3) + k, col);
                c.line(cx + c.S(3), cy + c.S(3) + k, cx + c.S(9), cy - c.S(3) + k, col);
            }
        }
        drawMnemonic(c, ir.x + c.S(20), ty2, it.label, PMF_SYSTEM, col);
        if (!it.accel.empty()) c.text(ir.x + ir.w - c.S(8) - c.textWidth(it.accel, PMF_SYSTEM), ty2, it.accel, PMF_SYSTEM, col);
        y += lh;
    }
}

int PmMenuBar::step(int dir) {
    if (open < 0) return sel;
    const auto& items = menus[open].items;
    int n = (int)items.size();
    for (int k = 0; k < n; ++k) {
        sel = (sel + dir + n) % n;
        if (!items[sel].sep) break;
    }
    return sel;
}

int PmMenuBar::choose() {
    if (open < 0 || menus[open].items.empty()) return -1;
    const PmMenuItem& it = menus[open].items[sel];
    if (it.sep || it.disabled) return -1;
    int id = it.id;
    close();
    return id > 0 ? id : -1;
}

static void openMenu(PmMenuBar& m, int i) {
    if (m.menus[i].items.empty()) {  // a command on the bar itself: just highlight it
        m.open = -1;
        m.focus = true;
        m.sel = i;
        return;
    }
    m.open = i;
    m.focus = true;
    m.sel = 0;
    if (m.onOpen) m.onOpen(i);
    const auto& items = m.menus[i].items;
    while (m.sel < (int)items.size() && (items[m.sel].sep || items[m.sel].disabled)) ++m.sel;
    if (m.sel >= (int)items.size()) m.sel = 0;
}

int PmMenuBar::key(const Key& k) {
    if (k.vk == VK_F10 && !k.ctrl && !k.alt && !k.shift) {  // F10: to the bar and back
        if (isActive()) close();
        else {
            focus = true;
            sel = 0;
        }
        return -1;
    }
    if (!isActive()) return 0;
    int n = (int)menus.size();
    if (k.vk == VK_ESCAPE) {
        if (open >= 0) {
            sel = open;
            open = -1;  // back to the bar
        } else close();
        return -1;
    }
    if (open < 0) {  // the bar has the focus
        switch (k.vk) {
            case VK_LEFT: sel = (sel + n - 1) % n; return -1;
            case VK_RIGHT: sel = (sel + 1) % n; return -1;
            case VK_DOWN:
            case VK_RETURN:
                if (menus[sel].items.empty()) {
                    int id = menus[sel].id;
                    close();
                    return id > 0 ? id : -1;
                }
                openMenu(*this, sel);
                return -1;
            default: break;
        }
        if (!k.ctrl && !k.alt)
            for (int i = 0; i < n; ++i)
                if (mnemonicOf(menus[i].label) == k.vk) {
                    if (menus[i].items.empty()) {
                        int id = menus[i].id;
                        close();
                        return id > 0 ? id : -1;
                    }
                    openMenu(*this, i);
                    return -1;
                }
        return -1;
    }
    switch (k.vk) {
        case VK_UP: step(-1); return -1;
        case VK_DOWN: step(1); return -1;
        case VK_LEFT: openMenu(*this, (open + n - 1) % n); return -1;
        case VK_RIGHT: openMenu(*this, (open + 1) % n); return -1;
        case VK_RETURN: return choose();
        default: break;
    }
    if (!k.ctrl && !k.alt) {
        const auto& items = menus[open].items;
        for (int i = 0; i < (int)items.size(); ++i)
            if (!items[i].sep && mnemonicOf(items[i].label) == k.vk) {
                sel = i;
                return choose();
            }
    }
    return -1;
}

int PmMenuBar::altLetter(int vk) {
    for (int i = 0; i < (int)menus.size(); ++i)
        if (mnemonicOf(menus[i].label) == vk) {
            if (menus[i].items.empty()) {
                close();
                return menus[i].id > 0 ? menus[i].id : -1;
            }
            openMenu(*this, i);
            return -1;
        }
    return 0;
}

int PmMenuBar::mouse(int x, int y, MouseEv ev) {
    if (open >= 0 && pull.in(x, y)) {
        for (int i = 0; i < (int)itemRects.size(); ++i)
            if (itemRects[i].w && itemRects[i].in(x, y)) {
                if (!menus[open].items[i].sep) sel = i;
                if (ev == ME_UP || ev == ME_DOWN) return choose();
            }
        return -1;
    }
    for (int i = 0; i < (int)barRects.size(); ++i)
        if (barRects[i].in(x, y)) {
            if (ev == ME_DOWN) {
                if (menus[i].items.empty()) {
                    close();
                    return menus[i].id > 0 ? menus[i].id : -1;
                }
                if (open == i) close();
                else openMenu(*this, i);
            } else if (ev == ME_MOVE && open >= 0 && open != i && !menus[i].items.empty()) openMenu(*this, i);
            return -1;
        }
    if (isActive() && ev == ME_DOWN) {  // a click elsewhere closes the menu
        close();
        return -1;
    }
    return 0;
}

// ================================================================ scroll bars
static PmRect thumbOf(Canvas& c, const PmScroll& s) {
    int len = s.vertical ? s.r.h : s.r.w, thick = s.vertical ? s.r.w : s.r.h;
    int track = std::max(1, len - 2 * thick);
    int range = std::max(1, s.range);
    int tl = std::max(c.S(8), (int)((long long)track * std::min(s.page, range) / range));
    tl = std::min(tl, track);
    int maxPos = std::max(1, range - s.page);
    int off = (int)((long long)(track - tl) * std::clamp(s.pos, 0, maxPos) / maxPos);
    if (s.range <= s.page) off = 0;
    return s.vertical ? PmRect{s.r.x, s.r.y + thick + off, thick, tl} : PmRect{s.r.x + thick + off, s.r.y, tl, thick};
}

void pmDrawScroll(Canvas& c, PmScroll& s) {
    const PmRect& r = s.r;
    int thick = s.vertical ? r.w : r.h;
    c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
    c.fill(r.x, r.y, r.w, r.h, 0xB0B0B0);
    PmRect a = s.vertical ? PmRect{r.x, r.y, thick, thick} : PmRect{r.x, r.y, thick, thick};
    PmRect b = s.vertical ? PmRect{r.x, r.y + r.h - thick, thick, thick} : PmRect{r.x + r.w - thick, r.y, thick, thick};
    for (int k = 0; k < 2; ++k) {
        PmRect q = k ? b : a;
        c.fill(q.x, q.y, q.w, q.h, PM_PALEGRAY);
        c.bevel(q.x, q.y, q.w, q.h, true, 1);
        glyphArrow(c, q, s.vertical ? (k ? 1 : 0) : (k ? 3 : 2), PM_BLACK);
    }
    PmRect t = thumbOf(c, s);
    c.fill(t.x, t.y, t.w, t.h, PM_PALEGRAY);
    c.bevel(t.x, t.y, t.w, t.h, true, 1);
}

int pmScrollHit(Canvas& c, const PmScroll& s, int x, int y) {
    if (!s.r.in(x, y)) return 0;
    int thick = s.vertical ? s.r.w : s.r.h;
    int along = s.vertical ? y - s.r.y : x - s.r.x, len = s.vertical ? s.r.h : s.r.w;
    if (along < thick) return -2;
    if (along >= len - thick) return 2;
    PmRect t = thumbOf(c, s);
    if (t.in(x, y)) return 3;
    int tpos = s.vertical ? t.y - s.r.y : t.x - s.r.x;
    return along < tpos ? -1 : 1;
}

// ================================================================ dialogs
PmCtl& PmDialog::add(PmCtl c) {
    if (c.kind == PmCtl::ENTRY) c.cur = (int)c.text.size();
    ctls.push_back(c);
    return ctls.back();
}

PmCtl* PmDialog::byId(int id) {
    for (PmCtl& c : ctls)
        if (c.id == id) return &c;
    return nullptr;
}

void PmDialog::focusFirst() {
    focus = -1;
    for (int i = 0; i < (int)ctls.size(); ++i)
        if (ctls[i].focusable()) {
            focus = i;
            break;
        }
    fresh = focus >= 0 && ctls[focus].kind == PmCtl::ENTRY ? focus : -1;
}

void PmDialog::focusOn(int i) {
    if (i < 0 || i >= (int)ctls.size() || !ctls[i].focusable()) return;
    focus = i;
    fresh = ctls[i].kind == PmCtl::ENTRY ? i : -1;
    if (fresh >= 0) ctls[i].cur = (int)ctls[i].text.size();
}

PmRect PmDialog::at(const PmCtl& c) const {
    return {ox + (int)(c.r.x * sc + 0.5), oy + (int)(c.r.y * sc + 0.5), (int)(c.r.w * sc + 0.5), (int)(c.r.h * sc + 0.5)};
}

void PmDialog::draw(Canvas& c) {
    sc = c.scale;
    int th = std::max(c.S(20), c.fontHeight(PMF_SYSTEM) + c.S(6)), b = c.S(3);
    int W = c.S(w) + 2 * b, H = c.S(h) + th + 2 * b;
    int X = std::max(0, (c.w - W) / 2), Y = std::max(0, (c.h - H) / 2);
    bool win = pmStyle == PMS_WIN31;
    if (!win) c.fill(X + c.S(4), Y + c.S(4), W, H, PM_DARKGRAY);  // shadow
    c.fill(X, Y, W, H, win ? 0xC0C0C0 : PM_PALEGRAY);
    c.frame(X, Y, W, H, PM_BLACK);
    if (win) {  // Windows 3.1's dialog frame: a dark blue band inside the black line
        for (int i = 1; i < b; ++i) c.frame(X + i, Y + i, W - 2 * i, H - 2 * i, i == b - 1 ? PM_BLACK : 0x000080);
    } else c.bevel(X + 1, Y + 1, W - 2, H - 2, true, 1);
    c.fill(X + b, Y + b, W - 2 * b, th, PM_ACTIVETITLE);
    c.textCentered(X + b, Y + b + (th - c.fontHeight(PMF_SYSTEM)) / 2, W - 2 * b, title, PMF_SYSTEM, PM_WHITE);
    ox = X + b;
    oy = Y + b + th;
    fh = c.fontHeight(PMF_SYSTEM);
    for (int i = 0; i < (int)ctls.size(); ++i) {
        PmCtl& k = ctls[i];
        PmRect r = at(k);
        bool f = i == focus;
        switch (k.kind) {
            case PmCtl::STATIC: {
                int y = r.y;
                size_t a = 0;
                for (;;) {  // \n separates lines
                    size_t e = k.text.find(U'\n', a);
                    std::u32string ln = k.text.substr(a, e == std::u32string::npos ? std::u32string::npos : e - a);
                    drawMnemonic(c, r.x, y, ln, PMF_SYSTEM, PM_BLACK);
                    y += fh;
                    if (e == std::u32string::npos) break;
                    a = e + 1;
                }
                break;
            }
            case PmCtl::GROUP:
                c.frame(r.x, r.y + fh / 2, r.w, r.h - fh / 2, PM_GRAY);
                c.fill(r.x + c.S(6), r.y, c.textWidth(k.text, PMF_SYSTEM) + c.S(6), fh, PM_PALEGRAY);
                c.text(r.x + c.S(9), r.y, k.text, PMF_SYSTEM, PM_BLACK);
                break;
            case PmCtl::ENTRY: {
                c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
                c.bevel(r.x - 1, r.y - 1, r.w + 2, r.h + 2, false, 1);
                c.clip(r.x + c.S(2), r.y, r.w - c.S(4), r.h);
                int ty = r.y + (r.h - fh) / 2;
                int cx = c.textWidth(k.text.substr(0, k.cur), PMF_SYSTEM);
                int scroll = std::max(0, cx - (r.w - c.S(8)));
                bool all = f && i == fresh && !k.text.empty();
                if (all) c.fill(r.x + c.S(3) - scroll, ty, c.textWidth(k.text, PMF_SYSTEM), fh, PM_SELECTION);
                c.text(r.x + c.S(3) - scroll, ty, k.text, PMF_SYSTEM, all ? PM_SELECTIONTEXT : PM_BLACK);
                if (f && c.caretOn) c.fill(r.x + c.S(3) - scroll + cx, ty, std::max(1, c.S(1)), fh, PM_BLACK);
                c.unclip();
                break;
            }
            case PmCtl::LIST: {
                c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
                c.bevel(r.x - 1, r.y - 1, r.w + 2, r.h + 2, false, 1);
                int rows = std::max(1, r.h / fh);
                if (k.sel < k.top) k.top = k.sel;
                if (k.sel >= k.top + rows) k.top = k.sel - rows + 1;
                c.clip(r.x, r.y, r.w, r.h);
                for (int j = 0; j < rows && k.top + j < (int)k.items.size(); ++j) {
                    int y = r.y + j * fh;
                    bool s = k.top + j == k.sel;
                    if (s) c.fill(r.x, y, r.w, fh, f ? PM_SELECTION : PM_PALEGRAY);
                    c.text(r.x + c.S(3), y, k.items[k.top + j], PMF_SYSTEM, s && f ? PM_SELECTIONTEXT : PM_BLACK);
                }
                c.unclip();
                break;
            }
            case PmCtl::BUTTON: {
                c.fill(r.x, r.y, r.w, r.h, PM_BUTTON);
                if (k.isDefault) c.frame(r.x - 1, r.y - 1, r.w + 2, r.h + 2, PM_BLACK);
                c.bevel(r.x, r.y, r.w, r.h, true, 2);
                int tw = c.textWidth(plain(k.text), PMF_SYSTEM);
                drawMnemonic(c, r.x + (r.w - tw) / 2, r.y + (r.h - fh) / 2, k.text, PMF_SYSTEM, PM_BLACK);
                if (f) c.frame(r.x + c.S(4), r.y + c.S(3), r.w - c.S(8), r.h - c.S(6), PM_GRAY);
                break;
            }
            case PmCtl::CHECK: {
                int bs = std::min(r.h, c.S(13)), by = r.y + (r.h - bs) / 2;
                c.fill(r.x, by, bs, bs, PM_WHITE);
                c.bevel(r.x, by, bs, bs, false, 1);
                if (k.checked)
                    for (int q = 0; q < c.S(2); ++q) {
                        c.line(r.x + c.S(3), by + bs / 2 + q, r.x + bs / 2 - 1, by + bs - c.S(4) + q, PM_BLACK);
                        c.line(r.x + bs / 2 - 1, by + bs - c.S(4) + q, r.x + bs - c.S(3), by + c.S(3) + q, PM_BLACK);
                    }
                drawMnemonic(c, r.x + bs + c.S(6), r.y + (r.h - fh) / 2, k.text, PMF_SYSTEM, PM_BLACK);
                if (f) c.frame(r.x + bs + c.S(4), r.y, c.textWidth(plain(k.text), PMF_SYSTEM) + c.S(4), r.h, PM_GRAY);
                break;
            }
        }
    }
}

void PmDialog::moveFocus(int dir) {
    int n = (int)ctls.size();
    for (int k = 0; k < n; ++k) {
        focus = (focus + dir + n) % n;
        if (ctls[focus].focusable()) {
            fresh = ctls[focus].kind == PmCtl::ENTRY ? focus : -1;
            if (fresh >= 0) ctls[focus].cur = (int)ctls[focus].text.size();
            return;
        }
    }
}

void PmDialog::press(PmCtl& c) {
    if (c.kind == PmCtl::CHECK) {
        c.checked = !c.checked;
        if (onChange) onChange(*this, c.id);
        return;
    }
    if (onCommand) onCommand(*this, c.id);
}

bool PmDialog::key(const Key& k) {
    PmCtl* f = focus >= 0 && focus < (int)ctls.size() ? &ctls[focus] : nullptr;
    if (k.vk == VK_TAB) {
        moveFocus(k.shift ? -1 : 1);
        return true;
    }
    if (k.vk == VK_ESCAPE) {
        for (PmCtl& c : ctls)
            if (c.isCancel) {
                press(c);
                return true;
            }
        done = true;
        return true;
    }
    if (k.vk == VK_RETURN) {
        if (f && f->kind == PmCtl::BUTTON) press(*f);
        else if (f && f->kind == PmCtl::LIST && onCommand) onCommand(*this, f->id);
        else
            for (PmCtl& c : ctls)
                if (c.isDefault) {
                    press(c);
                    break;
                }
        return true;
    }
    if (k.alt && !k.ctrl) {  // Alt+mnemonic: press that button / tick that box / focus the entry after the label
        for (int i = 0; i < (int)ctls.size(); ++i)
            if (mnemonicOf(ctls[i].text) == k.vk) {
                if (ctls[i].kind == PmCtl::BUTTON || ctls[i].kind == PmCtl::CHECK) {
                    focus = i;
                    press(ctls[i]);
                } else if (ctls[i].kind == PmCtl::STATIC) {
                    focus = i;
                    moveFocus(1);
                }
                return true;
            }
        return true;
    }
    if (!f) return true;
    if (f->kind == PmCtl::ENTRY) {
        bool nav = k.vk == VK_LEFT || k.vk == VK_RIGHT || k.vk == VK_HOME || k.vk == VK_END || k.vk == VK_BACK || k.vk == VK_DELETE;
        if (fresh == focus && nav) {  // the keys that edit or move end the selection (typed characters come to ch)
            fresh = -1;
            if ((k.vk == VK_BACK || k.vk == VK_DELETE) && !f->text.empty()) {  // deletes the selected text
                f->text.clear();
                f->cur = 0;
                if (onChange) onChange(*this, f->id);
                return true;
            }
        }
        switch (k.vk) {
            case VK_LEFT: if (f->cur > 0) --f->cur; break;
            case VK_RIGHT: if (f->cur < (int)f->text.size()) ++f->cur; break;
            case VK_HOME: f->cur = 0; break;
            case VK_END: f->cur = (int)f->text.size(); break;
            case VK_BACK:
                if (f->cur > 0) {
                    f->text.erase((size_t)--f->cur, 1);
                    if (onChange) onChange(*this, f->id);
                }
                break;
            case VK_DELETE:
                if (f->cur < (int)f->text.size()) {
                    f->text.erase((size_t)f->cur, 1);
                    if (onChange) onChange(*this, f->id);
                }
                break;
            default: break;
        }
        return true;
    }
    if (f->kind == PmCtl::LIST) {
        int n = (int)f->items.size(), old = f->sel;
        switch (k.vk) {
            case VK_UP: f->sel = std::max(0, f->sel - 1); break;
            case VK_DOWN: f->sel = std::min(n - 1, f->sel + 1); break;
            case VK_PRIOR: f->sel = std::max(0, f->sel - 8); break;
            case VK_NEXT: f->sel = std::min(n - 1, f->sel + 8); break;
            case VK_HOME: f->sel = 0; break;
            case VK_END: f->sel = n - 1; break;
            default: break;
        }
        if (f->sel < 0) f->sel = 0;
        if (f->sel != old && onChange) onChange(*this, f->id);
        return true;
    }
    if ((f->kind == PmCtl::BUTTON || f->kind == PmCtl::CHECK) && k.vk == VK_SPACE) press(*f);
    if (f->kind == PmCtl::BUTTON && (k.vk == VK_LEFT || k.vk == VK_UP)) moveFocus(-1);
    if (f->kind == PmCtl::BUTTON && (k.vk == VK_RIGHT || k.vk == VK_DOWN)) moveFocus(1);
    return true;
}

bool PmDialog::ch(char32_t c) {
    PmCtl* f = focus >= 0 && focus < (int)ctls.size() ? &ctls[focus] : nullptr;
    if (!f || c < 32) return true;
    if (f->kind == PmCtl::ENTRY) {
        if (fresh == focus) {  // typing replaces the selected text
            f->text.clear();
            f->cur = 0;
            fresh = -1;
        }
        f->text.insert((size_t)f->cur++, 1, c);
        if (onChange) onChange(*this, f->id);
    } else if (f->kind == PmCtl::LIST) {  // first letter jumps
        char32_t u = upper(c);
        int n = (int)f->items.size();
        for (int k = 1; k <= n; ++k) {
            int j = (f->sel + k) % n;
            std::u32string it = f->items[j];
            size_t q = it.find_first_not_of(U"[ ");
            if (q != std::u32string::npos && upper(it[q]) == u) {
                f->sel = j;
                if (onChange) onChange(*this, f->id);
                break;
            }
        }
    }
    return true;
}

bool PmDialog::mouse(int x, int y, MouseEv ev) {
    if (ev != ME_DOWN && ev != ME_DBL) return true;
    for (int i = 0; i < (int)ctls.size(); ++i) {
        PmCtl& k = ctls[i];
        PmRect r = at(k);
        if (!k.focusable() || !r.in(x, y)) continue;
        focus = i;
        fresh = -1;
        if (k.kind == PmCtl::LIST) {
            int row = (y - r.y) / std::max(1, fh);
            int s2 = std::min((int)k.items.size() - 1, k.top + row);
            if (s2 >= 0) k.sel = s2;
            if (onChange) onChange(*this, k.id);
            if (ev == ME_DBL && onCommand) onCommand(*this, k.id);
        } else if (k.kind == PmCtl::BUTTON || k.kind == PmCtl::CHECK) press(k);
        return true;
    }
    return true;
}

std::unique_ptr<PmDialog> pmMessageBox(const std::u32string& title, const std::u32string& text,
                                       const std::vector<std::u32string>& buttons, std::function<void(int)> done) {
    auto d = std::make_unique<PmDialog>();
    d->title = title;
    int lines = 1, longest = 0, cur = 0;
    for (char32_t c : text) {
        if (c == U'\n') {
            ++lines;
            cur = 0;
        } else longest = std::max(longest, ++cur);
    }
    int bw = 70, gap = 10, nb = (int)buttons.size();
    d->w = std::max(nb * (bw + gap) + 30, std::min(560, longest * 7 + 40));
    d->h = lines * 16 + 70;
    PmCtl t;
    t.kind = PmCtl::STATIC;
    t.text = text;
    t.r = {20, 15, d->w - 40, lines * 16};
    d->add(t);
    int bx = (d->w - (nb * bw + (nb - 1) * gap)) / 2;
    for (int i = 0; i < nb; ++i) {
        PmCtl b;
        b.kind = PmCtl::BUTTON;
        b.id = 1000 + i;
        b.text = buttons[i];
        b.isDefault = i == 0;
        b.isCancel = i == nb - 1 && nb > 1;
        b.r = {bx + i * (bw + gap), d->h - 38, bw, 26};
        d->add(b);
    }
    d->onCommand = [done](PmDialog& dd, int id) {
        dd.done = true;
        if (done) done(id >= 1000 ? id - 1000 : -1);
    };
    d->focusFirst();
    return d;
}
