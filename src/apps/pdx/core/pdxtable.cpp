// pdxtable.cpp - Paradox tables: values, the .DBF + .PXS files, keys, CSV, the sample tables.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include "pdx.h"
#include "xbase.h"

namespace xb {
bool xbReadFile(const std::string& p, std::string& out);   // dbtable.cpp (UTF-8 paths on Windows)
bool xbWriteFile(const std::string& p, const std::string& d);
bool xbDeleteFile(const std::string& p);
}  // namespace xb
using xb::xbReadFile;
using xb::xbWriteFile;

namespace pdx {

std::string upper(std::string s) {
    for (auto& c : s)
        if (c >= 'a' && c <= 'z') c -= 32;
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
static int u8len(const std::string& s) {
    int n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

// ================================================================ types
bool validType(const std::string& t0) {
    std::string t = upper(trim(t0));
    if (t == "N" || t == "$" || t == "S" || t == "D") return true;
    if (t.size() >= 2 && t[0] == 'A') {
        for (size_t i = 1; i < t.size(); ++i)
            if (t[i] < '0' || t[i] > '9') return false;
        int n = std::atoi(t.c_str() + 1);
        return n >= 1 && n <= 255;
    }
    return false;
}
std::string normType(const std::string& t) { return upper(trim(t)); }
int Field::alen() const { return kind() == 'A' && type.size() > 1 ? std::max(1, std::atoi(type.c_str() + 1)) : 0; }
int Field::width() const {
    int w;
    if (kind() == 'A') w = std::min(alen(), 30);
    else if (type == "D") w = 8;
    else if (type == "S") w = 6;
    else if (type == "$") w = 12;
    else w = 10;
    return std::max(w, u8len(name));
}

// ================================================================ dates
double parseDate(const std::string& s0) {
    std::string s = trim(s0);
    int a = 0, b = 0, c = 0;
    char m3[8] = {0};
    int y = 0, m = 0, d = 0;
    auto year = [](int yy, size_t digits) { return digits <= 2 ? (yy < 50 ? 2000 + yy : 1900 + yy) : yy; };
    if (std::sscanf(s.c_str(), "%d/%d/%d", &a, &b, &c) == 3) {
        size_t sl = s.rfind('/');
        m = a, d = b, y = year(c, s.size() - sl - 1);
    } else if (std::sscanf(s.c_str(), "%d-%3[A-Za-z]-%d", &a, m3, &c) == 3) {
        static const char* mn[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
        std::string u = upper(m3);
        for (int i = 0; i < 12; ++i)
            if (u == mn[i]) m = i + 1;
        size_t dash = s.rfind('-');
        d = a, y = year(c, s.size() - dash - 1);
    } else
        return 0;
    // the whole string must have been the date
    for (char ch : s)
        if (!(std::isalnum((unsigned char)ch) || ch == '/' || ch == '-')) return 0;
    return xb::julian(y, m, d);
}
std::string dateStr(double jd) {
    int y, m, d;
    xb::fromJulian(jd, y, m, d);
    char b[32];
    if (y >= 1950 && y <= 2049) std::snprintf(b, sizeof b, "%02d/%02d/%02d", m, d, y % 100);
    else std::snprintf(b, sizeof b, "%02d/%02d/%04d", m, d, y);
    return b;
}

// ================================================================ values
static std::string numGeneral(double n) {
    char b[64];
    if (std::fabs(n - std::round(n)) < 1e-9 && std::fabs(n) < 1e15) {
        std::snprintf(b, sizeof b, "%.0f", n);
        return b;
    }
    std::snprintf(b, sizeof b, "%.6f", n);
    std::string s = b;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}
static std::string commas(double n, int dec) {
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", dec, std::fabs(n));
    std::string s = b;
    size_t dot = s.find('.');
    int intEnd = dot == std::string::npos ? (int)s.size() : (int)dot;
    for (int i = intEnd - 3; i > 0; i -= 3) s.insert(i, ",");
    return s;
}
std::string show(const V& v, const Field& f) {
    if (v.blank()) return "";
    if (v.t == 'A') return v.s;
    if (v.t == 'D') return dateStr(v.n);
    if (f.type == "$") {
        std::string s = commas(v.n, 2);
        return v.n < -0.0049 ? "(" + s + ")" : s;
    }
    if (f.type == "S") return numGeneral(std::round(v.n));
    if (f.kind() == 'D') return dateStr(v.n);
    return numGeneral(v.n);
}
std::string editText(const V& v, const Field& f) {
    if (v.blank()) return "";
    if (v.t == 'A') return v.s;
    if (v.t == 'D') return dateStr(v.n);
    if (f.type == "$") {
        char b[64];
        std::snprintf(b, sizeof b, "%.2f", v.n);
        return b;
    }
    return numGeneral(v.n);
}
bool parse(const std::string& text, const Field& f, V& out, std::string& err) {
    std::string t = trim(text);
    out = V();
    if (t.empty()) return true;
    switch (f.kind()) {
        case 'A':
            if (u8len(t) > f.alen()) {
                err = f.name + " is limited to " + std::to_string(f.alen()) + " characters";
                return false;
            }
            out = V::A(t);
            return true;
        case 'D': {
            double jd = parseDate(t);
            if (jd <= 0) {
                err = "Not a possible date for " + f.name + " (type it as mm/dd/yy)";
                return false;
            }
            out = V::D(jd);
            return true;
        }
        default: {
            std::string s;
            bool neg = false;
            for (char c : t) {
                if (c == ',' || c == '$' || c == ' ') continue;
                if (c == '(' || c == ')') { neg = true; continue; }
                s += c;
            }
            char* end = nullptr;
            double n = std::strtod(s.c_str(), &end);
            if (s.empty() || !end || *end) {
                err = "Not a number: " + f.name + " takes numbers";
                return false;
            }
            if (neg) n = -std::fabs(n);
            if (f.type == "S") {
                if (std::fabs(n - std::round(n)) > 1e-9 || std::fabs(n) > 32767) {
                    err = f.name + " is a short number: a whole number between -32,767 and 32,767";
                    return false;
                }
            }
            if (f.type == "$") n = std::round(n * 100) / 100;
            out = V::N(n);
            return true;
        }
    }
}
static int icmp(const std::string& a, const std::string& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        int x = std::tolower((unsigned char)a[i]), y = std::tolower((unsigned char)b[i]);
        if (x != y) return x < y ? -1 : 1;
    }
    return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
}
int compare(const V& a, const V& b) {
    if (a.blank() || b.blank()) return a.blank() == b.blank() ? 0 : a.blank() ? -1 : 1;
    if (a.t == 'A' && b.t == 'A') {
        int c = icmp(a.s, b.s);
        if (c) return c;
        return a.s == b.s ? 0 : a.s < b.s ? -1 : 1;
    }
    if (a.t != 'A' && b.t != 'A') return a.n == b.n ? 0 : a.n < b.n ? -1 : 1;
    return a.t == 'A' ? 1 : -1;
}

// ================================================================ tables
int Table::field(const std::string& n) const {
    std::string u = upper(trim(n));
    for (int i = 0; i < (int)fields.size(); ++i)
        if (upper(fields[i].name) == u) return i;
    return -1;
}
static std::string baseName(const std::string& p) {
    size_t sl = p.find_last_of("\\/");
    std::string b = sl == std::string::npos ? p : p.substr(sl + 1);
    size_t dot = b.rfind('.');
    if (dot != std::string::npos) b.resize(dot);
    return upper(b);
}
static std::string pxsPath(const std::string& dbf) {
    size_t dot = dbf.rfind('.'), sl = dbf.find_last_of("\\/");
    if (dot == std::string::npos || (sl != std::string::npos && dot < sl)) return dbf + ".PXS";
    return dbf.substr(0, dot) + ".PXS";
}

bool Table::load(const std::string& p, std::string& err) {
    xb::Table t;
    if (!t.load(p, err)) return false;
    path = p;
    name = baseName(p);
    fields.clear();
    rows.clear();
    keyCount = 0;
    for (auto& f : t.fields) {
        Field pf;
        std::string nm = f.name;
        // CUST_ID -> Cust ID
        for (size_t i = 0; i < nm.size(); ++i) {
            char c = nm[i];
            if (c == '_') nm[i] = ' ';
            else if (i > 0 && f.name[i - 1] != '_' && c >= 'A' && c <= 'Z') nm[i] = c + 32;
        }
        pf.name = nm;
        switch (f.type) {
            case 'N':
                pf.type = f.dec == 2 ? "$" : (f.dec == 0 && f.len <= 6) ? "S" : "N";
                break;
            case 'D': pf.type = "D"; break;
            case 'L': pf.type = "A1"; break;
            case 'M': pf.type = "A255"; break;
            default: pf.type = "A" + std::to_string(std::max(1, f.len));
        }
        fields.push_back(pf);
    }
    // the Paradox structure, when it matches
    std::string px;
    if (xbReadFile(pxsPath(p), px)) {
        std::vector<Field> pf;
        int key = 0;
        size_t i = 0;
        while (i < px.size()) {
            size_t e = px.find('\n', i);
            std::string ln = px.substr(i, e == std::string::npos ? std::string::npos : e - i);
            i = e == std::string::npos ? px.size() : e + 1;
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            if (ln.compare(0, 4, "KEY ") == 0) key = std::atoi(ln.c_str() + 4);
            if (ln.compare(0, 2, "F\t") == 0) {
                size_t a = ln.find('\t', 2), b = a == std::string::npos ? a : ln.find('\t', a + 1);
                if (b == std::string::npos) continue;
                Field f;
                f.type = ln.substr(a + 1, b - a - 1);
                f.name = ln.substr(b + 1);
                if (validType(f.type) && !f.name.empty()) pf.push_back(f);
            }
        }
        if (pf.size() == t.fields.size()) {
            bool ok = true;
            for (size_t k = 0; k < pf.size(); ++k) {
                char dk = t.fields[k].type;
                char want = pf[k].kind() == 'A' ? 'C' : pf[k].kind() == 'D' ? 'D' : 'N';
                if (dk != want && !(want == 'C' && (dk == 'L' || dk == 'M'))) ok = false;
            }
            if (ok) {
                fields = pf;
                keyCount = std::clamp(key, 0, (int)fields.size());
            }
        }
    }
    for (int r = 1; r <= t.count(); ++r) {
        if (t.deleted(r)) continue;
        std::vector<V> row(fields.size());
        for (int f = 0; f < (int)fields.size(); ++f) {
            std::string raw = t.raw(r, f);
            if (trim(raw).empty() && t.fields[f].type != 'M') continue;
            xb::Val v = t.get(r, f);
            switch (v.t) {
                case 'N': row[f] = V::N(v.n); break;
                case 'D': row[f] = V::D(v.n); break;
                case 'L': row[f] = V::A(v.b ? "T" : "F"); break;
                default: row[f] = V::A(xb::trimR(v.s));
            }
        }
        rows.push_back(row);
    }
    dirty = false;
    return true;
}

bool Table::save(std::string& err) {
    xb::Table t;
    t.path = path;
    std::set<std::string> used;
    std::vector<int> decs(fields.size(), 0);
    for (int f = 0; f < (int)fields.size(); ++f) {
        const Field& fd = fields[f];
        xb::Field x;
        std::string nm;
        for (char c : upper(fd.name)) nm += std::isalnum((unsigned char)c) ? c : '_';
        if (nm.empty() || !(nm[0] >= 'A' && nm[0] <= 'Z')) nm = "F" + nm;
        nm = nm.substr(0, 10);
        for (int k = 2; used.count(nm); ++k) {
            std::string suf = std::to_string(k);
            nm = nm.substr(0, 10 - suf.size()) + suf;
        }
        used.insert(nm);
        x.name = nm;
        switch (fd.kind()) {
            case 'A': x.type = 'C'; x.len = std::min(254, fd.alen()); break;
            case 'D': x.type = 'D'; x.len = 8; break;
            default:
                x.type = 'N';
                if (fd.type == "$") x.len = 15, x.dec = 2;
                else if (fd.type == "S") x.len = 6, x.dec = 0;
                else {
                    int dec = 0;
                    for (auto& r : rows) {
                        if (r[f].blank()) continue;
                        std::string s = numGeneral(r[f].n);
                        size_t dot = s.find('.');
                        if (dot != std::string::npos) dec = std::max(dec, (int)(s.size() - dot - 1));
                    }
                    x.len = 18;
                    x.dec = std::min(dec, 6);
                }
        }
        decs[f] = x.dec;
        t.fields.push_back(x);
    }
    t.layout();
    for (auto& r : rows) {
        int rec = t.appendBlank();
        for (int f = 0; f < (int)fields.size(); ++f) {
            const V& v = r[f];
            if (v.blank()) continue;  // appendBlank left spaces
            switch (fields[f].kind()) {
                case 'A': t.put(rec, f, xb::Val::C(v.t == 'A' ? v.s : editText(v, fields[f]))); break;
                case 'D': t.put(rec, f, xb::Val::D(v.n)); break;
                default: t.put(rec, f, xb::Val::N(v.n, decs[f]));
            }
        }
    }
    if (!t.save(err)) return false;
    std::string px = "RWPARADOX 1\r\nKEY " + std::to_string(keyCount) + "\r\n";
    for (int f = 0; f < (int)fields.size(); ++f) px += "F\t" + t.fields[f].name + "\t" + fields[f].type + "\t" + fields[f].name + "\r\n";
    if (!xbWriteFile(pxsPath(path), px)) {
        err = "Cannot write " + pxsPath(path);
        return false;
    }
    dirty = false;
    return true;
}

static int keyCmp(const Table& t, const std::vector<V>& a, const std::vector<V>& b) {
    for (int f = 0; f < t.keyCount; ++f) {
        int c = compare(a[f], b[f]);
        if (c) return c;
    }
    return 0;
}
void Table::sortByKey() {
    if (keyCount <= 0) return;
    std::stable_sort(rows.begin(), rows.end(), [this](const std::vector<V>& a, const std::vector<V>& b) { return keyCmp(*this, a, b) < 0; });
}
int Table::findKey(const std::vector<V>& row, int except) const {
    if (keyCount <= 0) return -1;
    for (int i = 0; i < (int)rows.size(); ++i)
        if (i != except && keyCmp(*this, rows[i], row) == 0) return i;
    return -1;
}
bool Table::keyBlank(const std::vector<V>& row) const {
    for (int f = 0; f < keyCount && f < (int)row.size(); ++f)
        if (row[f].blank()) return true;
    return false;
}

// ================================================================ CSV
std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) {
        if (c == '"') o += '"';
        o += c;
    }
    return o + "\"";
}
std::vector<std::vector<std::string>> parseCsv(const std::string& t) {
    std::vector<std::vector<std::string>> out;
    std::vector<std::string> row;
    std::string cell;
    bool q = false, any = false;
    for (size_t i = 0; i < t.size(); ++i) {
        char c = t[i];
        if (q) {
            if (c == '"') {
                if (i + 1 < t.size() && t[i + 1] == '"') cell += '"', ++i;
                else q = false;
            } else
                cell += c;
            continue;
        }
        if (c == '"') { q = true; any = true; }
        else if (c == ',') { row.push_back(cell); cell.clear(); any = true; }
        else if (c == '\r') {}
        else if (c == '\n') {
            if (any || !cell.empty()) { row.push_back(cell); out.push_back(row); }
            row.clear(); cell.clear(); any = false;
        } else { cell += c; any = true; }
    }
    if (any || !cell.empty()) { row.push_back(cell); out.push_back(row); }
    return out;
}
std::string Table::csv() const {
    std::string o;
    for (size_t f = 0; f < fields.size(); ++f) o += (f ? "," : "") + csvField(fields[f].name);
    o += "\r\n";
    for (auto& r : rows) {
        for (size_t f = 0; f < fields.size(); ++f) o += (f ? "," : "") + csvField(editText(r[f], fields[f]));
        o += "\r\n";
    }
    return o;
}
bool Table::importCsv(const std::string& text, bool header, std::string& err) {
    auto rs = parseCsv(text);
    int bad = 0, added = 0;
    for (size_t i = header ? 1 : 0; i < rs.size(); ++i) {
        std::vector<V> row = blankRow();
        for (size_t f = 0; f < fields.size() && f < rs[i].size(); ++f) {
            std::string e;
            if (!parse(rs[i][f], fields[f], row[f], e)) {
                // too long for an A field: cut it; anything else stays blank
                if (fields[f].kind() == 'A') row[f] = V::A(rs[i][f].substr(0, fields[f].alen()));
                ++bad;
            }
        }
        if (keyCount && (keyBlank(row) || findKey(row) >= 0)) { ++bad; continue; }
        rows.push_back(row);
        ++added;
    }
    sortByKey();
    dirty = true;
    if (bad) err = std::to_string(bad) + " value(s) could not be used";
    return added > 0 || rs.size() <= (header ? 1u : 0u);
}

// ================================================================ samples
void Table::sample(const std::string& which) {
    fields.clear();
    rows.clear();
    name = upper(which);
    auto d = [](int y, int m, int dd) { return V::D(xb::julian(y, m, dd)); };
    if (name == "CUSTOMER") {
        fields = {{"Cust ID", "S"}, {"Name", "A20"}, {"Company", "A22"}, {"City", "A14"}, {"State", "A2"}, {"Phone", "A14"}, {"Credit Limit", "$"}};
        keyCount = 1;
        struct C { int id; const char *n, *c, *ci, *st, *ph; double cl; };
        static const C cs[] = {{1001, "Sarah Lee", "Lee & Partners", "Boston", "MA", "(617) 555-0101", 5000},
                               {1002, "Bob Grant", "Grant Hardware", "Chicago", "IL", "(312) 555-0144", 2500},
                               {1003, "Lisa Park", "Park Design", "Denver", "CO", "(303) 555-0190", 10000},
                               {1004, "Tom Reyes", "Reyes Imports", "Boston", "MA", "(617) 555-0133", 1500},
                               {1005, "Ann Smith", "Smith & Daughters", "Austin", "TX", "(512) 555-0177", 7500},
                               {1006, "Joe Smyth", "Harbor Supply", "Portland", "OR", "(503) 555-0122", 3000}};
        for (auto& c : cs) rows.push_back({V::N(c.id), V::A(c.n), V::A(c.c), V::A(c.ci), V::A(c.st), V::A(c.ph), V::N(c.cl)});
    } else if (name == "ORDERS") {
        fields = {{"Order No", "S"}, {"Cust ID", "S"}, {"Date", "D"}, {"Item", "A20"}, {"Qty", "S"}, {"Price", "$"}};
        keyCount = 1;
        struct O { int no, cust, y, m, dd; const char* item; int qty; double price; };
        static const O os[] = {{1, 1001, 2026, 8, 3, "Desk lamp", 4, 39.95},      {2, 1003, 2026, 8, 11, "Drafting table", 1, 489.00},
                               {3, 1002, 2026, 8, 19, "Toolbox", 10, 24.50},       {4, 1001, 2026, 9, 2, "Filing cabinet", 2, 159.00},
                               {5, 1005, 2026, 9, 14, "Desk lamp", 12, 39.95},     {6, 1003, 2026, 9, 21, "Desk lamp", 2, 39.95},
                               {7, 1004, 2026, 9, 30, "Office chair", 6, 129.00},  {8, 1005, 2026, 10, 5, "Filing cabinet", 3, 159.00},
                               {9, 1002, 2026, 10, 9, "Office chair", 1, 129.00}, {10, 1001, 2026, 10, 14, "Toolbox", 5, 24.50}};
        for (auto& o : os) rows.push_back({V::N(o.no), V::N(o.cust), d(o.y, o.m, o.dd), V::A(o.item), V::N(o.qty), V::N(o.price)});
    } else if (name == "STOCK") {
        fields = {{"Item", "A20"}, {"In Stock", "S"}, {"Reorder At", "S"}, {"Unit Cost", "$"}};
        keyCount = 1;
        struct St { const char* item; int in, re; double cost; };
        static const St ss[] = {{"Desk lamp", 14, 20, 18.40}, {"Drafting table", 3, 2, 260.00}, {"Filing cabinet", 9, 5, 82.00},
                                {"Office chair", 4, 6, 71.25}, {"Toolbox", 40, 15, 11.10}};
        for (auto& s : ss) rows.push_back({V::A(s.item), V::N(s.in), V::N(s.re), V::N(s.cost)});
    }
    dirty = true;
}

}  // namespace pdx
