// test_vp.cpp - Ventura's model and layout (apps/ventura/core), native
#include <cstdio>
#include "util.h"
#include "vp.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace vp;

// every character half its point size wide (bold a little wider), ascent 0.8 x size
struct FakeMetrics : Metrics {
    double width(const FontKey& f, const std::u32string& s) override { return s.size() * f.size * (f.bold ? 0.6 : 0.5); }
    double ascent(const FontKey& f) override { return f.size * 0.8; }
};

static std::string lineText(const Line& l) {
    std::u32string s;
    for (auto& p : l.pieces) {
        if (!s.empty()) s += U' ';
        s += p.text;
    }
    return toUtf8(s);
}

int main() {
    // ---- Ventura text files
    {
        auto ps = parseText("@HEADLINE = The <B>Big<D> News\r\n\r\nFirst paragraph,\r\nstill the first.\r\n\r\n@SUBHEAD = Next\r\n\r\nPlain <I>italic <BI>both<D> 1 << 2\r\n");
        CHECK(ps.size() == 4);
        CHECK(ps[0].tag == "HEADLINE");
        CHECK(toUtf8(ps[0].plain()) == "The Big News");
        CHECK(ps[0].runs.size() == 3 && ps[0].runs[1].bold && !ps[0].runs[2].bold);
        CHECK(ps[1].tag == "Body Text");
        CHECK(toUtf8(ps[1].plain()) == "First paragraph, still the first.");
        CHECK(ps[2].tag == "SUBHEAD" && toUtf8(ps[2].plain()) == "Next");
        CHECK(toUtf8(ps[3].plain()) == "Plain italic both 1 < 2");
        CHECK(ps[3].runs[1].italic && !ps[3].runs[1].bold);
        CHECK(ps[3].runs[2].italic && ps[3].runs[2].bold);
        // and back
        std::string w = writeText(ps);
        auto again = parseText(w);
        CHECK(again.size() == 4);
        CHECK(toUtf8(again[3].plain()) == "Plain italic both 1 < 2");
        CHECK(again[0].runs[1].bold && again[3].runs[2].bold && again[3].runs[2].italic);
        CHECK(w.find("@HEADLINE = The <B>Big<D> News") != std::string::npos);
        CHECK(w.find("1 << 2") != std::string::npos);
    }
    // ---- editing paragraphs
    {
        Para p;
        p.runs = {{U"Hello ", false, false, false}, {U"world", true, false, false}};
        p.insert(11, U"!");                   // continues the bold run
        CHECK(p.runs.size() == 2 && toUtf8(p.runs[1].text) == "world!");
        p.insert(0, U">> ");
        CHECK(toUtf8(p.plain()) == ">> Hello world!" && p.runs.size() == 2);
        p.setStyle(3, 8, 1, true);            // "Hello" italic
        CHECK(p.runs.size() == 4 && p.runs[1].italic && toUtf8(p.runs[1].text) == "Hello");
        p.erase(0, 3);
        CHECK(toUtf8(p.plain()) == "Hello world!" && p.runs[0].italic);
        Para rest = p.split(6);
        CHECK(toUtf8(p.plain()) == "Hello " && toUtf8(rest.plain()) == "world!" && rest.runs[0].bold);
        p.append(rest);
        CHECK(toUtf8(p.plain()) == "Hello world!");
        p.setStyle(0, 12, 3, false);
        CHECK(p.runs.size() == 1 && !p.runs[0].bold && !p.runs[0].italic);
    }
    // ---- style sheet and chapter files
    {
        StyleSheet s = StyleSheet::defaults();
        s.columns = 2;
        s.tags[1].size = 28;
        std::string err;
        StyleSheet t;
        CHECK(parseStyle(writeStyle(s), t, err));
        CHECK(t.columns == 2 && t.tags.size() == s.tags.size());
        CHECK(t.tag("headline").size == 28 && t.tag("Headline").bold && t.tag("Headline").align == VA_CENTER);
        CHECK(t.tag("Quote").ruleAbove && t.tag("Quote").ruleBelow && t.tag("Quote").italic);
        CHECK(t.tag("Bullet").bullet && t.tag("Bullet").indent == -12);
        CHECK(t.tag("No Such Tag").name == "Body Text");

        Chapter c;
        c.path = "/docs/NEWS.CHP";
        c.styPath = "/docs/NEWS.STY";
        c.main = "STORY.TXT";
        c.addArticle("STORY.TXT", "/docs/STORY.TXT");
        c.addArticle("SIDE.TXT", "/docs/side/SIDE.TXT");
        Frame f;
        f.page = 1;
        f.x = 300;
        f.article = "SIDE.TXT";
        f.border = true;
        c.frames.push_back(f);
        Frame pic;
        pic.picture = "/pics/LOGO.BMP";
        pic.runaround = false;
        c.frames.push_back(pic);
        Graphic g;
        g.kind = Graphic::CIRCLE;
        g.x2 = 50;
        g.fill = true;
        c.graphics.push_back(g);
        c.footers = true;
        c.footer[1] = "- [P#] -";
        Chapter d;
        CHECK(parseChapter(writeChapter(c), "/docs", d, err));
        CHECK(d.styPath == "/docs/NEWS.STY" && d.main == "STORY.TXT" && d.articles.size() == 2);
        CHECK(d.articles[1].path == "/docs/side/SIDE.TXT");
        CHECK(d.frames.size() == 2 && d.frames[0].page == 1 && d.frames[0].x == 300 && d.frames[0].border && d.frames[0].article == "SIDE.TXT");
        CHECK(d.frames[1].picture == "/pics/LOGO.BMP" && !d.frames[1].runaround);
        CHECK(d.graphics.size() == 1 && d.graphics[0].kind == Graphic::CIRCLE && d.graphics[0].fill);
        CHECK(d.footers && d.footer[1] == "- [P#] -" && !d.headers);
        CHECK(toUtf8(pageNumberText("Page [P#] of the issue", 12)) == "Page 12 of the issue");
    }
    // ---- layout
    FakeMetrics fm;
    MeasureCache mc(fm);
    auto chapter = [](const std::vector<std::string>& paras, const std::string& tag = "Body Text") {
        Chapter c;
        c.sty = StyleSheet::defaults();
        for (auto& t : c.sty.tags) t.align = VA_LEFT, t.below = 0, t.above = 0;
        c.sty.pageW = 300;
        c.sty.pageH = 200;
        c.sty.marginL = c.sty.marginR = c.sty.marginT = c.sty.marginB = 50;   // a 200 x 100 column
        Article& a = c.addArticle("A.TXT", "");
        for (auto& s : paras) {
            Para p;
            p.tag = tag;
            p.runs.push_back({fromUtf8(s)});
            a.paras.push_back(p);
        }
        c.main = "A.TXT";
        return c;
    };
    {
        // 12 pt Body Text: 6 points a character, 33 to a 200-point line; lines 14.4 apart, 6 to a column
        Chapter c = chapter({"aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj"});
        Layout L = layout(c, mc);
        CHECK(L.pages.size() == 1);
        CHECK(L.pages[0].lines.size() == 2);
        CHECK(lineText(L.pages[0].lines[0]) == "aaaa bbbb cccc dddd eeee ffff");
        CHECK(lineText(L.pages[0].lines[1]) == "gggg hhhh iiii jjjj");
        CHECK(L.pages[0].lines[0].x == 50 && L.pages[0].lines[0].y == 50);
        CHECK(std::abs(L.pages[0].lines[1].y - 64.4) < 1e-6);
        CHECK(L.pages[0].lines[0].a == 0 && L.pages[0].lines[0].b == 30 && L.pages[0].lines[1].a == 30);
        CHECK(L.pages[0].lines[0].first && !L.pages[0].lines[0].last && L.pages[0].lines[1].last);
        // caret positions
        const Line& l1 = L.pages[0].lines[1];
        CHECK(std::abs(xOf(l1, 30, mc) - 50) < 1e-6);
        CHECK(std::abs(xOf(l1, 32, mc) - 62) < 1e-6);
        CHECK(offsetAt(l1, 63, mc) == 32);
        CHECK(offsetAt(l1, 1000, mc) == 49);
    }
    {
        // pages are added as the text needs them; 7 paragraphs of one line each, 6 lines a page
        Chapter c = chapter({"1", "2", "3", "4", "5", "6", "7"});
        Layout L = layout(c, mc);
        CHECK(L.pages.size() == 2);
        CHECK(L.pages[0].lines.size() == 6 && L.pages[1].lines.size() == 1);
        CHECK(L.pages[1].lines[0].y == 50 && lineText(L.pages[1].lines[0]) == "7");
        // two columns of 91 points: the 7th paragraph goes to the top of the second column
        c.sty.columns = 2;
        L = layout(c, mc);
        CHECK(L.pages.size() == 1);
        CHECK(L.pages[0].lines[6].y == 50 && std::abs(L.pages[0].lines[6].x - (50 + 91 + 18)) < 1e-6);
        // a page break before a tag
        c.sty.columns = 1;
        c.sty.tags[c.sty.find("Subhead")].pageBreak = true;
        c.articles[0].paras[1].tag = "Subhead";
        L = layout(c, mc);
        CHECK(L.pages.size() == 2 && L.pages[0].lines.size() == 1);
    }
    {
        // alignment
        Chapter c = chapter({"ab"});
        c.sty.tags[0].align = VA_CENTER;
        Layout L = layout(c, mc);
        CHECK(std::abs(L.pages[0].lines[0].pieces[0].x - (50 + (200 - 12) / 2.0)) < 1e-6);
        c.sty.tags[0].align = VA_RIGHT;
        L = layout(c, mc);
        CHECK(std::abs(L.pages[0].lines[0].pieces[0].x - (250 - 12)) < 1e-6);
        // justified: the gaps of the first line widen so it ends at the right edge; the last line stays left
        c = chapter({"aaaa bbbb cccc dddd eeee ffff gggg"});
        c.sty.tags[0].align = VA_JUSTIFY;
        L = layout(c, mc);
        const Line& l = L.pages[0].lines[0];
        const Piece& last = l.pieces.back();
        CHECK(std::abs(last.x + 24 - 250) < 1e-6);
        CHECK(L.pages[0].lines[1].pieces[0].x == 50);
    }
    {
        // a word longer than the line is broken
        Chapter c = chapter({std::string(40, 'x')});
        Layout L = layout(c, mc);
        CHECK(L.pages[0].lines.size() == 2);
        CHECK(L.pages[0].lines[0].pieces[0].text.size() == 33 && L.pages[0].lines[1].pieces[0].text.size() == 7);
        CHECK(L.pages[0].lines[1].a == 33);
    }
    {
        // a frame on the right half: the lines beside it get the left part; below it, the full width
        Chapter c = chapter({"aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn"});
        Frame f;
        f.x = 150;
        f.y = 40;
        f.w = 150;
        f.h = 30;   // 34..76 with the 6 point gap: lines at 50 and 64.4 are beside it
        c.frames.push_back(f);
        Layout L = layout(c, mc);
        auto& ls = L.pages[0].lines;
        CHECK(ls.size() >= 3);
        CHECK(std::abs(ls[0].w - (144 - 50)) < 1e-6);
        CHECK(std::abs(ls[1].w - (144 - 50)) < 1e-6);
        CHECK(std::abs(ls[2].w - 200) < 1e-6);
        // a frame across the whole column: the text jumps below it
        c.frames[0].x = 0;
        c.frames[0].w = 300;
        L = layout(c, mc);
        CHECK(L.pages[0].lines[0].y >= 76);
        // no runaround: the text goes underneath
        c.frames[0].runaround = false;
        L = layout(c, mc);
        CHECK(L.pages[0].lines[0].y == 50);
    }
    {
        // a frame with an article of its own; text that doesn't fit is reported
        Chapter c = chapter({"main"});
        Article& s = c.addArticle("S.TXT", "");
        Para p;
        p.runs.push_back({U"side text that goes on and on"});
        s.paras.push_back(p);
        Frame f;
        f.page = 2;   // makes the chapter three pages long
        f.x = 10;
        f.y = 10;
        f.w = 72;     // 60 points of text: 10 characters a line
        f.h = 40;     // 28 points: one line
        f.pad = 6;
        f.article = "S.TXT";
        f.runaround = false;
        c.frames.push_back(f);
        Layout L = layout(c, mc);
        CHECK(L.pages.size() == 3);
        CHECK(L.pages[2].lines.size() == 1);
        CHECK(L.pages[2].lines[0].frame == 0 && L.pages[2].lines[0].x == 16);
        CHECK(L.overflow.size() == 1 && L.overflow[0] == 0);
    }
    {
        // headers and footers, bullets, rules
        Chapter c = chapter({"one", "two"}, "Bullet");
        c.footers = true;
        c.footer[2] = "Page [P#]";
        c.firstPage = 5;
        c.sty.tags[c.sty.find("Bullet")].ruleBelow = true;
        Layout L = layout(c, mc);
        CHECK(toUtf8(L.pages[0].footer[2]) == "Page 5");
        const Line& l = L.pages[0].lines[0];
        CHECK(l.pieces.size() == 2 && l.pieces[0].text == U"•");
        CHECK(l.pieces[0].x == 50 + 18 - 12 && l.pieces[1].x == 50 + 18);
        CHECK(L.pages[0].rules.size() == 2);
        // an empty paragraph still has a line (for the text cursor)
        c = chapter({""});
        L = layout(c, mc);
        CHECK(L.pages[0].lines.size() == 1 && L.pages[0].lines[0].pieces.empty() && L.pages[0].lines[0].last);
    }
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
