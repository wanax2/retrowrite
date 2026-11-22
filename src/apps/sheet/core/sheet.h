// sheet.h - the spreadsheet app's model (no UI, no Windows): cells, Lotus-style formulas and
// @functions, natural-order recalculation, cell formats, named ranges, copy/move/insert/delete
// with reference adjustment, sorting and file formats (.WK1/.WKS, .CSV, printed text).
//
// Strings are UTF-8 throughout. Coordinates are 0-based: column 0 = A, row 0 = row 1.
// The look (apps/sheet/dos/lotus.cpp) draws and edits a Sheet; another look (1-2-3/G, Quattro)
// can edit the same Sheet.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sheet {

const int MAXCOL = 256;   // A..IV
const int MAXROW = 8192;  // 1-2-3 Release 2

// ---------------------------------------------------------------- values
enum ValType { V_EMPTY = 0, V_NUM, V_STR, V_ERR, V_NA };
struct Value {
    ValType t = V_EMPTY;
    double n = 0;
    std::string s;
    static Value num(double v) { Value x; x.t = V_NUM; x.n = v; return x; }
    static Value str(const std::string& v) { Value x; x.t = V_STR; x.s = v; return x; }
    static Value err() { Value x; x.t = V_ERR; return x; }
    static Value na() { Value x; x.t = V_NA; return x; }
};

// ---------------------------------------------------------------- addresses
struct Ref {
    int col = 0, row = 0;
    bool absC = false, absR = false;
    bool bad = false;  // a reference to a deleted row/column (shows as ERR)
};
struct Range {
    int c1 = 0, r1 = 0, c2 = 0, r2 = 0;  // normalised: c1 <= c2, r1 <= r2
    Range() {}
    Range(int a, int b, int c, int d);
    bool contains(int c, int r) const { return c >= c1 && c <= c2 && r >= r1 && r <= r2; }
    int cols() const { return c2 - c1 + 1; }
    int rows() const { return r2 - r1 + 1; }
};
std::string colName(int c);                         // 0 -> "A", 26 -> "AA"
std::string cellName(int c, int r, bool absC = false, bool absR = false);  // "B7", "$B$7"
std::string rangeName(const Range& r);              // "A1..C4" (or "A1" for one cell)
// parses "B7", "$B$7", "A1..C4", "A1.C4"; false if it is not an address
bool parseRef(const std::string& s, size_t& pos, Ref& out);
bool parseRange(const std::string& s, Range& out);

// ---------------------------------------------------------------- formulas
enum NodeOp {
    N_NUM, N_STR, N_REF, N_RANGE, N_NAME,  // leaves (N_NAME: a named range, looked up when evaluated)
    N_NEG, N_POS, N_NOT, N_PAREN,          // unary
    N_ADD, N_SUB, N_MUL, N_DIV, N_POW, N_CAT,
    N_EQ, N_NE, N_LT, N_GT, N_LE, N_GE, N_AND, N_OR,
    N_FUNC
};
struct Node;
using NodeP = std::shared_ptr<Node>;
struct Node {
    NodeOp op = N_NUM;
    double num = 0;
    std::string str;   // N_STR text, N_NAME name (upper case)
    Ref a, b;          // N_REF: a; N_RANGE: a..b
    int fn = -1;       // N_FUNC: index into functions()
    std::vector<NodeP> kids;
};

struct FuncInfo {
    const char* name;  // without @
    int minArgs, maxArgs;  // maxArgs -1 = any number
    int wk1;           // WK1 opcode (-1: not storable in .WK1)
    bool wk1Count;     // WK1: followed by an argument count byte
};
const std::vector<FuncInfo>& functions();
int findFunction(const std::string& upperName);  // -1 if unknown

// ---------------------------------------------------------------- cells and formats
enum CellKind { C_EMPTY = 0, C_NUM, C_LABEL, C_FORMULA };

// Cell formats use 1-2-3's format byte: bit 7 protected, bits 4-6 type, bits 0-3 decimals or special
enum : uint8_t {
    F_FIXED = 0x00, F_SCI = 0x10, F_CURRENCY = 0x20, F_PERCENT = 0x30, F_COMMA = 0x40, F_SPECIAL = 0x70,
    F_PLUSMINUS = 0x70, F_GENERAL = 0x71, F_D1 = 0x72, F_D2 = 0x73, F_D3 = 0x74, F_TEXT = 0x75,
    F_HIDDEN = 0x76, F_D6 = 0x77 /*time HH:MM:SS AM*/, F_D7 = 0x78 /*HH:MM AM*/, F_D4 = 0x79 /*MM/DD/YY*/,
    F_D5 = 0x7A /*MM/DD*/, F_D8 = 0x7B /*HH:MM:SS 24h*/, F_D9 = 0x7C /*HH:MM 24h*/, F_DEFAULT = 0x7F,
    F_PROT = 0x80
};
std::string formatTag(uint8_t fmt);  // "(F2)", "(C0)", "(D1)", "(G)"; "" for default

struct Cell {
    CellKind kind = C_EMPTY;
    uint8_t fmt = F_DEFAULT | F_PROT;  // format byte (with the protection bit)
    double num = 0;         // C_NUM
    std::string text;       // C_LABEL: text without its prefix
    char prefix = '\'';     // C_LABEL: ' left  " right  ^ centre  \ repeat  | (non-printing)
    NodeP expr;             // C_FORMULA
    Value val;              // C_FORMULA: last calculated value
};

struct NamedRange {
    std::string name;  // upper case
    Range r;
};

// graph settings (/Graph)
enum GraphType { G_LINE = 0, G_BAR, G_XY, G_STACKED, G_PIE };
struct GraphSet {
    std::string name;      // named graphs (/Graph Name Create)
    int type = G_LINE;
    bool hasX = false, has[6] = {};
    Range x, ser[6];       // X and A..F
    std::string title1, title2, xtitle, ytitle, legend[6];
    bool gridH = false, gridV = false, color = true;
};

// print settings (/Print)
struct PrintSet {
    bool hasRange = false;
    Range range;
    std::string header, footer;   // "left|centre|right"; # page number, @ date
    int left = 4, right = 76, top = 2, bottom = 2, pageLen = 66;
    bool asFormulas = false;      // Other Cell-Formulas
    bool hasBorderCols = false, hasBorderRows = false;
    Range borderCols, borderRows;
};

class Sheet {
public:
    std::map<uint32_t, Cell> cells;  // key = col << 16 | row: column-major order
    std::vector<int> width;          // per column, 0 = global width
    std::vector<bool> hidden;        // per column
    std::vector<NamedRange> names;
    int globalWidth = 9;
    uint8_t globalFmt = F_GENERAL;
    char labelPrefix = '\'';
    bool autoCalc = true;
    bool protect = false;            // /Worksheet Global Protection Enable
    bool zeroBlank = false;          // /Worksheet Global Zero Yes
    bool circular = false;           // the last recalculation found a circular reference
    bool needCalc = false;           // manual recalculation pending (CALC indicator)
    GraphSet graph;
    std::vector<GraphSet> graphs;    // named graphs
    PrintSet print;
    // window state kept with the file
    int curC = 0, curR = 0, topR = 0, leftC = 0;
    int titleRows = 0, titleCols = 0, titleR = 0, titleC = 0;  // frozen titles (count and first row/col)

    Sheet();
    static uint32_t key(int c, int r) { return (uint32_t)c << 16 | (uint32_t)r; }
    const Cell* get(int c, int r) const;
    Cell* getMut(int c, int r);
    Cell& at(int c, int r);   // creates
    void erase(int c, int r); // keeps a non-default format as an empty cell
    bool empty() const { return cells.empty(); }
    int colWidth(int c) const;  // 0 if hidden
    void setWidth(int c, int w);
    Range extent() const;       // the used area (A1..A1 when empty)

    // entering cells as typed: "123", "+A1*2", "@SUM(A1..A3)", "'text", "text"
    // false + err when a value entry has a syntax error (the look returns to EDIT mode)
    bool enter(int c, int r, const std::string& typed, std::string& err);
    std::string contents(int c, int r) const;   // what the control panel shows: 'label, formula text, number
    Value value(int c, int r) const;            // number / label text / formula result
    // displayed text of a cell in a column `w` characters wide. Numbers come back exactly w
    // characters (right-aligned, "*****" when too wide); labels and string results come back
    // whole, with align 0 left, 1 right, 2 centre, 3 repeat (the caller places and overflows them)
    std::string display(int c, int r, int w, int* align = nullptr) const;
    // a worksheet row as the screen shows it: columns c1..c2 side by side (hidden ones left out),
    // long labels running on into empty cells to their right. colX receives each column's start
    std::string rowText(int r, int c1, int c2, std::vector<int>* colX = nullptr) const;
    uint8_t effFmt(const Cell& cl) const;       // the cell's format, or the global one

    // formulas
    NodeP parse(const std::string& src, std::string& err) const;  // a value entry (no leading ' etc.)
    std::string formulaText(const Node& n) const;                 // canonical 1-2-3 text, "+A1*2"
    Value eval(const Node& n, int c, int r) const;
    void recalc();                       // all formulas, natural order
    void changed();                      // after an edit: recalc when automatic, else CALC
    double toNum(const Value& v, bool* ok = nullptr) const;
    int findName(const std::string& name) const;  // index into names, -1
    bool rangeOf(const std::string& text, Range& r) const;  // "A1..B4", "B4" or a range name

    // commands
    void copy(const Range& from, int toC, int toR);  // pastes from's shape at (toC,toR), adjusting relative refs
    void copyTo(const Range& from, const Range& to); // 1-2-3 /Copy: repeats a single cell/row/column to fill `to`
    void move(const Range& from, int toC, int toR);  // formulas pointing into `from` follow it
    void insertRows(int at, int n);
    void deleteRows(int at, int n);
    void insertCols(int at, int n);
    void deleteCols(int at, int n);
    void eraseRange(const Range& r);
    void formatRange(const Range& r, uint8_t fmt);       // keeps the protection bit
    void protectRange(const Range& r, bool on);
    void labelRange(const Range& r, char prefix);
    void valuesOf(const Range& from, int toC, int toR);  // /Range Value
    void transpose(const Range& from, int toC, int toR);
    void fill(const Range& r, double start, double step, double stop);
    // /Data Sort: rows of `data` by up to two key columns (absolute column numbers), asc = true
    void sort(const Range& data, int key1, bool asc1, int key2, bool asc2);
    void clear();  // /Worksheet Erase

    // files
    bool loadWK1(const std::string& bytes, std::string& err);
    std::string saveWK1(bool quattro = false) const;  // quattro: a Quattro Pro .WQ1 (same records)
    bool loadCSV(const std::string& text, int atC, int atR, bool asText);  // /File Import Numbers / Text
    std::string saveCSV(const Range& r) const;
    // the range as printed text lines (as displayed, or cell formulas one per line)
    std::vector<std::string> printLines(const Range& r, bool asFormulas) const;
};

NodeP shiftNode(const NodeP& n, int dc, int dr);  // a copy with relative references moved by (dc, dr)

// ---------------------------------------------------------------- formatting helpers
std::string formatNumber(double v, uint8_t fmt, int width, bool* fits);  // as 1-2-3 shows it
double dateSerial(int y, int m, int d);      // 1-2-3 / Excel serial (1 = 1-Jan-1900)
void serialToDate(double s, int& y, int& m, int& d);
std::string cp437ToUtf8(const std::string& s);
std::string utf8ToCp437(const std::string& s);
int utf8Len(const std::string& s);           // characters
std::string utf8Sub(const std::string& s, int from, int n);

}  // namespace sheet
