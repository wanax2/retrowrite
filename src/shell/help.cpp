// help.cpp - RetroWrite help, the same in every look (an overlay):
//   Ctrl-Shift-F1 (or Ctrl-Shift-?)  opens it at the topic for the look in use; also plain F1 in a
//                                    look that has no F1 key of its own
// A topic per look (tools/help/*.txt -> helptext.cpp): what the program was, how it works in
// RetroWrite, its keys and its own help; "retrowrite" has the keys every look shares.
// In the window: Up/Down/PgUp/PgDn scroll, Tab the index (Enter opens a topic, letters jump),
// Backspace goes back, Esc closes.
#include <algorithm>
#include <string>
#include <vector>
#include "app.h"
#include "helptext.h"
#include "looks.h"
#include "util.h"

#ifndef VK_F1
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_UP 0x26
#define VK_DOWN 0x28
#define VK_F1 0x70
#define VK_OEM_2 0xBF
#endif

namespace {

const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHead = AT(YELLOW, BLUE), cKey = AT(WHITE, BLUE);
const uint8_t cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE), cTitle = AT(LIGHTCYAN, BLUE);

bool gOpen = false, gIndex = false;
int gTopic = 0, gTop = 0, gSel = 0, gIdxTop = 0;
int gLines = 0, gRows = 1;
std::vector<int> gBack;
std::vector<int> gOrder;  // the index: "retrowrite" first, then the looks in the picker's order

int topicOf(const std::string& key) {
    for (int i = 0; i < kHelpTextCount; ++i)
        if (key == kHelpTexts[i].key) return i;
    return -1;
}

// the topic for a look; the three Amber Pro looks share one
int topicForLook(int id) {
    const LookInfo* l = lookById(id);
    if (!l) return topicOf("retrowrite");
    if (l->family == LF_EXTERNAL) return topicOf("amipro");
    int t = topicOf(l->key);
    return t >= 0 ? t : topicOf("retrowrite");
}

void buildOrder() {
    if (!gOrder.empty()) return;
    std::vector<bool> used(kHelpTextCount, false);
    auto push = [&](int t) {
        if (t >= 0 && !used[t]) {
            used[t] = true;
            gOrder.push_back(t);
        }
    };
    push(topicOf("retrowrite"));
    for (const LookInfo& l : looks()) push(l.family == LF_EXTERNAL ? topicOf("amipro") : topicOf(l.key));
    for (int i = 0; i < kHelpTextCount; ++i) push(i);
}

void open(int topic) {
    buildOrder();
    gOpen = true;
    gIndex = false;
    gBack.clear();
    gTopic = topic >= 0 ? topic : 0;
    gTop = 0;
}

void show(int topic) {
    if (topic != gTopic) gBack.push_back(gTopic);
    gTopic = topic;
    gTop = 0;
    gIndex = false;
}

// the topic's text laid out to a width: (attribute, line)
std::vector<std::pair<uint8_t, std::u32string>> layout(int width) {
    std::vector<std::pair<uint8_t, std::u32string>> out;
    std::u32string body = fromUtf8(kHelpTexts[gTopic].body);
    bool keys = false;
    size_t a = 0;
    while (a <= body.size()) {
        size_t e = body.find(U'\n', a);
        std::u32string ln = body.substr(a, e == std::u32string::npos ? std::u32string::npos : e - a);
        if (ln.compare(0, 3, U"## ") == 0) {
            std::u32string h = ln.substr(3);
            keys = h == U"Keys";
            out.push_back({cHead, h});
        } else if (ln.empty()) {
            out.push_back({cText, U""});
        } else if (keys) {  // "keys  what it does": the keys bright, the rest indented on wrap
            size_t gap = ln.find(U"  ");
            std::u32string k = gap == std::u32string::npos ? U"" : ln.substr(0, gap);
            std::u32string rest = gap == std::u32string::npos ? ln : ln.substr(gap);
            std::u32string first = k + rest;
            if ((int)first.size() <= width) out.push_back({cKey, first});
            else {
                out.push_back({cKey, first.substr(0, width)});
                std::u32string more = first.substr(width);
                while (!more.empty()) {
                    out.push_back({cKey, U"    " + more.substr(0, width - 4)});
                    more = more.size() > (size_t)(width - 4) ? more.substr(width - 4) : U"";
                }
            }
        } else {  // a paragraph, wrapped at spaces
            std::u32string p = ln;
            while (!p.empty()) {
                size_t fit = p.size();
                if ((int)fit > width) {
                    size_t sp = p.rfind(U' ', width);
                    fit = sp == std::u32string::npos || sp == 0 ? width : sp;
                }
                out.push_back({cText, p.substr(0, fit)});
                p = p.substr(fit);
                while (!p.empty() && p[0] == U' ') p.erase(0, 1);
            }
        }
        if (e == std::u32string::npos) break;
        a = e + 1;
    }
    return out;
}

bool hActive() { return gOpen; }

void hDraw(Screen& s) {
    if (!gOpen) return;
    int w = std::min(s.w - 4, 80), h = std::max(10, s.h - 4);
    int x = (s.w - w) / 2, y = (s.h - h) / 2;
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    s.shadow(x, y, w, h);
    std::u32string t = gIndex ? U" RetroWrite Help - Index " : U" RetroWrite Help ";
    s.text(x + (w - (int)t.size()) / 2, y, t, cFrame);
    std::u32string foot = gIndex ? U" Enter: open   letter: jump   Esc: back to the topic "
                                 : U" PgUp/PgDn: scroll   Tab: index   Backspace: back   Esc: close ";
    s.text(x + (w - (int)foot.size()) / 2, y + h - 1, foot, cFrame);
    int ix = x + 2, iw = w - 4, iy = y + 1, ih = h - 2;
    if (gIndex) {
        int n = (int)gOrder.size();
        gSel = std::clamp(gSel, 0, n - 1);
        if (gSel < gIdxTop) gIdxTop = gSel;
        if (gSel >= gIdxTop + ih) gIdxTop = gSel - ih + 1;
        for (int r = 0; r < ih && gIdxTop + r < n; ++r) {
            int ti = gOrder[gIdxTop + r];
            bool sel = gIdxTop + r == gSel;
            if (sel) s.fill(ix - 1, iy + r, iw + 2, 1, U' ', cHi);
            std::u32string name = fromUtf8(kHelpTexts[ti].title);
            s.text(ix, iy + r, name, sel ? cHi : ti == topicForLook(gApp->set.theme) ? cHead : cText, iw);
        }
        return;
    }
    // the title, then the topic
    std::u32string title = fromUtf8(kHelpTexts[gTopic].title);
    s.text(ix, iy, title, cTitle, iw);
    s.fill(ix, iy + 1, std::min(iw, (int)title.size()), 1, 0x2500, cTitle);
    auto L = layout(iw);
    gLines = (int)L.size();
    gRows = std::max(1, ih - 3);
    gTop = std::clamp(gTop, 0, std::max(0, gLines - gRows));
    for (int r = 0; r < gRows && gTop + r < gLines; ++r) s.text(ix, iy + 3 + r, L[gTop + r].second, L[gTop + r].first, iw);
    if (gLines > gRows) {  // a scroll position
        int pos = gRows > 1 ? (iy + 3) + (gRows - 1) * gTop / std::max(1, gLines - gRows) : iy + 3;
        for (int r = 0; r < gRows; ++r) s.put(x + w - 1, iy + 3 + r, 0x2591, cDim);
        s.put(x + w - 1, pos, 0x2588, cFrame);
    }
}

bool isHelpKey(const Key& k) {
    return k.ctrl && k.shift && !k.alt && (k.vk == VK_F1 || k.vk == VK_OEM_2);
}

int hKey(const Key& k) {
    if (!gOpen) {
        if (isHelpKey(k)) {
            open(topicForLook(gApp->set.theme));
            return 1;
        }
        // plain F1 in a look that had no F1 of its own
        if (k.vk == VK_F1 && !k.ctrl && !k.shift && !k.alt && gApp->theme && gApp->theme->idle()) {
            int t = topicForLook(gApp->set.theme);
            if (t >= 0 && !kHelpTexts[t].f1) {
                open(t);
                return 1;
            }
        }
        return 0;
    }
    if (isHelpKey(k)) {
        gOpen = false;
        return 1;
    }
    if (gIndex) {
        int n = (int)gOrder.size();
        switch (k.vk) {
            case VK_UP: gSel = std::max(0, gSel - 1); break;
            case VK_DOWN: gSel = std::min(n - 1, gSel + 1); break;
            case VK_PRIOR: gSel = std::max(0, gSel - 10); break;
            case VK_NEXT: gSel = std::min(n - 1, gSel + 10); break;
            case VK_HOME: gSel = 0; break;
            case VK_END: gSel = n - 1; break;
            case VK_RETURN: show(gOrder[gSel]); break;
            case VK_ESCAPE: case VK_TAB: case VK_BACK: gIndex = false; break;
            default: return 2;  // letters come to hChar
        }
        return 1;
    }
    switch (k.vk) {
        case VK_UP: gTop = std::max(0, gTop - 1); break;
        case VK_DOWN: gTop = std::min(std::max(0, gLines - gRows), gTop + 1); break;
        case VK_PRIOR: gTop = std::max(0, gTop - std::max(1, gRows - 1)); break;
        case VK_NEXT: gTop = std::min(std::max(0, gLines - gRows), gTop + std::max(1, gRows - 1)); break;
        case VK_HOME: gTop = 0; break;
        case VK_END: gTop = std::max(0, gLines - gRows); break;
        case VK_TAB:
            gIndex = true;
            for (int i = 0; i < (int)gOrder.size(); ++i)
                if (gOrder[i] == gTopic) gSel = i;
            break;
        case VK_BACK:
            if (!gBack.empty()) {
                gTopic = gBack.back();
                gBack.pop_back();
                gTop = 0;
            }
            break;
        case VK_ESCAPE: case VK_F1: gOpen = false; break;
        default: return 2;
    }
    return 1;
}

bool hChar(char32_t c) {
    if (!gOpen) return false;
    if (gIndex && c > U' ') {  // a letter jumps to the next topic starting with it
        char32_t u = c >= U'a' && c <= U'z' ? c - 32 : c;
        int n = (int)gOrder.size();
        for (int q = 1; q <= n; ++q) {
            int i = (gSel + q) % n;
            std::u32string t = fromUtf8(kHelpTexts[gOrder[i]].title);
            char32_t f = t.empty() ? 0 : (t[0] >= U'a' && t[0] <= U'z' ? t[0] - 32 : t[0]);
            if (f == u) {
                gSel = i;
                break;
            }
        }
    } else if (!gIndex && (c == U'i' || c == U'I')) {
        gIndex = true;
        for (int i = 0; i < (int)gOrder.size(); ++i)
            if (gOrder[i] == gTopic) gSel = i;
    }
    return true;
}

OverlayReg gReg({hActive, hKey, hChar, hDraw});

void openHelpAt(int look) { open(topicForLook(look)); }

}  // namespace

void App::openHelp() { openHelpAt(set.theme); }
