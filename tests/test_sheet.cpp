// test_sheet.cpp - the spreadsheet engine: formulas, functions, formats, commands, files
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include "sheet.h"
using namespace sheet;

static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9 * std::max(1.0, std::fabs(b)); }
static double N(Sheet& s, const char* a) { Range r; parseRange(a, r); return s.value(r.c1, r.r1).n; }
static std::string S(Sheet& s, const char* a) { Range r; parseRange(a, r); return s.value(r.c1, r.r1).s; }
static ValType T(Sheet& s, const char* a) { Range r; parseRange(a, r); return s.value(r.c1, r.r1).t; }
static std::string C(Sheet& s, const char* a) { Range r; parseRange(a, r); return s.contents(r.c1, r.r1); }
static bool E(Sheet& s, const char* a, const char* v) {
    Range r; parseRange(a, r); std::string err;
    bool ok = s.enter(r.c1, r.r1, v, err);
    if (!ok) std::printf("  (enter %s %s: %s)\n", a, v, err.c_str());
    return ok;
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    {
        Sheet s;
        E(s, "A1", "10"); E(s, "A2", "20"); E(s, "A3", "30.5");
        E(s, "A4", "@SUM(A1..A3)");
        CHECK(near(N(s, "A4"), 60.5));
        E(s, "B1", "+A1*2+A2^2");  // ^ binds tighter
        CHECK(near(N(s, "B1"), 420));
        E(s, "B2", "-2^2");
        CHECK(near(N(s, "B2"), -4));
        E(s, "B3", "(A1+A2)/4");
        CHECK(near(N(s, "B3"), 7.5));
        CHECK(C(s, "B3") == "(A1+A2)/4");
        CHECK(C(s, "B1") == "+A1*2+A2^2");
        E(s, "C1", "Hello");
        CHECK(C(s, "C1") == "'Hello");
        E(s, "C2", "+C1&\" world\"");
        CHECK(S(s, "C2") == "Hello world");
        E(s, "C3", "@IF(A1>5,\"big\",\"small\")");
        CHECK(S(s, "C3") == "big");
        E(s, "C4", "@AVG(A1..A3)"); CHECK(near(N(s, "C4"), 60.5 / 3));
        E(s, "C5", "@COUNT(A1..C3)"); CHECK(near(N(s, "C5"), 9));
        E(s, "C6", "@MAX(A1..A3)-@MIN(A1..A3)"); CHECK(near(N(s, "C6"), 20.5));
        E(s, "C7", "1/0"); CHECK(T(s, "C7") == V_ERR);
        E(s, "C8", "+C7+1"); CHECK(T(s, "C8") == V_ERR);
        E(s, "C9", "@ISERR(C7)"); CHECK(near(N(s, "C9"), 1));
        E(s, "D1", "@ROUND(2.567,2)"); CHECK(near(N(s, "D1"), 2.57));
        E(s, "D2", "@PMT(10000,0.01,12)"); CHECK(std::fabs(N(s, "D2") - 888.4878867) < 1e-6);
        E(s, "D3", "@DATE(89,10,19)"); CHECK(near(N(s, "D3"), 32800));
        E(s, "D4", "@YEAR(D3)"); CHECK(near(N(s, "D4"), 89));
        E(s, "D5", "@DATE(1900,3,1)"); CHECK(near(N(s, "D5"), 61));
        E(s, "D6", "@MID(\"spreadsheet\",6,5)"); CHECK(S(s, "D6") == "sheet");
        E(s, "D7", "@FIND(\"sheet\",\"spreadsheet\",0)"); CHECK(near(N(s, "D7"), 6));
        E(s, "D8", "@VLOOKUP(25,A1..B3,1)"); CHECK(near(N(s, "D8"), -4));
        E(s, "D9", "@CHOOSE(1,\"a\",\"b\",\"c\")"); CHECK(S(s, "D9") == "b");
        E(s, "D10", "@UPPER(\"abc\")&@STRING(3.14159,2)"); CHECK(S(s, "D10") == "ABC3.14");
        E(s, "D11", "@IRR(0.1,E1..E4)");
        E(s, "E1", "-1000"); E(s, "E2", "500"); E(s, "E3", "400"); E(s, "E4", "300");
        CHECK(std::fabs(N(s, "D11") - 0.1065168124) < 1e-6);
        E(s, "D12", "#NOT#(A1=10)#OR#A2=20"); CHECK(near(N(s, "D12"), 1));
        E(s, "D13", "50%"); CHECK(near(N(s, "D13"), 0.5));
        std::string err;
        CHECK(!s.enter(0, 20, "+A1+", err));
        CHECK(!s.enter(0, 20, "@NOSUCH(1)", err));
        // circular
        E(s, "F1", "+F2+1"); E(s, "F2", "+F1");
        CHECK(s.circular);
        s.eraseRange(Range(5, 0, 5, 1)); CHECK(!s.circular);
        // natural order: A long chain written bottom-up
        Sheet t;
        for (int i = 0; i < 3000; ++i) { std::string e; t.enter(0, i, i == 2999 ? "1" : "+A" + std::to_string(i + 2) + "+1", e); }
        CHECK(near(t.value(0, 0).n, 3000));
    }
    {   // copy with relative/absolute, move, insert/delete
        Sheet s;
        E(s, "A1", "1"); E(s, "A2", "2"); E(s, "B1", "+A1*$A$1"); 
        s.copyTo(Range(1, 0, 1, 0), Range(1, 1, 1, 4));
        CHECK(C(s, "B2") == "+A2*$A$1");
        CHECK(near(N(s, "B2"), 2));
        E(s, "C1", "@SUM(A1..A2)");
        s.insertRows(1, 2);  // two rows above row 2
        CHECK(C(s, "C1") == "@SUM(A1..A4)");
        CHECK(C(s, "B4") == "+A4*$A$1");
        s.deleteRows(1, 2);
        CHECK(C(s, "C1") == "@SUM(A1..A2)");
        s.insertCols(0, 1);
        CHECK(C(s, "D1") == "@SUM(B1..B2)");
        s.deleteCols(0, 1);
        E(s, "D1", "+A2");
        s.deleteRows(1, 1);
        CHECK(C(s, "D1") == "+ERR");
        CHECK(T(s, "D1") == V_ERR);
        Sheet m;
        E(m, "A1", "5"); E(m, "B1", "+A1*2");
        m.move(Range(0, 0, 0, 0), 4, 4);
        CHECK(C(m, "B1") == "+E5*2"); CHECK(near(N(m, "B1"), 10));
        // names
        Sheet n;
        E(n, "A1", "3"); E(n, "A2", "4");
        n.names.push_back({"PARTS", Range(0, 0, 0, 1)});
        E(n, "B1", "@SUM(parts)"); CHECK(near(N(n, "B1"), 7)); CHECK(C(n, "B1") == "@SUM(PARTS)");
        n.insertRows(0, 1); CHECK(n.names[0].r.r1 == 1 && n.names[0].r.r2 == 2);
        // sort
        Sheet o;
        E(o, "A1", "pear"); E(o, "B1", "3");
        E(o, "A2", "apple"); E(o, "B2", "1");
        E(o, "A3", "fig"); E(o, "B3", "2");
        E(o, "C1", "+B1*10"); E(o, "C2", "+B2*10"); E(o, "C3", "+B3*10");
        o.sort(Range(0, 0, 2, 2), 1, true, -1, true);
        CHECK(S(o, "A1") == "apple" && S(o, "A3") == "pear");
        CHECK(near(N(o, "C1"), 10) && C(o, "C1") == "+B1*10");
        o.sort(Range(0, 0, 2, 2), 0, false, -1, true);
        CHECK(S(o, "A1") == "pear");
        // fill
        Sheet f;
        f.fill(Range(0, 0, 0, 9), 1, 2, 7);
        CHECK(near(N(f, "A4"), 7) && T(f, "A5") == V_EMPTY);
    }
    {   // formats
        bool fit;
        CHECK(formatNumber(1234.5, F_FIXED | 2, 9, &fit) == " 1234.50 ");
        CHECK(formatNumber(-1234.5, F_CURRENCY | 2, 12, &fit) == " ($1,234.50)");
        CHECK(formatNumber(1234567, F_COMMA | 0, 9, &fit) == "*********");
        CHECK(formatNumber(0.256, F_PERCENT | 1, 9, &fit) == "   25.6% ");
        CHECK(formatNumber(123456789, F_FIXED | 2, 9, &fit) == "*********" && !fit);
        CHECK(formatNumber(32800, F_D1, 10, &fit) == "19-Oct-89 ");
        CHECK(formatNumber(32800, F_D4, 9, &fit) == "10/19/89 ");
        CHECK(formatNumber(0.75, F_D7, 9, &fit) == "06:00 PM ");
        CHECK(formatNumber(1.0 / 3, F_GENERAL, 9, &fit) == "0.333333 ");
        CHECK(formatNumber(123456789012.0, F_GENERAL, 9, &fit) == "1.23E+11 ");
        CHECK(formatNumber(42, F_GENERAL, 9, &fit) == "      42 ");
        CHECK(formatNumber(1234.5, F_SCI | 2, 10, &fit) == " 1.23E+03 ");
        CHECK(formatNumber(3, F_PLUSMINUS, 9, &fit) == "     +++ ");
        Sheet s;
        E(s, "A1", "Long label runs over");
        E(s, "C1", "5");
        std::string row = s.rowText(0, 0, 3);
        CHECK(row.substr(0, 18) == "Long label runs ov");
        CHECK(row.substr(18, 9) == "       5 ");
        E(s, "A2", "^mid"); E(s, "B2", "\"right"); E(s, "C2", "\\-=");
        row = s.rowText(1, 0, 2);
        CHECK(row == "   mid      right -=-=-=-=-");
    }
    {   // CSV
        Sheet s;
        s.loadCSV("Quarter,Sales,Costs\r\nQ1,120,80\r\n\"Q2, late\",150,\"95\"\r\n", 0, 0, false);
        CHECK(S(s, "A1") == "Quarter" && near(N(s, "B2"), 120) && S(s, "A3") == "Q2, late" && T(s, "C3") == V_STR);
        CHECK(s.saveCSV(Range(0, 0, 2, 2)) == "Quarter,Sales,Costs\r\nQ1,120,80\r\n\"Q2, late\",150,\"95\"\r\n");
    }
    {   // WK1 round trip
        Sheet s;
        E(s, "A1", "Item"); E(s, "B1", "^Qty"); E(s, "C1", "\"Price");
        E(s, "A2", "Widget"); E(s, "B2", "3"); E(s, "C2", "2.5");
        E(s, "A3", "Gadget"); E(s, "B3", "40000"); E(s, "C3", "-1.25");
        E(s, "D2", "+B2*C2"); E(s, "D3", "+B3*$C$3"); E(s, "D4", "@SUM(D2..D3)");
        E(s, "D5", "@IF(D4>0,\"profit\",\"loss\")&\"!\"");
        E(s, "D6", "@ROUND(@AVG(B2..B3),1)");
        E(s, "D7", "@DATE(2026,10,19)"); s.formatRange(Range(3, 6, 3, 6), F_D1);
        s.formatRange(Range(2, 1, 2, 2), F_CURRENCY | 2);
        s.setWidth(0, 14);
        s.names.push_back({"TOTAL", Range(3, 3, 3, 3)});
        E(s, "E1", "+TOTAL*2");
        E(s, "A5", "Caf\xC3\xA9");
        std::string bin = s.saveWK1();
        std::ofstream(dir + "/t.wk1", std::ios::binary) << bin;
        Sheet r;
        std::string err;
        CHECK(r.loadWK1(bin, err));
        CHECK(C(r, "D3") == "+B3*$C$3");
        CHECK(C(r, "D5") == "@IF(D4>0,\"profit\",\"loss\")&\"!\"");
        CHECK(S(r, "D5") == "loss!");
        CHECK(near(N(r, "D4"), 3 * 2.5 - 40000 * 1.25));
        CHECK(near(N(r, "E1"), 2 * N(r, "D4")));
        CHECK(S(r, "A5") == "Caf\xC3\xA9");
        CHECK(r.width[0] == 14 && (r.get(2, 1)->fmt & 0x7F) == (F_CURRENCY | 2));
        CHECK(r.names.size() == 1 && r.names[0].name == "TOTAL");
        CHECK(C(r, "C1") == "\"Price");
    }
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
