// test_qk.cpp - the Quicken look's money engine (apps/quicken/core), native
#include <cstdio>
#include "qk.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace qk;

static bool has(const Report& r, const std::string& s) {
    for (auto& l : r.lines)
        if (l.find(s) != std::string::npos) return true;
    return false;
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    std::string err;
    int today = ymd(2026, 10, 20);
    // ---- dates and money
    int d;
    CHECK(parseDate("10/20/26", today, d) && d == 20261020);
    CHECK(parseDate("1/5", today, d) && d == 20260105);
    CHECK(parseDate("2/29/2024", today, d) && d == 20240229);
    CHECK(!parseDate("2/30/2024", today, d));
    CHECK(parseDate("12/31'99", today, d) && d == 19991231);
    CHECK(addDays(20261231, 1) == 20270101 && addDays(20260301, -1) == 20260228);
    CHECK(addMonths(20260131, 1) == 20260228 && addMonths(20260115, -2) == 20251115);
    CHECK(dateStr(20261020) == "10/20/26");
    Money m;
    CHECK(parseMoney("1,234.56", m) && m == 123456);
    CHECK(parseMoney("$45", m) && m == 4500);
    CHECK(parseMoney("12.50+3*2", m) && m == 1850);
    CHECK(parseMoney("-3.5", m) && m == -350);
    CHECK(!parseMoney("abc", m));
    CHECK(money(123456) == "1,234.56" && money(-5) == "-0.05");
    CHECK(regMoney(123456) == "1,234 56");
    CHECK(checkWords(123456) == "One Thousand Two Hundred Thirty-Four and 56/100");
    CHECK(checkWords(7500) == "Seventy-Five and 00/100");
    CHECK(checkWords(100000000) == "One Million and 00/100");

    // ---- accounts, transfers
    File f;
    f.defaultCategories();
    CHECK(f.findCat("auto:fuel") >= 0 && f.findCat("Auto") >= 0);
    int ck = f.addAccount("Checking", AC_BANK, 100000, 20261001);
    int sv = f.addAccount("Savings", AC_BANK, 0, 20261001);
    CHECK(f.balance(ck) == 100000 && f.countTx(ck) == 1);
    Txn t;
    t.date = 20261005;
    t.payee = "Safeway";
    t.cat = "Groceries";
    t.amt = -4321;
    t.num = "101";
    f.add(ck, t);
    Txn x;
    x.date = 20261006;
    x.payee = "To savings";
    x.cat = "[savings]";
    x.amt = -20000;
    int xi = f.add(ck, x);
    CHECK(f.balance(ck) == 100000 - 4321 - 20000);
    CHECK(f.balance(sv) == 20000);
    CHECK(f.acc[ck].tx[xi].cat == "[Savings]" && f.acc[ck].tx[xi].link != 0);
    // change the transfer's amount: the other side follows
    Txn y = f.acc[ck].tx[xi];
    y.amt = -25000;
    xi = f.update(ck, xi, y);
    CHECK(f.balance(sv) == 25000);
    // make it an ordinary payment: the other side goes
    y = f.acc[ck].tx[xi];
    y.cat = "Misc";
    xi = f.update(ck, xi, y);
    CHECK(f.balance(sv) == 0 && f.countTx(sv) == 1);
    // and back to a transfer, then delete it
    y = f.acc[ck].tx[xi];
    y.cat = "[Savings]";
    xi = f.update(ck, xi, y);
    CHECK(f.balance(sv) == 25000);
    f.remove(ck, xi);
    CHECK(f.balance(sv) == 0 && f.balance(ck) == 100000 - 4321);
    // sorting by date
    Txn early;
    early.date = 20261002;
    early.payee = "Early";
    early.amt = 100;
    int ei = f.add(ck, early);
    CHECK(ei == 1);
    CHECK(f.balanceThrough(ck, 1) == 100100);
    CHECK(f.balanceAt(ck, 20261003) == 100100);
    // splits
    Txn s;
    s.date = 20261010;
    s.payee = "Longs";
    s.amt = -3000;
    s.splits = {{"Medical", "", -2000}, {"Household", "", -1000}};
    f.add(ck, s);
    // quickfill
    f.memorize(t);
    CHECK(f.completePayee("saf") == "Safeway");
    CHECK(f.recall("SAFEWAY") && f.recall("SAFEWAY")->cat == "Groceries");
    CHECK(f.completeCat("gro") == "Groceries" && f.completeCat("[sa") == "[Savings]");
    CHECK(f.catKnown("Groceries") && f.catKnown("[Checking]") && !f.catKnown("Nonesuch") && f.catKnown("Dining/Business"));
    // rename keeps transfers
    Txn z;
    z.date = 20261011;
    z.cat = "[Savings]";
    z.amt = -500;
    f.add(ck, z);
    f.renameAccount(sv, "Nest Egg");
    CHECK(f.catKnown("[Nest Egg]") && f.balance(sv) == 500);
    bool found = false;
    for (auto& tt : f.acc[ck].tx) found = found || tt.cat == "[Nest Egg]";
    CHECK(found);
    // reconcile
    for (auto& tt : f.acc[ck].tx) if (tt.payee == "Safeway") tt.clr = '*';
    CHECK(f.cleared(ck, false) == 100000 - 4321 && f.cleared(ck, true) == 100000);
    f.finishReconcile(ck, -100, 20261015);
    CHECK(f.cleared(ck, true) == 100000 - 4321 - 100);
    // checks to print
    Txn w;
    w.date = 20261012;
    w.num = "****";
    w.payee = "Dr. Park";
    w.amt = -7500;
    f.add(ck, w);
    int n;
    CHECK(f.checksToPrint(ck, &n) == 7500 && n == 1);
    CHECK(f.numberChecks(ck, 1050) == 1 && f.checksToPrint(ck) == 0);

    // ---- QIF round trip
    f.path = dir + "/QDATA.QIF";
    CHECK(f.save(err));
    File g;
    CHECK(g.load(f.path, err));
    CHECK(g.acc.size() == 2 && g.acc[1].name == "Nest Egg");
    CHECK(g.balance(0) == f.balance(0) && g.balance(1) == f.balance(1));
    CHECK(g.cats.size() == f.cats.size());
    CHECK(g.recall("Safeway") != nullptr);
    int li = -1;
    for (int i = 0; i < g.countTx(0); ++i) if (g.acc[0].tx[i].cat == "[Nest Egg]") li = i;
    CHECK(li >= 0 && g.acc[0].tx[li].link != 0);   // transfers paired up again
    bool split = false;
    for (auto& tt : g.acc[0].tx) split = split || (tt.payee == "Longs" && tt.splits.size() == 2);
    CHECK(split);
    // a QIF from somewhere else: one bank register, no account list
    File h;
    CHECK(h.fromQif("!Type:Bank\nD1/ 5'26\nT-12.34\nPCoffee\nLDining\n^\nD1/6/2026\nT100\nPPay\nLSalary\nCX\n^\n", err));
    CHECK(h.acc.size() == 1 && h.balance(0) == 8766 && h.findCat("Dining") >= 0);
    CHECK(!h.fromQif("!Type:Bank\nDnonsense\n^\n", err));

    // ---- reports
    File r;
    r.sample(today);
    CHECK(r.acc.size() == 4 && r.findAcct("visa") == 2);
    Report cf = r.report(RP_CASHFLOW, ymd(2026, 1, 1), today, -1, today, "QDATA");
    CHECK(has(cf, "CASH FLOW REPORT") && has(cf, "Salary Income") && has(cf, "OVERALL TOTAL"));
    CHECK(!has(cf, "TO Savings"));           // internal transfers left out of an all-accounts report
    CHECK(has(cf, "Automobile Expenses:") && has(cf, "Total Automobile Expenses"));
    Report cf1 = r.report(RP_CASHFLOW, ymd(2026, 1, 1), today, 0, today, "QDATA");
    CHECK(has(cf1, "TO Savings"));
    Report nw = r.report(RP_NETWORTH, 0, today, -1, today, "QDATA");
    CHECK(has(nw, "TOTAL ASSETS") && has(nw, "Visa") && has(nw, "TOTAL LIABILITIES"));
    Report it = r.report(RP_ITEMIZED, ymd(2026, 1, 1), today, -1, today, "QDATA");
    CHECK(has(it, "Total Groceries") && has(it, "Safeway"));
    Report tx = r.report(RP_TAX, ymd(2026, 1, 1), today, -1, today, "QDATA");
    CHECK(has(tx, "Salary") && !has(tx, "Total Groceries"));
    Report mc = r.report(RP_MISSING, ymd(2026, 1, 1), today, 0, today, "QDATA");
    CHECK(has(mc, "MISSING CHECK"));
    Report tr = r.report(RP_TRANSACTION, ymd(2026, 1, 1), today, 0, today, "QDATA");
    CHECK(has(tr, "--Splits--") && has(tr, "Prescripti"));

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
