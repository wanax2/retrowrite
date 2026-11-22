// test_qa.cpp - Q&A's Intelligent Assistant (apps/qa/core), native
#include <cstdio>
#include "qaia.h"
static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static fc::Db sample() {
    fc::Db d;
    std::string err;
    d.setForm({"Name: ", "Company: ", "City: ", "State: ", "Balance: ", "Last Order: "}, err);
    auto add = [&](std::vector<std::string> v) { d.recs.push_back(v); };
    add({"Ann Smith", "Smith & Daughters", "Columbus", "OH", "1250.50", "03/14/89"});
    add({"Bob Grant", "Grant Hardware", "Chicago", "IL", "310.00", "07/01/89"});
    add({"Lisa Park", "Park Design", "Cleveland", "OH", "75.25", "11/20/88"});
    add({"Tom Reyes", "Reyes Imports", "Boston", "MA", "4410.75", "02/08/90"});
    add({"Joe Smyth", "Harbor Supply", "Toledo", "OH", "980.00", "05/30/89"});
    add({"Nora Chen", "Cascade Lumber", "Seattle", "WA", "0", "06/17/88"});
    return d;
}
static std::string names(const fc::Db& d, const qa::Answer& a) {
    std::string s;
    for (int i : a.rows) s += (s.empty() ? "" : ",") + d.recs[i][0];
    return s;
}

int main() {
    fc::Db d = sample();
    qa::Assistant ia;
    ia.defaultSynonyms(d);
    qa::Request r = ia.ask(d, "Show me the names and cities of the customers in Ohio who owe more than 500, sorted by name");
    CHECK(r.ok);
    CHECK(r.show.size() == 2 && r.show[0] == 0 && r.show[1] == 2);
    CHECK(r.conds.size() == 2);
    CHECK(r.sortField == 0);
    qa::Answer a = ia.run(d, r);
    CHECK(names(d, a) == "Ann Smith,Joe Smyth");
    CHECK(r.restate.find("State is OH") != std::string::npos && r.restate.find("Balance is greater than 500") != std::string::npos);
    std::printf("%s\n", r.restate.c_str());

    r = ia.ask(d, "How many customers are in Ohio?");
    a = ia.run(d, r);
    CHECK(r.agg == qa::AG_COUNT && a.summary == "There are 3 forms.");
    std::printf("%s / %s\n", r.restate.c_str(), a.summary.c_str());

    r = ia.ask(d, "What is the total balance of the customers in Ohio?");
    a = ia.run(d, r);
    CHECK(r.agg == qa::AG_SUM && a.summary.find("2,305.75") != std::string::npos);
    std::printf("%s / %s\n", r.restate.c_str(), a.summary.c_str());

    r = ia.ask(d, "Who owes the most?");
    a = ia.run(d, r);
    CHECK(r.agg == qa::AG_MAX && names(d, a) == "Tom Reyes");
    std::printf("%s / %s\n", r.restate.c_str(), a.summary.c_str());

    r = ia.ask(d, "List the companies in Boston");
    a = ia.run(d, r);
    CHECK(names(d, a) == "Tom Reyes" && r.show.size() == 1 && r.show[0] == 1);

    r = ia.ask(d, "Show the customers with a balance between 100 and 1000 sorted by balance descending");
    a = ia.run(d, r);
    CHECK(names(d, a) == "Joe Smyth,Bob Grant");

    r = ia.ask(d, "average balance in Ohio");
    a = ia.run(d, r);
    CHECK(r.agg == qa::AG_AVG && a.summary.find("768.58") != std::string::npos);

    r = ia.ask(d, "Find the customers whose last order was before 1/1/89");
    a = ia.run(d, r);
    CHECK(names(d, a) == "Lisa Park,Nora Chen");

    r = ia.ask(d, "show the people from Chicago with purple hats");
    CHECK(r.unknown.size() == 2);   // purple, hats
    a = ia.run(d, r);
    CHECK(names(d, a) == "Bob Grant");

    ia.teach("firm", "Company");
    r = ia.ask(d, "list each firm in Washington");
    a = ia.run(d, r);
    CHECK(names(d, a) == "Nora Chen" && r.show.size() == 1 && r.show[0] == 1);

    r = ia.ask(d, "show the names alphabetically");
    a = ia.run(d, r);
    CHECK(r.sortField == 0 && names(d, a).compare(0, 9, "Ann Smith") == 0);

    r = ia.ask(d, "show companies containing \"Lumber\"");
    a = ia.run(d, r);
    CHECK(names(d, a) == "Nora Chen");

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
