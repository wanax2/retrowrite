// pmdesk.cpp - the Workplace Shell style desktop and the multi-line entry field (see pmdesk.h)
#include "pmdesk.h"
#include <algorithm>
#include <cmath>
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
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F10 0x79
#define VK_OEM_2 0xBF
#endif

enum { SM_RESTORE = 1, SM_MOVE, SM_SIZE, SM_MIN, SM_MAX, SM_HIDE, SM_CLOSE, SM_LIST, SM_DESK = 100 };

// ================================================================ windows
PmRect PmDesk::dev(const PmRect& r) const {
    return {(int)std::lround(r.x * scale), (int)std::lround(r.y * scale), (int)std::lround(r.w * scale), (int)std::lround(r.h * scale)};
}

PmWin* PmDesk::add(std::unique_ptr<PmWin> w, bool act) {
    w->desk = this;
    PmWin* p = w.get();
    if (act || wins.empty()) {
        wins.push_back(std::move(w));
        deskFocus = false;
    } else wins.insert(wins.begin(), std::move(w));
    return p;
}

PmWin* PmDesk::active() {
    for (int i = (int)wins.size() - 1; i >= 0; --i)
        if (!wins[i]->minimized) return wins[i].get();
    return nullptr;
}

PmWin* PmDesk::find(const std::string& kind) {
    for (auto& w : wins)
        if (w->kind == kind) return w.get();
    return nullptr;
}

void PmDesk::activate(PmWin* w) {
    for (size_t i = 0; i < wins.size(); ++i)
        if (wins[i].get() == w) {
            auto u = std::move(wins[i]);
            wins.erase(wins.begin() + i);
            u->minimized = false;
            wins.push_back(std::move(u));
            break;
        }
    deskFocus = false;
    keyMode = 0;
    for (auto& o : wins)
        if (o.get() != w) o->mb.close();
}

void PmDesk::closeNow(PmWin* w) {
    for (size_t i = 0; i < wins.size(); ++i)
        if (wins[i].get() == w) {
            std::unique_ptr<PmWin> u = std::move(wins[i]);
            wins.erase(wins.begin() + i);
            if (dragWin == w) {
                dragWin = nullptr;
                drag = D_NONE;
            }
            if (pop.w == w) pop.open = false;
            u->closed();
            break;
        }
    if (!active()) deskFocus = true;
}

void PmDesk::close(PmWin* w) {
    if (!w) return;
    if (w->canClose()) closeNow(w);
}

void PmDesk::reap() {
    for (;;) {
        PmWin* gone = nullptr;
        for (auto& w : wins)
            if (w->wantClose && !w->dlg) gone = w.get();
        if (!gone) return;
        closeNow(gone);
    }
}

void PmDesk::minimize(PmWin* w) {
    w->minimized = true;
    w->mb.close();
    // the minimized window goes to the bottom; the next one up becomes active
    for (size_t i = 0; i < wins.size(); ++i)
        if (wins[i].get() == w) {
            auto u = std::move(wins[i]);
            wins.erase(wins.begin() + i);
            wins.insert(wins.begin(), std::move(u));
            break;
        }
    if (!active()) deskFocus = true;
}

void PmDesk::toggleMax(PmWin* w) {
    if (!w->sizeable) return;
    w->maximized = !w->maximized;
}

void PmDesk::restore(PmWin* w) {
    w->maximized = false;
    activate(w);
}

void PmDesk::nextWindow(int dir) {
    if (wins.empty()) {
        deskFocus = true;
        return;
    }
    if (dir > 0) {  // Alt+Esc: the active window to the bottom
        PmWin* a = active();
        if (a && !deskFocus) {
            for (size_t i = 0; i < wins.size(); ++i)
                if (wins[i].get() == a) {
                    auto u = std::move(wins[i]);
                    wins.erase(wins.begin() + i);
                    wins.insert(wins.begin(), std::move(u));
                    break;
                }
        }
        deskFocus = !active();
    } else {        // the bottom window to the top
        activate(wins.front().get());
    }
}

void PmDesk::message(const std::u32string& title, const std::u32string& text) {
    dlg = pmMessageBox(title, text, {U"OK"}, nullptr);
}

void PmDesk::windowList() {
    auto d = std::make_unique<PmDialog>();
    d->title = U"Window List";
    d->w = 300;
    d->h = 230;
    PmCtl l;
    l.kind = PmCtl::LIST;
    l.id = 1;
    l.r = {10, 10, 280, 160};
    l.items.push_back(U"Desktop - Icon View");
    std::vector<PmWin*> order{nullptr};
    for (int i = (int)wins.size() - 1; i >= 0; --i) {
        l.items.push_back(U"   " + wins[i]->frameTitle() + (wins[i]->minimized ? U"  (minimized)" : U""));
        order.push_back(wins[i].get());
    }
    l.sel = order.size() > 1 ? 1 : 0;
    d->add(l);
    auto btn = [&](int id, const char32_t* t, int x, bool def, bool can) {
        PmCtl b;
        b.kind = PmCtl::BUTTON;
        b.id = id;
        b.text = t;
        b.r = {x, 182, 80, 26};
        b.isDefault = def;
        b.isCancel = can;
        d->add(b);
    };
    btn(2, U"~Show", 15, true, false);
    btn(3, U"~Close", 110, false, false);
    btn(4, U"Cancel", 205, false, true);
    d->onCommand = [this, order](PmDialog& dd, int id) {
        int s = dd.byId(1)->sel;
        PmWin* w = s >= 0 && s < (int)order.size() ? order[s] : nullptr;
        dd.done = true;
        if (id == 1 || id == 2) {
            if (w) restore(w);
            else deskFocus = true;
        } else if (id == 3 && w) close(w);
    };
    d->focusFirst();
    dlg = std::move(d);
}

// ================================================================ the system menu
void PmDesk::openSysMenu(PmWin* w, int x, int y) {
    pop = Popup();
    pop.open = true;
    pop.w = w;
    pop.x = x;
    pop.y = y;
    if (!w) {
        pop.items = deskMenu;
    } else {
        pop.items = {{U"~Restore", SM_RESTORE, U"Alt+F5"}, {U"~Move", SM_MOVE, U"Alt+F7"}, {U"~Size", SM_SIZE, U"Alt+F8"},
                     {U"Mi~nimize", SM_MIN, U"Alt+F9"}, {U"Ma~ximize", SM_MAX, U"Alt+F10"}, {U"~Hide", SM_HIDE, U"Alt+F11"},
                     {U"", 0, U"", true}, {U"~Close", SM_CLOSE, U"Alt+F4"}, {U"", 0, U"", true},
                     {U"~Window list", SM_LIST, U"Ctrl+W"}};
        pop.items[0].disabled = !w->maximized && !w->minimized;
        pop.items[2].disabled = !w->sizeable || w->maximized;
        pop.items[1].disabled = w->maximized;
        pop.items[4].disabled = !w->sizeable || w->maximized;
        pop.sel = 7;
    }
    while (pop.sel < (int)pop.items.size() && (pop.items[pop.sel].sep || pop.items[pop.sel].disabled)) ++pop.sel;
    if (pop.sel >= (int)pop.items.size()) pop.sel = 0;
}

void PmDesk::popupCommand(int id) {
    PmWin* w = pop.w;
    bool desk = !w;
    pop.open = false;
    if (desk) {
        if (deskCommand) deskCommand(id);
        return;
    }
    switch (id) {
        case SM_RESTORE: w->maximized = false; activate(w); break;
        case SM_MOVE: activate(w); keyMode = 1; break;
        case SM_SIZE: activate(w); keyMode = 2; break;
        case SM_MIN: case SM_HIDE: minimize(w); break;
        case SM_MAX: activate(w); w->maximized = true; break;
        case SM_CLOSE: close(w); break;
        case SM_LIST: windowList(); break;
    }
}

static std::u32string plainLabel(const std::u32string& s) {
    std::u32string o;
    for (char32_t c : s)
        if (c != U'~') o += c;
    return o;
}

void PmDesk::drawPopup(Canvas& c) {
    if (!pop.open) return;
    int lh = c.fontHeight(PMF_SYSTEM) + c.S(6), sh = c.S(8), w0 = 0, wa = 0;
    for (auto& it : pop.items) {
        w0 = std::max(w0, c.textWidth(plainLabel(it.label), PMF_SYSTEM));
        wa = std::max(wa, c.textWidth(it.accel, PMF_SYSTEM));
    }
    int pw = w0 + (wa ? wa + c.S(30) : 0) + c.S(34), ph = c.S(4);
    for (auto& it : pop.items) ph += it.sep ? sh : lh;
    int x = std::clamp(pop.x, 0, std::max(0, c.w - pw)), y = std::clamp(pop.y, 0, std::max(0, c.h - ph));
    pop.rect = {x, y, pw, ph};
    c.fill(x + c.S(3), y + c.S(3), pw, ph, PM_DARKGRAY);
    c.fill(x, y, pw, ph, PM_MENU);
    c.frame(x, y, pw, ph, PM_BLACK);
    c.bevel(x + 1, y + 1, pw - 2, ph - 2, true, 1);
    pop.rows.clear();
    int yy = y + c.S(2);
    for (int i = 0; i < (int)pop.items.size(); ++i) {
        auto& it = pop.items[i];
        if (it.sep) {
            c.fill(x + c.S(4), yy + sh / 2, pw - c.S(8), 1, PM_GRAY);
            c.fill(x + c.S(4), yy + sh / 2 + 1, pw - c.S(8), 1, PM_WHITE);
            pop.rows.push_back({0, 0, 0, 0});
            yy += sh;
            continue;
        }
        PmRect ir{x + c.S(2), yy, pw - c.S(4), lh};
        pop.rows.push_back(ir);
        bool hi = i == pop.sel;
        if (hi) c.fill(ir.x, ir.y, ir.w, ir.h, PM_MENUHILITE);
        uint32_t col = it.disabled ? PM_GRAY : hi ? PM_WHITE : PM_BLACK;
        int ty = yy + (lh - c.fontHeight(PMF_SYSTEM)) / 2;
        std::u32string t = plainLabel(it.label);
        c.text(ir.x + c.S(20), ty, t, PMF_SYSTEM, col);
        size_t mn = it.label.find(U'~');
        if (mn != std::u32string::npos && mn + 1 < it.label.size()) {
            int x0 = ir.x + c.S(20) + c.textWidth(t.substr(0, mn), PMF_SYSTEM);
            int x1 = ir.x + c.S(20) + c.textWidth(t.substr(0, mn + 1), PMF_SYSTEM);
            c.fill(x0, ty + c.fontAscent(PMF_SYSTEM) + 1, std::max(1, x1 - x0), 1, col);
        }
        if (it.checked) {
            int cx = ir.x + c.S(6), cy = ty + c.fontHeight(PMF_SYSTEM) / 2;
            for (int k = 0; k < c.S(2); ++k) {
                c.line(cx, cy + k, cx + c.S(3), cy + c.S(3) + k, col);
                c.line(cx + c.S(3), cy + c.S(3) + k, cx + c.S(9), cy - c.S(3) + k, col);
            }
        }
        if (!it.accel.empty()) c.text(ir.x + ir.w - c.S(8) - c.textWidth(it.accel, PMF_SYSTEM), ty, it.accel, PMF_SYSTEM, col);
        yy += lh;
    }
}

// ================================================================ painting
void PmDesk::place(Canvas& c, PmWin* w) {
    PmRect d = deskArea;
    if (w->r.w <= 0) w->r.w = 440;
    if (w->r.h <= 0) w->r.h = 300;
    w->r.w = std::min(w->r.w, std::max(w->minW, d.w - 20));
    w->r.h = std::min(w->r.h, std::max(w->minH, d.h - 20));
    if (w->r.x < 0 || w->r.y < 0) {
        int n = 0;
        for (auto& o : wins)
            if (o.get() != w && !o->minimized) ++n;
        int step = 26;
        int maxN = std::max(1, std::min((d.w - w->r.w - 130) / step, (d.h - w->r.h - 60) / step));
        w->r.x = 130 + step * (n % maxN);  // right of the desktop icons
        w->r.y = 20 + step * (n % maxN);
    }
}

void PmDesk::paint(Canvas& c) {
    scale = c.scale;
    deskArea = {0, 0, (int)(c.w / scale), (int)(c.h / scale)};
    c.fill(0, 0, c.w, c.h, color);
    int fh = c.fontHeight(PMF_SYSTEM);
    // desktop icons
    iconRects.clear();
    int isz = c.S(32);
    for (int i = 0; i < (int)icons.size(); ++i) {
        DeskIcon& ic = icons[i];
        int x = c.S(ic.x), y = c.S(ic.y);
        int tw = c.textWidth(ic.label, PMF_SYSTEM);
        PmRect hit{std::min(x, x + isz / 2 - tw / 2 - c.S(2)), y, std::max(isz, tw + c.S(4)), isz + fh + c.S(6)};
        iconRects.push_back(hit);
        if (drawIcon) drawIcon(c, ic.icon, x, y, isz);
        bool sel = deskFocus && i == iconSel;
        int lx = std::max(c.S(2), x + isz / 2 - tw / 2), ly = y + isz + c.S(3);
        if (sel) c.fill(lx - c.S(2), ly, tw + c.S(4), fh, PM_SELECTION);
        c.text(lx, ly, ic.label, PMF_SYSTEM, sel ? PM_WHITE : PM_BLACK);
    }
    // windows: ticks first (a tick may close or open windows)
    for (size_t i = 0; i < wins.size(); ++i) wins[i]->tick();
    reap();
    // minimized windows sit along the bottom of the desktop
    minRects.clear();
    int mx = c.S(12);
    for (auto& w : wins) {
        if (!w->minimized) continue;
        int tw = std::min(c.S(110), c.textWidth(w->frameTitle(), PMF_SYSTEM));
        int cellW = std::max(isz, tw) + c.S(16);
        int y = c.h - isz - fh - c.S(10);
        if (drawIcon) drawIcon(c, w->icon, mx + (cellW - isz) / 2, y, isz);
        c.text(mx + (cellW - tw) / 2, y + isz + c.S(3), w->frameTitle(), PMF_SYSTEM, PM_BLACK, tw);
        minRects.push_back({{mx, y, cellW, isz + fh + c.S(6)}, w.get()});
        mx += cellW + c.S(6);
    }
    if (!statusText.empty())
        c.text(c.w - c.textWidth(statusText, PMF_SMALL) - c.S(8), c.h - c.fontHeight(PMF_SMALL) - c.S(4), statusText, PMF_SMALL, 0xE0FFFF);
    hits.clear();
    PmWin* act = deskFocus ? nullptr : active();
    for (auto& up : wins) {
        PmWin* w = up.get();
        if (w->minimized) continue;
        if (w->r.w <= 0 || w->r.x < 0 || w->r.y < 0) place(c, w);
        PmRect fr = w->maximized ? PmRect{0, 0, c.w, c.h} : dev(w->r);
        PmFrame f = pmDrawFrame(c, fr, w->frameTitle(), w == act);
        PmRect cl = f.client, bar{0, 0, 0, 0};
        if (w->hasMenu) {
            int mh = w->mb.height(c);
            bar = {cl.x, cl.y, cl.w, mh};
            cl.y += mh;
            cl.h -= mh;
        }
        c.fill(cl.x, cl.y, cl.w, cl.h, w->clientColor());
        c.clip(cl.x, cl.y, cl.w, cl.h);
        w->paint(c, cl, w == act);
        c.unclip();
        if (w->hasMenu) w->mb.draw(c, bar);
        if (w == act && keyMode) c.frame(fr.x + 1, fr.y + 1, fr.w - 2, fr.h - 2, 0xFF0000, c.S(2));
        Hit h;
        h.w = w;
        h.f = f;
        h.frame = fr;
        h.bar = bar;
        h.client = cl;
        hits.push_back(h);
    }
    if (act && act->dlg) act->dlg->draw(c);
    drawPopup(c);
    if (dlg) dlg->draw(c);
}

bool PmDesk::idle() const {
    if (dlg || pop.open) return false;
    for (auto& w : wins)
        if (w->dlg || w->mb.isActive()) return false;
    return true;
}

// ================================================================ keyboard
void PmDesk::key(const Key& k) {
    if (dlg) {
        dlg->key(k);
        if (dlg && dlg->done) dlg.reset();
        reap();
        return;
    }
    if (pop.open) {
        int n = (int)pop.items.size();
        auto step = [&](int dir) {
            for (int q = 0; q < n; ++q) {
                pop.sel = (pop.sel + dir + n) % n;
                if (!pop.items[pop.sel].sep && !pop.items[pop.sel].disabled) break;
            }
        };
        if (k.vk == VK_ESCAPE) pop.open = false;
        else if (k.vk == VK_UP) step(-1);
        else if (k.vk == VK_DOWN) step(1);
        else if (k.vk == VK_RETURN) {
            if (pop.sel >= 0 && pop.sel < n && !pop.items[pop.sel].disabled) popupCommand(pop.items[pop.sel].id);
        } else {
            for (auto& it : pop.items) {
                size_t mn = it.label.find(U'~');
                if (!it.disabled && mn != std::u32string::npos && mn + 1 < it.label.size()) {
                    char32_t m = it.label[mn + 1];
                    if (m >= U'a' && m <= U'z') m -= 32;
                    if ((int)m == k.vk) {
                        popupCommand(it.id);
                        break;
                    }
                }
            }
        }
        reap();
        return;
    }
    PmWin* w = deskFocus ? nullptr : active();
    if (w && w->dlg) {
        w->dlg->key(k);
        if (w->dlg && w->dlg->done) w->dlg.reset();
        reap();
        return;
    }
    if (keyMode && w) {
        int st = k.ctrl ? 1 : 8;
        PmRect& r = w->r;
        switch (k.vk) {
            case VK_LEFT: if (keyMode == 1) r.x -= st; else r.w = std::max(w->minW, r.w - st); break;
            case VK_RIGHT: if (keyMode == 1) r.x += st; else r.w += st; break;
            case VK_UP: if (keyMode == 1) r.y -= st; else r.h = std::max(w->minH, r.h - st); break;
            case VK_DOWN: if (keyMode == 1) r.y += st; else r.h += st; break;
            case VK_RETURN: keyMode = 0; break;
            case VK_ESCAPE: keyMode = 0; break;
            default: break;
        }
        r.x = std::clamp(r.x, -r.w + 40, std::max(0, deskArea.w - 40));
        r.y = std::clamp(r.y, 0, std::max(0, deskArea.h - 20));
        return;
    }
    // OS/2's Ctrl+Esc and Alt+Esc are Windows' own keys too, so Ctrl+W and Ctrl+Tab do the same
    if (k.ctrl && !k.alt && (k.vk == VK_ESCAPE || (k.vk == 'W' && !k.shift))) {
        windowList();
        return;
    }
    if ((k.alt && !k.ctrl && (k.vk == VK_ESCAPE || k.vk == VK_TAB)) || (k.ctrl && !k.alt && k.vk == VK_TAB)) {
        nextWindow(k.shift ? -1 : 1);
        return;
    }
    if (w && ((k.alt && !k.ctrl && k.vk == VK_SPACE) || (k.shift && !k.alt && !k.ctrl && k.vk == VK_ESCAPE))) {
        PmRect fr = w->maximized ? PmRect{0, 0, (int)(deskArea.w * scale), (int)(deskArea.h * scale)} : dev(w->r);
        openSysMenu(w, fr.x + (int)(4 * scale), fr.y + (int)(24 * scale));
        return;
    }
    if (k.alt && !k.ctrl && w) {  // Alt+F4 .. F11: the system menu's shortcuts
        switch (k.vk) {
            case VK_F4: close(w); reap(); return;
            case VK_F4 + 1: w->maximized = false; return;            // F5 restore
            case VK_F4 + 3: keyMode = 1; return;                      // F7 move
            case VK_F4 + 4: if (w->sizeable && !w->maximized) keyMode = 2; return;  // F8 size
            case VK_F4 + 5: minimize(w); return;                      // F9
            case VK_F10: if (w->sizeable) w->maximized = true; return;
            case VK_F10 + 1: minimize(w); return;                     // F11 hide
            default: break;
        }
    }
    if (!w) {  // the desktop: arrows among the icons, Enter opens
        int n = (int)icons.size();
        if (!n) return;
        iconSel = std::clamp(iconSel, 0, n - 1);
        auto nearest = [&](int dx, int dy) {
            int best = -1;
            long bd = 1L << 30;
            for (int i = 0; i < n; ++i) {
                if (i == iconSel) continue;
                int ddx = icons[i].x - icons[iconSel].x, ddy = icons[i].y - icons[iconSel].y;
                if ((dx && ddx * dx <= 0) || (dy && ddy * dy <= 0)) continue;
                long dist = (long)(dx ? std::abs(ddx) : std::abs(ddy)) * 4 + (dx ? std::abs(ddy) : std::abs(ddx));
                if (dist < bd) {
                    bd = dist;
                    best = i;
                }
            }
            if (best >= 0) iconSel = best;
        };
        switch (k.vk) {
            case VK_LEFT: nearest(-1, 0); break;
            case VK_RIGHT: nearest(1, 0); break;
            case VK_UP: nearest(0, -1); break;
            case VK_DOWN: nearest(0, 1); break;
            case VK_HOME: iconSel = 0; break;
            case VK_END: iconSel = n - 1; break;
            case VK_RETURN:
                if (icons[iconSel].open) icons[iconSel].open();
                break;
            case VK_F10:
            case VK_TAB:
                if (active()) deskFocus = false;
                break;
            default: break;
        }
        reap();
        return;
    }
    if (w->hasMenu) {
        int r = w->mb.key(k);
        if (r) {
            if (r > 0) run(w, r);
            reap();
            return;
        }
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z') {
            int a = w->mb.altLetter(k.vk);
            if (a > 0) run(w, a);
            if (a) {
                reap();
                return;
            }
        }
    }
    if (w->key(k)) {
        reap();
        return;
    }
    if (k.vk == VK_F3 && !k.ctrl && !k.alt && !k.shift) close(w);
    reap();
}

void PmDesk::ch(char32_t c) {
    if (dlg) {
        dlg->ch(c);
        return;
    }
    if (pop.open || keyMode) return;
    if (deskFocus || !active()) {
        int n = (int)icons.size();
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        for (int q = 1; q <= n; ++q) {
            int i = (iconSel + q) % n;
            char32_t f = icons[i].label.empty() ? 0 : icons[i].label[0];
            if (f >= U'a' && f <= U'z') f -= 32;
            if (f == u) {
                iconSel = i;
                break;
            }
        }
        return;
    }
    PmWin* w = active();
    if (w->dlg) {
        w->dlg->ch(c);
        return;
    }
    if (w->mb.isActive()) return;
    w->ch(c);
    reap();
}

void PmDesk::wheel(int lines) {
    PmWin* w = deskFocus ? nullptr : active();
    if (w && !w->dlg && !dlg) w->wheel(lines);
}

// ================================================================ mouse
void PmDesk::mouse(int x, int y, MouseEv ev) {
    if (dlg) {
        dlg->mouse(x, y, ev);
        if (dlg && dlg->done) dlg.reset();
        reap();
        return;
    }
    PmWin* a = deskFocus ? nullptr : active();
    if (a && a->dlg) {
        a->dlg->mouse(x, y, ev);
        if (a->dlg && a->dlg->done) a->dlg.reset();
        reap();
        return;
    }
    keyMode = 0;
    if (pop.open) {
        if (ev == ME_MOVE && pop.rect.in(x, y)) {
            for (int i = 0; i < (int)pop.rows.size(); ++i)
                if (pop.rows[i].w && pop.rows[i].in(x, y)) pop.sel = i;
            return;
        }
        if (ev == ME_DOWN || ev == ME_UP || ev == ME_DBL || ev == ME_RDOWN) {
            if (pop.rect.in(x, y)) {
                for (int i = 0; i < (int)pop.rows.size(); ++i)
                    if (pop.rows[i].w && pop.rows[i].in(x, y) && !pop.items[i].disabled && !pop.items[i].sep) {
                        if (ev == ME_UP || ev == ME_DOWN) popupCommand(pop.items[i].id);
                        reap();
                        return;
                    }
                return;
            }
            if (ev == ME_UP) return;  // the release of the click that opened it
            pop.open = false;
            if (ev != ME_RDOWN) return;
        } else return;
    }
    if (ev == ME_MOVE || ev == ME_UP) {
        if (drag == D_MOVE && dragWin) {
            dragWin->r.x = r0.x + (int)std::lround((x - dx0) / scale);
            dragWin->r.y = std::max(0, r0.y + (int)std::lround((y - dy0) / scale));
            dragWin->r.x = std::clamp(dragWin->r.x, -dragWin->r.w + 40, std::max(0, deskArea.w - 40));
            dragWin->r.y = std::min(dragWin->r.y, std::max(0, deskArea.h - 24));
        } else if (drag == D_SIZE && dragWin) {
            int ddx = (int)std::lround((x - dx0) / scale), ddy = (int)std::lround((y - dy0) / scale);
            PmRect r = r0;
            if (dragEdges & 1) {
                r.x = std::min(r0.x + ddx, r0.x + r0.w - dragWin->minW);
                r.w = r0.x + r0.w - r.x;
            }
            if (dragEdges & 2) r.w = std::max(dragWin->minW, r0.w + ddx);
            if (dragEdges & 4) {
                r.y = std::max(0, std::min(r0.y + ddy, r0.y + r0.h - dragWin->minH));
                r.h = r0.y + r0.h - r.y;
            }
            if (dragEdges & 8) r.h = std::max(dragWin->minH, r0.h + ddy);
            dragWin->r = r;
        } else if (drag == D_CLIENT && dragWin) {
            dragWin->mouse(x, y, ev);
        } else if (drag == D_ICON && dragIcon >= 0 && dragIcon < (int)icons.size()) {
            icons[dragIcon].x = std::max(0, r0.x + (int)std::lround((x - dx0) / scale));
            icons[dragIcon].y = std::max(0, r0.y + (int)std::lround((y - dy0) / scale));
        }
        if (ev == ME_UP) {
            drag = D_NONE;
            dragWin = nullptr;
            dragIcon = -1;
        }
        reap();
        return;
    }
    // a press: ME_DOWN, ME_DBL, ME_RDOWN
    if (a && a->hasMenu && a->mb.open >= 0) {
        int r = a->mb.mouse(x, y, ev == ME_RDOWN ? ME_DOWN : ev);
        if (r > 0) run(a, r);
        reap();
        if (r) return;
    }
    for (int i = (int)hits.size() - 1; i >= 0; --i) {
        Hit h = hits[i];
        if (!h.frame.in(x, y)) continue;
        PmWin* w = h.w;
        bool exists = false;
        for (auto& o : wins) exists = exists || o.get() == w;
        if (!exists) return;
        if (w != a) activate(w);
        if (h.f.sysMenu.in(x, y)) {
            if (ev == ME_DBL) {
                pop.open = false;
                close(w);
            } else openSysMenu(w, h.f.sysMenu.x, h.f.sysMenu.y + h.f.sysMenu.h);
            reap();
            return;
        }
        if (h.f.minBtn.in(x, y)) {
            if (ev == ME_DOWN) minimize(w);
            return;
        }
        if (h.f.maxBtn.in(x, y)) {
            if (ev == ME_DOWN) toggleMax(w);
            return;
        }
        if (h.f.title.in(x, y)) {
            if (ev == ME_DBL) toggleMax(w);
            else if (ev == ME_RDOWN) openSysMenu(w, x, y);
            else if (!w->maximized) {
                drag = D_MOVE;
                dragWin = w;
                dx0 = x;
                dy0 = y;
                r0 = w->r;
            }
            return;
        }
        if (w->hasMenu && h.bar.in(x, y)) {
            int r = w->mb.mouse(x, y, ME_DOWN);
            if (r > 0) run(w, r);
            reap();
            return;
        }
        if (h.client.in(x, y)) {
            if (w->mb.isActive()) w->mb.close();
            drag = D_CLIENT;
            dragWin = w;
            w->mouse(x, y, ev);
            reap();
            return;
        }
        // the sizing border
        if (w->sizeable && !w->maximized && ev != ME_RDOWN) {
            int m = (int)std::lround(8 * scale);
            dragEdges = 0;
            if (x < h.frame.x + m) dragEdges |= 1;
            if (x >= h.frame.x + h.frame.w - m) dragEdges |= 2;
            if (y < h.frame.y + m) dragEdges |= 4;
            if (y >= h.frame.y + h.frame.h - m) dragEdges |= 8;
            if (!dragEdges) dragEdges = 10;
            drag = D_SIZE;
            dragWin = w;
            dx0 = x;
            dy0 = y;
            r0 = w->r;
        }
        return;
    }
    for (auto& mr : minRects)
        if (mr.first.in(x, y)) {
            if (ev == ME_DBL || ev == ME_DOWN) restore(mr.second);
            return;
        }
    // the desktop
    for (auto& w : wins) w->mb.close();
    deskFocus = true;
    for (int i = (int)iconRects.size() - 1; i >= 0; --i)
        if (iconRects[i].in(x, y)) {
            iconSel = i;
            if (ev == ME_DBL) {
                drag = D_NONE;
                if (icons[i].open) icons[i].open();
            } else if (ev == ME_DOWN) {
                drag = D_ICON;
                dragIcon = i;
                dx0 = x;
                dy0 = y;
                r0 = {icons[i].x, icons[i].y, 0, 0};
            }
            reap();
            return;
        }
    if (ev == ME_RDOWN && !deskMenu.empty()) openSysMenu(nullptr, x, y);
}

// ================================================================ PmEdit
void PmEdit::setText(const std::u32string& s) {
    L.assign(1, U"");
    for (char32_t c : s) {
        if (c == U'\n') L.emplace_back();
        else if (c != U'\r') L.back() += c;
    }
    cl = cc = 0;
    al = -1;
    top = 0;
    changed = false;
}

std::u32string PmEdit::text() const {
    std::u32string o;
    for (size_t i = 0; i < L.size(); ++i) {
        if (i) o += U'\n';
        o += L[i];
    }
    return o;
}

void PmEdit::layout() {
    rows.clear();
    for (int i = 0; i < (int)L.size(); ++i) {
        const std::u32string& s = L[i];
        int start = 0, n = (int)s.size();
        while (wrap && n - start > cols) {
            int brk = -1;
            for (int j = start + cols; j > start; --j)
                if (s[j - 1] == U' ') {
                    brk = j;
                    break;
                }
            if (brk < 0) brk = start + cols;
            rows.push_back({i, start, brk - start});
            start = brk;
        }
        rows.push_back({i, start, n - start});
    }
}

int PmEdit::rowOf(int line, int col) const {
    for (int r = 0; r < (int)rows.size(); ++r) {
        const VRow& v = rows[r];
        if (v.line != line) continue;
        bool lastOfLine = r + 1 >= (int)rows.size() || rows[r + 1].line != line;
        if (col < v.start + v.len || lastOfLine) return r;
    }
    return 0;
}

void PmEdit::ensureVisible() {
    if (rows.empty()) return;
    int r = rowOf(cl, cc);
    if (r < top) top = r;
    if (r >= top + nrows) top = r - nrows + 1;
    top = std::max(0, std::min(top, std::max(0, (int)rows.size() - 1)));
}

void PmEdit::draw(Canvas& c, PmRect r, bool focus) {
    box = r;
    cw = std::max(1, c.textWidth(U"M", font));
    lh = std::max(1, c.fontHeight(font) + c.S(1));
    int pad = c.S(4);
    cols = std::max(4, (r.w - 2 * pad) / cw);
    nrows = std::max(1, (r.h - pad) / lh);
    layout();
    c.fill(r.x, r.y, r.w, r.h, bg);
    c.clip(r.x, r.y, r.w, r.h);
    if (ruled)
        for (int y = r.y + pad / 2 + lh - 1; y < r.y + r.h; y += lh) c.fill(r.x, y, r.w, 1, rule);
    int l1 = 0, c1 = 0, l2 = 0, c2 = 0;
    bool sel = hasSel();
    if (sel) selRange(l1, c1, l2, c2);
    for (int i = 0; i < nrows + 1 && top + i < (int)rows.size(); ++i) {
        const VRow& v = rows[top + i];
        int y = r.y + pad / 2 + i * lh, x = r.x + pad;
        std::u32string t = L[v.line].substr(v.start, v.len);
        if (sel && v.line >= l1 && v.line <= l2) {
            int s0 = v.line == l1 ? std::max(c1, v.start) : v.start;
            int s1 = v.line == l2 ? std::min(c2, v.start + v.len) : v.start + v.len + 1;
            if (s1 > s0) c.fill(x + (s0 - v.start) * cw, y, (s1 - s0) * cw, lh - c.S(1), PM_SELECTION);
            c.text(x, y, t, font, fg);
            if (s1 > s0 && s0 - v.start < (int)t.size())
                c.text(x + (s0 - v.start) * cw, y, t.substr(s0 - v.start, std::max(0, std::min(s1, v.start + v.len) - s0)), font, PM_SELECTIONTEXT);
        } else c.text(x, y, t, font, fg);
    }
    if (focus && c.caretOn && !readOnly) {
        int rr = rowOf(cl, cc);
        if (rr >= top && rr < top + nrows + 1) {
            const VRow& v = rows[rr];
            c.fill(r.x + pad + (cc - v.start) * cw, r.y + pad / 2 + (rr - top) * lh, std::max(2, c.S(2)), lh - c.S(1), fg);
        }
    }
    c.unclip();
}

void PmEdit::selRange(int& l1, int& c1, int& l2, int& c2) const {
    if (al < cl || (al == cl && ac <= cc)) {
        l1 = al; c1 = ac; l2 = cl; c2 = cc;
    } else {
        l1 = cl; c1 = cc; l2 = al; c2 = ac;
    }
}

std::u32string PmEdit::selText() const {
    if (!hasSel()) return U"";
    int l1, c1, l2, c2;
    selRange(l1, c1, l2, c2);
    if (l1 == l2) return L[l1].substr(c1, c2 - c1);
    std::u32string o = L[l1].substr(c1);
    for (int i = l1 + 1; i < l2; ++i) o += U"\n" + L[i];
    o += U"\n" + L[l2].substr(0, c2);
    return o;
}

void PmEdit::delSel() {
    if (!hasSel()) {
        al = -1;
        return;
    }
    int l1, c1, l2, c2;
    selRange(l1, c1, l2, c2);
    L[l1] = L[l1].substr(0, c1) + L[l2].substr(c2);
    L.erase(L.begin() + l1 + 1, L.begin() + l2 + 1);
    cl = l1;
    cc = c1;
    al = -1;
    changed = true;
}

void PmEdit::insert(const std::u32string& s) {
    if (readOnly) return;
    delSel();
    for (char32_t ch : s) {
        if (ch == U'\r') continue;
        if (ch == U'\n') {
            std::u32string rest = L[cl].substr(cc);
            L[cl].erase(cc);
            L.insert(L.begin() + cl + 1, rest);
            ++cl;
            cc = 0;
        } else if (ch == U'\t') {
            L[cl].insert((size_t)cc, U"    ");
            cc += 4;
        } else L[cl].insert((size_t)cc++, 1, ch);
    }
    changed = true;
    if (cols > 0) layout();
    ensureVisible();
}

void PmEdit::selectAll() {
    al = 0;
    ac = 0;
    cl = (int)L.size() - 1;
    cc = (int)L[cl].size();
}
void PmEdit::copy() {
    if (hasSel() && clipSet) clipSet(selText());
}
void PmEdit::cut() {
    if (readOnly || !hasSel()) return;
    copy();
    delSel();
}
void PmEdit::paste() {
    if (!readOnly && clipGet) insert(clipGet());
}

void PmEdit::moveTo(int line, int col, bool extend) {
    if (extend) {
        if (al < 0) {
            al = cl;
            ac = cc;
        }
    } else al = -1;
    cl = std::clamp(line, 0, (int)L.size() - 1);
    cc = std::clamp(col, 0, (int)L[cl].size());
    ensureVisible();
}

bool PmEdit::key(const Key& k) {
    if (rows.empty()) layout();
    bool sh = k.shift;
    int r = rowOf(cl, cc);
    auto toRow = [&](int nr) {
        nr = std::clamp(nr, 0, (int)rows.size() - 1);
        int off = cc - rows[r].start;
        const VRow& v = rows[nr];
        bool lastOfLine = nr + 1 >= (int)rows.size() || rows[nr + 1].line != v.line;
        int maxc = v.start + v.len - (lastOfLine ? 0 : 1);
        moveTo(v.line, std::min(v.start + off, std::max(v.start, maxc)), sh);
    };
    if (k.ctrl && !k.alt) {
        switch (k.vk) {
            case VK_HOME: moveTo(0, 0, sh); return true;
            case VK_END: moveTo((int)L.size() - 1, (int)L.back().size(), sh); return true;
            case VK_INSERT: case 'C': copy(); return true;
            case 'X': cut(); return true;
            case 'V': paste(); return true;
            case 'A': case VK_OEM_2: selectAll(); return true;
            case VK_LEFT: {
                int l = cl, c = cc;
                if (c == 0 && l > 0) {
                    --l;
                    c = (int)L[l].size();
                } else {
                    while (c > 0 && L[l][c - 1] == U' ') --c;
                    while (c > 0 && L[l][c - 1] != U' ') --c;
                }
                moveTo(l, c, sh);
                return true;
            }
            case VK_RIGHT: {
                int l = cl, c = cc;
                if (c >= (int)L[l].size() && l + 1 < (int)L.size()) {
                    ++l;
                    c = 0;
                } else {
                    while (c < (int)L[l].size() && L[l][c] != U' ') ++c;
                    while (c < (int)L[l].size() && L[l][c] == U' ') ++c;
                }
                moveTo(l, c, sh);
                return true;
            }
            default: return false;
        }
    }
    if (k.alt) return false;
    switch (k.vk) {
        case VK_LEFT:
            if (!sh && hasSel()) {
                int l1, c1, l2, c2;
                selRange(l1, c1, l2, c2);
                moveTo(l1, c1, false);
            } else if (cc > 0) moveTo(cl, cc - 1, sh);
            else if (cl > 0) moveTo(cl - 1, (int)L[cl - 1].size(), sh);
            return true;
        case VK_RIGHT:
            if (!sh && hasSel()) {
                int l1, c1, l2, c2;
                selRange(l1, c1, l2, c2);
                moveTo(l2, c2, false);
            } else if (cc < (int)L[cl].size()) moveTo(cl, cc + 1, sh);
            else if (cl + 1 < (int)L.size()) moveTo(cl + 1, 0, sh);
            return true;
        case VK_UP: toRow(r - 1); return true;
        case VK_DOWN: toRow(r + 1); return true;
        case VK_PRIOR: toRow(r - std::max(1, nrows - 1)); top = std::max(0, top - std::max(1, nrows - 1)); ensureVisible(); return true;
        case VK_NEXT: toRow(r + std::max(1, nrows - 1)); return true;
        case VK_HOME: moveTo(cl, rows[r].start, sh); return true;
        case VK_END: {
            const VRow& v = rows[r];
            bool lastOfLine = r + 1 >= (int)rows.size() || rows[r + 1].line != v.line;
            moveTo(cl, v.start + v.len - (lastOfLine ? 0 : 1), sh);
            return true;
        }
        case VK_INSERT:
            if (sh) paste();
            return true;
        case VK_DELETE:
            if (readOnly) return true;
            if (sh) {
                cut();
                return true;
            }
            if (hasSel()) delSel();
            else if (cc < (int)L[cl].size()) {
                L[cl].erase((size_t)cc, 1);
                changed = true;
            } else if (cl + 1 < (int)L.size()) {
                L[cl] += L[cl + 1];
                L.erase(L.begin() + cl + 1);
                changed = true;
            }
            al = -1;
            return true;
        case VK_BACK:
            if (readOnly) return true;
            if (hasSel()) delSel();
            else if (cc > 0) {
                L[cl].erase((size_t)--cc, 1);
                changed = true;
            } else if (cl > 0) {
                cc = (int)L[cl - 1].size();
                L[cl - 1] += L[cl];
                L.erase(L.begin() + cl);
                --cl;
                changed = true;
            }
            al = -1;
            layout();
            ensureVisible();
            return true;
        case VK_RETURN:
            if (!readOnly) insert(U"\n");
            return true;
        case VK_TAB:
            if (!readOnly && !k.ctrl) insert(U"\t");
            return !readOnly;
        default: return false;
    }
}

bool PmEdit::ch(char32_t c) {
    if (readOnly || c < 32 || c == 127) return false;
    insert(std::u32string(1, c));
    return true;
}

void PmEdit::mouse(int x, int y, MouseEv ev) {
    if (rows.empty()) return;
    int pad = (int)(lh / 4);
    int rr = top + std::max(0, (y - box.y - pad / 2)) / std::max(1, lh);
    rr = std::clamp(rr, 0, (int)rows.size() - 1);
    const VRow& v = rows[rr];
    int col = v.start + std::clamp((x - box.x - 4 + cw / 2) / std::max(1, cw), 0, v.len);
    if (ev == ME_DOWN) moveTo(v.line, col, false);
    else if (ev == ME_MOVE) moveTo(v.line, col, true);
    else if (ev == ME_DBL) {  // a word
        const std::u32string& s = L[v.line];
        int a = std::min(col, (int)s.size()), b = a;
        while (a > 0 && s[a - 1] != U' ') --a;
        while (b < (int)s.size() && s[b] != U' ') ++b;
        moveTo(v.line, a, false);
        moveTo(v.line, b, true);
    }
}

void PmEdit::wheel(int n) {
    top = std::clamp(top + n, 0, std::max(0, (int)rows.size() - nrows));
}
