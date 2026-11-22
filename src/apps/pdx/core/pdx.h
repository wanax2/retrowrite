// pdx.h - the Paradox look's engine (no UI, no Windows): tables and Query By Example.
//
// A table is kept as a dBASE .DBF (so the dBASE look and other programs read it) plus a small
// text file beside it, NAME.PXS, holding what a .DBF cannot: the Paradox field names (up to 25
// characters, spaces allowed), the field types (A1..A255 alphanumeric, N number, $ currency,
// S short number, D date) and how many leading fields make the key (marked * in a structure).
// Without a .PXS the structure comes from the .DBF.
//
// Queries are Paradox's: one query image per table, a row of cells under its fields. In a cell:
//   a check mark (F6), check plus (Alt-F6: keep duplicates), check descending (Ctrl-F6),
//   group-by check (Shift-F6, for set-free summaries: groups without showing the field) and
//   selection conditions -   Smith (exactly)   Sm..  ..ith  ..mi..  S@ith (wildcards, any case)
//   >100  <=12/31/26  <>CA  not CA  blank  not blank  today  like Smyth  "A, B" (quoted)
//   commas join conditions (AND), "or" joins alternatives; several rows are alternatives too;
//   example elements (F5, written _name) link tables and rows and carry values into
//   conditions and calculations:  _c in CUSTOMER's Cust ID and ORDERS' Cust ID join them,
//   >_p compares, "calc _q * _p as Total" adds a field, "calc sum", "calc count all",
//   "calc average" summarize per group of the checked fields.
//   In the table's own column: insert, delete or find; "old, changeto new" in a field changes.
// The ANSWER table has the checked fields (left to right, image by image) and calculated ones;
// a plain check removes duplicates and sorts; check plus keeps every record in table order.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace pdx {

struct V {
    char t = 0;        // 0 blank, 'A' text, 'N' number, 'D' date (Julian day)
    std::string s;
    double n = 0;
    static V A(const std::string& s) { V v; v.t = s.empty() ? 0 : 'A'; v.s = s; return v; }
    static V N(double n) { V v; v.t = 'N'; v.n = n; return v; }
    static V D(double jd) { V v; v.t = jd > 0 ? 'D' : 0; v.n = jd; return v; }
    bool blank() const { return t == 0; }
};

struct Field {
    std::string name;  // as typed: "Cust ID"
    std::string type;  // "A20", "N", "$", "S", "D"
    char kind() const { return type.empty() ? 'A' : type[0] == 'A' ? 'A' : type[0] == 'D' ? 'D' : 'N'; }
    int alen() const;  // A fields: the length
    int width() const; // columns a table view gives it (at least the name's length)
};
bool validType(const std::string& t);   // A1..A255 N $ S D (any case)
std::string normType(const std::string& t);

class Table {
public:
    std::string path;    // .DBF (UTF-8)
    std::string name;    // upper case, no extension: CUSTOMER
    std::vector<Field> fields;
    int keyCount = 0;
    std::vector<std::vector<V>> rows;
    bool dirty = false;

    int field(const std::string& n) const;  // case-insensitive, -1
    bool load(const std::string& dbfPath, std::string& err);
    bool save(std::string& err);
    void sortByKey();                        // keyed tables stay in key order
    int findKey(const std::vector<V>& row, int except = -1) const;  // a row with the same key, -1
    bool keyBlank(const std::vector<V>& row) const;
    std::vector<V> blankRow() const { return std::vector<V>(fields.size()); }
    std::string csv() const;
    bool importCsv(const std::string& text, bool header, std::string& err);  // appends
    void sample(const std::string& which);   // CUSTOMER, ORDERS, STOCK
};

std::string show(const V& v, const Field& f);           // as a table view shows it
std::string editText(const V& v, const Field& f);       // as you edit it
bool parse(const std::string& text, const Field& f, V& out, std::string& err);  // "" = blank
int compare(const V& a, const V& b);                    // blank first; text case-insensitive then exact
std::string dateStr(double jd);                         // m/d/yy (4-digit year outside 1950-2049)
double parseDate(const std::string& s);                 // m/d/yy, m/d/yyyy, d-Mon-yy; 0 if not
std::string upper(std::string s);
std::string trim(const std::string& s);
std::string csvField(const std::string& s);
std::vector<std::vector<std::string>> parseCsv(const std::string& text);

// ================================================================ queries
enum Check { CK_NONE, CK_CHECK, CK_PLUS, CK_DESC, CK_GROUP };
struct QRow {
    std::string op;                 // "", "insert", "delete", "find" (the table column)
    std::vector<int> check;         // per field
    std::vector<std::string> text;  // per field
};
struct QImage {
    std::string table;              // name as shown (upper case)
    std::vector<Field> fields;
    std::vector<QRow> rows;
};
struct QResult {
    bool ok = false;
    std::string err;
    std::string kind;               // ANSWER, DELETED, INSERTED, CHANGED, FIND
    Table answer;                   // the result table (named kind)
    int count = 0;                  // records in it / affected
    std::string findTable;          // FIND: the table and its first matching record
    int findRow = -1;
    std::vector<std::string> changedTables;  // names of tables the query changed (save them)
};
using Loader = std::function<Table*(const std::string& name)>;  // nullptr if there is none
QResult runQuery(const std::vector<QImage>& q, const Loader& load, double today);

// a query as text (Scripts QuerySave) and back
std::string queryText(const std::vector<QImage>& q);
bool parseQueryText(const std::string& s, std::vector<QImage>& q, const Loader& load, std::string& err);

}  // namespace pdx
