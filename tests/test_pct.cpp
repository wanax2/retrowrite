// test_pct.cpp - PC Tools Desktop's calculators (apps/pctools/core), native
#include <cmath>
#include <cstdio>
#include "pct.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace pct;
static bool near(double a, double b, double tol = 0.01) { return std::fabs(a - b) <= tol; }
static std::string keys(Prog& p, const char* k) {
    for (; *k; ++k) p.key(*k);
    return p.display();
}

int main() {
    // a $200,000 mortgage at 6%/12 for 360 months: payment -1199.10
    Tvm t;
    t.n = 360; t.i = 0.5; t.pv = 200000; t.fv = 0;
    CHECK(t.solve(TV_PMT) && near(t.pmt, -1199.10));
    // back again: the rate, the term, the amount
    t.i = 0;
    CHECK(t.solve(TV_I) && near(t.i, 0.5, 1e-6));
    t.n = 0;
    CHECK(t.solve(TV_N) && near(t.n, 360, 1e-6));
    t.pv = 0;
    CHECK(t.solve(TV_PV) && near(t.pv, 200000, 0.5));
    // savings: $100 a month at 0.5% for 120 months grows to 16,387.93
    Tvm s;
    s.n = 120; s.i = 0.5; s.pv = 0; s.pmt = -100;
    CHECK(s.solve(TV_FV) && near(s.fv, 16387.93));
    // no interest
    Tvm z;
    z.n = 10; z.i = 0; z.pv = 1000;
    CHECK(z.solve(TV_PMT) && near(z.pmt, -100));
    CHECK(!Tvm().solve(TV_PMT));
    double in, pr, bal;
    amortize(200000, 0.5, -1199.10, 1, in, pr, bal);
    CHECK(near(in, 1000) && near(pr, 199.10) && near(bal, 199800.90));

    // programmer's calculator
    Prog p;
    CHECK(keys(p, "255=") == "255");
    p.base = 16;
    CHECK(p.display() == "FF" && p.in(2) == "11111111" && p.in(8) == "377");
    CHECK(keys(p, "#1F+1=") == "20");
    CHECK(keys(p, "#F0&3C=") == "30");
    CHECK(keys(p, "#0~") == "FFFFFFFF");
    p.base = 10;
    CHECK(p.display() == "-1");
    CHECK(keys(p, "#7/0=") == "Error" && p.error());
    CHECK(keys(p, "#1<4=") == "16");
    CHECK(keys(p, "#17%5=") == "2");
    p.base = 2;
    CHECK(keys(p, "#1012") == "101");  // 2 is not a binary digit
    CHECK(toBase(-2, 16) == "FFFFFFFE" && toBase(10, 8) == "12");

    // scientific
    std::string err;
    CHECK(near(eval("2*sin(30)+sqrt(16)^2", true, 0, err), 17, 1e-9) && err.empty());
    CHECK(near(eval("2^3^2", false, 0, err), 512, 1e-9));
    CHECK(near(eval("-(3+4)*2", false, 0, err), -14, 1e-9));
    CHECK(near(eval("ln(e)+log(1000)", false, 0, err), 4, 1e-9));
    CHECK(near(eval("5!", false, 0, err), 120, 1e-9));
    CHECK(near(eval("ans*2", false, 21, err), 42, 1e-9));
    CHECK(near(eval("1.5e3/3", false, 0, err), 500, 1e-9));
    eval("1/0", false, 0, err);
    CHECK(!err.empty());
    eval("sin(", false, 0, err);
    CHECK(!err.empty());
    eval("2+foo", false, 0, err);
    CHECK(!err.empty());
    CHECK(fmt(1.0 / 3) == "0.333333333333" || fmt(1.0 / 3) == "0.33333333333");
    CHECK(fmt(42) == "42" && fmt(-0.5) == "-0.5" && fmt(2.5e15).find('e') != std::string::npos);
    CHECK(commas(1234567) == "1,234,567" && commas(12) == "12");

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
