// test_agenda.cpp - the Agenda engine (apps/agenda/core), native: g++ -std=c++17 -fsanitize=address,undefined
#include <cstdio>
#include <string>
#include "agenda.h"

static int checks = 0, failed = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        ++checks;                                                        \
        if (!(c)) {                                                      \
            ++failed;                                                    \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);     \
        }                                                                \
    } while (0)
#define CHECKEQ(a, b)                                                                              \
    do {                                                                                           \
        ++checks;                                                                                  \
        auto va = (a);                                                                             \
        auto vb = (b);                                                                             \
        if (!(va == vb)) {                                                                         \
            ++failed;                                                                              \
            std::printf("FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b);                     \
        }                                                                                          \
    } while (0)

using namespace ag;

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    // Tuesday 20 October 2026, 9:00
    int T = julian(2026, 10, 20);
    CHECKEQ(weekday(T), 2);
    int y, m, d;
    fromJulian(T, y, m, d);
    CHECK(y == 2026 && m == 10 && d == 20);
    CHECKEQ(fmtWhen({T, 14 * 60 + 5}), std::string("10/20/26 2:05pm"));
    CHECKEQ(fmtWhen({T, -1}, 1), std::string("Tue Oct 20, 2026"));

    When w;
    size_t at = 0, len = 0;
    CHECK(findDate("call Bob tomorrow", T, w, &at, &len) && w.jd == T + 1 && w.min == -1);
    CHECKEQ(std::string("call Bob tomorrow").substr(at, len), std::string("tomorrow"));
    CHECK(findDate("lunch Friday at noon", T, w) && w.jd == T + 3 && w.min == 720);
    CHECK(findDate("meeting next Friday", T, w) && w.jd == T + 10);
    CHECK(findDate("meeting next Monday", T, w) && w.jd == T + 6);
    CHECK(findDate("report due 5/30", T, w) && w.jd == julian(2027, 5, 30));
    CHECK(findDate("due 9/30", T, w) && w.jd == julian(2026, 9, 30));
    CHECK(findDate("report due 10/1", T, w) && w.jd == julian(2026, 10, 1));
    CHECK(findDate("on 12/25/26 at 8:30am", T, w) && w.jd == julian(2026, 12, 25) && w.min == 510);
    CHECK(findDate("May 30, 2027", T, w) && w.jd == julian(2027, 5, 30));
    CHECK(findDate("the 3rd of November", T, w) && w.jd == julian(2026, 11, 3));
    CHECK(findDate("in 2 weeks", T, w) && w.jd == T + 14);
    CHECK(findDate("in three days", T, w) && w.jd == T + 3);
    CHECK(findDate("dentist at 3", T, w) && w.jd == T && w.min == 15 * 60);
    CHECK(findDate("dentist 9:15pm", T, w) && w.min == 21 * 60 + 15);
    CHECK(findDate("2026-11-02", T, w) && w.jd == julian(2026, 11, 2));
    CHECK(!findDate("buy 3 apples", T, w));
    CHECK(!findDate("you may go", T, w));
    CHECK(!findDate("version 3.5", T, w));
    CHECK(parseDate("next Tue", T, w) && w.jd == T + 7);
    CHECK(parseDate("11/5", T, w) && w.jd == julian(2026, 11, 5));
    CHECK(!parseDate("lunch with Bob", T, w));
    CHECK(!parseDate("13/45", T, w));

    // wrapping
    auto wr = wrapText("one two three four", 10);
    CHECKEQ((int)wr.size(), 2);
    CHECKEQ(std::string("one two three four").substr(wr[1].first, wr[1].second), std::string("three four"));
    CHECKEQ((int)wrapText("abcdefghij", 4).size(), 3);

    // the model
    File f;
    f.today = [T] { return T; };
    f.nowMin = [] { return 9 * 60; };
    f.clear();
    CHECKEQ(f.cats[f.MAIN].name, std::string("MAIN"));
    CHECK(f.find("when") == f.WHEN);
    int people = f.addCategory("People", f.MAIN);
    f.cats[people].matchName = false;
    int sarah = f.addCategory("Sarah", people);
    int bob = f.addCategory("Bob", people);
    f.cats[bob].alsoMatch = "Robert;Bobby";
    int prio = f.addCategory("Priority", f.MAIN);
    f.cats[prio].exclusive = true;
    f.cats[prio].matchName = false;
    int hi = f.addCategory("High", prio), lo = f.addCategory("Low", prio);
    f.cats[hi].alsoMatch = "urgent";
    int init = f.find("Initial Section");
    int a = f.addItem("Call Sarah's office tomorrow at 10am", init);
    CHECK(f.assigned(a, sarah));
    CHECK(f.assigned(a, people));
    CHECK(f.assigned(a, init));
    CHECK(!f.assigned(a, bob));
    CHECK(f.items[a].dates[f.WHEN].jd == T + 1 && f.items[a].dates[f.WHEN].min == 600);
    CHECK(f.items[a].dates[f.ENTRY].jd == T);
    int b = f.addItem("urgent: lunch with Robert");
    CHECK(f.assigned(b, bob));
    CHECK(f.assigned(b, hi));
    f.assign(b, lo);  // exclusive: High goes
    CHECK(f.assigned(b, lo) && !f.assigned(b, hi));
    f.setText(b, "urgent: lunch with Robert (moved)");
    CHECK(f.assigned(b, hi) && !f.assigned(b, lo));  // re-matched: urgent -> High, Low leaves
    f.unassign(b, hi);
    f.setText(b, "urgent lunch");
    CHECK(!f.assigned(b, hi));  // a broken assignment stays broken
    Column pc{people, 12};
    CHECKEQ(f.cellText(a, pc), std::string("Sarah"));
    f.assign(a, bob);
    CHECKEQ(f.cellText(a, pc), std::string("Sarah, Bob"));
    std::string err;
    Column wc{f.WHEN, 15};
    CHECK(f.setCell(a, wc, "11/2 at 2pm", err));
    CHECKEQ(f.cellText(a, wc), std::string("11/02/26 2:00pm"));
    CHECK(!f.setCell(a, wc, "someday", err));
    int cost = f.addCategory("Cost", f.MAIN, CT_NUMERIC);
    CHECK(f.setCell(b, {cost, 8}, "$1,250.50", err));
    CHECKEQ(f.cellText(b, {cost, 8}), std::string("1250.50"));
    CHECK(f.assigned(b, cost));

    // views
    View& v = f.view();
    v.sections = {people, prio};
    v.sort = SORT_ALPHA;
    auto s0 = f.sectionItems(v, 0);
    CHECKEQ((int)s0.size(), 2);
    CHECKEQ(s0[0], a);  // "Call..." < "urgent..."
    f.setDone(a, true);
    CHECK(f.done(a));
    v.hideDone = true;
    CHECKEQ((int)f.sectionItems(v, 0).size(), 1);
    v.hideDone = false;
    v.sort = SORT_WHEN;
    v.sections = {f.MAIN};
    auto s1 = f.sectionItems(v, 0);
    CHECKEQ(s1[0], a);  // dated first, undated last

    // categories: new ones file existing items
    int lunch = f.addCategory("Lunch", f.MAIN);
    CHECK(f.assigned(b, lunch));
    CHECK(f.completions("s", people).size() == 1);
    CHECKEQ(f.pathOf(sarah), std::string("People:Sarah"));
    CHECK(f.moveCategory(lunch, people, 0));
    CHECK(f.isUnder(lunch, people));
    CHECKEQ(f.cats[people].kids[0], lunch);
    CHECK(!f.moveCategory(people, sarah, 0));  // not under its own child

    // discard and undiscard
    f.discardItem(b);
    CHECKEQ((int)f.liveItems().size(), 1);
    CHECKEQ(f.undiscard(), b);
    f.discardCategory(prio);
    CHECK(f.find("High") < 0);
    CHECK(!f.items[b].cats.count(hi));

    // save and load
    f.items[a].note = "line one\nline\ttwo \\ back";
    f.addView("Second", {sarah, bob});
    f.views[1].cols.push_back({cost, 9});
    f.curView = 1;
    std::string p = dir + "/test.agx";
    CHECK(f.saveAs(p, err));
    File g;
    g.today = f.today;
    CHECK(g.load(p, err));
    CHECKEQ((int)g.liveItems().size(), 2);
    CHECKEQ(g.items[0].note, f.items[a].note);
    CHECKEQ(g.curView, 1);
    CHECKEQ(g.views[1].name, std::string("Second"));
    CHECKEQ((int)g.views[1].cols.size(), 2);
    int gs = g.find("Sarah");
    CHECK(gs >= 0 && g.assigned(0, gs));
    CHECK(g.done(0));
    CHECKEQ(g.cellText(0, {g.WHEN, 15}), std::string("11/02/26 2:00pm"));
    CHECKEQ(g.cellText(1, {g.find("Cost"), 8}), std::string("1250.50"));
    CHECK(g.cats[g.find("Bob")].alsoMatch == "Robert;Bobby");
    CHECK(g.isUnder(g.find("Lunch"), g.find("People")));
    CHECK(!g.load(dir + "/nonexistent.agx", err));

    // export / import
    std::string t = g.exportText(true);
    CHECK(t.find("Sarah") != std::string::npos && t.find("line one") != std::string::npos);
    std::string csv = g.exportCSV();
    CHECK(csv.find("\"People\"") != std::string::npos);
    int n = g.importText("- buy milk\n\n* call Bob on Friday\n", g.find("Bob"));
    CHECKEQ(n, 2);
    CHECK(g.assigned((int)g.items.size() - 1, g.find("Bob")));

    // the starter file
    File s;
    s.today = f.today;
    s.nowMin = f.nowMin;
    s.sample();
    CHECKEQ((int)s.views.size(), 3);
    CHECK(s.find("Initial Section") < 0);
    int call = 0;
    CHECK(s.assigned(call, s.find("Sarah")) && s.assigned(call, s.find("Budget")) && s.assigned(call, s.find("Phone calls")));
    CHECK(s.assigned(call, s.find("High")));
    CHECK(!s.sectionItems(s.views[0], 0).empty());

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
