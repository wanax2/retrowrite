// test_mailedit.cpp - e-mail helpers (core/mailedit.cpp), native: the quoted thread of replies,
// the document as HTML, the CF_HTML wrapper.
#include <cstdio>
#include <cstring>
#include "mailedit.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static Para para(const std::u32string& s, uint8_t a = 0) {
    Para p;
    for (char32_t c : s) p.t.push_back(Ch(c, a));
    return p;
}
static bool has(const std::string& h, const char* s) { return h.find(s) != std::string::npos; }

int main() {
    using mail::quoteStart;
    // replies
    CHECK(quoteStart({U"Thanks!", U"", U"> On Monday you said", U"> hello"}) == 2);
    CHECK(quoteStart({U"Sounds good.", U"", U"-----Original Message-----", U"From: Bob"}) == 2);
    CHECK(quoteStart({U"Yes.", U"", U"________________________________", U"From: Bob", U"Sent: Monday"}) == 2);
    CHECK(quoteStart({U"Yes.", U"", U"From: Bob Smith <bob@x.org>", U"Sent: Monday, October 19, 2026 9:12 AM", U"To: me"}) == 2);
    CHECK(quoteStart({U"Sure", U"On Mon, Oct 19, 2026 at 9:12 AM Bob <bob@x.org> wrote:", U"> hi"}) == 1);
    // not replies
    CHECK(quoteStart({U"Dear Bob,", U"", U"From: the committee we heard nothing.", U"Regards"}) == -1);
    CHECK(quoteStart({U"Plain text", U"with no quote"}) == -1);
    CHECK(quoteStart({}) == -1);
    CHECK(quoteStart({U"3 > 2 is true"}) == -1);

    // HTML
    std::vector<Para> ps;
    Para p1 = para(U"Hello ");
    for (char32_t c : std::u32string(U"bold")) p1.t.push_back(Ch(c, A_BOLD));
    for (char32_t c : std::u32string(U" and ")) p1.t.push_back(Ch(c, 0));
    for (char32_t c : std::u32string(U"both")) p1.t.push_back(Ch(c, A_BOLD | A_ITALIC));
    ps.push_back(p1);
    ps.push_back(para(U""));
    ps.push_back(para(U"- first"));
    ps.push_back(para(U"- second"));
    ps.push_back(para(U"1. one"));
    ps.push_back(para(U"See https://example.com/a?b=1&c=2. Or www.anthropic.com"));
    ps.push_back(para(U"a < b & c > d"));
    ps.push_back(para(U"café"));
    std::string h = mail::toHtml(ps);
    CHECK(has(h, "Hello <b>bold</b> and <b><i>both</i></b></p>"));
    CHECK(has(h, "<p style=\"margin:0\">&nbsp;</p>"));
    CHECK(has(h, "<ul style=\"margin-top:0;margin-bottom:0\">\r\n<li>first</li>\r\n<li>second</li>\r\n</ul>"));
    CHECK(has(h, "<ol style=\"margin-top:0;margin-bottom:0\">\r\n<li>one</li>\r\n</ol>"));
    CHECK(has(h, "<a href=\"https://example.com/a?b=1&amp;c=2\">https://example.com/a?b=1&amp;c=2</a>."));
    CHECK(has(h, "<a href=\"http://www.anthropic.com\">www.anthropic.com</a>"));
    CHECK(has(h, "a &lt; b &amp; c &gt; d"));
    CHECK(has(h, "caf\xc3\xa9"));
    // alignment
    Para c = para(U"Centred");
    c.align = AL_CENTER;
    CHECK(has(mail::toHtml({c}), "align=\"center\""));

    // markdown-style marks in plain text
    {
        std::string m = mail::toHtml({para(U"This is *really* important and _quite_ urgent, **very**.")});
        CHECK(has(m, "This is <b>really</b> important and <i>quite</i> urgent, <b>very</b>."));
        std::string n = mail::toHtml({para(U"snake_case_name and 2*3*4 and * not this *")});
        CHECK(has(n, "snake_case_name and 2*3*4 and * not this *"));
        std::string u = mail::toHtml({para(U"see https://x.org/a_b_c and _this_")});
        CHECK(has(u, "https://x.org/a_b_c</a> and <i>this</i>"));
        std::string off = mail::toHtml({para(U"*plain*")}, false);
        CHECK(has(off, "*plain*"));
        CHECK(has(mail::toHtml({para(U"* first"), para(U"* second")}), "<li>first</li>"));
    }
    // who wrote, first names, templates
    {
        std::vector<std::u32string> r1 = {U"Thanks", U"", U"From: Bob Smith <bob@x.org>", U"Sent: Monday"};
        CHECK(mail::senderOf(r1, 2) == U"Bob Smith <bob@x.org>");
        std::vector<std::u32string> r2 = {U"Sure", U"On Mon, Oct 19, 2026 at 9:12 AM Bob Smith <bob@x.org> wrote:"};
        CHECK(mail::senderOf(r2, 1) == U"Bob Smith");
        CHECK(mail::senderOf(r2, -1).empty());
        CHECK(mail::firstName(U"Bob Smith <bob@x.org>") == U"Bob");
        CHECK(mail::firstName(U"Smith, Robert") == U"Robert");
        CHECK(mail::firstName(U"\"Alice Jones\"") == U"Alice");
        CHECK(mail::firstName(U"carol.white@x.org") == U"Carol");
        CHECK(mail::firstName(U"Dave") == U"Dave");
        int cur = 0;
        std::map<std::u32string, std::u32string> f = {{U"first", U"Bob"}, {U"subject", U"Slides"}};
        std::u32string t = mail::fillTemplate(U"Hi {first},\n\nAbout {Subject}: {cursor}\n{unknown}", f, &cur);
        CHECK(t == U"Hi Bob,\n\nAbout Slides: \n{unknown}");
        CHECK(cur == 23);
        mail::fillTemplate(U"no cursor", f, &cur);
        CHECK(cur == -1);
    }

    // CF_HTML: the offsets point at the right places
    std::string frag = "<p>x</p>";
    std::string cf = mail::cfHtml(frag);
    auto num = [&](const char* key) {
        size_t a = cf.find(key);
        return a == std::string::npos ? -1 : std::atoi(cf.c_str() + a + std::strlen(key));
    };
    int sh = num("StartHTML:"), eh = num("EndHTML:"), sf = num("StartFragment:"), ef = num("EndFragment:");
    CHECK(cf.compare(sh, 6, "<html>") == 0);
    CHECK(eh == (int)cf.size());
    CHECK(cf.substr(sf, ef - sf) == frag);

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
