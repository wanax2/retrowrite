// test_prod.cpp - the OS/2 Productivity applets' data (apps/prod/core), native
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "prod.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace prod;

static std::string calc(Calc& c, const std::string& keys) {
    for (char k : keys) c.key(k);
    return c.display();
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    // ---- dates
    CHECK(weekday(20261021) == 3);  // a Wednesday
    CHECK(weekday(19930101) == 5);
    CHECK(addDays(20261231, 1) == 20270101 && addDays(20240301, -1) == 20240229);
    CHECK(fromDayNumber(dayNumber(20000229)) == 20000229);
    CHECK(addMonths(20260131, 1) == 20260228 && addMonths(20260115, -13) == 20241215);
    CHECK(daysInMonth(2024, 2) == 29 && daysInMonth(1900, 2) == 28 && daysInMonth(2000, 2) == 29);
    CHECK(dateText(20261021) == "10-21-26");
    CHECK(longDate(20261021) == "Wednesday, October 21, 2026");
    int d = 0, t = 0;
    CHECK(parseDate("10-21-26", 2026, d) && d == 20261021);
    CHECK(parseDate("1/5", 2027, d) && d == 20270105);
    CHECK(parseDate("12/31/93", 2026, d) && d == 19931231);
    CHECK(!parseDate("2-30-26", 2026, d) && !parseDate("hello", 2026, d));
    CHECK(parseTime("9:30", t) && t == 570);
    CHECK(parseTime("9:30p", t) && t == 21 * 60 + 30);
    CHECK(parseTime("12am", t) && t == 0);
    CHECK(parseTime("1415", t) && t == 14 * 60 + 15);
    CHECK(parseTime("", t) && t == -1);
    CHECK(!parseTime("25:00", t) && !parseTime("9:7", t) && !parseTime("13pm", t));
    CHECK(timeText(570) == "9:30a" && timeText(12 * 60) == "12:00p" && timeText(5) == "12:05a");
    CHECK(time24(21 * 60 + 5) == "21:05");

    // ---- records
    auto f = splitRecord(escField("a|b\\c\nd") + "|x");
    CHECK(f.size() == 2 && f[0] == "a|b\\c\nd" && f[1] == "x");

    // ---- planner
    Planner p;
    PlanEntry e;
    e.date = 20261021; e.start = 600; e.end = 660; e.text = "Staff meeting"; e.symbol = SYM_MEETING;
    p.add(e);
    e.start = 540; e.end = 570; e.text = "Call Dr. Kim"; e.alarm = true; e.symbol = SYM_PHONE;
    p.add(e);
    e.start = -1; e.end = -1; e.text = "Grand rounds slides"; e.alarm = false; e.symbol = SYM_NONE;
    p.add(e);
    e.date = 20261019; e.start = 480; e.text = "Old entry";
    p.add(e);
    auto on = p.on(20261021);
    CHECK(on.size() == 3 && p.items[on[0]].start == -1 && p.items[on[1]].text == "Call Dr. Kim" && p.items[on[2]].start == 600);
    PlanEntry o; o.date = 20261021; o.start = 630; o.end = 700;
    CHECK(p.overlaps(o));
    o.start = 570; o.end = 600;
    CHECK(!p.overlaps(o));
    CHECK(p.search("dr. kim").size() == 1);
    CHECK(p.archiveBefore(20261020) == 1 && p.archive.size() == 1 && p.items.size() == 3);
    Planner p2;
    CHECK(p2.load(p.save()) && p2.items.size() == 3 && p2.archive.size() == 1);
    CHECK(p2.items[1].alarm && p2.items[1].symbol == SYM_PHONE && p2.items[1].end == 570);
    CHECK(p2.restore(0) >= 0 && p2.items.size() == 4 && p2.archive.empty());

    // ---- to-do
    TodoList td;
    Todo a; a.prio = 2; a.text = "Sign out cases"; a.due = 20261022;
    Todo b; b.prio = 1; b.text = "Review budget"; b.due = 20261030;
    Todo c; c.prio = 2; c.text = "Order stains"; c.due = 20261015;
    td.add(a); td.add(b); td.add(c);
    CHECK(td.items[0].text == "Review budget" && td.items[1].text == "Order stains");
    CHECK(td.overdue(1, 20261021) && !td.overdue(0, 20261021));
    td.sortBy = TS_DATE; td.sort();
    CHECK(td.items[0].text == "Order stains" && td.items[2].text == "Review budget");
    td.complete(0, 20261021);
    CHECK(td.items.size() == 2 && td.archive.size() == 1 && td.archive[0].doneDate == 20261021);
    TodoList td2;
    CHECK(td2.load(td.save()) && td2.items.size() == 2 && td2.archive.size() == 1 && td2.sortBy == TS_DATE);

    // ---- alarms
    Alarms al;
    Alarm x; x.time = 9 * 60; x.date = 20261021; x.repeat = R_ONCE; x.msg = "Tumor board";
    Alarm y; y.time = 12 * 60; y.date = 20261019; y.repeat = R_WEEKDAYS; y.msg = "Lunch";
    Alarm z; z.time = 8 * 60; z.date = 20240131; z.repeat = R_MONTHLY; z.msg = "Rent";
    al.items = {x, y, z};
    CHECK(al.due(20261021, 9 * 60).size() == 1 && !al.items[0].on);
    CHECK(al.due(20261021, 9 * 60).empty());          // fired once only
    CHECK(al.due(20261024, 12 * 60).empty());         // a Saturday
    CHECK(al.due(20261023, 12 * 60).size() == 1);
    CHECK(alarmOnDay(al.items[2], 20260228) && !alarmOnDay(al.items[2], 20260227));  // clamped to the month's end
    CHECK(nextAlarm(al.items[1], 20261024, 0) == 202610261200LL);
    CHECK(nextAlarm(al.items[0], 20261021, 0) == 0);  // off
    Alarms al2;
    CHECK(al2.load(al.save()) && al2.items.size() == 3 && al2.items[2].repeat == R_MONTHLY && al2.items[1].fired == 202610231200LL);

    // ---- notepad, stickies
    Notepad np;
    np.pages = {"first page\nline 2", "", "third | page"};
    Notepad np2;
    CHECK(np2.load(np.save()) && np2.pages.size() == 3 && np2.pages[0] == "first page\nline 2" && np2.pages[2] == "third | page");
    Sticky s; s.text = "Call back"; s.x = 300;
    auto st = loadStickies(saveStickies({s, s}));
    CHECK(st.size() == 2 && st[1].x == 300 && st[0].text == "Call back");

    // ---- database
    CardFile cf;
    CHECK(cf.fields() == 8);
    cf.add({"Smith, Ann", "Acme", "", "", "555-1234"});
    cf.add({"Jones, Bob", "", "", "", "", "", "", "met at the conference"});
    cf.add({"Adams, Cy"});
    CHECK(cf.find("conference", 0) == 1 && cf.find("acme", 2) == 0 && cf.find("zzz", 0) == -1);
    CHECK(cf.find("smith", 0, 1) == -1);
    CHECK(cf.phone(0) == "555-1234" && cf.phone(1).empty());
    cf.sortBy(0);
    CHECK(cf.recs[0][0] == "Adams, Cy" && cf.recs[2][0] == "Smith, Ann");
    cf.sortBy(1);
    CHECK(cf.recs[0][1] == "Acme");
    CardFile cf2;
    CHECK(cf2.load(cf.save()) && cf2.recs.size() == 3 && cf2.labels[4] == "Phone");
    CHECK(cf.toCSV().find("\"Smith, Ann\"") != std::string::npos);

    // ---- calculator
    Calc k;
    CHECK(calc(k, "12+30=") == "42.");
    CHECK(calc(k, "C7/2=") == "3.5");
    CHECK(calc(k, "C1/0=") == "E" && k.error());
    CHECK(calc(k, "C2*3+4=") == "10.");
    CHECK(calc(k, "C200+10%") == "20." && calc(k, "=") == "220.");
    CHECK(calc(k, "C9SN") == "-3.");
    CHECK(calc(k, "C5M3MR") == "8." && k.memory());
    CHECK(calc(k, "Z") == "8." && !k.memory());
    CHECK(calc(k, "C1+-2=") == "-1.");   // the last operator wins
    CHECK(calc(k, "C123B") == "12.");
    CHECK(calc(k, "C.5+.25=") == "0.75");
    CHECK(calcFormat(1.0 / 3, 12) == "0.33333333333" && calcFormat(1e13, 12) == "E");
    bool tapeHas = false;
    for (auto& l : k.tape) tapeHas = tapeHas || l.find("0.75 *") != std::string::npos;
    CHECK(tapeHas);

    // ---- seek and scan
    CHECK(wildMatch("*.txt", "Notes.TXT") && !wildMatch("*.txt", "notes.doc"));
    CHECK(wildMatch("a?c*", "abcdef") && wildMatch("*.doc;*.txt", "x.txt") && wildMatch("*.*", "README"));
    CHECK(wildMatch("README.", "readme") && !wildMatch("README.", "readme.txt"));
    namespace fs = std::filesystem;
    fs::path root = fs::path(dir) / "seektest";
    fs::remove_all(root);
    fs::create_directories(root / "sub" / "deep");
    std::ofstream(root / "a.txt") << "hello\nthe quick brown fox\nbye\n";
    std::ofstream(root / "sub" / "b.txt") << "nothing here\n";
    std::ofstream(root / "sub" / "deep" / "c.txt") << "A QUICK test\n";
    std::ofstream(root / "sub" / "d.doc") << "quick but not a txt\n";
    Seek sk;
    sk.start({root.u8string()}, "*.txt", "quick");
    while (sk.step(3)) {}
    CHECK(sk.hits.size() == 2 && sk.matched == 2 && sk.files == 4 && sk.dirs == 3);
    bool line2 = false;
    for (auto& h : sk.hits) line2 = line2 || (h.line == 2 && h.text == "the quick brown fox");
    CHECK(line2);
    sk.start({root.u8string()}, "*.doc;*.txt", "", false);
    while (sk.step()) {}
    CHECK(sk.hits.size() == 1 && sk.hits[0].line == 0);
    fs::remove_all(root);

    // ---- tune
    CHECK(Tune::freq(9) > 439.9 && Tune::freq(9) < 440.1 && Tune::freq(-3) > 219.9 && Tune::freq(-3) < 220.1);
    CHECK(Tune::pitchName(0) == "C4" && Tune::pitchName(13) == "C#5" && Tune::pitchName(-1) == "B3" && Tune::pitchName(-100) == "Rest");
    Tune tu; tu.title = "Scale"; tu.tempo = 90;
    tu.notes = {{0, 4}, {2, 8}, {-100, 2}};
    CHECK(tu.ms(tu.notes[0]) == 666 && tu.ms(tu.notes[2]) == 1333);
    Tune tu2;
    CHECK(tu2.load(tu.save()) && tu2.notes.size() == 3 && tu2.tempo == 90 && tu2.notes[2].pitch == -100 && tu2.title == "Scale");

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
