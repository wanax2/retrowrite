// qkreport.cpp - Quicken's reports, laid out as lines of text 78 columns wide
#include <algorithm>
#include <cstdio>
#include <map>
#include "qk.h"

namespace qk {

namespace {

std::string padR(std::string s, int w) {
    if ((int)s.size() > w) s.resize(w);
    return s + std::string(w - s.size(), ' ');
}
std::string padL(std::string s, int w) {
    if ((int)s.size() > w) s = s.substr(s.size() - w);
    return std::string(w - s.size(), ' ') + s;
}
std::string center(const std::string& s, int w = 78) {
    int p = std::max(0, (w - (int)s.size()) / 2);
    return std::string(p, ' ') + s;
}
// "label ........ amount" with the amount ending at column 60
std::string amtLine(int indent, const std::string& label, Money m) {
    return padR(std::string(indent, ' ') + label, 48) + padL(money(m), 12);
}
std::string rule(int from = 48, int w = 12, char c = '-') { return std::string(from, ' ') + std::string(w, c); }

// the pieces of a transaction a category report counts: (category, memo, amount)
struct Piece {
    int acct;
    const Txn* t;
    std::string cat, memo;
    Money amt;
};
std::string baseCat(const std::string& c) {
    size_t sl = c.find('/');
    return sl == std::string::npos ? c : c.substr(0, sl);
}

}  // namespace

Report File::report(int kind, int from, int to, int acct, int today, const std::string& fileName) const {
    Report r;
    auto inAcct = [&](int a) { return acct < 0 || a == acct; };
    std::string scope = fileName + "-" + (acct < 0 ? std::string("All Accounts") : acc[acct].name);
    r.sub = kind == RP_NETWORTH ? "As of " + dateStr(to) : dateStr(from) + " Through " + dateStr(to);
    auto header = [&](const char* title) {
        r.title = title;
        r.lines.push_back(center(title));
        r.lines.push_back(center(r.sub));
        r.lines.push_back(padR(scope, 70) + "Page 1");
        r.lines.push_back(dateStr(today));
        r.lines.push_back("");
    };
    // the pieces in range, transfers between accounts in the report left out
    std::vector<Piece> pieces;
    for (int a = 0; a < (int)acc.size(); ++a) {
        if (!inAcct(a)) continue;
        for (const auto& t : acc[a].tx) {
            if (t.date < from || t.date > to) continue;
            auto addPiece = [&](const std::string& cat, const std::string& memo, Money m) {
                std::string other;
                if (isTransfer(cat, &other)) {
                    int b = findAcct(other);
                    if (b == a || (b >= 0 && inAcct(b))) return;   // internal (or an opening balance)
                }
                pieces.push_back({a, &t, baseCat(cat), memo, m});
            };
            if (t.isSplit())
                for (const auto& s : t.splits) addPiece(s.cat, s.memo.empty() ? t.memo : s.memo, s.amt);
            else addPiece(t.cat, t.memo, t.amt);
        }
    }
    auto isIncome = [&](const std::string& cat) {
        int c = findCat(cat);
        if (c >= 0) return cats[c].income;
        size_t col = cat.find(':');
        if (col != std::string::npos) {
            c = findCat(cat.substr(0, col));
            if (c >= 0) return cats[c].income;
        }
        return false;
    };
    auto catLabel = [&](const std::string& cat, Money m) -> std::string {
        std::string other;
        if (isTransfer(cat, &other)) return (m > 0 ? "FROM " : "TO ") + other;
        if (cat.empty()) return "Uncategorized";
        int c = findCat(cat);
        std::string leaf = cat.substr(cat.rfind(':') == std::string::npos ? 0 : cat.rfind(':') + 1);
        if (c >= 0 && !cats[c].desc.empty()) return cats[c].desc;
        return leaf;
    };

    if (kind == RP_CASHFLOW) {
        header("CASH FLOW REPORT");
        r.lines.push_back(padR("", 48) + padL(dateStr(from) + "-", 12));
        r.lines.push_back(padR("              Category Description", 48) + padL(dateStr(to), 12));
        r.lines.push_back(rule(2, 46) + " " + rule(0, 11));
        // net per category, split into inflows and outflows
        std::map<std::string, Money> net;
        for (const auto& p : pieces) net[p.cat] += p.amt;
        auto section = [&](bool inflow, Money& total) {
            r.lines.push_back(inflow ? "  INFLOWS" : "  OUTFLOWS");
            total = 0;
            std::string lastParent;
            // parents with subcategories: the subcategories indented, then a total
            std::vector<std::string> names;
            for (const auto& kv : net) {
                std::string other;
                bool tr = isTransfer(kv.first, &other);
                bool in = tr ? kv.second > 0 : (kv.first.empty() ? kv.second > 0 : isIncome(kv.first));
                if (in == inflow && kv.second != 0) names.push_back(kv.first);
            }
            std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
                bool ta = a.size() && a[0] == '[', tb = b.size() && b[0] == '[';
                if (ta != tb) return tb;
                return upper(a) < upper(b);
            });
            for (size_t i = 0; i < names.size(); ++i) {
                const std::string& n = names[i];
                Money v = inflow ? net[n] : -net[n];
                size_t col = n.find(':');
                if (col == std::string::npos) {
                    // does it have subcategories in the report?
                    bool hasSub = false;
                    Money sub = v;
                    for (size_t j = i + 1; j < names.size() && upper(names[j]).compare(0, n.size() + 1, upper(n) + ":") == 0; ++j) {
                        hasSub = true;
                        sub += inflow ? net[names[j]] : -net[names[j]];
                    }
                    if (!hasSub) {
                        r.lines.push_back(amtLine(4, catLabel(n, net[n]), v));
                        total += v;
                    } else {
                        r.lines.push_back("    " + catLabel(n, net[n]) + ":");
                        if (v) r.lines.push_back(amtLine(6, catLabel(n, net[n]) + " - Other", v));
                        size_t j = i + 1;
                        for (; j < names.size() && upper(names[j]).compare(0, n.size() + 1, upper(n) + ":") == 0; ++j)
                            r.lines.push_back(amtLine(6, catLabel(names[j], net[names[j]]), inflow ? net[names[j]] : -net[names[j]]));
                        r.lines.push_back(rule(48, 12));
                        r.lines.push_back(amtLine(4, "Total " + catLabel(n, net[n]), sub));
                        total += sub;
                        i = j - 1;
                    }
                } else {
                    // a subcategory whose parent had no amount of its own
                    std::string parent = n.substr(0, col);
                    Money sub = 0;
                    size_t j = i;
                    r.lines.push_back("    " + catLabel(parent, 0) + ":");
                    for (; j < names.size() && upper(names[j]).compare(0, parent.size() + 1, upper(parent) + ":") == 0; ++j) {
                        Money w = inflow ? net[names[j]] : -net[names[j]];
                        r.lines.push_back(amtLine(6, catLabel(names[j], net[names[j]]), w));
                        sub += w;
                    }
                    r.lines.push_back(rule(48, 12));
                    r.lines.push_back(amtLine(4, "Total " + catLabel(parent, 0), sub));
                    total += sub;
                    i = j - 1;
                }
            }
            r.lines.push_back(rule(48, 12));
            r.lines.push_back(amtLine(2, inflow ? "TOTAL INFLOWS" : "TOTAL OUTFLOWS", total));
            r.lines.push_back("");
        };
        Money tin, tout;
        section(true, tin);
        section(false, tout);
        r.lines.push_back(rule(48, 12, '='));
        r.lines.push_back(amtLine(2, "OVERALL TOTAL", tin - tout));
        r.lines.push_back(rule(48, 12, '='));
        return r;
    }

    if (kind == RP_ITEMIZED || kind == RP_TAX) {
        header(kind == RP_TAX ? "TAX SUMMARY REPORT" : "ITEMIZED CATEGORY REPORT");
        r.lines.push_back("    Date   Acct      Num  Description      Memo       Category    Clr   Amount");
        r.lines.push_back(std::string(78, '-'));
        std::vector<const Piece*> ps;
        for (const auto& p : pieces) {
            if (kind == RP_TAX) {
                int c = findCat(p.cat);
                size_t col = p.cat.find(':');
                bool tax = c >= 0 && cats[c].tax;
                if (!tax && col != std::string::npos) {
                    int pc = findCat(p.cat.substr(0, col));
                    tax = pc >= 0 && cats[pc].tax;
                }
                if (!tax) continue;
            }
            ps.push_back(&p);
        }
        std::stable_sort(ps.begin(), ps.end(), [&](const Piece* a, const Piece* b) {
            bool ia = isIncome(a->cat), ib = isIncome(b->cat);
            if (ia != ib) return ia;
            if (upper(a->cat) != upper(b->cat)) return upper(a->cat) < upper(b->cat);
            return a->t->date < b->t->date;
        });
        Money in = 0, out = 0;
        int sec = -1;
        for (size_t i = 0; i < ps.size();) {
            bool inc = isIncome(ps[i]->cat) || (ps[i]->cat.size() && ps[i]->cat[0] == '[' && ps[i]->amt > 0);
            if ((int)inc != sec) {
                r.lines.push_back(inc ? "  INCOME/INFLOWS" : "  EXPENSES/OUTFLOWS");
                sec = inc;
            }
            std::string cat = ps[i]->cat;
            r.lines.push_back("    " + catLabel(cat, ps[i]->amt));
            Money sub = 0;
            size_t j = i;
            for (; j < ps.size() && upper(ps[j]->cat) == upper(cat); ++j) {
                const Piece& p = *ps[j];
                std::string ln = "  " + padR(dateStr(p.t->date), 9) + padR(acc[p.acct].name, 9) + " " + padR(p.t->num, 5) +
                                 padR(p.t->payee, 16) + " " + padR(p.memo, 10) + " " +
                                 padR(p.cat.empty() ? std::string("") : p.cat, 11) + "  " + std::string(1, p.t->clr) + " " +
                                 padL(money(p.amt), 10);
                r.lines.push_back(ln);
                sub += p.amt;
            }
            r.lines.push_back(std::string(68, ' ') + std::string(10, '-'));
            r.lines.push_back(padR("    Total " + catLabel(cat, sub), 68) + padL(money(sub), 10));
            r.lines.push_back("");
            if (sub > 0) in += sub;
            else out += sub;
            i = j;
        }
        r.lines.push_back(padR("  TOTAL INFLOWS", 68) + padL(money(in), 10));
        r.lines.push_back(padR("  TOTAL OUTFLOWS", 68) + padL(money(out), 10));
        r.lines.push_back(std::string(68, ' ') + std::string(10, '='));
        r.lines.push_back(padR("  OVERALL TOTAL", 68) + padL(money(in + out), 10));
        return r;
    }

    if (kind == RP_NETWORTH) {
        header("NET WORTH REPORT");
        r.lines.push_back(padR("", 48) + padL(dateStr(to), 12));
        r.lines.push_back(padR("              Acct", 48) + padL("Balance", 12));
        r.lines.push_back(rule(2, 46) + " " + rule(0, 11));
        r.lines.push_back("  ASSETS");
        Money assets = 0, liab = 0;
        auto group = [&](const char* title, std::initializer_list<int> types, bool liabSide) {
            Money sub = 0;
            bool any = false;
            for (int a = 0; a < (int)acc.size(); ++a) {
                if (!inAcct(a)) continue;
                if (std::find(types.begin(), types.end(), acc[a].type) == types.end()) continue;
                if (!any) r.lines.push_back(std::string("    ") + title);
                any = true;
                Money b = balanceAt(a, to);
                if (liabSide) b = -b;
                r.lines.push_back(amtLine(6, acc[a].name, b));
                sub += b;
            }
            if (any) {
                r.lines.push_back(rule(48, 12));
                r.lines.push_back(amtLine(4, std::string("Total ") + title, sub));
                r.lines.push_back("");
            }
            return sub;
        };
        assets += group("Cash and Bank Accounts", {AC_BANK, AC_CASH}, false);
        assets += group("Other Assets", {AC_OASSET}, false);
        r.lines.push_back(rule(48, 12));
        r.lines.push_back(amtLine(2, "TOTAL ASSETS", assets));
        r.lines.push_back("");
        r.lines.push_back("  LIABILITIES");
        liab += group("Credit Cards", {AC_CCARD}, true);
        liab += group("Other Liabilities", {AC_OLIAB}, true);
        r.lines.push_back(rule(48, 12));
        r.lines.push_back(amtLine(2, "TOTAL LIABILITIES", liab));
        r.lines.push_back("");
        r.lines.push_back(rule(48, 12, '='));
        r.lines.push_back(amtLine(2, "OVERALL TOTAL", assets - liab));
        r.lines.push_back(rule(48, 12, '='));
        return r;
    }

    if (kind == RP_MISSING) {
        header("MISSING CHECK REPORT");
        r.lines.push_back("    Date   Acct      Num   Description          Memo         Category       Amount");
        r.lines.push_back(std::string(78, '-'));
        struct C { long long n; int a; const Txn* t; };
        std::vector<C> cs;
        for (int a = 0; a < (int)acc.size(); ++a) {
            if (!inAcct(a)) continue;
            for (const auto& t : acc[a].tx) {
                if (t.date < from || t.date > to || t.num.empty()) continue;
                bool digits = true;
                for (char c : t.num) digits = digits && c >= '0' && c <= '9';
                if (digits && t.num.size() < 10) cs.push_back({std::stoll(t.num), a, &t});
            }
        }
        std::stable_sort(cs.begin(), cs.end(), [](const C& x, const C& y) { return x.n < y.n; });
        for (size_t i = 0; i < cs.size(); ++i) {
            if (i) {
                if (cs[i].n == cs[i - 1].n) r.lines.push_back("    *** Duplicate Check " + std::to_string(cs[i].n) + " ***");
                else if (cs[i].n > cs[i - 1].n + 1) {
                    if (cs[i].n == cs[i - 1].n + 2) r.lines.push_back("    *** Missing Check " + std::to_string(cs[i].n - 1) + " ***");
                    else r.lines.push_back("    *** Missing Checks " + std::to_string(cs[i - 1].n + 1) + " to " + std::to_string(cs[i].n - 1) + " ***");
                }
            }
            const Txn& t = *cs[i].t;
            r.lines.push_back("  " + padR(dateStr(t.date), 9) + padR(acc[cs[i].a].name, 9) + " " + padR(t.num, 6) +
                              padR(t.payee, 20) + " " + padR(t.memo, 12) + " " + padR(t.isSplit() ? "--Splits--" : t.cat, 12) +
                              padL(money(t.amt), 10));
        }
        if (cs.empty()) r.lines.push_back("    (no numbered checks in this period)");
        return r;
    }

    // RP_TRANSACTION: every transaction, by date
    header("TRANSACTION REPORT");
    r.lines.push_back("    Date   Acct      Num  Description      Memo       Category    Clr   Amount");
    r.lines.push_back(std::string(78, '-'));
    struct T { int a; const Txn* t; };
    std::vector<T> ts;
    for (int a = 0; a < (int)acc.size(); ++a)
        if (inAcct(a))
            for (const auto& t : acc[a].tx)
                if (t.date >= from && t.date <= to) ts.push_back({a, &t});
    std::stable_sort(ts.begin(), ts.end(), [](const T& x, const T& y) { return x.t->date < y.t->date; });
    Money tot = 0;
    for (const auto& x : ts) {
        const Txn& t = *x.t;
        r.lines.push_back("  " + padR(dateStr(t.date), 9) + padR(acc[x.a].name, 9) + " " + padR(t.num, 5) + padR(t.payee, 16) +
                          " " + padR(t.memo, 10) + " " + padR(t.isSplit() ? "--Splits--" : t.cat, 11) + "  " +
                          std::string(1, t.clr) + " " + padL(money(t.amt), 10));
        for (const auto& s : t.splits)
            r.lines.push_back(std::string(45, ' ') + padR(s.memo, 10) + " " + padR(s.cat, 11) + "    " + padL(money(s.amt), 10));
        tot += t.amt;
    }
    r.lines.push_back(std::string(68, ' ') + std::string(10, '='));
    r.lines.push_back(padR("  TOTAL " + dateStr(from) + " - " + dateStr(to), 68) + padL(money(tot), 10));
    return r;
}

}  // namespace qk
