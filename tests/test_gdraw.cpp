// test_gdraw.cpp - the GEM Draw engine (apps/gem/core/gdraw.cpp), native: geometry, hit testing,
// drawing, and the GEM metafile and SVG files.
#include <cstdio>
#include "gdraw.h"

using namespace gdraw;

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static Obj mk(int kind, std::vector<Pt> p) {
    Obj o;
    o.kind = kind;
    o.p = p;
    return o;
}
static bool sameObj(const Obj& a, const Obj& b) {
    if (a.kind != b.kind || a.p.size() != b.p.size() || a.width != b.width || a.dash != b.dash || a.text != b.text || a.style != b.style)
        return false;
    for (size_t i = 0; i < a.p.size(); ++i)
        if (a.p[i].x != b.p[i].x || a.p[i].y != b.p[i].y) return false;
    if (a.kind == K_LINE || a.kind == K_POLY) return a.ends == b.ends;
    if (a.kind == K_RECT || a.kind == K_RRECT || a.kind == K_OVAL) return a.filled == b.filled && (!a.filled || a.fill == b.fill);
    return true;
}

int main() {
    // geometry
    Obj ln = mk(K_LINE, {{10, 10}, {110, 10}});
    CHECK(hit(ln, 60, 11));
    CHECK(!hit(ln, 60, 30));
    Obj r = mk(K_RECT, {{100, 100}, {50, 60}});
    CHECK(hit(r, 50, 80));    // on the edge
    CHECK(!hit(r, 75, 80));   // inside, hollow
    r.filled = true;
    CHECK(hit(r, 75, 80));
    Obj ov = mk(K_OVAL, {{0, 0}, {100, 50}});
    ov.filled = true;
    CHECK(hit(ov, 50, 25));
    CHECK(!hit(ov, 2, 2));
    Box b = bbox(r);
    CHECK(b.x0 == 50 && b.y0 == 60 && b.x1 == 100 && b.y1 == 100);
    Obj t = mk(K_TEXT, {{5, 5}});
    t.text = U"Hello\nWorld!";
    b = bbox(t);
    CHECK(b.x1 == 5 + 6 * 8 - 1 && b.y1 == 5 + 32 - 1);
    Obj sc = mk(K_RECT, {{0, 0}, {10, 10}});
    scaleTo(sc, {0, 0, 10, 10}, {20, 20, 40, 60});
    CHECK(sc.p[1].x == 40 && sc.p[1].y == 60 && sc.p[0].x == 20);
    move(sc, -20, -20);
    CHECK(sc.p[0].x == 0 && sc.p[1].y == 40);

    // drawing
    Drawing d;
    d.w = 200;
    d.h = 150;
    d.objs.push_back(ln);
    Obj fr = mk(K_RECT, {{20, 30}, {80, 90}});
    fr.filled = true;
    fr.fill = gpaint::PAT_BLACK;
    d.objs.push_back(fr);
    Obj da = mk(K_POLY, {{10, 120}, {190, 120}, {190, 140}});
    da.dash = D_LONG;
    da.width = 3;
    da.ends = E_END;
    d.objs.push_back(da);
    Obj rr = mk(K_RRECT, {{100, 30}, {180, 90}});
    rr.filled = true;
    rr.fill = 5;
    d.objs.push_back(rr);
    Obj e = mk(K_OVAL, {{120, 40}, {160, 80}});
    e.dash = D_DOT;
    d.objs.push_back(e);
    Obj tx = t;
    tx.style = gpaint::ST_BOLD | gpaint::ST_UNDER;
    d.objs.push_back(tx);
    gpaint::Bitmap bm;
    render(d, bm);
    CHECK(bm.w == 200 && bm.h == 150);
    CHECK(bm.get(50, 60));          // inside the black rectangle
    CHECK(bm.get(60, 10));          // on the line
    CHECK(!bm.get(150, 5));
    int black = bm.black();
    CHECK(black > 4000);
    // the dashed line has gaps, the solid one none
    int on = 0;
    for (int x = 10; x < 190; ++x) on += bm.get(x, 120);
    CHECK(on > 80 && on < 175);
    CHECK(hitTop(d, 50, 60) == 1);
    CHECK(hitTop(d, 5, 5) == 5);

    // GEM metafile round trip
    std::string gem = saveGEM(d);
    CHECK(gem.size() > 48 && (unsigned char)gem[0] == 0xFF && (unsigned char)gem[1] == 0xFF);
    CHECK((unsigned char)gem[gem.size() - 1] == 0xFF && (unsigned char)gem[gem.size() - 2] == 0xFF);
    Drawing d2;
    std::string err;
    CHECK(loadGEM(gem, d2, err));
    CHECK(d2.w == 200 && d2.h == 150);
    CHECK(d2.objs.size() == d.objs.size());
    for (size_t i = 0; i < d.objs.size() && i < d2.objs.size(); ++i) {
        bool s = sameObj(d.objs[i], d2.objs[i]);
        CHECK(s);
        if (!s) std::printf("  object %d differs\n", (int)i);
    }
    gpaint::Bitmap bm2;
    render(d2, bm2);
    CHECK(bm2.px == bm.px);
    CHECK(!loadGEM("not a metafile", d2, err));
    CHECK(!loadGEM(std::string(), d2, err));
    // truncated and garbage files do not crash
    for (size_t cut = 0; cut < gem.size(); cut += 7) {
        Drawing dd;
        loadGEM(gem.substr(0, cut), dd, err);
    }
    std::string junk = gem;
    for (size_t i = 48; i < junk.size(); i += 5) junk[i] = (char)(junk[i] * 31 + 7);
    Drawing dj;
    loadGEM(junk, dj, err);
    gpaint::Bitmap bj;
    render(dj, bj);
    // an NDC file: the whole page, y up
    std::string ndc;
    auto put = [&](int v) {
        ndc += (char)(v & 255);
        ndc += (char)((v >> 8) & 255);
    };
    for (int v : {0xFFFF, 16, 101, 0, 0, 0, 32767, 32767, 2032, 2794, 0, 0, 32767, 32767, 0, 0}) put(v);
    for (int v : {6, 2, 0, 0, 0, 0, 32767, 32767, 0xFFFF}) put(v);
    Drawing dn;
    CHECK(loadGEM(ndc, dn, err));
    CHECK(dn.objs.size() == 1 && dn.objs[0].p[0].y == dn.h - 1 && dn.objs[0].p[1].y == 0 && dn.objs[0].p[1].x == dn.w - 1);

    // SVG
    std::string svg = saveSVG(d);
    CHECK(svg.find("<svg") != std::string::npos && svg.find("</svg>") != std::string::npos);
    CHECK(svg.find("<ellipse") != std::string::npos && svg.find("marker-end") != std::string::npos);
    CHECK(svg.find(">World!</text>") != std::string::npos);

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
