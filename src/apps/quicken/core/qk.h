// qk.h - the Quicken look's money engine (no UI): accounts with their registers, categories
// (Auto:Fuel style subcategories, income/expense, tax related), split transactions, transfers
// between accounts ([Savings] in the category field makes the matching transaction in the other
// register and keeps the two in step), memorized transactions for QuickFill, reconciling, and
// the reports (cash flow, itemized categories, tax summary, net worth, missing checks,
// transactions).  Files are QIF, the Quicken Interchange Format, so other programs can read them.
//
// Money is kept in cents (long long); dates as yyyymmdd ints.
#pragma once
#include <string>
#include <vector>

namespace qk {

using Money = long long;

// ---------------------------------------------------------------- dates and money
int ymd(int y, int m, int d);
int yearOf(int date);
int monthOf(int date);
int dayOf(int date);
int addDays(int date, int n);
int addMonths(int date, int n);
int daysIn(int y, int m);
std::string dateStr(int date, bool fourDigitYear = false);     // "10/20/26"
// "10/20/26", "10/20/2026", "10-20-26", "10/20" (the year of `today`), "+" / "-" handled by callers
bool parseDate(const std::string& s, int today, int& out);
std::string money(Money m, bool commas = true, bool blankZero = false);  // "1,234.56", "-5.00"
std::string regMoney(Money m);                                 // register style: "1,234 56"
bool parseMoney(const std::string& s, Money& out);             // "1,234.56" "45" "-3.5" "$12" "2+3*4" (simple sums)
std::string checkWords(Money m);                               // "One Thousand Two Hundred and 56/100"
std::string upper(std::string s);
std::string trim(const std::string& s);

// ---------------------------------------------------------------- data
struct Split {
    std::string cat, memo;
    Money amt = 0;   // signed like the transaction (+ deposit / - payment)
};

struct Txn {
    int id = 0;
    int date = 0;
    std::string num;         // check number, "DEP", "ATM", "****" (a check written but not printed)
    std::string payee, memo, cat;   // cat: "Groceries", "Auto:Fuel", "[Savings]" (a transfer), "" when split
    std::vector<std::string> addr;  // checks written on the Write Checks screen: up to 5 address lines
    Money amt = 0;           // + deposit (increase), - payment (decrease)
    char clr = ' ';          // ' ', '*' marked while reconciling, 'X' reconciled
    std::vector<Split> splits;
    int link = 0;            // id of the transaction this one is a transfer with (0 = none)
    bool isSplit() const { return !splits.empty(); }
};

enum AcType { AC_BANK = 0, AC_CCARD, AC_CASH, AC_OASSET, AC_OLIAB, AC_COUNT };
const char* typeName(int t);         // "Bank", "Credit Card", "Cash", "Oth Asset", "Oth Liab"
const char* qifType(int t);          // "Bank", "CCard", "Cash", "Oth A", "Oth L"
bool isLiability(int t);

struct Account {
    std::string name, desc;
    int type = AC_BANK;
    Money limit = 0;                 // credit card limit
    std::vector<Txn> tx;             // kept sorted by date (stable)
};

struct Category {
    std::string name, desc;
    bool income = false, tax = false;
};

struct Memorized {
    std::string payee, memo, cat;
    Money amt = 0;
    std::vector<Split> splits;
};

// what a report shows: one line of text each, already laid out
struct Report {
    std::string title, sub;
    std::vector<std::string> lines;
};

enum ReportKind { RP_CASHFLOW = 0, RP_ITEMIZED, RP_TAX, RP_NETWORTH, RP_MISSING, RP_TRANSACTION, RP_BUDGETLESS_COUNT };

class File {
public:
    std::vector<Account> acc;
    std::vector<Category> cats;
    std::vector<Memorized> mem;
    std::string path;                // the .QIF it is kept in (UTF-8)
    int nextId = 1;
    bool dirty = false;

    void clear();
    void defaultCategories();
    void sample(int today);          // a few months of a household's money

    int findAcct(const std::string& name) const;          // case-insensitive; -1
    int findCat(const std::string& name) const;           // -1
    bool catKnown(const std::string& cat) const;          // a category or a [transfer] to an account
    static bool isTransfer(const std::string& cat, std::string* acct = nullptr);
    void addCategory(const std::string& name, bool income, bool tax = false, const std::string& desc = "");
    void sortCats();

    int addAccount(const std::string& name, int type, Money opening, int date, const std::string& desc = "");
    void renameAccount(int a, const std::string& name);    // fixes [Name] everywhere
    void deleteAccount(int a);

    Money balance(int a) const;                    // ending balance
    Money balanceThrough(int a, int idx) const;    // after transaction idx
    Money balanceAt(int a, int date) const;        // on a date (inclusive)
    Money cleared(int a, bool reconciledOnly) const;
    int countTx(int a) const { return (int)acc[a].tx.size(); }
    Money checksToPrint(int a, int* count = nullptr) const;

    // record: a new transaction (returns its index after sorting), or a change to an existing one;
    // a [transfer] category makes or updates the other side
    int add(int a, Txn t);
    int update(int a, int i, Txn t);
    void remove(int a, int i);
    int indexOf(int a, int id) const;
    bool findLinked(int id, int& a, int& i) const;
    void sortAccount(int a);

    // QuickFill
    void memorize(const Txn& t);
    const Memorized* recall(const std::string& payee) const;          // exact (case-insensitive)
    std::string completePayee(const std::string& prefix) const;      // memorized and register payees
    std::string completeCat(const std::string& prefix) const;        // categories and [accounts]

    // reconcile: mark '*' -> 'X' and optionally add an adjustment
    void finishReconcile(int a, Money adjust, int date);

    // printing checks: number the "****" ones from first; returns how many
    int numberChecks(int a, int first);

    // QIF
    std::string toQif() const;
    bool fromQif(const std::string& text, std::string& err);
    bool save(std::string& err);
    bool load(const std::string& path, std::string& err);

    // reports over the date range [from, to]; acct -1 = all accounts
    Report report(int kind, int from, int to, int acct, int today, const std::string& fileName) const;

private:
    void pairTransfers();
    Txn mirrorOf(const Txn& t, int a) const;
};

}  // namespace qk
