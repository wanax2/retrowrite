// gem.cpp - GEM-style menus, dialogs, alerts and the item selector on a Canvas.
#include "gem.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include "util.h"
#include "vgafont.h"

namespace gem {

int px(Canvas& c) { return std::max(1, (int)std::lround(c.scale)); }
int cw(Canvas& c) { return 8 * px(c); }
int ch(Canvas& c) { return 16 * px(c); }

static int glyphIndex(char32_t cp) {
    int lo = 0, hi = VGA_GLYPHS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (vga_cp[mid] == cp) return mid;
        if (vga_cp[mid] < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}
void glyph(Canvas& c, int gx0, int y, char32_t ch0, uint32_t fg, int p, bool bold, bool italic) {
    if (ch0 == U' ') return;
    int gi = glyphIndex(ch0);
    if (gi < 0) gi = glyphIndex(U'?');
    const uint8_t* g = vga_bits[gi];
    for (int row = 0; row < 16; ++row) {
        uint8_t bits = g[row];
        if (!bits) continue;
        int gx = gx0 + (italic ? (12 - row) / 4 * p : 0);  // GEM's skewed italic: the top leans right
        int col = 0;
        while (col < 8) {
            if (!(bits & (0x80 >> col))) {
                ++col;
                continue;
            }
            int s0 = col;
            while (col < 8 && (bits & (0x80 >> col))) ++col;
            c.fill(gx + s0 * p, y + row * p, (col - s0) * p + (bold ? p : 0), p, fg);
        }
    }
}
int text(Canvas& c, int x, int y, const std::u32string& s, uint32_t fg, int maxw, bool bold) {
    int p = px(c), w = 8 * p, n = 0;
    for (char32_t ch0 : s) {
        if (maxw >= 0 && (n + 1) * w > maxw) break;
        glyph(c, x + n * w, y, ch0, fg, p, bold);
        ++n;
    }
    return n * w;
}
int textW(Canvas& c, const std::u32string& s) { return (int)s.size() * cw(c); }

void dither(Canvas& c, int x, int y, int w, int h, uint32_t a, uint32_t b) {
    int p = px(c);
    c.fill(x, y, w, h, a);
    for (int yy = 0; yy < h; yy += p)
        for (int xx = ((yy / p) % 2) * p; xx < w; xx += 2 * p) c.fill(x + xx, y + yy, std::min(p, w - xx), std::min(p, h - yy), b);
}
void shadowBox(Canvas& c, int x, int y, int w, int h) {
    int p = px(c);
    c.fill(x + 2 * p, y + 2 * p, w, h, BLACK);
    c.fill(x, y, w, h, WHITE);
    c.frame(x, y, w, h, BLACK, p);
}

// ================================================================ menus
void MenuBar::draw(Canvas& c, int y, int w) {
    int p = px(c);
    barY = y;
    barH = height(c);
    c.fill(0, y, w, barH, WHITE);
    c.fill(0, y + barH - p, w, p, BLACK);
    titles.clear();
    int x = cw(c);
    for (int i = 0; i < (int)menus.size(); ++i) {
        std::u32string t = U" " + menus[i].title + U" ";
        int tw = textW(c, t);
        titles.push_back({x, tw});
        if (i == open) {
            c.fill(x, y, tw, barH - p, BLACK);
            text(c, x, y + p, t, WHITE);
        } else text(c, x, y + p, t, BLACK);
        x += tw;
    }
}
void MenuBar::drawDrop(Canvas& c) {
    if (open < 0 || open >= (int)menus.size() || open >= (int)titles.size()) return;
    int p = px(c);
    const Menu& m = menus[open];
    size_t wl = 0, wk = 0;
    for (auto& it : m.items) {
        wl = std::max(wl, it.label.size());
        wk = std::max(wk, it.key.size());
    }
    int cols = (int)(wl + wk + 5);
    dw = cols * cw(c);
    rowH = ch(c);
    dx = std::min(titles[open].first, c.w - dw - 3 * p);
    dy = barY + barH;
    int h = (int)m.items.size() * rowH + 2 * p;
    shadowBox(c, dx, dy, dw, h);
    for (int i = 0; i < (int)m.items.size(); ++i) {
        const MenuItem& it = m.items[i];
        int yy = dy + p + i * rowH;
        if (it.sep) {
            // GEM drew separators as a row of dashes, disabled
            std::u32string dash(cols - 1, U'-');
            text(c, dx + p, yy, dash, GRAY);
            continue;
        }
        bool hi = i == sel && !it.disabled;
        uint32_t fg = it.disabled ? GRAY : hi ? WHITE : BLACK;
        if (hi) c.fill(dx + p, yy, dw - 2 * p, rowH, BLACK);
        if (it.checked) text(c, dx + p, yy, U"√", fg);
        text(c, dx + p + 2 * cw(c), yy, it.label, fg);
        if (!it.key.empty()) text(c, dx + dw - p - ((int)it.key.size() + 1) * cw(c), yy, it.key, fg);
    }
}
void MenuBar::openMenu(int i) {
    if (i < 0 || i >= (int)menus.size()) {
        open = -1;
        return;
    }
    if (onOpen) onOpen(i);
    open = i;
    sel = -1;
    for (int k = 0; k < (int)menus[i].items.size(); ++k)
        if (!menus[i].items[k].sep && !menus[i].items[k].disabled) {
            sel = k;
            break;
        }
}
int MenuBar::key(const Key& k) {
    if (open < 0) {
        if (k.vk == VK_F10) {
            openMenu(0);
            return -1;
        }
        return 0;
    }
    const Menu& m = menus[open];
    int n = (int)m.items.size();
    auto step = [&](int d) {
        for (int t = 0; t < n; ++t) {
            sel = (sel + d + n) % n;
            if (!m.items[sel].sep && !m.items[sel].disabled) return;
        }
    };
    switch (k.vk) {
        case VK_ESCAPE:
        case VK_F10: open = -1; return -1;
        case VK_LEFT: openMenu((open + (int)menus.size() - 1) % (int)menus.size()); return -1;
        case VK_RIGHT: openMenu((open + 1) % (int)menus.size()); return -1;
        case VK_UP: step(-1); return -1;
        case VK_DOWN: step(1); return -1;
        case VK_RETURN:
            if (sel >= 0 && sel < n && !m.items[sel].disabled && !m.items[sel].sep) {
                int id = m.items[sel].id;
                open = -1;
                return id;
            }
            return -1;
    }
    return -1;
}
int MenuBar::mouse(int x, int y, MouseEv ev) {
    // the bar: a click opens (GEM opened on touch; a click is kinder to a desktop mouse)
    if (y >= barY && y < barY + barH) {
        for (int i = 0; i < (int)titles.size(); ++i)
            if (x >= titles[i].first && x < titles[i].first + titles[i].second) {
                if (ev == ME_DOWN) {
                    if (open == i) open = -1;
                    else openMenu(i);
                    return -1;
                }
                if (ev == ME_MOVE && open >= 0 && open != i) {
                    openMenu(i);
                    return -1;
                }
                return open >= 0 ? -1 : 0;
            }
        if (ev == ME_DOWN && open >= 0) {
            open = -1;
            return -1;
        }
        return 0;
    }
    if (open < 0) return 0;
    const Menu& m = menus[open];
    int h = (int)m.items.size() * rowH;
    if (x >= dx && x < dx + dw && y >= dy && y < dy + h + 4) {
        int i = std::clamp((y - dy) / std::max(1, rowH), 0, (int)m.items.size() - 1);
        if (ev == ME_MOVE) sel = m.items[i].sep || m.items[i].disabled ? -1 : i;
        if ((ev == ME_UP || ev == ME_DOWN) && !m.items[i].sep && !m.items[i].disabled) {
            int id = m.items[i].id;
            open = -1;
            return id;
        }
        return -1;
    }
    if (ev == ME_DOWN) {
        open = -1;
        return -1;
    }
    if (ev == ME_MOVE) sel = -1;
    return -1;
}

// ================================================================ dialogs
Ctl label(int x, int y, const std::u32string& t, bool bold) {
    Ctl c;
    c.kind = Ctl::LABEL;
    c.x = x;
    c.y = y;
    c.w = (int)t.size();
    c.text = t;
    c.bold = bold;
    return c;
}
Ctl entry(int id, int x, int y, int w, const std::u32string& t, int maxLen) {
    Ctl c;
    c.kind = Ctl::ENTRY;
    c.id = id;
    c.x = x;
    c.y = y;
    c.w = w;
    c.text = t;
    c.cur = (int)t.size();
    c.maxLen = maxLen;
    return c;
}
Ctl button(int id, int x, int y, int w, const std::u32string& t, bool def, bool cancel) {
    Ctl c;
    c.kind = Ctl::BUTTON;
    c.id = id;
    c.x = x;
    c.y = y;
    c.w = w;
    c.text = t;
    c.def = def;
    c.cancel = cancel;
    return c;
}
Ctl check(int id, int x, int y, int w, const std::u32string& t, bool on) {
    Ctl c;
    c.kind = Ctl::CHECK;
    c.id = id;
    c.x = x;
    c.y = y;
    c.w = w;
    c.text = t;
    c.on = on;
    return c;
}
Ctl radio(int id, int group, int x, int y, int w, const std::u32string& t, bool on) {
    Ctl c = check(id, x, y, w, t, on);
    c.kind = Ctl::RADIO;
    c.group = group;
    return c;
}
Ctl list(int id, int x, int y, int w, int rows, const std::vector<std::u32string>& items, int sel) {
    Ctl c;
    c.kind = Ctl::LIST;
    c.id = id;
    c.x = x;
    c.y = y;
    c.w = w;
    c.h = rows;
    c.items = items;
    c.sel = std::clamp(sel, 0, std::max(0, (int)items.size() - 1));
    return c;
}

Ctl& Dialog::add(const Ctl& c) {
    ctls.push_back(c);
    return ctls.back();
}
Ctl* Dialog::byId(int id) {
    for (auto& c : ctls)
        if (c.id == id && id) return &c;
    return nullptr;
}
std::u32string Dialog::textOf(int id) {
    Ctl* c = byId(id);
    return c ? c->text : U"";
}
void Dialog::setText(int id, const std::u32string& t) {
    if (Ctl* c = byId(id)) {
        c->text = t;
        c->cur = (int)t.size();
    }
}
bool Dialog::isOn(int id) {
    Ctl* c = byId(id);
    return c && c->on;
}
int Dialog::radio(int group) {
    for (auto& c : ctls)
        if (c.kind == Ctl::RADIO && c.group == group && c.on) return c.id;
    return 0;
}
void Dialog::focusFirst() {
    focus = -1;
    for (int i = 0; i < (int)ctls.size(); ++i)
        if (ctls[i].focusable()) {
            focus = i;
            return;
        }
}
void Dialog::draw(Canvas& c) {
    int p = px(c);
    cx = cw(c);
    cy = ch(c);
    int W = w * cx, H = h * cy;
    ox = (c.w - W) / 2;
    oy = std::max(0, (c.h - H) / 2);
    // GEM's outlined box: a white border ring round a black line
    c.fill(ox - 4 * p, oy - 4 * p, W + 8 * p, H + 8 * p, BLACK);
    c.fill(ox - 3 * p, oy - 3 * p, W + 6 * p, H + 6 * p, WHITE);
    c.fill(ox - p, oy - p, W + 2 * p, H + 2 * p, BLACK);
    c.fill(ox, oy, W, H, WHITE);
    if (!title.empty()) {
        int tx = ox + (W - textW(c, title)) / 2;
        text(c, tx, oy + cy / 2, title, BLACK, -1, true);
    }
    for (int i = 0; i < (int)ctls.size(); ++i) {
        Ctl& k = ctls[i];
        int x = ox + k.x * cx, y = oy + k.y * cy, wpx = k.w * cx;
        bool foc = i == focus;
        switch (k.kind) {
            case Ctl::LABEL: text(c, x, y, k.text, BLACK, -1, k.bold); break;
            case Ctl::BOX: c.frame(x, y, wpx, k.h * cy, BLACK, p); break;
            case Ctl::ENTRY: {
                int vis = k.w;
                int sc = std::max(0, k.cur - vis + 1);
                std::u32string shown = k.text.substr(std::min<size_t>(sc, k.text.size()));
                if ((int)shown.size() < vis) shown += std::u32string(vis - shown.size(), U'_');
                text(c, x, y, shown.substr(0, vis), BLACK);
                if (foc && c.caretOn) c.fill(x + (k.cur - sc) * cx, y, 2 * p, cy, BLACK);
                break;
            }
            case Ctl::BUTTON: {
                int bh = cy + 4 * p;
                int by = y - 2 * p;
                bool down = pressing == i;
                c.fill(x, by, wpx, bh, down ? BLACK : WHITE);
                c.frame(x, by, wpx, bh, BLACK, k.def ? 3 * p : p);
                int tx = x + (wpx - textW(c, k.text)) / 2;
                text(c, tx, by + 2 * p, k.text, down ? WHITE : BLACK);
                break;
            }
            case Ctl::CHECK:
            case Ctl::RADIO: {
                int bh = cy + 2 * p;
                c.fill(x, y - p, wpx, bh, k.on ? BLACK : WHITE);
                c.frame(x, y - p, wpx, bh, BLACK, p);
                int tx = x + (wpx - textW(c, k.text)) / 2;
                text(c, tx, y, k.text, k.on ? WHITE : BLACK);
                break;
            }
            case Ctl::LIST: {
                int lh = k.h * cy;
                c.fill(x, y, wpx, lh, WHITE);
                c.frame(x - p, y - p, wpx + 2 * p, lh + 2 * p, BLACK, p);
                // scroll arrows and slider on the right
                int sx = x + wpx - cx - p;
                c.fill(sx, y, p, lh, BLACK);
                text(c, sx + p, y, U"↑", BLACK);
                text(c, sx + p, y + lh - cy, U"↓", BLACK);
                dither(c, sx + p, y + cy, cx, std::max(0, lh - 2 * cy), WHITE, GRAY);
                int n = (int)k.items.size();
                if (n > k.h) {
                    int track = lh - 2 * cy;
                    int th = std::max(cy / 2, track * k.h / n);
                    int ty = y + cy + (track - th) * k.top / std::max(1, n - k.h);
                    c.fill(sx + p, ty, cx, th, WHITE);
                    c.frame(sx + p, ty, cx, th, BLACK, p);
                }
                for (int r = 0; r < k.h && k.top + r < n; ++r) {
                    int idx = k.top + r;
                    bool s = idx == k.sel;
                    if (s) c.fill(x, y + r * cy, sx - x, cy, BLACK);
                    text(c, x + p, y + r * cy, k.items[idx], s ? WHITE : BLACK, sx - x - p);
                }
                if (foc) c.frame(x - 2 * p, y - 2 * p, wpx + 4 * p, lh + 4 * p, BLACK, p);
                break;
            }
        }
    }
}
void Dialog::moveFocus(int dir) {
    int n = (int)ctls.size();
    if (!n) return;
    int i = focus;
    for (int t = 0; t < n; ++t) {
        i = (i + dir + n) % n;
        if (ctls[i].focusable()) {
            focus = i;
            return;
        }
    }
}
void Dialog::setOn(Ctl& k) {
    if (k.kind == Ctl::RADIO) {
        for (auto& o : ctls)
            if (o.kind == Ctl::RADIO && o.group == k.group) o.on = false;
        k.on = true;
    } else k.on = !k.on;
    if (onChange) onChange(*this, k.id);
}
void Dialog::listScroll(Ctl& l) {
    int n = (int)l.items.size();
    l.sel = std::clamp(l.sel, 0, std::max(0, n - 1));
    if (l.sel < l.top) l.top = l.sel;
    if (l.sel >= l.top + l.h) l.top = l.sel - l.h + 1;
    l.top = std::clamp(l.top, 0, std::max(0, n - l.h));
}
void Dialog::press(int id) {
    result = id;
    done = true;
    if (onCommand) onCommand(*this, id);
}
bool Dialog::key(const Key& k) {
    Ctl* f = focus >= 0 && focus < (int)ctls.size() ? &ctls[focus] : nullptr;
    if (k.vk == VK_TAB) {
        moveFocus(k.shift ? -1 : 1);
        return true;
    }
    if (k.vk == VK_ESCAPE) {
        for (auto& c : ctls)
            if (c.kind == Ctl::BUTTON && c.cancel) {
                press(c.id);
                return true;
            }
        done = true;
        result = 0;
        return true;
    }
    if (k.vk == VK_RETURN) {
        if (f && f->kind == Ctl::ENTRY && f->enterId) {
            int id = f->enterId;
            if (onCommand) onCommand(*this, id);
            return true;
        }
        if (f && f->kind == Ctl::LIST && onDouble) {
            onDouble(*this, f->id);
            return true;
        }
        for (auto& c : ctls)
            if (c.kind == Ctl::BUTTON && c.def) {
                press(c.id);
                return true;
            }
        return true;
    }
    if (!f) return true;
    if (f->kind == Ctl::ENTRY) {
        switch (k.vk) {
            case VK_LEFT: if (f->cur > 0) --f->cur; return true;
            case VK_RIGHT: if (f->cur < (int)f->text.size()) ++f->cur; return true;
            case VK_HOME: f->cur = 0; return true;
            case VK_END: f->cur = (int)f->text.size(); return true;
            case VK_DELETE:
                if (f->cur < (int)f->text.size()) f->text.erase(f->cur, 1);
                if (onChange) onChange(*this, f->id);
                return true;
            case VK_BACK:
                if (f->cur > 0) f->text.erase(--f->cur, 1);
                if (onChange) onChange(*this, f->id);
                return true;
            case VK_UP: moveFocus(-1); return true;
            case VK_DOWN: moveFocus(1); return true;
        }
        return true;
    }
    if (f->kind == Ctl::LIST) {
        int old = f->sel;
        switch (k.vk) {
            case VK_UP: --f->sel; break;
            case VK_DOWN: ++f->sel; break;
            case VK_PRIOR: f->sel -= f->h; break;
            case VK_NEXT: f->sel += f->h; break;
            case VK_HOME: f->sel = 0; break;
            case VK_END: f->sel = (int)f->items.size() - 1; break;
            default: return true;
        }
        listScroll(*f);
        if (f->sel != old && onChange) onChange(*this, f->id);
        return true;
    }
    return true;
}
bool Dialog::chr(char32_t c) {
    Ctl* f = focus >= 0 && focus < (int)ctls.size() ? &ctls[focus] : nullptr;
    if (!f) return true;
    if (f->kind == Ctl::ENTRY) {
        if (c == 8) {
            if (f->cur > 0) f->text.erase(--f->cur, 1);
        } else if (c >= 32 && (int)f->text.size() < f->maxLen) {
            f->text.insert(f->text.begin() + f->cur++, c);
        } else return true;
        if (onChange) onChange(*this, f->id);
        return true;
    }
    if (f->kind == Ctl::LIST && c > 32) {
        // jump to the next item starting with the letter
        int n = (int)f->items.size();
        for (int t = 1; t <= n; ++t) {
            int i = (f->sel + t) % n;
            std::u32string s = f->items[i];
            size_t a = s.find_first_not_of(U" ♦");
            if (a != std::u32string::npos && towupper((wint_t)s[a]) == towupper((wint_t)c)) {
                f->sel = i;
                listScroll(*f);
                if (onChange) onChange(*this, f->id);
                break;
            }
        }
    }
    return true;
}
bool Dialog::mouse(int x, int y, MouseEv ev) {
    int p = std::max(1, cx / 8);
    if (ev == ME_UP) {
        if (pressing >= 0) {
            Ctl& k = ctls[pressing];
            pressing = -1;
            int bx = ox + k.x * cx, by = oy + k.y * cy - 2 * p;
            if (x >= bx && x < bx + k.w * cx && y >= by && y < by + cy + 4 * p) press(k.id);
        }
        return true;
    }
    if (ev != ME_DOWN && ev != ME_DBL) return true;
    for (int i = 0; i < (int)ctls.size(); ++i) {
        Ctl& k = ctls[i];
        int bx = ox + k.x * cx, by = oy + k.y * cy, bw = k.w * cx, bh = (k.kind == Ctl::LIST ? k.h : 1) * cy;
        if (k.kind == Ctl::BUTTON) by -= 2 * p, bh += 4 * p;
        if (x < bx || x >= bx + bw || y < by || y >= by + bh) continue;
        switch (k.kind) {
            case Ctl::BUTTON: pressing = i; return true;
            case Ctl::CHECK:
            case Ctl::RADIO: setOn(k); return true;
            case Ctl::ENTRY:
                focus = i;
                k.cur = std::clamp((x - bx) / cx + std::max(0, k.cur - k.w + 1), 0, (int)k.text.size());
                return true;
            case Ctl::LIST: {
                focus = i;
                int sx = bx + bw - cx - p;
                int n = (int)k.items.size();
                if (x >= sx) {   // the scroll bar
                    if (y < by + cy) k.top = std::max(0, k.top - 1);
                    else if (y >= by + bh - cy) k.top = std::min(std::max(0, n - k.h), k.top + 1);
                    else k.top = std::clamp(y - by < bh / 2 ? k.top - k.h : k.top + k.h, 0, std::max(0, n - k.h));
                    return true;
                }
                int r = k.top + (y - by) / cy;
                if (r < n) {
                    bool changed = r != k.sel;
                    k.sel = r;
                    if (changed && onChange) onChange(*this, k.id);
                    if (ev == ME_DBL && onDouble) onDouble(*this, k.id);
                }
                return true;
            }
            default: return true;
        }
    }
    return true;
}

// ================================================================ alerts
std::unique_ptr<Dialog> alert(int icon, const std::u32string& text, const std::vector<std::u32string>& buttons,
                              std::function<void(int)> done) {
    auto d = std::make_unique<Dialog>();
    std::vector<std::u32string> lines;
    std::u32string cur;
    for (char32_t c : text) {
        if (c == U'\n') {
            lines.push_back(cur);
            cur.clear();
        } else cur += c;
    }
    lines.push_back(cur);
    int tw = 0;
    for (auto& l : lines) tw = std::max(tw, (int)l.size());
    int bw = 0;
    for (auto& b : buttons) bw = std::max(bw, (int)b.size() + 4);
    int nb = (int)buttons.size();
    d->w = std::max(8 + tw + 2, nb * (bw + 2) + 4);
    d->h = (int)lines.size() + 5;
    // the icon: a big character in a box
    static const char32_t* icons[] = {U"", U"!", U"?", U"STOP"};
    Ctl box;
    box.kind = Ctl::BOX;
    box.x = 2;
    box.y = 1;
    box.w = 4;
    box.h = 2;
    d->add(box);
    d->add(label(icon == 3 ? 2 : 3, 1, icon >= 1 && icon <= 3 ? icons[icon] : U"!", true));
    for (int i = 0; i < (int)lines.size(); ++i) d->add(label(8, 1 + i, lines[i]));
    int x = d->w - nb * (bw + 2);
    for (int i = 0; i < nb; ++i) d->add(button(100 + i, x + i * (bw + 2), d->h - 2, bw, buttons[i], i == 0, i == nb - 1 && nb > 1));
    d->onCommand = [done](Dialog& dd, int id) {
        if (done) done(id >= 100 ? id - 100 : -1);
        (void)dd;
    };
    return d;
}

// ================================================================ the item selector
namespace {
struct Sel {
    std::wstring dir, pattern;
    std::vector<std::wstring> names;   // shown: folders end with '\'
};
bool wildMatch(const std::wstring& n, const std::wstring& p) {
    std::wstring a = lowerW(n), b = lowerW(p);
    std::function<bool(size_t, size_t)> m = [&](size_t i, size_t j) -> bool {
        if (j == b.size()) return i == a.size();
        if (b[j] == L'*') return m(i, j + 1) || (i < a.size() && m(i + 1, j));
        if (i < a.size() && (b[j] == L'?' || b[j] == a[i])) return m(i + 1, j + 1);
        return false;
    };
    return b == L"*.*" || m(0, 0);
}
void readDir(Sel& s) {
    s.names.clear();
    std::vector<std::wstring> dirs, files;
    WIN32_FIND_DATAW fd;
    std::wstring d = s.dir;
    if (!d.empty() && d.back() != L'\\') d += L'\\';
    HANDLE h = FindFirstFileW((d + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (n == L".") continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (n != L"..") dirs.push_back(n);
            } else if (wildMatch(n, s.pattern)) files.push_back(n);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    auto cmp = [](const std::wstring& a, const std::wstring& b) { return lowerW(a) < lowerW(b); };
    std::sort(dirs.begin(), dirs.end(), cmp);
    std::sort(files.begin(), files.end(), cmp);
    if (s.dir.size() > 3) s.names.push_back(L"..\\");
    for (auto& x : dirs) s.names.push_back(x + L"\\");
    for (auto& x : files) s.names.push_back(x);
}
std::vector<std::u32string> shown(const Sel& s) {
    std::vector<std::u32string> v;
    for (auto& n : s.names) {
        if (!n.empty() && n.back() == L'\\') v.push_back(U"♦ " + fromW(n.substr(0, n.size() - 1)));
        else v.push_back(U"  " + fromW(n));
    }
    return v;
}
}  // namespace

std::unique_ptr<Dialog> fileSelector(const std::u32string& title, const std::wstring& dir0, const std::wstring& pattern,
                                     const std::wstring& name, std::function<void(const std::wstring&)> done) {
    auto st = std::make_shared<Sel>();
    st->dir = dir0;
    while (st->dir.size() > 3 && st->dir.back() == L'\\') st->dir.pop_back();
    st->pattern = pattern;
    readDir(*st);
    auto d = std::make_unique<Dialog>();
    d->title = U"ITEM SELECTOR";
    d->w = 50;
    d->h = 20;
    auto dirText = [st]() {
        std::wstring d = st->dir;
        if (!d.empty() && d.back() != L'\\') d += L'\\';
        return fromW(d + st->pattern);
    };
    d->add(label(3, 2, title.empty() ? U"Select a file:" : title));
    d->add(label(3, 4, U"Directory:"));
    Ctl& de = d->add(entry(1, 3, 5, 44, dirText(), 200));
    de.enterId = 20;
    d->add(label(3, 7, U"Selection:"));
    d->add(entry(2, 15, 7, 32, fromW(name), 120));
    d->add(list(3, 3, 9, 30, 9, shown(*st), 0));
    d->add(button(10, 36, 11, 11, U"OK", true));
    d->add(button(11, 36, 14, 11, U"Cancel", false, true));
    auto refresh = [st](Dialog& dd) {
        readDir(*st);
        if (Ctl* l = dd.byId(3)) {
            l->items = shown(*st);
            l->sel = 0;
            l->top = 0;
        }
        std::wstring d = st->dir;
        if (!d.empty() && d.back() != L'\\') d += L'\\';
        dd.setText(1, fromW(d + st->pattern));
    };
    auto enter = [st, refresh](Dialog& dd, int idx) {
        if (idx < 0 || idx >= (int)st->names.size()) return false;
        const std::wstring& n = st->names[idx];
        if (n.empty() || n.back() != L'\\') return false;
        if (n == L"..\\") {
            size_t i = st->dir.find_last_of(L'\\');
            if (i != std::wstring::npos) st->dir = i <= 2 ? st->dir.substr(0, 3) : st->dir.substr(0, i);
        } else {
            std::wstring d = st->dir;
            if (!d.empty() && d.back() != L'\\') d += L'\\';
            st->dir = d + n.substr(0, n.size() - 1);
        }
        refresh(dd);
        return true;
    };
    d->onChange = [st](Dialog& dd, int id) {
        if (id != 3) return;
        Ctl* l = dd.byId(3);
        if (!l || l->sel < 0 || l->sel >= (int)st->names.size()) return;
        const std::wstring& n = st->names[l->sel];
        if (!n.empty() && n.back() != L'\\') dd.setText(2, fromW(n));
    };
    d->onDouble = [st, enter](Dialog& dd, int id) {
        if (id != 3) return;
        Ctl* l = dd.byId(3);
        if (!l) return;
        if (!enter(dd, l->sel)) dd.press(10);
    };
    d->onCommand = [st, refresh, done](Dialog& dd, int id) {
        if (id == 20) {   // Enter in Directory: read what it says
            std::wstring t = toW(dd.textOf(1));
            size_t i = t.find_last_of(L'\\');
            if (i != std::wstring::npos) {
                std::wstring dir = t.substr(0, i), pat = t.substr(i + 1);
                if (dir.size() == 2 && dir[1] == L':') dir += L'\\';
                st->dir = dir;
                if (!pat.empty()) st->pattern = pat;
            }
            refresh(dd);
            dd.done = false;
            return;
        }
        if (id == 10) {
            std::wstring n = toW(dd.textOf(2));
            if (n.empty()) {
                dd.done = false;
                return;
            }
            std::wstring d = st->dir;
            if (!d.empty() && d.back() != L'\\') d += L'\\';
            std::wstring full = n.find(L':') != std::wstring::npos || (!n.empty() && n[0] == L'\\') ? n : d + n;
            if (done) done(full);
        }
    };
    d->focus = 4;   // Selection
    return d;
}

}  // namespace gem
