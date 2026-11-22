// qkdata.cpp - the Quicken engine: dates, money, accounts, transfers, QuickFill and QIF files
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "qk.h"
#ifdef _WIN32
#include <windows.h>
#endif

namespace qk {

// ================================================================ helpers
std::string upper(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
static bool ieq(const std::string& a, const std::string& b) { return upper(a) == upper(b); }

int ymd(int y, int m, int d) { return y * 10000 + m * 100 + d; }
int yearOf(int date) { return date / 10000; }
int monthOf(int date) { return date / 100 % 100; }
int dayOf(int date) { return date % 100; }
int daysIn(int y, int m) {
    static const int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return n[(m + 11) % 12];
}
int addDays(int date, int n) {
    int y = yearOf(date), m = monthOf(date), d = dayOf(date);
    while (n > 0) {
        if (++d > daysIn(y, m)) {
            d = 1;
            if (++m > 12) { m = 1; ++y; }
        }
        --n;
    }
    while (n < 0) {
        if (--d < 1) {
            if (--m < 1) { m = 12; --y; }
            d = daysIn(y, m);
        }
        ++n;
    }
    return ymd(y, m, d);
}
int addMonths(int date, int n) {
    int y = yearOf(date), m = monthOf(date) - 1 + n, d = dayOf(date);
    y += m >= 0 ? m / 12 : -((11 - m) / 12);
    m = ((m % 12) + 12) % 12 + 1;
    return ymd(y, m, std::min(d, daysIn(y, m)));
}
std::string dateStr(int date, bool four) {
    char b[16];
    if (four) std::snprintf(b, sizeof b, "%d/%d/%04d", monthOf(date), dayOf(date), yearOf(date));
    else std::snprintf(b, sizeof b, "%2d/%02d/%02d", monthOf(date), dayOf(date), yearOf(date) % 100);
    return b;
}
bool parseDate(const std::string& s0, int today, int& out) {
    std::string s;
    for (char c : s0)
        if (c != ' ') s += c == '\'' || c == '-' || c == '.' ? '/' : c;
    int p[3] = {0, 0, 0}, n = 0;
    std::string cur;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == '/') {
            if (cur.empty() || n >= 3) return false;
            p[n++] = std::atoi(cur.c_str());
            cur.clear();
            if (i < s.size() && cur.size() > 4) return false;
        } else if (std::isdigit((unsigned char)s[i])) cur += s[i];
        else return false;
    }
    if (n < 2) return false;
    int y = n == 3 ? p[2] : yearOf(today);
    if (n == 3 && y < 100) y += y < 50 ? 2000 : 1900;
    if (p[0] < 1 || p[0] > 12 || p[1] < 1 || p[1] > daysIn(y, p[0]) || y < 1900 || y > 2199) return false;
    out = ymd(y, p[0], p[1]);
    return true;
}
std::string money(Money m, bool commas, bool blankZero) {
    if (m == 0 && blankZero) return "";
    bool neg = m < 0;
    unsigned long long v = neg ? (unsigned long long)(-m) : (unsigned long long)m;
    std::string d = std::to_string(v / 100);
    if (commas)
        for (int i = (int)d.size() - 3; i > 0; i -= 3) d.insert(i, ",");
    char c[8];
    std::snprintf(c, sizeof c, ".%02llu", v % 100);
    return (neg ? "-" : "") + d + c;
}
std::string regMoney(Money m) {
    std::string s = money(m < 0 ? -m : m);
    s[s.size() - 3] = ' ';
    return (m < 0 ? "-" : "") + s;
}
// a sum like 12.50+3*2 (left to right, * and / before + and -)
bool parseMoney(const std::string& s0, Money& out) {
    std::string s;
    for (char c : s0)
        if (c != ',' && c != '$' && c != ' ') s += c;
    if (s.empty()) return false;
    double total = 0, term = 0;
    char termOp = '+';
    size_t i = 0;
    bool any = false;
    auto num = [&](double& v) {
        size_t st = i;
        bool neg = false;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) { neg = s[i] == '-'; ++i; }
        size_t ds = i;
        while (i < s.size() && (std::isdigit((unsigned char)s[i]) || s[i] == '.')) ++i;
        if (i == ds) { i = st; return false; }
        v = std::atof(s.substr(ds, i - ds).c_str());
        if (neg) v = -v;
        return true;
    };
    double v;
    if (!num(v)) return false;
    term = v;
    any = true;
    while (i < s.size()) {
        char op = s[i++];
        if (!num(v)) return false;
        if (op == '*') term *= v;
        else if (op == '/') { if (v == 0) return false; term /= v; }
        else if (op == '+' || op == '-') {
            total += termOp == '-' ? -term : term;
            termOp = op;
            term = v;
        } else return false;
    }
    total += termOp == '-' ? -term : term;
    if (!any) return false;
    out = (Money)(total * 100 + (total < 0 ? -0.5 : 0.5));
    return true;
}
static std::string words999(int n) {
    static const char* ones[] = {"", "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine", "Ten",
                                 "Eleven", "Twelve", "Thirteen", "Fourteen", "Fifteen", "Sixteen", "Seventeen",
                                 "Eighteen", "Nineteen"};
    static const char* tens[] = {"", "", "Twenty", "Thirty", "Forty", "Fifty", "Sixty", "Seventy", "Eighty", "Ninety"};
    std::string r;
    if (n >= 100) {
        r = std::string(ones[n / 100]) + " Hundred";
        n %= 100;
        if (n) r += " ";
    }
    if (n >= 20) {
        r += tens[n / 10];
        if (n % 10) r += std::string("-") + ones[n % 10];
    } else if (n) r += ones[n];
    return r;
}
std::string checkWords(Money m) {
    if (m < 0) m = -m;
    long long d = m / 100;
    int c = (int)(m % 100);
    std::string r;
    static const char* big[] = {"", " Thousand", " Million", " Billion"};
    std::vector<std::string> parts;
    for (int g = 0; d > 0 && g < 4; ++g, d /= 1000)
        if (d % 1000) parts.insert(parts.begin(), words999((int)(d % 1000)) + big[g]);
    for (size_t i = 0; i < parts.size(); ++i) r += (i ? " " : "") + parts[i];
    if (r.empty()) r = "Zero";
    char b[16];
    std::snprintf(b, sizeof b, " and %02d/100", c);
    return r + b;
}

const char* typeName(int t) {
    static const char* n[] = {"Bank", "Credit Card", "Cash", "Oth Asset", "Oth Liab"};
    return t >= 0 && t < AC_COUNT ? n[t] : "Bank";
}
const char* qifType(int t) {
    static const char* n[] = {"Bank", "CCard", "Cash", "Oth A", "Oth L"};
    return t >= 0 && t < AC_COUNT ? n[t] : "Bank";
}
bool isLiability(int t) { return t == AC_CCARD || t == AC_OLIAB; }

// ================================================================ file
void File::clear() {
    acc.clear();
    cats.clear();
    mem.clear();
    nextId = 1;
    dirty = false;
}
void File::addCategory(const std::string& name, bool income, bool tax, const std::string& desc) {
    if (name.empty() || findCat(name) >= 0) return;
    // a subcategory's parent comes along
    size_t c = name.rfind(':');
    if (c != std::string::npos) addCategory(name.substr(0, c), income, false);
    cats.push_back({name, desc, income, tax});
    sortCats();
    dirty = true;
}
void File::sortCats() {
    std::stable_sort(cats.begin(), cats.end(), [](const Category& a, const Category& b) {
        if (a.income != b.income) return a.income;
        return upper(a.name) < upper(b.name);
    });
}
void File::defaultCategories() {
    struct D { const char* n; const char* d; bool inc, tax; };
    static const D defs[] = {
        {"Bonus", "Bonus Income", true, true}, {"Div Income", "Dividend Income", true, true},
        {"Gift Received", "Gift Received", true, false}, {"Int Inc", "Interest Income", true, true},
        {"Other Inc", "Other Income", true, true}, {"Salary", "Salary Income", true, true},
        {"Auto", "Automobile Expenses", false, false}, {"Auto:Fuel", "Auto Fuel", false, false},
        {"Auto:Loan", "Auto Loan Payment", false, false}, {"Auto:Service", "Auto Service", false, false},
        {"Bank Chrg", "Bank Charge", false, false}, {"Charity", "Charitable Donations", false, true},
        {"Childcare", "Childcare Expense", false, false}, {"Christmas", "Christmas Expenses", false, false},
        {"Clothing", "Clothing", false, false}, {"Dining", "Dining Out", false, false},
        {"Dues", "Dues", false, false}, {"Education", "Education", false, false},
        {"Entertain", "Entertainment", false, false}, {"Gifts", "Gift Expenses", false, false},
        {"Groceries", "Groceries", false, false}, {"Home Rpair", "Home Repair & Maint.", false, false},
        {"Household", "Household Misc. Exp", false, false}, {"Housing", "Housing", false, false},
        {"Insurance", "Insurance", false, false}, {"Int Exp", "Interest Expense", false, true},
        {"Medical", "Medical & Dental", false, true}, {"Misc", "Miscellaneous", false, false},
        {"Mort Int", "Mortgage Interest Exp", false, true}, {"Recreation", "Recreation Expense", false, false},
        {"Subscriptions", "Subscriptions", false, false}, {"Supplies", "Supplies", false, false},
        {"Tax", "Taxes", false, true}, {"Tax:Fed", "Federal Tax", false, true}, {"Tax:FICA", "Social Security Tax", false, true},
        {"Tax:Prop", "Property Tax", false, true}, {"Tax:State", "State Tax", false, true},
        {"Telephone", "Telephone Expense", false, false}, {"Utilities", "Water, Gas, Electric", false, false},
        {"Utilities:Gas & Electric", "Gas and Electricity", false, false}, {"Utilities:Water", "Water", false, false},
    };
    for (const D& d : defs) addCategory(d.n, d.inc, d.tax, d.d);
}

int File::findAcct(const std::string& name) const {
    for (size_t i = 0; i < acc.size(); ++i)
        if (ieq(acc[i].name, trim(name))) return (int)i;
    return -1;
}
int File::findCat(const std::string& name) const {
    for (size_t i = 0; i < cats.size(); ++i)
        if (ieq(cats[i].name, trim(name))) return (int)i;
    return -1;
}
bool File::isTransfer(const std::string& cat, std::string* a) {
    std::string c = trim(cat);
    if (c.size() < 3 || c.front() != '[' || c.back() != ']') return false;
    if (a) *a = c.substr(1, c.size() - 2);
    return true;
}
bool File::catKnown(const std::string& cat) const {
    std::string a;
    if (isTransfer(cat, &a)) return findAcct(a) >= 0;
    std::string c = trim(cat);
    size_t sl = c.find('/');   // Category/Class: the class is free text
    if (sl != std::string::npos) c = c.substr(0, sl);
    return c.empty() || findCat(c) >= 0;
}

int File::addAccount(const std::string& name, int type, Money opening, int date, const std::string& desc) {
    Account a;
    a.name = trim(name);
    a.type = type;
    a.desc = desc;
    acc.push_back(a);
    int ai = (int)acc.size() - 1;
    Txn t;
    t.date = date;
    t.payee = "Opening Balance";
    t.cat = "[" + a.name + "]";
    t.amt = isLiability(type) ? -opening : opening;
    t.clr = 'X';
    add(ai, t);
    dirty = true;
    return ai;
}
void File::renameAccount(int a, const std::string& name) {
    std::string old = "[" + acc[a].name + "]", now = "[" + trim(name) + "]";
    acc[a].name = trim(name);
    for (auto& ac : acc)
        for (auto& t : ac.tx) {
            if (ieq(t.cat, old)) t.cat = now;
            for (auto& s : t.splits)
                if (ieq(s.cat, old)) s.cat = now;
        }
    for (auto& m : mem)
        if (ieq(m.cat, old)) m.cat = now;
    dirty = true;
}
void File::deleteAccount(int a) {
    // the other sides of its transfers stay, as plain transactions
    for (auto& t : acc[a].tx)
        if (t.link) {
            int b, j;
            if (findLinked(t.link, b, j) && b != a) acc[b].tx[j].link = 0;
        }
    acc.erase(acc.begin() + a);
    dirty = true;
}

Money File::balance(int a) const {
    Money b = 0;
    for (const auto& t : acc[a].tx) b += t.amt;
    return b;
}
Money File::balanceThrough(int a, int idx) const {
    Money b = 0;
    for (int i = 0; i <= idx && i < (int)acc[a].tx.size(); ++i) b += acc[a].tx[i].amt;
    return b;
}
Money File::balanceAt(int a, int date) const {
    Money b = 0;
    for (const auto& t : acc[a].tx)
        if (t.date <= date) b += t.amt;
    return b;
}
Money File::cleared(int a, bool reconciledOnly) const {
    Money b = 0;
    for (const auto& t : acc[a].tx)
        if (t.clr == 'X' || (!reconciledOnly && t.clr == '*')) b += t.amt;
    return b;
}
Money File::checksToPrint(int a, int* count) const {
    Money m = 0;
    int n = 0;
    for (const auto& t : acc[a].tx)
        if (t.num == "****") { m -= t.amt; ++n; }
    if (count) *count = n;
    return m;
}

void File::sortAccount(int a) {
    std::stable_sort(acc[a].tx.begin(), acc[a].tx.end(), [](const Txn& x, const Txn& y) {
        if (x.date != y.date) return x.date < y.date;
        return x.id < y.id;
    });
}
int File::indexOf(int a, int id) const {
    for (size_t i = 0; i < acc[a].tx.size(); ++i)
        if (acc[a].tx[i].id == id) return (int)i;
    return -1;
}
bool File::findLinked(int id, int& a, int& i) const {
    for (size_t x = 0; x < acc.size(); ++x)
        for (size_t y = 0; y < acc[x].tx.size(); ++y)
            if (acc[x].tx[y].id == id) {
                a = (int)x;
                i = (int)y;
                return true;
            }
    return false;
}
Txn File::mirrorOf(const Txn& t, int a) const {
    Txn m;
    m.date = t.date;
    m.num = t.num == "****" ? "" : t.num;
    m.payee = t.payee;
    m.memo = t.memo;
    m.cat = "[" + acc[a].name + "]";
    m.amt = -t.amt;
    return m;
}
int File::add(int a, Txn t) {
    t.id = nextId++;
    t.link = 0;
    std::string other;
    int b = -1;
    if (!t.isSplit() && isTransfer(t.cat, &other)) b = findAcct(other);
    if (b >= 0 && b != a) {
        Txn m = mirrorOf(t, a);
        m.id = nextId++;
        m.link = t.id;
        t.link = m.id;
        t.cat = "[" + acc[b].name + "]";
        acc[b].tx.push_back(m);
        sortAccount(b);
    }
    int id = t.id;
    acc[a].tx.push_back(std::move(t));
    sortAccount(a);
    dirty = true;
    return indexOf(a, id);
}
int File::update(int a, int i, Txn t) {
    Txn& old = acc[a].tx[i];
    t.id = old.id;
    t.link = old.link;
    std::string other;
    int nb = -1;
    if (!t.isSplit() && isTransfer(t.cat, &other)) nb = findAcct(other);
    if (nb == a) nb = -1;
    int b = -1, j = -1;
    if (t.link && findLinked(t.link, b, j)) {
        if (b == nb) {
            Txn& m = acc[b].tx[j];
            Txn n = mirrorOf(t, a);
            m.date = n.date;
            m.num = n.num;
            m.payee = n.payee;
            m.memo = n.memo;
            m.amt = n.amt;
            sortAccount(b);
            nb = -1;   // done
        } else {
            acc[b].tx.erase(acc[b].tx.begin() + j);
            t.link = 0;
        }
    } else t.link = 0;
    if (nb >= 0) {
        Txn m = mirrorOf(t, a);
        m.id = nextId++;
        m.link = t.id;
        t.link = m.id;
        t.cat = "[" + acc[nb].name + "]";
        acc[nb].tx.push_back(m);
        sortAccount(nb);
    }
    int id = t.id;
    acc[a].tx[indexOf(a, id)] = std::move(t);
    sortAccount(a);
    dirty = true;
    return indexOf(a, id);
}
void File::remove(int a, int i) {
    int link = acc[a].tx[i].link;
    acc[a].tx.erase(acc[a].tx.begin() + i);
    int b, j;
    if (link && findLinked(link, b, j)) acc[b].tx.erase(acc[b].tx.begin() + j);
    dirty = true;
}

// ---------------------------------------------------------------- QuickFill
void File::memorize(const Txn& t) {
    if (trim(t.payee).empty()) return;
    Memorized m{t.payee, t.memo, t.cat, t.amt, t.splits};
    for (auto& x : mem)
        if (ieq(x.payee, t.payee)) {
            x = m;
            dirty = true;
            return;
        }
    mem.push_back(m);
    std::sort(mem.begin(), mem.end(), [](const Memorized& a, const Memorized& b) { return upper(a.payee) < upper(b.payee); });
    dirty = true;
}
const Memorized* File::recall(const std::string& payee) const {
    for (const auto& m : mem)
        if (ieq(m.payee, payee)) return &m;
    return nullptr;
}
std::string File::completePayee(const std::string& prefix) const {
    if (prefix.empty()) return "";
    std::string p = upper(prefix);
    for (const auto& m : mem)
        if (upper(m.payee).compare(0, p.size(), p) == 0) return m.payee;
    return "";
}
std::string File::completeCat(const std::string& prefix) const {
    if (prefix.empty()) return "";
    std::string p = upper(prefix);
    if (p[0] == '[') {
        for (const auto& a : acc)
            if (upper("[" + a.name + "]").compare(0, p.size(), p) == 0) return "[" + a.name + "]";
        return "";
    }
    for (const auto& c : cats)
        if (upper(c.name).compare(0, p.size(), p) == 0) return c.name;
    return "";
}

void File::finishReconcile(int a, Money adjust, int date) {
    for (auto& t : acc[a].tx)
        if (t.clr == '*') t.clr = 'X';
    if (adjust) {
        Txn t;
        t.date = date;
        t.payee = "Balance Adjustment";
        t.amt = adjust;
        t.clr = 'X';
        add(a, t);
    }
    dirty = true;
}
int File::numberChecks(int a, int first) {
    int n = 0;
    for (auto& t : acc[a].tx)
        if (t.num == "****") {
            t.num = std::to_string(first + n++);
            int b, j;
            if (t.link && findLinked(t.link, b, j)) acc[b].tx[j].num = t.num;
        }
    if (n) dirty = true;
    return n;
}

// ================================================================ the sample household
void File::sample(int today) {
    clear();
    defaultCategories();
    int start = addMonths(ymd(yearOf(today), monthOf(today), 1), -3);
    int ck = addAccount("Checking", AC_BANK, 241837, start, "First National checking");
    int sv = addAccount("Savings", AC_BANK, 500000, start, "Passbook savings");
    int vi = addAccount("Visa", AC_CCARD, 0, start, "Visa card");
    acc[vi].limit = 300000;
    addAccount("Cash", AC_CASH, 6000, start, "Cash in wallet");
    struct S { int day; const char* num; const char* payee; const char* memo; const char* cat; Money amt; };
    static const S month[] = {
        {1, "DEP", "Acme Industries", "Paycheck", "Salary", 162500},
        {1, "1041", "Maple Grove Apartments", "Rent", "Housing", -85000},
        {3, "1042", "Pacific Bell", "Phone bill", "Telephone", -4217},
        {5, "1043", "Safeway", "", "Groceries", -8642},
        {8, "ATM", "Cash Machine", "", "[Cash]", -6000},
        {10, "1044", "City Light & Power", "", "Utilities:Gas & Electric", -6380},
        {12, "1045", "State Farm", "Car insurance", "Insurance", -11200},
        {15, "DEP", "Acme Industries", "Paycheck", "Salary", 162500},
        {16, "", "Transfer to savings", "", "[Savings]", -20000},
        {18, "1046", "Safeway", "", "Groceries", -9318},
        {22, "1047", "Visa", "Payment", "[Visa]", -15000},
        {25, "1048", "Chevron", "", "Auto:Fuel", -2850},
    };
    static const S card[] = {
        {6, "", "Macy's", "", "Clothing", -6499},
        {13, "", "The Olive Garden", "", "Dining", -4275},
        {20, "", "Chevron", "", "Auto:Fuel", -3120},
        {27, "", "B. Dalton Bookseller", "", "Recreation", -1895},
    };
    static const S cash[] = {
        {9, "", "Lunch", "", "Dining", -650},
        {17, "", "Newsstand", "", "Subscriptions", -450},
    };
    int ckNum = 1041;
    for (int mo = 0; mo < 4; ++mo) {
        int base = addMonths(start, mo);
        auto put = [&](int a, const S& s, bool isCheck) {
            int d = ymd(yearOf(base), monthOf(base), std::min(s.day, daysIn(yearOf(base), monthOf(base))));
            if (d > today) return;
            Txn t;
            t.date = d;
            t.num = isCheck ? std::to_string(ckNum++) : s.num;
            t.payee = s.payee;
            t.memo = s.memo;
            t.cat = s.cat;
            t.amt = s.amt + (mo % 2 && std::strcmp(s.cat, "Groceries") == 0 ? 1137 : 0);
            if (d < addMonths(today, -1)) t.clr = 'X';
            add(a, t);
        };
        for (const S& s : month) put(ck, s, std::isdigit((unsigned char)s.num[0]) != 0);
        for (const S& s : card) put(vi, s, false);
        for (const S& s : cash) put(acc.size() > 3 ? 3 : ck, s, false);
    }
    // a split: one check, three categories
    Txn t;
    t.date = addDays(today, -2);
    t.num = std::to_string(ckNum++);
    t.payee = "Longs Drugs";
    t.amt = -5470;
    t.splits = {{"Medical", "Prescription", -2500}, {"Household", "Paper goods", -1880}, {"Gifts", "Card", -1090}};
    add(ck, t);
    // a check written, waiting to print
    Txn w;
    w.date = today;
    w.num = "****";
    w.payee = "Dr. Eleanor Park";
    w.memo = "Checkup";
    w.cat = "Medical";
    w.amt = -7500;
    w.addr = {"Dr. Eleanor Park", "1200 El Camino Real", "Palo Alto, CA 94306"};
    add(ck, w);
    for (int a = 0; a < (int)acc.size(); ++a)
        for (const auto& x : acc[a].tx)
            if (x.payee != "Opening Balance" && x.num != "****") memorize(x);
    (void)sv;
    dirty = false;
}

// ================================================================ QIF
static std::string qifDate(int d) {
    char b[16];
    std::snprintf(b, sizeof b, "%d/%d/%04d", monthOf(d), dayOf(d), yearOf(d));
    return b;
}
static std::string qifMoney(Money m) { return money(m, false); }

std::string File::toQif() const {
    std::string o;
    o += "!Type:Cat\n";
    for (const auto& c : cats) {
        o += "N" + c.name + "\n";
        if (!c.desc.empty()) o += "D" + c.desc + "\n";
        if (c.tax) o += "T\n";
        o += c.income ? "I\n" : "E\n";
        o += "^\n";
    }
    o += "!Option:AutoSwitch\n!Account\n";
    for (const auto& a : acc) {
        o += "N" + a.name + "\nT" + qifType(a.type) + "\n";
        if (!a.desc.empty()) o += "D" + a.desc + "\n";
        if (a.limit) o += "L" + qifMoney(a.limit) + "\n";
        o += "^\n";
    }
    o += "!Clear:AutoSwitch\n";
    for (const auto& a : acc) {
        o += "!Account\nN" + a.name + "\nT" + qifType(a.type) + "\n^\n";
        o += std::string("!Type:") + qifType(a.type) + "\n";
        for (const auto& t : a.tx) {
            o += "D" + qifDate(t.date) + "\n";
            o += "T" + qifMoney(t.amt) + "\n";
            if (t.clr != ' ') o += std::string("C") + t.clr + "\n";
            if (!t.num.empty()) o += "N" + t.num + "\n";
            if (!t.payee.empty()) o += "P" + t.payee + "\n";
            if (!t.memo.empty()) o += "M" + t.memo + "\n";
            for (const auto& l : t.addr) o += "A" + l + "\n";
            if (!t.cat.empty() && !t.isSplit()) o += "L" + t.cat + "\n";
            for (const auto& s : t.splits) {
                o += "S" + s.cat + "\n";
                if (!s.memo.empty()) o += "E" + s.memo + "\n";
                o += "$" + qifMoney(s.amt) + "\n";
            }
            o += "^\n";
        }
    }
    if (!mem.empty()) {
        o += "!Type:Memorized\n";
        for (const auto& m : mem) {
            o += "KC\nP" + m.payee + "\n";
            if (!m.memo.empty()) o += "M" + m.memo + "\n";
            if (!m.cat.empty() && m.splits.empty()) o += "L" + m.cat + "\n";
            o += "T" + qifMoney(m.amt) + "\n";
            for (const auto& s : m.splits) {
                o += "S" + s.cat + "\n";
                if (!s.memo.empty()) o += "E" + s.memo + "\n";
                o += "$" + qifMoney(s.amt) + "\n";
            }
            o += "^\n";
        }
    }
    return o;
}

static int typeFromQif(const std::string& t0) {
    std::string t = upper(trim(t0));
    if (t == "CCARD") return AC_CCARD;
    if (t == "CASH") return AC_CASH;
    if (t == "OTH A") return AC_OASSET;
    if (t == "OTH L") return AC_OLIAB;
    return AC_BANK;
}

bool File::fromQif(const std::string& text, std::string& err) {
    clear();
    enum { NONE, CAT, ACCTLIST, TXN, MEM, SKIP } sec = NONE;
    bool autoSwitch = false;
    int cur = -1;
    Category c;
    Account ah;
    Txn t;
    Memorized m;
    bool haveSplit = false;
    Split sp;
    int today = ymd(2000, 1, 1);
    size_t pos = 0;
    int lineNo = 0;
    auto flushSplit = [&](std::vector<Split>& v) {
        if (haveSplit) v.push_back(sp);
        haveSplit = false;
        sp = Split{};
    };
    while (pos <= text.size()) {
        size_t e = text.find('\n', pos);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos);
        pos = e + 1;
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) {
            if (e >= text.size()) break;
            continue;
        }
        if (line[0] == '!') {
            std::string h = upper(trim(line));
            if (h == "!OPTION:AUTOSWITCH") autoSwitch = true;
            else if (h == "!CLEAR:AUTOSWITCH") autoSwitch = false;
            else if (h == "!ACCOUNT") sec = ACCTLIST;
            else if (h == "!TYPE:CAT") sec = CAT;
            else if (h == "!TYPE:MEMORIZED") sec = MEM;
            else if (h.compare(0, 6, "!TYPE:") == 0) {
                std::string ty = h.substr(6);
                if (ty == "BANK" || ty == "CCARD" || ty == "CASH" || ty == "OTH A" || ty == "OTH L") {
                    if (cur < 0) {
                        Account a;
                        a.name = acc.empty() ? "Checking" : "Account " + std::to_string(acc.size() + 1);
                        a.type = typeFromQif(ty);
                        acc.push_back(a);
                        cur = (int)acc.size() - 1;
                    }
                    sec = TXN;
                } else sec = SKIP;   // investments, classes, ... not kept
            }
            continue;
        }
        char k = line[0];
        std::string v = line.substr(1);
        if (sec == CAT) {
            if (k == 'N') c.name = trim(v);
            else if (k == 'D') c.desc = v;
            else if (k == 'I') c.income = true;
            else if (k == 'E') c.income = false;
            else if (k == 'T') c.tax = true;
            else if (k == '^') {
                if (!c.name.empty() && findCat(c.name) < 0) cats.push_back(c);
                c = Category{};
            }
        } else if (sec == ACCTLIST) {
            if (k == 'N') ah.name = trim(v);
            else if (k == 'T') ah.type = typeFromQif(v);
            else if (k == 'D') ah.desc = v;
            else if (k == 'L') parseMoney(v, ah.limit);
            else if (k == '^') {
                int i = findAcct(ah.name);
                if (i < 0 && !ah.name.empty()) {
                    acc.push_back(ah);
                    i = (int)acc.size() - 1;
                }
                if (!autoSwitch) cur = i;
                ah = Account{};
            }
        } else if (sec == TXN) {
            switch (k) {
                case 'D':
                    if (!parseDate(v, today, t.date)) {
                        err = "Bad date on line " + std::to_string(lineNo) + ": " + v;
                        return false;
                    }
                    break;
                case 'T':
                case 'U':
                    if (!parseMoney(v, t.amt)) {
                        err = "Bad amount on line " + std::to_string(lineNo) + ": " + v;
                        return false;
                    }
                    break;
                case 'C': t.clr = v.empty() ? ' ' : (v[0] == 'x' || v[0] == 'X' || v[0] == 'R') ? 'X' : '*'; break;
                case 'N': t.num = trim(v); break;
                case 'P': t.payee = v; break;
                case 'M': t.memo = v; break;
                case 'A': t.addr.push_back(v); break;
                case 'L': t.cat = trim(v); break;
                case 'S': flushSplit(t.splits); sp.cat = trim(v); haveSplit = true; break;
                case 'E': sp.memo = v; haveSplit = true; break;
                case '$': parseMoney(v, sp.amt); haveSplit = true; break;
                case '^':
                    flushSplit(t.splits);
                    if (cur >= 0) {
                        if (t.date == 0) t.date = today;
                        t.id = nextId++;
                        if (t.isSplit()) t.cat.clear();
                        acc[cur].tx.push_back(t);
                    }
                    t = Txn{};
                    break;
                default: break;
            }
        } else if (sec == MEM) {
            switch (k) {
                case 'P': m.payee = v; break;
                case 'M': m.memo = v; break;
                case 'L': m.cat = trim(v); break;
                case 'T': parseMoney(v, m.amt); break;
                case 'S': flushSplit(m.splits); sp.cat = trim(v); haveSplit = true; break;
                case 'E': sp.memo = v; haveSplit = true; break;
                case '$': parseMoney(v, sp.amt); haveSplit = true; break;
                case '^':
                    flushSplit(m.splits);
                    if (!m.payee.empty()) mem.push_back(m);
                    m = Memorized{};
                    break;
                default: break;
            }
        }
    }
    // categories used but not listed join the list
    for (auto& a : acc)
        for (auto& x : a.tx) {
            auto note = [&](const std::string& cat) {
                std::string cc = cat;
                size_t sl = cc.find('/');
                if (sl != std::string::npos) cc = cc.substr(0, sl);
                if (!cc.empty() && !isTransfer(cc) && findCat(cc) < 0) addCategory(cc, x.amt > 0);
            };
            note(x.cat);
            for (auto& s : x.splits) note(s.cat);
        }
    sortCats();
    for (int i = 0; i < (int)acc.size(); ++i) sortAccount(i);
    pairTransfers();
    dirty = false;
    return true;
}

void File::pairTransfers() {
    for (int a = 0; a < (int)acc.size(); ++a)
        for (auto& t : acc[a].tx) {
            std::string other;
            if (t.link || t.isSplit() || !isTransfer(t.cat, &other)) continue;
            int b = findAcct(other);
            if (b < 0 || b == a) continue;
            Txn* best = nullptr;
            for (auto& u : acc[b].tx) {
                std::string back;
                if (u.link || u.amt != -t.amt || !isTransfer(u.cat, &back) || findAcct(back) != a) continue;
                if (u.date == t.date) { best = &u; break; }
                if (!best) best = &u;
            }
            if (best) {
                best->link = t.id;
                t.link = best->id;
            }
        }
}

static bool readFile(const std::string& path, std::string& out) {
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
    FILE* f = _wfopen(w.c_str(), L"rb");
#else
    FILE* f = std::fopen(path.c_str(), "rb");
#endif
    if (!f) return false;
    char buf[65536];
    size_t k;
    out.clear();
    while ((k = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, k);
    std::fclose(f);
    return true;
}
static bool writeFile(const std::string& path, const std::string& d) {
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
    FILE* f = _wfopen(w.c_str(), L"wb");
#else
    FILE* f = std::fopen(path.c_str(), "wb");
#endif
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}

bool File::save(std::string& err) {
    if (path.empty()) {
        err = "No file name";
        return false;
    }
    std::string q = toQif();
#ifdef _WIN32
    std::string crlf;
    for (char c : q) {
        if (c == '\n') crlf += '\r';
        crlf += c;
    }
    q.swap(crlf);
#endif
    if (!writeFile(path, q)) {
        err = "Can't write " + path;
        return false;
    }
    dirty = false;
    return true;
}
bool File::load(const std::string& p, std::string& err) {
    std::string d;
    if (!readFile(p, d)) {
        err = "Can't read " + p;
        return false;
    }
    if (!fromQif(d, err)) return false;
    path = p;
    return true;
}

}  // namespace qk
