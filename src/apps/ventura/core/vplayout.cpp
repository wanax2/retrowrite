// vplayout.cpp - setting the type: the main article through the base-page columns, page after
// page, around the frames on them; frame articles inside their frames.
#include <algorithm>
#include <cmath>
#include <functional>
#include "util.h"
#include "vp.h"

namespace vp {

bool FontKey::operator<(const FontKey& o) const {
    if (face != o.face) return face < o.face;
    if (size != o.size) return size < o.size;
    if (bold != o.bold) return bold < o.bold;
    return italic < o.italic;
}
double MeasureCache::width(const FontKey& f, const std::u32string& s) {
    if (s.empty()) return 0;
    auto& m = w[f];
    auto it = m.find(s);
    if (it != m.end()) return it->second;
    double v = M.width(f, s);
    if (m.size() < 200000) m[s] = v;
    return v;
}
double MeasureCache::ascent(const FontKey& f) { return M.ascent(f); }

std::vector<std::pair<double, double>> columnsOf(const StyleSheet& s) {
    std::vector<std::pair<double, double>> c;
    int n = std::max(1, s.columns);
    double inner = s.pageW - s.marginL - s.marginR;
    double w = (inner - s.gutter * (n - 1)) / n;
    if (w < 18) w = 18;
    for (int i = 0; i < n; ++i) c.push_back({s.marginL + i * (w + s.gutter), w});
    return c;
}

std::u32string pageNumberText(const std::string& tmpl, int page) {
    std::u32string t = fromUtf8(tmpl), out;
    std::u32string key = U"[P#]";
    for (size_t i = 0; i < t.size();) {
        if (t.compare(i, key.size(), key) == 0) {
            out += itou(page);
            i += key.size();
        } else out += t[i++];
    }
    return out;
}

namespace {

struct Rect {
    double x, y, w, h;
};
struct Seg {          // a piece of a word in one style
    int a, b;         // characters
    FontKey font;
    bool underline;
    double w;
};
struct Word {
    int a = 0, b = 0;        // the word's characters
    int end = 0;             // after its trailing spaces
    std::vector<Seg> segs;
    double w = 0, space = 0; // widths of the word and of its trailing spaces
};

FontKey keyFor(const Tag& t, const Run& r) {
    FontKey k;
    k.face = t.face;
    k.size = t.size;
    k.bold = t.bold || r.bold;
    k.italic = t.italic || r.italic;
    return k;
}

class Setter {
public:
    Setter(const Chapter& c, MeasureCache& m, Layout& L, int maxPages) : C(c), M(m), L(L), maxPages(maxPages) {}

    // where text may go: a sequence of rectangles, asked for one by one
    struct Flow {
        bool base = true;     // the base page's columns (adds pages) or a frame (one rectangle)
        int frame = -1;
        int page = 0, col = 0;
        Rect r{};             // the current rectangle
    };

    void page(int p) {
        while ((int)L.pages.size() <= p) L.pages.emplace_back();
    }
    std::vector<Rect> exclusions(int pg, int self) {
        std::vector<Rect> ex;
        for (int i = 0; i < (int)C.frames.size(); ++i) {
            const Frame& f = C.frames[i];
            if (i == self || f.page != pg || !f.runaround) continue;
            ex.push_back({f.x - 6, f.y - 6, f.w + 12, f.h + 12});
        }
        return ex;
    }
    bool nextRect(Flow& fl) {
        if (!fl.base) return false;
        auto cols = columnsOf(C.sty);
        if (fl.col + 1 < (int)cols.size()) ++fl.col;
        else {
            if (fl.page + 1 >= maxPages) return false;
            ++fl.page;
            fl.col = 0;
        }
        setRect(fl);
        return true;
    }
    void setRect(Flow& fl) {
        auto cols = columnsOf(C.sty);
        const StyleSheet& s = C.sty;
        fl.r = {cols[fl.col].first, s.marginT, cols[fl.col].second, s.pageH - s.marginT - s.marginB};
        page(fl.page);
    }

    std::vector<Word> words(const Para& p, const Tag& t) {
        std::vector<Word> out;
        // style of each character
        std::u32string text;
        std::vector<const Run*> st;
        for (auto& r : p.runs)
            for (char32_t c : r.text) {
                text += c;
                st.push_back(&r);
            }
        Run plain;
        int n = (int)text.size(), i = 0;
        while (i < n) {
            Word w;
            w.a = i;
            while (i < n && text[i] != U' ' && text[i] != U'\t') ++i;
            w.b = i;
            int s0 = i;
            while (i < n && (text[i] == U' ' || text[i] == U'\t')) ++i;
            w.end = i;
            for (int k = w.a; k < w.b;) {
                int e = k;
                while (e < w.b && st[e]->sameStyle(*st[k])) ++e;
                Seg sg;
                sg.a = k;
                sg.b = e;
                sg.font = keyFor(t, *st[k]);
                sg.underline = t.underline || st[k]->underline;
                sg.w = M.width(sg.font, text.substr(k, e - k));
                w.w += sg.w;
                w.segs.push_back(sg);
                k = e;
            }
            if (w.end > s0) {
                FontKey f = keyFor(t, *st[s0]);
                w.space = M.width(f, U" ") * (w.end - s0);
            }
            out.push_back(w);
        }
        ptext = text;
        pstyle = st;
        return out;
    }

    // a word too long for any line: split it to fit `room`
    int fitChars(const Word& w, double room) {
        double x = 0;
        for (auto& sg : w.segs)
            for (int k = sg.a; k < sg.b; ++k) {
                double cw = M.width(sg.font, ptext.substr(k, 1));
                if (x + cw > room && k > w.a) return k;
                x += cw;
            }
        return w.b;
    }

    // sets one article into a flow; returns false if it ran out of room
    bool article(int ai, Flow& fl) {
        const Article& A = C.articles[ai];
        bool atTop = true;
        double y = fl.r.y;
        for (int pi = 0; pi < (int)A.paras.size(); ++pi) {
            const Para& p = A.paras[pi];
            const Tag& t = C.sty.tag(p.tag);
            double lh = t.lineHeight();
            if (t.pageBreak && fl.base && !(atTop && fl.col == 0)) {
                if (fl.page + 1 >= maxPages) return false;
                ++fl.page;
                fl.col = 0;
                setRect(fl);
                y = fl.r.y;
                atTop = true;
            }
            if (!atTop) y += t.above;
            if (t.ruleAbove) {
                if (y + 4 > fl.r.y + fl.r.h) {
                    if (!nextRect(fl)) return false;
                    y = fl.r.y;
                }
                L.pages[fl.page].rules.push_back({fl.r.x + t.left, fl.r.x + fl.r.w - t.right, y + 1});
                y += 4;
            }
            std::vector<Word> ws = words(p, t);
            FontKey base = keyFor(t, Run());
            double asc = M.ascent(base);
            double baseline = asc + std::max(0.0, lh - t.size * 1.2) / 2;
            size_t wi = 0;
            bool first = true;
            int charPos = 0;
            int plen = (int)ptext.size();
            Word split;          // the rest of a word that was split
            bool haveSplit = false;
            do {
                // find room for a line
                double lx = 0, rx = 0;
                for (int guard = 0;; ++guard) {
                    if (guard > 10000) return false;
                    if (y + lh > fl.r.y + fl.r.h + 0.01) {
                        if (!nextRect(fl)) {
                            if (!fl.base) L.overflow.push_back(fl.frame);
                            return false;
                        }
                        y = fl.r.y;
                    }
                    double x0 = fl.r.x + t.left + (first ? std::max(0.0, t.indent) : 0);
                    double x1 = fl.r.x + fl.r.w - t.right;
                    if (first && t.indent < 0) x0 = fl.r.x + t.left;   // hanging: the text starts at the left indent
                    lx = x0;
                    rx = x1;
                    // the widest gap the frames leave
                    std::vector<std::pair<double, double>> free = {{x0, x1}};
                    double lowest = -1;
                    for (const Rect& e : exclusions(fl.page, fl.frame)) {
                        if (e.y >= y + lh || e.y + e.h <= y) continue;
                        std::vector<std::pair<double, double>> next;
                        for (auto& f : free) {
                            if (e.x >= f.second || e.x + e.w <= f.first) {
                                next.push_back(f);
                                continue;
                            }
                            if (e.x > f.first) next.push_back({f.first, e.x});
                            if (e.x + e.w < f.second) next.push_back({e.x + e.w, f.second});
                        }
                        free = next;
                        lowest = lowest < 0 ? e.y + e.h : std::min(lowest, e.y + e.h);
                    }
                    double best = -1;
                    for (auto& f : free)
                        if (f.second - f.first > best) {
                            best = f.second - f.first;
                            lx = f.first;
                            rx = f.second;
                        }
                    double need = std::min(36.0, (x1 - x0) / 3);
                    if (best >= need) break;
                    y = lowest > y ? lowest : y + 1;
                }
                // fill it
                Line ln;
                ln.article = ai;
                ln.para = pi;
                ln.x = lx;
                ln.y = y;
                ln.w = rx - lx;
                ln.height = lh;
                ln.baseline = baseline;
                ln.first = first;
                ln.frame = fl.frame;
                ln.a = charPos;
                double room = rx - lx, used = 0;
                std::vector<Word> taken;
                while (true) {
                    Word w;
                    bool fromSplit = haveSplit;
                    if (haveSplit) w = split;
                    else if (wi < ws.size()) w = ws[wi];
                    else break;
                    double add = (taken.empty() ? 0 : taken.back().space) + w.w;
                    if (!taken.empty() && used + add > room) break;
                    if (taken.empty() && w.w > room) {
                        // break the word inside
                        int k = fitChars(w, room);
                        if (k < w.b) {
                            Word head = w, tail = w;
                            head.b = head.end = k;
                            head.space = 0;
                            head.segs.clear();
                            head.w = 0;
                            tail.a = k;
                            tail.segs.clear();
                            tail.w = 0;
                            for (auto& sg : w.segs) {
                                if (sg.a < k) {
                                    Seg h = sg;
                                    h.b = std::min(sg.b, k);
                                    h.w = M.width(h.font, ptext.substr(h.a, h.b - h.a));
                                    head.segs.push_back(h);
                                    head.w += h.w;
                                }
                                if (sg.b > k) {
                                    Seg tl = sg;
                                    tl.a = std::max(sg.a, k);
                                    tl.w = M.width(tl.font, ptext.substr(tl.a, tl.b - tl.a));
                                    tail.segs.push_back(tl);
                                    tail.w += tl.w;
                                }
                            }
                            taken.push_back(head);
                            used += head.w;
                            split = tail;
                            haveSplit = true;
                            if (!fromSplit) ++wi;
                            break;
                        }
                    }
                    taken.push_back(w);
                    used += add;
                    if (fromSplit) haveSplit = false;
                    else ++wi;
                }
                bool lastLine = !haveSplit && wi >= ws.size();
                ln.last = lastLine;
                ln.b = lastLine ? plen : (taken.empty() ? charPos : taken.back().end);
                if (!taken.empty() && haveSplit) ln.b = taken.back().b;
                // place the words
                double extra = room - used, gap = 0, x = lx;
                int al = t.align;
                if (al == VA_JUSTIFY && (lastLine || taken.size() < 2)) al = VA_LEFT;
                if (al == VA_CENTER) x += extra / 2;
                else if (al == VA_RIGHT) x += extra;
                else if (al == VA_JUSTIFY) gap = extra / (double)(taken.size() - 1);
                if (first && t.bullet) {
                    Piece b;
                    b.text = U"•";
                    b.font = base;
                    b.x = t.indent < 0 ? lx + t.indent : lx;
                    b.a = b.b = 0;
                    ln.pieces.push_back(b);
                    if (t.indent >= 0) x += M.width(base, U"• ");
                }
                for (size_t k = 0; k < taken.size(); ++k) {
                    double wx = x;
                    for (auto& sg : taken[k].segs) {
                        Piece pc;
                        pc.x = wx;
                        pc.text = ptext.substr(sg.a, sg.b - sg.a);
                        pc.font = sg.font;
                        pc.underline = sg.underline;
                        pc.a = sg.a;
                        pc.b = sg.b;
                        ln.pieces.push_back(pc);
                        wx += sg.w;
                    }
                    x = wx + taken[k].space + gap;
                }
                L.pages[fl.page].lines.push_back(ln);
                charPos = ln.b;
                y += lh;
                first = false;
                if (lastLine) break;
            } while (true);
            y += t.below;
            if (t.ruleBelow) {
                L.pages[fl.page].rules.push_back({fl.r.x + t.left, fl.r.x + fl.r.w - t.right, y - t.below / 2});
                y += 4;
            }
            atTop = false;
        }
        return true;
    }

private:
    const Chapter& C;
    MeasureCache& M;
    Layout& L;
    int maxPages;
    std::u32string ptext;
    std::vector<const Run*> pstyle;
};

}  // namespace

Layout layout(const Chapter& c, MeasureCache& mc, int maxPages) {
    Layout L;
    Setter S(c, mc, L, maxPages);
    S.page(0);
    int lastPage = 0;
    for (auto& f : c.frames) lastPage = std::max(lastPage, f.page);
    for (auto& g : c.graphics) lastPage = std::max(lastPage, g.page);
    S.page(std::min(lastPage, maxPages - 1));
    int mi = c.main.empty() ? -1 : c.articleIndex(c.main);
    if (mi >= 0) {
        Setter::Flow fl;
        fl.base = true;
        S.setRect(fl);
        S.article(mi, fl);
    }
    for (int i = 0; i < (int)c.frames.size(); ++i) {
        const Frame& f = c.frames[i];
        int ai = f.article.empty() ? -1 : c.articleIndex(f.article);
        if (ai < 0 || ai == mi || f.page >= maxPages) continue;
        Setter::Flow fl;
        fl.base = false;
        fl.frame = i;
        fl.page = f.page;
        S.page(f.page);
        fl.r = {f.x + f.pad, f.y + f.pad, std::max(1.0, f.w - 2 * f.pad), std::max(1.0, f.h - 2 * f.pad)};
        S.article(ai, fl);
    }
    for (int p = 0; p < (int)L.pages.size(); ++p) {
        for (int k = 0; k < 3; ++k) {
            if (c.headers) L.pages[p].header[k] = pageNumberText(c.header[k], c.firstPage + p);
            if (c.footers) L.pages[p].footer[k] = pageNumberText(c.footer[k], c.firstPage + p);
        }
    }
    return L;
}

double xOf(const Line& l, int off, MeasureCache& mc) {
    const Piece* prev = nullptr;
    for (const Piece& p : l.pieces) {
        if (p.a == p.b) continue;   // the bullet
        if (off < p.a) {
            if (!prev) return p.x;
            double pe = prev->x + mc.width(prev->font, prev->text);
            double f = (double)(off - prev->b) / std::max(1, p.a - prev->b);
            return pe + f * (p.x - pe);
        }
        if (off <= p.b) return p.x + mc.width(p.font, p.text.substr(0, off - p.a));
        prev = &p;
    }
    if (!prev) return l.x;
    double pe = prev->x + mc.width(prev->font, prev->text);
    return pe + (off - prev->b) * mc.width(prev->font, U" ");
}
int offsetAt(const Line& l, double x, MeasureCache& mc) {
    int best = l.a;
    double bestD = 1e18;
    for (int off = l.a; off <= l.b; ++off) {
        double d = std::fabs(xOf(l, off, mc) - x);
        if (d < bestD) {
            bestD = d;
            best = off;
        }
    }
    // the end of a line that wraps is the start of the next one: stay on this line
    if (!l.last && best == l.b && l.b > l.a) best = l.b - 1 >= l.a ? l.b - 1 : l.b;
    return best;
}

}  // namespace vp
