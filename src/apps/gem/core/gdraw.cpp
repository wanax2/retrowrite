// gdraw.cpp - GEM Draw's objects, their drawing and their files (see gdraw.h)
#include "gdraw.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gdraw {

namespace {

const double PI = 3.14159265358979;

std::vector<std::u32string> lines(const std::u32string& s) {
    std::vector<std::u32string> v;
    size_t a = 0;
    for (;;) {
        size_t b = s.find(U'\n', a);
        v.push_back(s.substr(a, b == std::u32string::npos ? std::u32string::npos : b - a));
        if (b == std::u32string::npos) break;
        a = b + 1;
    }
    return v;
}
int textAdvance(int style) { return (style & gpaint::ST_BOLD) ? 9 : 8; }

double segDist(double px, double py, double x0, double y0, double x1, double y1) {
    double dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? std::clamp(((px - x0) * dx + (py - y0) * dy) / l2, 0.0, 1.0) : 0;
    double qx = x0 + t * dx - px, qy = y0 + t * dy - py;
    return std::sqrt(qx * qx + qy * qy);
}
Box norm(Pt a, Pt b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)}; }

// the outline of a box shape as a closed polygon (for dashed lines and hit testing)
std::vector<Pt> outline(const Obj& o) {
    Box b = norm(o.p[0], o.p[1]);
    std::vector<Pt> v;
    if (o.kind == K_RECT) {
        v = {{b.x0, b.y0}, {b.x1, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}, {b.x0, b.y0}};
    } else if (o.kind == K_OVAL) {
        double cx = (b.x0 + b.x1) / 2.0, cy = (b.y0 + b.y1) / 2.0, rx = (b.x1 - b.x0) / 2.0, ry = (b.y1 - b.y0) / 2.0;
        for (int i = 0; i <= 72; ++i) {
            double a = i * 2 * PI / 72;
            v.push_back({(int)std::lround(cx + rx * std::cos(a)), (int)std::lround(cy + ry * std::sin(a))});
        }
    } else {  // a rounded rectangle: quarter circles of radius r in the corners
        int r = std::min({8, (b.x1 - b.x0) / 2, (b.y1 - b.y0) / 2});
        struct C { int cx, cy; double a0; } cs[4] = {{b.x1 - r, b.y0 + r, -PI / 2}, {b.x1 - r, b.y1 - r, 0}, {b.x0 + r, b.y1 - r, PI / 2},
                                                      {b.x0 + r, b.y0 + r, PI}};
        for (auto& c : cs)
            for (int i = 0; i <= 6; ++i) {
                double a = c.a0 + i * (PI / 2) / 6;
                v.push_back({(int)std::lround(c.cx + r * std::cos(a)), (int)std::lround(c.cy + r * std::sin(a))});
            }
        v.push_back(v.front());
    }
    return v;
}

// a line of width w in a dash style: the pen is dabbed along it while the pattern is "on"
void dashLine(gpaint::Bitmap& b, int x0, int y0, int x1, int y1, int w, int dash, int& phase) {
    if (dash == D_SOLID) {
        gpaint::line(b, x0, y0, x1, y1, w, gpaint::PAT_BLACK);
        return;
    }
    static const int pats[D_COUNT][4] = {{1, 0, 0, 0}, {12, 6, 0, 0}, {2, 4, 0, 0}, {12, 4, 2, 4}};
    const int* pt = pats[dash];
    int s = std::max(1, w);
    int len = 0;
    for (int i = 0; i < 4; ++i) len += pt[i] * s;
    int dx = std::abs(x1 - x0), dy = std::abs(y1 - y0), n = std::max(dx, dy);
    for (int i = 0; i <= n; ++i) {
        int x = n ? x0 + (x1 - x0) * i / n : x0, y = n ? y0 + (y1 - y0) * i / n : y0;
        int q = phase % len, on = 0, acc = 0;
        for (int k = 0; k < 4; ++k) {
            acc += pt[k] * s;
            if (q < acc) {
                on = k % 2 == 0;
                break;
            }
        }
        if (on) gpaint::dab(b, x, y, w, gpaint::PAT_BLACK);
        if (i < n) ++phase;
    }
}
void polyLine(gpaint::Bitmap& b, const std::vector<Pt>& v, int w, int dash) {
    int phase = 0;
    for (size_t i = 1; i < v.size(); ++i) dashLine(b, v[i - 1].x, v[i - 1].y, v[i].x, v[i].y, w, dash, phase);
}
void arrowHead(gpaint::Bitmap& b, Pt tip, Pt from, int w) {
    double ang = std::atan2((double)tip.y - from.y, (double)tip.x - from.x), L = 8 + 2 * w;
    for (double s : {-1.0, 1.0}) {
        double a = ang + PI + s * 0.45;
        gpaint::line(b, tip.x, tip.y, (int)std::lround(tip.x + L * std::cos(a)), (int)std::lround(tip.y + L * std::sin(a)), w,
                     gpaint::PAT_BLACK);
    }
}

// ---------------------------------------------------------------- metafile words
struct Out {
    std::vector<uint16_t> w;
    void rec(int op, const std::vector<int>& pts, const std::vector<int>& ints, int sub = 0) {
        w.push_back((uint16_t)op);
        w.push_back((uint16_t)(pts.size() / 2));
        w.push_back((uint16_t)ints.size());
        w.push_back((uint16_t)sub);
        for (int v : pts) w.push_back((uint16_t)(int16_t)v);
        for (int v : ints) w.push_back((uint16_t)(int16_t)v);
    }
};
const int kLineType[D_COUNT] = {1, 2, 3, 4};  // GEM: 1 solid, 2 long dash, 3 dot, 4 dash-dot
const int kFont = 12;                         // the system font's ascent: v_gtext places the baseline

}  // namespace

// ---------------------------------------------------------------- geometry
Box bbox(const Obj& o) {
    Box b;
    if (o.p.empty()) return b;
    if (o.kind == K_TEXT) {
        auto ls = lines(o.text);
        size_t n = 1;
        for (auto& l : ls) n = std::max(n, l.size());
        b = {o.p[0].x, o.p[0].y, o.p[0].x + (int)n * textAdvance(o.style) - 1, o.p[0].y + 16 * (int)ls.size() - 1};
        return b;
    }
    b = {o.p[0].x, o.p[0].y, o.p[0].x, o.p[0].y};
    for (const Pt& q : o.p) {
        b.x0 = std::min(b.x0, q.x);
        b.y0 = std::min(b.y0, q.y);
        b.x1 = std::max(b.x1, q.x);
        b.y1 = std::max(b.y1, q.y);
    }
    int h = o.width / 2;
    b.x0 -= h;
    b.y0 -= h;
    b.x1 += h;
    b.y1 += h;
    return b;
}
Box bbox(const Drawing& d, const std::vector<int>& which) {
    Box r;
    bool first = true;
    for (int i : which) {
        if (i < 0 || i >= (int)d.objs.size()) continue;
        Box b = bbox(d.objs[i]);
        if (first) r = b;
        else r = {std::min(r.x0, b.x0), std::min(r.y0, b.y0), std::max(r.x1, b.x1), std::max(r.y1, b.y1)};
        first = false;
    }
    return r;
}
bool hit(const Obj& o, int x, int y, int tol) {
    if (o.p.empty()) return false;
    double t = tol + o.width / 2.0;
    switch (o.kind) {
        case K_LINE:
        case K_POLY:
            for (size_t i = 1; i < o.p.size(); ++i)
                if (segDist(x, y, o.p[i - 1].x, o.p[i - 1].y, o.p[i].x, o.p[i].y) <= t) return true;
            return false;
        case K_TEXT: {
            Box b = bbox(o);
            return x >= b.x0 - tol && x <= b.x1 + tol && y >= b.y0 - tol && y <= b.y1 + tol;
        }
        default: {
            if (o.p.size() < 2) return false;
            Box b = norm(o.p[0], o.p[1]);
            if (o.filled) {
                if (o.kind == K_OVAL) {
                    double cx = (b.x0 + b.x1) / 2.0, cy = (b.y0 + b.y1) / 2.0, rx = std::max(1.0, (b.x1 - b.x0) / 2.0 + tol),
                           ry = std::max(1.0, (b.y1 - b.y0) / 2.0 + tol);
                    double u = (x - cx) / rx, v = (y - cy) / ry;
                    if (u * u + v * v <= 1) return true;
                } else if (x >= b.x0 - tol && x <= b.x1 + tol && y >= b.y0 - tol && y <= b.y1 + tol)
                    return true;
            }
            auto v = outline(o);
            for (size_t i = 1; i < v.size(); ++i)
                if (segDist(x, y, v[i - 1].x, v[i - 1].y, v[i].x, v[i].y) <= t) return true;
            return false;
        }
    }
}
int hitTop(const Drawing& d, int x, int y, int tol) {
    for (int i = (int)d.objs.size() - 1; i >= 0; --i)
        if (hit(d.objs[i], x, y, tol)) return i;
    return -1;
}
void move(Obj& o, int dx, int dy) {
    for (Pt& q : o.p) {
        q.x += dx;
        q.y += dy;
    }
}
void scaleTo(Obj& o, const Box& f, const Box& t) {
    if (o.kind == K_TEXT) {  // text keeps its size: it moves with the box's corner
        for (Pt& q : o.p) {
            q.x += t.x0 - f.x0;
            q.y += t.y0 - f.y0;
        }
        return;
    }
    double sx = f.x1 > f.x0 ? (double)(t.x1 - t.x0) / (f.x1 - f.x0) : 1, sy = f.y1 > f.y0 ? (double)(t.y1 - t.y0) / (f.y1 - f.y0) : 1;
    for (Pt& q : o.p) {
        q.x = t.x0 + (int)std::lround((q.x - f.x0) * sx);
        q.y = t.y0 + (int)std::lround((q.y - f.y0) * sy);
    }
}

// ---------------------------------------------------------------- drawing
void render(const Obj& o, gpaint::Bitmap& b) {
    if (o.p.empty()) return;
    int w = std::max(1, o.width);
    switch (o.kind) {
        case K_LINE:
        case K_POLY:
            if (o.p.size() < 2) return;
            polyLine(b, o.p, w, o.dash);
            if (o.ends & E_START) arrowHead(b, o.p[0], o.p[1], w);
            if (o.ends & E_END) arrowHead(b, o.p.back(), o.p[o.p.size() - 2], w);
            return;
        case K_TEXT: {
            int y = o.p[0].y;
            for (auto& l : lines(o.text)) {
                gpaint::text(b, o.p[0].x, y, l, o.style);
                y += 16;
            }
            return;
        }
        default: {
            if (o.p.size() < 2) return;
            Box bx = norm(o.p[0], o.p[1]);
            if (o.filled) {
                if (o.kind == K_RECT) gpaint::rect(b, bx.x0, bx.y0, bx.x1, bx.y1, 1, gpaint::PAT_BLACK, o.fill, false, true);
                else if (o.kind == K_RRECT) gpaint::roundRect(b, bx.x0, bx.y0, bx.x1, bx.y1, 1, gpaint::PAT_BLACK, o.fill, false, true);
                else gpaint::oval(b, bx.x0, bx.y0, bx.x1, bx.y1, 1, gpaint::PAT_BLACK, o.fill, false, true);
            }
            if (o.dash == D_SOLID && o.kind == K_RECT) gpaint::rect(b, bx.x0, bx.y0, bx.x1, bx.y1, w, gpaint::PAT_BLACK, 0, true, false);
            else if (o.dash == D_SOLID && o.kind == K_OVAL) gpaint::oval(b, bx.x0, bx.y0, bx.x1, bx.y1, w, gpaint::PAT_BLACK, 0, true, false);
            else polyLine(b, outline(o), w, o.dash);
            return;
        }
    }
}
void render(const Drawing& d, gpaint::Bitmap& b) {
    if (b.w != d.w || b.h != d.h) b.resize(d.w, d.h);
    else b.clear();
    for (const Obj& o : d.objs) render(o, b);
}

// ---------------------------------------------------------------- GEM metafiles
std::string saveGEM(const Drawing& d) {
    Out m;
    Box ext = {0, 0, d.w - 1, d.h - 1};
    if (!d.objs.empty()) {
        std::vector<int> all;
        for (int i = 0; i < (int)d.objs.size(); ++i) all.push_back(i);
        ext = bbox(d, all);
    }
    // the header: 24 words
    std::vector<uint16_t> h = {0xFFFF, 24, 101, 2, (uint16_t)ext.x0, (uint16_t)ext.y0, (uint16_t)ext.x1, (uint16_t)ext.y1,
                               (uint16_t)(d.w * 254 / 80), (uint16_t)(d.h * 254 / 80),  // the page in 1/10 mm (80 pixels an inch)
                               0, 0, (uint16_t)(d.w - 1), (uint16_t)(d.h - 1), 0};
    h.resize(24, 0);
    m.w = h;
    for (const Obj& o : d.objs) {
        if (o.p.empty()) continue;
        if (o.kind == K_TEXT) {
            m.rec(106, {}, {o.style & 7});  // vst_effects: GEM's bits are 1 bold, 4 italic, 8 underline
            std::vector<int> chars;
            for (char32_t c : o.text) chars.push_back((int)(c > 0x7FFF ? '?' : c));
            m.rec(8, {o.p[0].x, o.p[0].y + kFont}, chars);
            continue;
        }
        m.rec(16, {o.width, 0}, {});              // vsl_width
        m.rec(15, {}, {kLineType[o.dash]});       // vsl_type
        if (o.kind == K_LINE || o.kind == K_POLY) {
            m.rec(108, {}, {(o.ends & E_START) ? 1 : 0, (o.ends & E_END) ? 1 : 0});  // vsl_ends: 1 = arrow
            std::vector<int> pts;
            for (const Pt& q : o.p) {
                pts.push_back(q.x);
                pts.push_back(q.y);
            }
            m.rec(6, pts, {});                    // v_pline
            continue;
        }
        bool solid = o.fill == gpaint::PAT_BLACK;
        m.rec(23, {}, {o.filled ? (solid ? 1 : 2) : 0});  // vsf_interior: hollow, solid, pattern
        if (o.filled && !solid) m.rec(24, {}, {o.fill});  // vsf_style
        Box b = norm(o.p[0], o.p[1]);
        if (o.kind == K_RECT) m.rec(11, {b.x0, b.y0, b.x1, b.y1}, {}, 1);                         // v_bar
        else if (o.kind == K_RRECT) m.rec(11, {b.x0, b.y0, b.x1, b.y1}, {}, o.filled ? 9 : 8);   // v_rfbox / v_rbox
        else m.rec(11, {(b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, (b.x1 - b.x0) / 2, (b.y1 - b.y0) / 2}, {}, 5);  // v_ellipse
    }
    m.w.push_back(0xFFFF);
    std::string s;
    for (uint16_t v : m.w) {
        s += (char)(v & 255);
        s += (char)(v >> 8);
    }
    return s;
}

bool loadGEM(const std::string& data, Drawing& d, std::string& err) {
    size_t n = data.size() / 2;
    auto W = [&](size_t i) -> int { return i < n ? (int)(int16_t)((uint8_t)data[2 * i] | ((uint8_t)data[2 * i + 1] << 8)) : 0; };
    if (n < 4 || W(0) != -1) {
        err = "not a GEM metafile";
        return false;
    }
    int hlen = W(1);
    if (hlen < 4 || (size_t)hlen > n) {
        err = "bad header";
        return false;
    }
    int transform = W(3);
    Drawing out;
    int pw = hlen > 9 ? W(8) : 0, ph = hlen > 9 ? W(9) : 0;
    if (pw > 0 && ph > 0) {
        out.w = std::clamp((pw * 80 + 127) / 254, 64, 4000);
        out.h = std::clamp((ph * 80 + 127) / 254, 64, 4000);
    }
    // raster files: the coordinate window maps onto the page; NDC files run 0..32767, y up
    int wx0 = 0, wy0 = 0, wx1 = out.w - 1, wy1 = out.h - 1;
    if (transform == 2 && hlen > 13 && W(12) > W(10) && W(13) > W(11)) {
        wx0 = W(10);
        wy0 = W(11);
        wx1 = W(12);
        wy1 = W(13);
    }
    auto X = [&](int v) {
        if (transform == 0) return (int)((long long)(v & 0x7FFF) * (out.w - 1) / 32767);
        return wx1 > wx0 ? (int)((long long)(v - wx0) * (out.w - 1) / (wx1 - wx0)) : v;
    };
    auto Y = [&](int v) {
        if (transform == 0) return (int)((long long)(32767 - (v & 0x7FFF)) * (out.h - 1) / 32767);
        return wy1 > wy0 ? (int)((long long)(v - wy0) * (out.h - 1) / (wy1 - wy0)) : v;
    };
    auto L = [&](int v) {  // a length (radius, width) in the x direction
        if (transform == 0) return (int)((long long)(v & 0x7FFF) * (out.w - 1) / 32767);
        return wx1 > wx0 ? (int)((long long)v * (out.w - 1) / (wx1 - wx0)) : v;
    };
    auto LY = [&](int v) {
        if (transform == 0) return (int)((long long)(v & 0x7FFF) * (out.h - 1) / 32767);
        return wy1 > wy0 ? (int)((long long)v * (out.h - 1) / (wy1 - wy0)) : v;
    };
    int width = 1, dash = D_SOLID, ends = 0, interior = 0, pat = gpaint::PAT_BLACK, effects = 0;
    size_t i = hlen;
    int guard = 0;
    while (i + 4 <= n && ++guard < 1000000) {
        int op = W(i);
        if (op == -1) break;
        int np = W(i + 1), ni = W(i + 2), sub = W(i + 3);
        if (np < 0 || ni < 0) break;
        size_t pts = i + 4, ints = pts + 2 * (size_t)np;
        if (ints + ni > n) break;
        auto P = [&](int k) { return Pt{X(W(pts + 2 * k)), Y(W(pts + 2 * k + 1))}; };
        auto I = [&](int k) { return k < ni ? W(ints + k) : 0; };
        Obj o;
        o.width = width;
        o.dash = dash;
        bool add = false;
        switch (op) {
            case 15: {  // vsl_type
                int t = I(0);
                dash = t == 2 ? D_LONG : t == 3 ? D_DOT : t == 4 || t == 5 || t == 6 ? D_DASHDOT : D_SOLID;
                break;
            }
            case 16: width = std::clamp(np > 0 ? L(W(pts)) : 1, 1, 15); break;  // vsl_width
            case 108: ends = (I(0) == 1 ? E_START : 0) | (I(1) == 1 ? E_END : 0); break;
            case 23: interior = I(0); break;
            case 24: pat = std::clamp(I(0), 0, gpaint::NPAT - 1); break;
            case 106: effects = I(0); break;
            case 6:    // v_pline
            case 9:    // v_fillarea (drawn as its outline)
                if (np >= 2) {
                    o.kind = np == 2 ? K_LINE : K_POLY;
                    for (int k = 0; k < np; ++k) o.p.push_back(P(k));
                    if (op == 9 && !(o.p.front().x == o.p.back().x && o.p.front().y == o.p.back().y)) o.p.push_back(o.p.front());
                    o.ends = op == 6 ? ends : 0;
                    add = true;
                }
                break;
            case 8:  // v_gtext
                if (np >= 1) {
                    o.kind = K_TEXT;
                    o.width = 1;
                    o.dash = D_SOLID;
                    Pt q = P(0);
                    q.y -= kFont;
                    o.p.push_back(q);
                    for (int k = 0; k < ni; ++k) o.text += (char32_t)(uint16_t)I(k);
                    o.style = effects & 7;
                    add = true;
                }
                break;
            case 11:  // GDP: bars, boxes, circles, ellipses
                if (sub == 1 && np >= 2) {
                    o.kind = K_RECT;
                    o.p = {P(0), P(1)};
                } else if ((sub == 8 || sub == 9) && np >= 2) {
                    o.kind = K_RRECT;
                    o.p = {P(0), P(1)};
                } else if (sub == 5 && np >= 2) {
                    Pt c = P(0);
                    int rx = L(W(pts + 2)), ry = LY(W(pts + 3));
                    o.kind = K_OVAL;
                    o.p = {{c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}};
                } else if (sub == 4 && np >= 3) {  // v_circle: centre, (0,0), (radius,0)
                    Pt c = P(0);
                    int r = L(W(pts + 4));
                    o.kind = K_OVAL;
                    o.p = {{c.x - r, c.y - r}, {c.x + r, c.y + r}};
                } else
                    break;
                o.filled = interior != 0 && sub != 8;
                o.fill = interior == 1 ? gpaint::PAT_BLACK : pat;
                add = true;
                break;
            default: break;  // colours, fonts and the rest: not kept
        }
        if (add) out.objs.push_back(o);
        i = ints + ni;
    }
    d = out;
    return true;
}

// ---------------------------------------------------------------- SVG
std::string saveSVG(const Drawing& d) {
    std::string s;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
                  "viewBox=\"0 0 %d %d\">\n<rect width=\"100%%\" height=\"100%%\" fill=\"white\"/>\n",
                  d.w, d.h, d.w, d.h);
    s += buf;
    static const char* dashes[D_COUNT] = {"", " stroke-dasharray=\"12 6\"", " stroke-dasharray=\"2 4\"", " stroke-dasharray=\"12 4 2 4\""};
    auto grey = [](int pat) {  // the pattern's darkness as a grey
        int black = 0;
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x) black += gpaint::patBit(pat, x, y);
        int v = 255 - black * 255 / 64;
        char b[16];
        std::snprintf(b, sizeof b, "#%02x%02x%02x", v, v, v);
        return std::string(b);
    };
    s += "<defs><marker id=\"a\" markerWidth=\"10\" markerHeight=\"10\" refX=\"9\" refY=\"5\" orient=\"auto-start-reverse\">"
         "<path d=\"M0,0 L10,5 L0,10\" fill=\"none\" stroke=\"black\"/></marker></defs>\n";
    for (const Obj& o : d.objs) {
        if (o.p.empty()) continue;
        std::string stroke = "stroke=\"black\" stroke-width=\"" + std::to_string(o.width) + "\"" + dashes[o.dash];
        std::string fill = o.filled ? "fill=\"" + grey(o.fill) + "\"" : "fill=\"none\"";
        if (o.kind == K_LINE || o.kind == K_POLY) {
            s += "<polyline points=\"";
            for (const Pt& q : o.p) s += std::to_string(q.x) + "," + std::to_string(q.y) + " ";
            s += "\" fill=\"none\" " + stroke;
            if (o.ends & E_START) s += " marker-start=\"url(#a)\"";
            if (o.ends & E_END) s += " marker-end=\"url(#a)\"";
            s += "/>\n";
        } else if (o.kind == K_TEXT) {
            int y = o.p[0].y + kFont;
            for (auto& l : lines(o.text)) {
                std::string t;
                for (char32_t c : l) {
                    if (c == U'<') t += "&lt;";
                    else if (c == U'>') t += "&gt;";
                    else if (c == U'&') t += "&amp;";
                    else if (c < 0x80) t += (char)c;
                    else t += "&#" + std::to_string((unsigned)c) + ";";
                }
                std::snprintf(buf, sizeof buf, "<text x=\"%d\" y=\"%d\" font-family=\"monospace\" font-size=\"14\"%s%s%s>", o.p[0].x, y,
                              (o.style & gpaint::ST_BOLD) ? " font-weight=\"bold\"" : "",
                              (o.style & gpaint::ST_ITALIC) ? " font-style=\"italic\"" : "",
                              (o.style & gpaint::ST_UNDER) ? " text-decoration=\"underline\"" : "");
                s += buf + t + "</text>\n";
                y += 16;
            }
        } else {
            Box b = norm(o.p[0], o.p[1]);
            if (o.kind == K_OVAL)
                std::snprintf(buf, sizeof buf, "<ellipse cx=\"%g\" cy=\"%g\" rx=\"%g\" ry=\"%g\" ", (b.x0 + b.x1) / 2.0, (b.y0 + b.y1) / 2.0,
                              (b.x1 - b.x0) / 2.0, (b.y1 - b.y0) / 2.0);
            else
                std::snprintf(buf, sizeof buf, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\"%s ", b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0,
                              o.kind == K_RRECT ? " rx=\"8\"" : "");
            s += buf + fill + " " + stroke + "/>\n";
        }
    }
    s += "</svg>\n";
    return s;
}

}  // namespace gdraw
