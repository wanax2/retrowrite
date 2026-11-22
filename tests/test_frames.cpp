// test_frames.cpp - the Framework look's desktop model (apps/frame/core), native
#include <cstdio>
#include "frames.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace fw;
int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    Desktop d;
    d.sample();
    CHECK(d.order.size() == 4);
    int bud = d.find("budget");
    CHECK(bud >= 0 && d.get(bud)->sheet);
    CHECK(d.get(bud)->sheet->value(1, 6).n == 446);
    int g = d.find("Sales chart");
    std::vector<std::vector<double>> s;
    std::vector<std::string> l;
    std::string err;
    CHECK(d.graphData(*d.get(g), s, l, err));
    CHECK(s.size() == 1 && s[0].size() == 4 && s[0][2] == 143 && l[0] == "North");
    int rep = d.find("Report");
    CHECK(d.get(rep)->kids.size() == 3);
    int contacts = d.find("Contacts");
    CHECK(d.number(contacts) == "2");
    int sub = d.create(FT_WORD, "Detail", contacts);  // (an entry under an entry)
    CHECK(d.number(sub) == "2.1");
    CHECK(d.csv(contacts).find("Sarah Lee,555-0101,Boston") != std::string::npos);
    auto pl = d.printLines(rep, 60);
    CHECK(pl.size() > 5);
    // copy
    int c = d.copy(rep);
    CHECK(c >= 0 && d.get(c)->kids.size() == 3 && d.order.back() == c);
    // save / load
    d.get(bud)->sheet->enter(1, 1, "200", err);
    d.get(bud)->sheet->recalc();
    std::string p = dir + "/test.fwx";
    CHECK(d.saveAs(p, err));
    Desktop e;
    CHECK(e.load(p, err));
    CHECK(e.order.size() == d.order.size());
    int eb = e.find("Budget");
    CHECK(eb >= 0 && e.get(eb)->sheet->value(1, 6).n == 526);
    int eg = e.find("Sales chart");
    CHECK(e.get(eg)->source == eb && e.get(eg)->range == "A2..B5");
    int ec = e.find("Contacts");
    CHECK(e.get(ec)->rows.size() == 3 && e.get(ec)->rows[1][2] == "Chicago");
    CHECK(e.get(e.find("Memo"))->text.find("Third quarter") != std::string::npos);
    CHECK(e.number(e.find("Detail")) == "2.1");
    // remove
    e.remove(eb);
    CHECK(e.find("Budget") < 0 && e.get(eg)->source == -1);
    CHECK(!e.graphData(*e.get(eg), s, l, err));
    CHECK(b64dec(b64enc("hello world!?")) == "hello world!?");
    CHECK(!e.load(dir + "/nope.fwx", err));
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
