// test_fc.cpp - First Choice's forms database (apps/fc/core), native
#include <cstdio>
#include "fcdb.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace fc;
int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    auto f = parseForm({"Name: xxxxxxxx    Phone: yyyy", "  First name:   ", "Total:"});
    CHECK(f.size() == 4);
    CHECK(f[0].name == "Name" && f[0].line == 0 && f[0].col == 6 && f[0].width == 11);
    CHECK(f[1].name == "Phone" && f[1].col == 25);
    CHECK(f[2].name == "First name" && f[2].line == 1);
    CHECK(f[3].name == "Total");
    CHECK(Db::matches("Smith", "smith"));
    CHECK(!Db::matches("Smithers", "smith"));
    CHECK(Db::matches("Smithers", "smith.."));
    CHECK(Db::matches("Goldsmith", "..smith"));
    CHECK(Db::matches("Arrowsmithery", "..smith.."));
    CHECK(!Db::matches("Jones", "..smith.."));
    CHECK(Db::matches("Jones", "/smith"));
    CHECK(Db::matches("150", ">100") && !Db::matches("50", ">100"));
    CHECK(Db::matches("1,250", ">=1000"));
    CHECK(Db::matches("120", "100->200") && !Db::matches("220", "100->200"));
    CHECK(Db::matches("10/02/26", ">09/30/26") && !Db::matches("08/21/26", ">09/30/26"));
    CHECK(Db::matches("Boston", "B->C"));
    CHECK(!Db::matches("", ">1"));
    Db d;
    d.sample();
    CHECK(d.fields.size() == 10);
    int city = d.field("city"), amount = d.field("Amount");
    CHECK(city >= 0 && amount >= 0);
    std::vector<std::string> crit(d.fields.size());
    crit[city] = "boston";
    CHECK(d.search(crit).size() == 2);
    crit[amount] = ">100";
    CHECK(d.search(crit).size() == 1);
    d.sort(amount, true);
    CHECK(d.recs[0][0] == "Lisa Park");
    d.sort(d.field("Name"), false);
    CHECK(d.recs[0][0] == "Bob Grant");
    // a changed form keeps the values by field name
    std::vector<std::string> nf = d.form;
    nf.push_back("  Email: ");
    std::string err;
    CHECK(d.setForm(nf, err) && d.fields.size() == 11 && d.recs[0][0] == "Bob Grant" && d.recs[0][10].empty());
    d.path = dir + "/test.fol";
    CHECK(d.save(err));
    Db e;
    CHECK(e.load(d.path, err));
    CHECK(e.recs.size() == 4 && e.fields.size() == 11 && e.recs[2][e.field("City")] == d.recs[2][d.field("City")]);
    CHECK(e.csv().find("Name,Phone,Company") == 0);
    CHECK(!e.setForm({"no fields here"}, err));
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
