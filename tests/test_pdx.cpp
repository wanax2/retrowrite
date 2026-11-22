// test_pdx.cpp - the Paradox look's tables and Query By Example (apps/pdx/core), native
#include <cstdio>
#include <map>
#include "pdx.h"
#include "xbase.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace pdx;

static std::map<std::string, Table> tabs;
static Table* get(const std::string& n) {
    auto it = tabs.find(upper(n));
    return it == tabs.end() ? nullptr : &it->second;
}
static void reset() {
    tabs.clear();
    for (const char* n : {"CUSTOMER", "ORDERS", "STOCK"}) tabs[n].sample(n);
}
static QImage img(const std::string& t, std::vector<QRow> rows) {
    QImage q;
    Table* tb = get(t);
    q.table = tb->name;
    q.fields = tb->fields;
    for (auto& r : rows) {
        r.check.resize(tb->fields.size(), CK_NONE);
        r.text.resize(tb->fields.size());
    }
    q.rows = rows;
    return q;
}
// a row from {field, check, text} triples
struct C { const char* f; int ck; const char* t; };
static QRow row(const std::string& t, std::vector<C> cs, const char* op = "") {
    Table* tb = get(t);
    QRow r;
    r.op = op;
    r.check.assign(tb->fields.size(), CK_NONE);
    r.text.assign(tb->fields.size(), "");
    for (auto& c : cs) {
        int f = tb->field(c.f);
        if (f < 0) { std::printf("no field %s\n", c.f); continue; }
        r.check[f] = c.ck;
        r.text[f] = c.t;
    }
    return r;
}
static double today() { return xb::julian(2026, 10, 20); }
static QResult run(std::vector<QImage> q) { return runQuery(q, get, today()); }
static std::string col(const QResult& r, int f, const char* sep = ",") {
    std::string o;
    for (auto& rw : r.answer.rows) o += (o.empty() ? "" : sep) + show(rw[f], r.answer.fields[f]);
    return o;
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "/tmp";
    std::string err;
    // ---- values
    Field n{"Amt", "N"}, m{"Price", "$"}, s{"Qty", "S"}, d{"When", "D"}, a{"Name", "A5"};
    V v;
    CHECK(parse("1,250.5", n, v, err) && v.n == 1250.5 && show(v, n) == "1250.5");
    CHECK(parse("$1234.567", m, v, err) && show(v, m) == "1,234.57");
    CHECK(parse("(12)", m, v, err) && show(v, m) == "(12.00)");
    CHECK(!parse("1.5", s, v, err) && !parse("40000", s, v, err) && parse("-7", s, v, err));
    CHECK(parse("10/2/26", d, v, err) && show(v, d) == "10/02/26");
    CHECK(parse("2-Oct-1989", d, v, err) && show(v, d) == "10/02/89");
    CHECK(!parse("2/30/26", d, v, err));
    CHECK(!parse("abcdef", a, v, err) && parse("abc", a, v, err) && v.s == "abc");
    CHECK(parse("", n, v, err) && v.blank());
    CHECK(validType("a20") && validType("$") && !validType("A0") && !validType("A256") && !validType("X"));
    CHECK(compare(V(), V::N(-5)) < 0 && compare(V::A("apple"), V::A("Banana")) < 0);

    // ---- tables on disk: .DBF + .PXS
    reset();
    Table& c = tabs["CUSTOMER"];
    c.path = dir + "/CUSTOMER.DBF";
    c.rows[1][c.field("Phone")] = V();   // a blank
    CHECK(c.save(err));
    Table c2;
    CHECK(c2.load(c.path, err));
    CHECK(c2.name == "CUSTOMER" && c2.keyCount == 1 && c2.fields.size() == 7);
    CHECK(c2.fields[0].name == "Cust ID" && c2.fields[0].type == "S" && c2.fields[6].type == "$");
    CHECK(c2.rows.size() == 6 && c2.rows[2][1].s == "Lisa Park" && c2.rows[1][5].blank());
    CHECK(c2.rows[2][6].n == 10000);
    {   // a .DBF without its .PXS: the structure comes from the .DBF
        std::remove((dir + "/CUSTOMER.PXS").c_str());
        Table c3;
        CHECK(c3.load(c.path, err) && c3.fields[0].name == "Cust Id" && c3.fields[1].type == "A20" && c3.keyCount == 0);
        CHECK(c3.fields[6].name == "Credit Lim" && c3.fields[6].type == "$");
    }
    Table o2 = tabs["ORDERS"];
    o2.path = dir + "/ORDERS.DBF";
    CHECK(o2.save(err));
    Table o3;
    CHECK(o3.load(o2.path, err) && o3.rows[4][2].n == xb::julian(2026, 9, 14) && o3.rows[4][5].n == 39.95);
    // keys
    std::vector<V> dup = c.rows[0];
    CHECK(c.findKey(dup) == 0 && c.findKey(dup, 0) < 0);
    std::vector<V> nr = c.blankRow();
    nr[0] = V::N(1000);
    c.rows.push_back(nr);
    c.sortByKey();
    CHECK(c.rows[0][0].n == 1000);
    // CSV out and in
    std::string csv = tabs["STOCK"].csv();
    CHECK(csv.find("Item,In Stock,Reorder At,Unit Cost\r\nDesk lamp,14,20,18.40") == 0);
    Table st;
    st.fields = tabs["STOCK"].fields;
    st.keyCount = 1;
    CHECK(st.importCsv(csv, true, err) && st.rows.size() == 5 && st.rows[4][3].n == 11.10);
    CHECK(st.importCsv("Desk lamp,1,1,1\r\nWidget,x,2,3.5\r\n", false, err) && st.rows.size() == 6 && !err.empty());

    // ---- queries
    reset();
    QResult r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"State", CK_NONE, "MA"}})})});
    CHECK(r.ok && r.kind == "ANSWER" && r.answer.fields.size() == 1 && col(r, 0) == "Sarah Lee,Tom Reyes");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"City", CK_CHECK, ""}})})});
    CHECK(r.ok && col(r, 0) == "Austin,Boston,Chicago,Denver,Portland");      // unique, sorted
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"City", CK_PLUS, ""}})})});
    CHECK(r.ok && r.count == 6 && col(r, 0) == "Boston,Chicago,Denver,Boston,Austin,Portland");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Credit Limit", CK_DESC, ""}})})});
    CHECK(r.ok && col(r, 0) == "10,000.00,7,500.00,5,000.00,3,000.00,2,500.00,1,500.00");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"Credit Limit", CK_NONE, ">=5000"}})})});
    CHECK(r.ok && col(r, 0) == "Ann Smith,Lisa Park,Sarah Lee");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, "S.."}})})});
    CHECK(r.ok && col(r, 0) == "Sarah Lee");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, "..sm@th"}})})});
    CHECK(r.ok && col(r, 0) == "Ann Smith,Joe Smyth");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, "like Ann Smyth"}})})});
    CHECK(r.ok && col(r, 0) == "Ann Smith");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, "sarah lee"}})})});
    CHECK(r.ok && r.count == 0);                                                // exact match is exact
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"State", CK_NONE, "MA or CO"}})})});
    CHECK(r.ok && col(r, 0) == "Lisa Park,Sarah Lee,Tom Reyes");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"State", CK_NONE, "not MA"}, {"Credit Limit", CK_NONE, ">2000, <8000"}})})});
    CHECK(r.ok && col(r, 0) == "Ann Smith,Bob Grant,Joe Smyth");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"State", CK_NONE, "TX"}}),
                              row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"City", CK_NONE, "Denver"}})})});
    CHECK(r.ok && col(r, 0) == "Ann Smith,Lisa Park");                           // two rows: OR
    r = run({img("ORDERS", {row("ORDERS", {{"Order No", CK_CHECK, ""}, {"Date", CK_NONE, ">=10/1/26"}})})});
    CHECK(r.ok && col(r, 0) == "8,9,10");
    r = run({img("ORDERS", {row("ORDERS", {{"Order No", CK_CHECK, ""}, {"Date", CK_NONE, ">=today - 14"}})})});
    CHECK(r.ok && col(r, 0) == "9,10");
    // a join: customers and what they ordered
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Cust ID", CK_NONE, "_c"}, {"Name", CK_CHECK, ""}})}),
             img("ORDERS", {row("ORDERS", {{"Cust ID", CK_NONE, "_c"}, {"Item", CK_CHECK, "Desk lamp"}})})});
    CHECK(r.ok && r.answer.fields.size() == 2 && col(r, 0) == "Ann Smith,Lisa Park,Sarah Lee");
    // calculations
    r = run({img("ORDERS", {row("ORDERS", {{"Order No", CK_CHECK, ""}, {"Qty", CK_NONE, "_q"}, {"Price", CK_NONE, "_p, calc _q * _p as Total"}})})});
    CHECK(r.ok && r.answer.fields[1].name == "Total" && r.answer.fields[1].type == "$" && show(r.answer.rows[4][1], r.answer.fields[1]) == "479.40");
    r = run({img("ORDERS", {row("ORDERS", {{"Order No", CK_CHECK, ""}, {"Qty", CK_NONE, "_q"}, {"Price", CK_NONE, ">_q * 20"}})})});
    CHECK(r.ok && col(r, 0) == "2,4,7,8,9");                               // a condition on an element
    // summaries
    r = run({img("ORDERS", {row("ORDERS", {{"Cust ID", CK_CHECK, ""}, {"Qty", CK_NONE, "calc sum"}})})});
    CHECK(r.ok && r.answer.fields[1].name == "Sum of Qty" && col(r, 1) == "11,11,3,6,15");
    r = run({img("ORDERS", {row("ORDERS", {{"Item", CK_CHECK, ""}, {"Order No", CK_NONE, "calc count"}})})});
    CHECK(r.ok && col(r, 1) == "3,1,2,2,2");
    r = run({img("ORDERS", {row("ORDERS", {{"Item", CK_GROUP, ""}, {"Price", CK_NONE, "calc count all"}})})});
    CHECK(r.ok && r.answer.fields.size() == 1 && col(r, 0) == "1,2,3");        // group-by: groups, not shown
    r = run({img("ORDERS", {row("ORDERS", {{"Price", CK_NONE, "calc average all"}})})});
    CHECK(r.ok && r.count == 1 && std::abs(r.answer.rows[0][0].n - 123.39) < 0.001);
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Cust ID", CK_NONE, "_c"}, {"Name", CK_CHECK, ""}})}),
             img("ORDERS", {row("ORDERS", {{"Cust ID", CK_NONE, "_c"}, {"Qty", CK_NONE, "calc sum"}})})});
    CHECK(r.ok && col(r, 0) == "Ann Smith,Bob Grant,Lisa Park,Sarah Lee,Tom Reyes" && col(r, 1) == "15,11,3,11,6");
    // errors
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"State", CK_NONE, "MA"}})})});
    CHECK(!r.ok && r.err.find("checked") != std::string::npos);
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}, {"Credit Limit", CK_NONE, ">_x"}})})});
    CHECK(!r.ok && r.err.find("_x") != std::string::npos);
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Name", CK_CHECK, ""}})}), img("ORDERS", {row("ORDERS", {{"Item", CK_CHECK, ""}})})});
    CHECK(!r.ok && r.err.find("not linked") != std::string::npos);
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Cust ID", CK_CHECK, ">abc"}})})});
    CHECK(!r.ok);
    // changeto, delete, insert, find
    r = run({img("STOCK", {row("STOCK", {{"Unit Cost", CK_NONE, "_u, changeto _u * 1.1"}, {"Item", CK_NONE, "Toolbox"}})})});
    CHECK(r.ok && r.kind == "CHANGED" && r.count == 1 && get("STOCK")->rows[4][3].n == 12.21 && r.answer.rows[0][3].n == 11.10);
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"State", CK_NONE, "OR"}}, "delete")})});
    CHECK(r.ok && r.kind == "DELETED" && r.count == 1 && get("CUSTOMER")->rows.size() == 5 && r.changedTables[0] == "CUSTOMER");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Cust ID", CK_NONE, "1007"}, {"Name", CK_NONE, "Kim Wu"}, {"State", CK_NONE, "WA"}}, "insert")})});
    CHECK(r.ok && r.kind == "INSERTED" && r.count == 1 && get("CUSTOMER")->rows.back()[1].s == "Kim Wu");
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"Cust ID", CK_NONE, "1007"}, {"Name", CK_NONE, "Again"}}, "insert")})});
    CHECK(r.ok && r.count == 0);                                                // key violation
    r = run({img("CUSTOMER", {row("CUSTOMER", {{"City", CK_NONE, "Austin"}}, "find")})});
    CHECK(r.ok && r.kind == "FIND" && r.findTable == "CUSTOMER" && r.findRow == 4);
    // insert from another table through example elements
    reset();
    Table& stk = tabs["STOCK"];
    stk.rows.erase(stk.rows.begin());   // no Desk lamp
    r = run({img("ORDERS", {row("ORDERS", {{"Item", CK_NONE, "_i"}, {"Price", CK_NONE, "_p"}})}),
             img("STOCK", {row("STOCK", {{"Item", CK_NONE, "_i"}, {"In Stock", CK_NONE, "0"}, {"Unit Cost", CK_NONE, "_p"}}, "insert")})});
    CHECK(r.ok && r.kind == "INSERTED" && r.count == 1 && stk.rows.size() == 5 && stk.rows[0][0].s == "Desk lamp" && stk.rows[0][3].n == 39.95);
    // the query as script text and back
    std::vector<QImage> q = {img("CUSTOMER", {row("CUSTOMER", {{"Cust ID", CK_NONE, "_c"}, {"Name", CK_CHECK, "S.."}})}),
                             img("ORDERS", {row("ORDERS", {{"Cust ID", CK_NONE, "_c"}, {"Item", CK_DESC, ""}})})};
    std::string qt = queryText(q);
    CHECK(qt.find("Query") == 0 && qt.find("Check S..") != std::string::npos && qt.find("CheckDescending") != std::string::npos);
    std::vector<QImage> q2;
    CHECK(parseQueryText(qt, q2, get, err) && q2.size() == 2 && q2[0].rows[0].check[1] == CK_CHECK && q2[0].rows[0].text[1] == "S.." && q2[1].rows[0].check[3] == CK_DESC);
    r = run(q2);
    CHECK(r.ok && r.answer.fields.size() == 2 && r.count == 3 && show(r.answer.rows[0][1], r.answer.fields[1]) == "Toolbox");
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
