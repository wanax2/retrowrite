// pdxquery.cpp - Query By Example: parsing the cells of query images, matching records (joins
// through example elements), the ANSWER table, summaries, and insert / delete / changeto / find.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include "pdx.h"

namespace pdx {

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
bool startsWordI(const std::string& s, const std::string& w) {   // "calc ..." / "calc"
    if (s.size() < w.size() || lower(s.substr(0, w.size())) != w) return false;
    return s.size() == w.size() || s[w.size()] == ' ';
}

// ---------------------------------------------------------------- expressions
struct Expr;
using EP = std::shared_ptr<Expr>;
struct Expr {
    char k = 'n';     // n number, s string, d date, e element, t today, b blank, o binary op, u minus
    double n = 0;
    std::string s;
    char op = 0;
    EP l, r;
};
struct Lex {
    const std::string& s;
    size_t i = 0;
    explicit Lex(const std::string& src) : s(src) {}
    void ws() { while (i < s.size() && s[i] == ' ') ++i; }
};
EP parseSum(Lex& L, bool& ok);
EP parseAtom(Lex& L, bool& ok) {
    L.ws();
    if (L.i >= L.s.size()) { ok = false; return nullptr; }
    char c = L.s[L.i];
    auto e = std::make_shared<Expr>();
    if (c == '(') {
        ++L.i;
        EP in = parseSum(L, ok);
        L.ws();
        if (L.i >= L.s.size() || L.s[L.i] != ')') ok = false;
        else ++L.i;
        return in;
    }
    if (c == '-') {
        ++L.i;
        e->k = 'u';
        e->l = parseAtom(L, ok);
        return e;
    }
    if (c == '"') {
        size_t j = L.s.find('"', L.i + 1);
        if (j == std::string::npos) { ok = false; return nullptr; }
        e->k = 's';
        e->s = L.s.substr(L.i + 1, j - L.i - 1);
        L.i = j + 1;
        return e;
    }
    if (c == '_') {
        size_t j = L.i + 1;
        while (j < L.s.size() && (std::isalnum((unsigned char)L.s[j]) || L.s[j] == '_')) ++j;
        if (j == L.i + 1) { ok = false; return nullptr; }
        e->k = 'e';
        e->s = lower(L.s.substr(L.i, j - L.i));
        L.i = j;
        return e;
    }
    if (std::isdigit((unsigned char)c) || c == '.') {
        // a date (m/d/yy) before a number
        size_t j = L.i;
        while (j < L.s.size() && (std::isdigit((unsigned char)L.s[j]) || L.s[j] == '/')) ++j;
        std::string tok = L.s.substr(L.i, j - L.i);
        if (std::count(tok.begin(), tok.end(), '/') == 2) {
            double jd = parseDate(tok);
            if (jd > 0) {
                e->k = 'd';
                e->n = jd;
                L.i = j;
                return e;
            }
        }
        size_t k = L.i;
        while (k < L.s.size() && (std::isdigit((unsigned char)L.s[k]) || L.s[k] == '.')) ++k;
        std::string num = L.s.substr(L.i, k - L.i);
        char* end = nullptr;
        e->n = std::strtod(num.c_str(), &end);
        if (num.empty() || *end) { ok = false; return nullptr; }
        L.i = k;
        return e;
    }
    if (std::isalpha((unsigned char)c)) {
        size_t j = L.i;
        while (j < L.s.size() && std::isalpha((unsigned char)L.s[j])) ++j;
        std::string w = lower(L.s.substr(L.i, j - L.i));
        if (w == "today") { e->k = 't'; L.i = j; return e; }
        if (w == "blank") { e->k = 'b'; L.i = j; return e; }
    }
    ok = false;
    return nullptr;
}
EP parseProd(Lex& L, bool& ok) {
    EP a = parseAtom(L, ok);
    for (;;) {
        L.ws();
        if (!ok || L.i >= L.s.size() || (L.s[L.i] != '*' && L.s[L.i] != '/')) return a;
        auto e = std::make_shared<Expr>();
        e->k = 'o';
        e->op = L.s[L.i++];
        e->l = a;
        e->r = parseAtom(L, ok);
        a = e;
    }
}
EP parseSum(Lex& L, bool& ok) {
    EP a = parseProd(L, ok);
    for (;;) {
        L.ws();
        if (!ok || L.i >= L.s.size() || (L.s[L.i] != '+' && L.s[L.i] != '-')) return a;
        auto e = std::make_shared<Expr>();
        e->k = 'o';
        e->op = L.s[L.i++];
        e->l = a;
        e->r = parseProd(L, ok);
        a = e;
    }
}
// the whole string as an expression, or nullptr
EP parseExpr(const std::string& s) {
    Lex L(s);
    bool ok = true;
    EP e = parseSum(L, ok);
    L.ws();
    if (!ok || !e || L.i != s.size()) return nullptr;
    return e;
}
void elems(const EP& e, std::set<std::string>& out) {
    if (!e) return;
    if (e->k == 'e') out.insert(e->s);
    elems(e->l, out);
    elems(e->r, out);
}
bool hasDynamic(const EP& e) {   // elements or today: not a plain literal
    if (!e) return false;
    if (e->k == 'e' || e->k == 't' || e->k == 'o' || e->k == 'u') return true;
    return hasDynamic(e->l) || hasDynamic(e->r);
}

using Binds = std::map<std::string, V>;
V evalE(const EP& e, const Binds& b, double today) {
    switch (e->k) {
        case 'n': return V::N(e->n);
        case 's': return V::A(e->s);
        case 'd': return V::D(e->n);
        case 't': return V::D(today);
        case 'b': return V();
        case 'e': {
            auto it = b.find(e->s);
            return it == b.end() ? V() : it->second;
        }
        case 'u': {
            V a = evalE(e->l, b, today);
            if (a.t != 'N') return V();
            return V::N(-a.n);
        }
        default: {
            V a = evalE(e->l, b, today), c = evalE(e->r, b, today);
            if (a.blank() || c.blank()) return V();
            switch (e->op) {
                case '+':
                    if (a.t == 'A' && c.t == 'A') return V::A(a.s + c.s);
                    if (a.t == 'D' && c.t == 'N') return V::D(a.n + c.n);
                    if (a.t == 'N' && c.t == 'D') return V::D(a.n + c.n);
                    if (a.t == 'N' && c.t == 'N') return V::N(a.n + c.n);
                    return V();
                case '-':
                    if (a.t == 'D' && c.t == 'D') return V::N(a.n - c.n);
                    if (a.t == 'D' && c.t == 'N') return V::D(a.n - c.n);
                    if (a.t == 'N' && c.t == 'N') return V::N(a.n - c.n);
                    return V();
                case '*':
                    if (a.t == 'N' && c.t == 'N') return V::N(a.n * c.n);
                    return V();
                case '/':
                    if (a.t == 'N' && c.t == 'N' && c.n != 0) return V::N(a.n / c.n);
                    return V();
            }
            return V();
        }
    }
}

// ---------------------------------------------------------------- cells
struct Item {
    enum K { ELEM, CMP, PATTERN, BLANK, LIKE } k = CMP;
    bool neg = false;
    std::string op = "=";        // CMP: = <> < > <= >=
    EP rhs;                      // CMP: an expression ...
    V lit;                       // ... or a literal
    bool exactText = false;      // = on an A literal: case-sensitive
    std::string pat;             // PATTERN, LIKE
    std::string elem;            // ELEM
    std::set<std::string> uses;  // elements the item needs bound
};
struct Calc {
    std::string agg;             // "", sum average count max min
    bool all = false;
    EP expr;                     // plain calc
    std::string as;              // answer field name
    std::string src;             // the expression as typed (for the default name)
};
struct Cell {
    std::vector<std::vector<Item>> alts;   // OR of ANDs
    std::vector<Calc> calcs;
    bool change = false;
    EP changeExpr;
    V changeLit;
    bool changeIsLit = false;
    std::set<std::string> uses() const {
        std::set<std::string> u;
        for (auto& a : alts)
            for (auto& it : a) u.insert(it.uses.begin(), it.uses.end());
        return u;
    }
    std::vector<std::string> binds() const {   // ELEM items of a single alternative bind
        std::vector<std::string> v;
        if (alts.size() == 1)
            for (auto& it : alts[0])
                if (it.k == Item::ELEM && !it.neg) v.push_back(it.elem);
        return v;
    }
};

std::vector<std::string> splitTop(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    bool q = false;
    for (char c : s) {
        if (c == '"') q = !q;
        if (c == sep && !q) { out.push_back(cur); cur.clear(); continue; }
        cur += c;
    }
    out.push_back(cur);
    return out;
}
std::vector<std::string> splitOr(const std::string& s) {
    std::vector<std::string> out;
    std::string ls = lower(s);
    size_t from = 0;
    bool q = false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '"') q = !q;
        if (!q && i > 0 && s[i - 1] == ' ' && ls.compare(i, 3, "or ") == 0) {
            out.push_back(s.substr(from, i - from));
            from = i + 3;
        }
    }
    out.push_back(s.substr(from));
    return out;
}
std::string unquote(const std::string& s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') return s.substr(1, s.size() - 2);
    return s;
}
bool isElem(const std::string& s) {
    if (s.size() < 2 || s[0] != '_') return false;
    for (size_t i = 1; i < s.size(); ++i)
        if (!std::isalnum((unsigned char)s[i]) && s[i] != '_') return false;
    return true;
}

bool parseItem(std::string p, const Field& f, Item& it, std::string& err) {
    p = trim(p);
    if (startsWordI(p, "not")) {
        it.neg = true;
        p = trim(p.substr(3));
    }
    std::string lp = lower(p);
    if (lp == "blank") { it.k = Item::BLANK; return true; }
    if (startsWordI(p, "like")) {
        it.k = Item::LIKE;
        it.pat = unquote(trim(p.substr(4)));
        return true;
    }
    static const char* ops[] = {"<=", ">=", "<>", "<", ">", "="};
    for (const char* o : ops) {
        size_t n = std::strlen(o);
        if (p.compare(0, n, o) == 0) {
            it.k = Item::CMP;
            it.op = o;
            std::string r = trim(p.substr(n));
            if (r.empty()) {
                err = "Nothing after " + std::string(o) + " in " + f.name;
                return false;
            }
            EP e = parseExpr(r);
            if (e && (hasDynamic(e) || f.kind() != 'A' || e->k == 's')) {
                it.rhs = e;
                elems(e, it.uses);
            } else {
                std::string pe;
                if (!parse(unquote(r), f, it.lit, pe)) {
                    err = pe;
                    return false;
                }
            }
            return true;
        }
    }
    if (isElem(p)) {
        it.k = Item::ELEM;
        it.elem = lower(p);
        it.uses.insert(it.elem);
        if (it.neg) {   // not _x: compare
            it.k = Item::CMP;
            it.op = "=";
            it.rhs = parseExpr(p);
        }
        return true;
    }
    bool quoted = p.size() >= 2 && p.front() == '"' && p.back() == '"';
    if (!quoted && (p.find("..") != std::string::npos || p.find('@') != std::string::npos)) {
        it.k = Item::PATTERN;
        it.pat = p;
        return true;
    }
    EP e = quoted ? nullptr : parseExpr(p);
    if (e && hasDynamic(e)) {
        it.k = Item::CMP;
        it.op = "=";
        it.rhs = e;
        elems(e, it.uses);
        return true;
    }
    it.k = Item::CMP;
    it.op = "=";
    std::string pe;
    if (!parse(unquote(p), f, it.lit, pe)) {
        err = pe;
        return false;
    }
    it.exactText = f.kind() == 'A';
    return true;
}

bool parseCell(const std::string& text, const Field& f, Cell& c, std::string& err) {
    std::string t = trim(text);
    if (t.empty()) return true;
    // calc / changeto pieces come off first (they are joined to the rest by commas)
    std::vector<std::string> keep;
    for (auto& piece0 : splitTop(t, ',')) {
        std::string piece = trim(piece0);
        if (startsWordI(piece, "calc")) {
            Calc k;
            std::string r = trim(piece.substr(4));
            std::string lr = lower(r);
            size_t as = lr.rfind(" as ");
            if (as != std::string::npos) {
                k.as = trim(r.substr(as + 4));
                r = trim(r.substr(0, as));
                lr = lower(r);
            }
            static const char* aggs[] = {"sum", "average", "count", "max", "min"};
            for (const char* a : aggs)
                if (startsWordI(r, a)) {
                    k.agg = a;
                    std::string rest = lower(trim(r.substr(std::strlen(a))));
                    k.all = k.agg == "sum" || k.agg == "average";
                    if (rest == "all") k.all = true;
                    else if (rest == "unique") k.all = false;
                    else if (!rest.empty()) {
                        err = "calc " + k.agg + " takes only ALL or UNIQUE";
                        return false;
                    }
                }
            if (k.agg.empty()) {
                k.expr = parseExpr(r);
                k.src = r;
                if (!k.expr) {
                    err = "Cannot calculate \"" + r + "\" (use example elements, numbers, + - * /)";
                    return false;
                }
            }
            c.calcs.push_back(k);
            continue;
        }
        if (startsWordI(piece, "changeto")) {
            std::string r = trim(piece.substr(8));
            c.change = true;
            EP e = parseExpr(r);
            if (e && (hasDynamic(e) || f.kind() != 'A' || e->k == 's')) c.changeExpr = e;
            else {
                std::string pe;
                if (!parse(unquote(r), f, c.changeLit, pe)) {
                    err = pe;
                    return false;
                }
                c.changeIsLit = true;
            }
            continue;
        }
        keep.push_back(piece0);
    }
    std::string rest;
    for (size_t i = 0; i < keep.size(); ++i) rest += (i ? "," : "") + keep[i];
    if (trim(rest).empty()) return true;
    for (auto& alt : splitOr(rest)) {
        std::vector<Item> items;
        for (auto& piece : splitTop(alt, ',')) {
            if (trim(piece).empty()) continue;
            Item it;
            if (!parseItem(piece, f, it, err)) return false;
            items.push_back(it);
        }
        if (!items.empty()) c.alts.push_back(items);
    }
    return true;
}

// wildcard match: .. any characters, @ one character; any case
bool wild(const std::string& p, size_t pi, const std::string& s, size_t si) {
    while (pi < p.size()) {
        if (p.compare(pi, 2, "..") == 0) {
            pi += 2;
            for (size_t k = si; k <= s.size(); ++k)
                if (wild(p, pi, s, k)) return true;
            return false;
        }
        if (si >= s.size()) return false;
        if (p[pi] != '@' && std::tolower((unsigned char)p[pi]) != std::tolower((unsigned char)s[si])) return false;
        ++pi, ++si;
    }
    return si == s.size();
}
int editDistance(const std::string& a0, const std::string& b0) {
    std::string a = lower(a0), b = lower(b0);
    std::vector<int> d(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) d[j] = (int)j;
    for (size_t i = 1; i <= a.size(); ++i) {
        int prev = d[0];
        d[0] = (int)i;
        for (size_t j = 1; j <= b.size(); ++j) {
            int t = d[j];
            d[j] = std::min({d[j] + 1, d[j - 1] + 1, prev + (a[i - 1] == b[j - 1] ? 0 : 1)});
            prev = t;
        }
    }
    return d[b.size()];
}

bool cmpOp(int c, const std::string& op) {
    if (op == "=") return c == 0;
    if (op == "<>") return c != 0;
    if (op == "<") return c < 0;
    if (op == ">") return c > 0;
    if (op == "<=") return c <= 0;
    return c >= 0;
}
// does value v (of field f) satisfy item it? bindings must hold what the item uses
bool test(const Item& it, const V& v, const Field& f, const Binds& b, double today) {
    bool r = false;
    switch (it.k) {
        case Item::ELEM: {
            auto e = b.find(it.elem);
            r = e != b.end() && compare(v, e->second) == 0 && (v.t != 'A' || v.s == e->second.s);
            break;
        }
        case Item::BLANK: r = v.blank(); break;
        case Item::PATTERN: r = !v.blank() && wild(it.pat, 0, editText(v, f), 0); break;
        case Item::LIKE: {
            if (v.blank()) break;
            std::string s = editText(v, f);
            int lim = std::max(1, (int)it.pat.size() / 4);
            r = editDistance(s, it.pat) <= lim;
            break;
        }
        case Item::CMP: {
            V rhs = it.rhs ? evalE(it.rhs, b, today) : it.lit;
            if (it.op == "=" && rhs.blank()) { r = v.blank(); break; }
            if (v.blank()) { r = it.op == "<>" || ((it.op == "<" || it.op == "<=") && !rhs.blank()); break; }
            // numbers typed against text and the like: compare as text
            if ((v.t == 'A') != (rhs.t == 'A')) {
                std::string a = editText(v, f), c = rhs.t == 'A' ? rhs.s : rhs.t == 'D' ? dateStr(rhs.n) : editText(rhs, Field{"", "N"});
                r = cmpOp(compare(V::A(a), V::A(c)), it.op);
                break;
            }
            int c = compare(v, rhs);
            if (it.op == "=" && v.t == 'A' && (it.exactText || it.rhs)) c = v.s == rhs.s ? 0 : 1;
            if (it.op == "<>" && v.t == 'A' && (it.exactText || it.rhs)) c = v.s == rhs.s ? 0 : 1;
            r = cmpOp(c, it.op);
            break;
        }
    }
    return it.neg ? !r : r;
}

struct PRow {               // a parsed query row
    int img = 0, row = 0;
    Table* t = nullptr;
    std::string op;
    std::vector<Cell> cells;
    std::vector<int> check;
};

}  // namespace

// ================================================================ running
QResult runQuery(const std::vector<QImage>& q, const Loader& load, double today) {
    QResult res;
    if (q.empty()) { res.err = "There is no query on the workspace"; return res; }
    std::vector<Table*> tabs;
    for (auto& im : q) {
        Table* t = load(im.table);
        if (!t) { res.err = "Table " + im.table + " not found"; return res; }
        tabs.push_back(t);
    }
    // parse every non-empty row
    std::vector<PRow> rows;
    bool anyCheck = false, anyOp = false, anyCalc = false, anyAgg = false, anyChange = false;
    for (int i = 0; i < (int)q.size(); ++i)
        for (int r = 0; r < (int)q[i].rows.size(); ++r) {
            const QRow& qr = q[i].rows[r];
            PRow p;
            p.img = i, p.row = r, p.t = tabs[i];
            p.op = lower(trim(qr.op));
            bool empty = p.op.empty();
            p.cells.resize(tabs[i]->fields.size());
            p.check.assign(tabs[i]->fields.size(), CK_NONE);
            for (int f = 0; f < (int)tabs[i]->fields.size(); ++f) {
                std::string text = f < (int)qr.text.size() ? qr.text[f] : "";
                int ck = f < (int)qr.check.size() ? qr.check[f] : CK_NONE;
                p.check[f] = ck;
                if (ck != CK_NONE) empty = false, anyCheck = true;
                if (trim(text).empty()) continue;
                empty = false;
                std::string err;
                if (!parseCell(text, tabs[i]->fields[f], p.cells[f], err)) {
                    res.err = tabs[i]->name + " " + tabs[i]->fields[f].name + ": " + err;
                    return res;
                }
                for (auto& c : p.cells[f].calcs) {
                    anyCalc = true;
                    if (!c.agg.empty()) anyAgg = true;
                }
                if (p.cells[f].change) anyChange = true;
            }
            if (empty) continue;
            if (!p.op.empty() && p.op != "insert" && p.op != "delete" && p.op != "find") {
                res.err = "In the table's column use Insert, Delete or Find";
                return res;
            }
            if (!p.op.empty()) anyOp = true;
            rows.push_back(std::move(p));
        }
    if (rows.empty()) { res.err = "The query is empty: check fields (F6) or type conditions"; return res; }
    int nOps = (anyOp ? 1 : 0) + (anyChange ? 1 : 0);
    if (nOps > 1 || ((anyOp || anyChange) && (anyCheck || anyCalc))) {
        res.err = "A query can do one thing: check fields, or Insert, Delete, Find or changeto";
        return res;
    }
    if (!anyCheck && !anyOp && !anyChange && !anyCalc) {
        res.err = "Nothing is checked: press F6 in the fields you want in the ANSWER table";
        return res;
    }
    // components: rows joined by shared example elements
    int n = (int)rows.size();
    std::vector<int> comp(n);
    for (int i = 0; i < n; ++i) comp[i] = i;
    std::function<int(int)> root = [&](int i) { return comp[i] == i ? i : comp[i] = root(comp[i]); };
    std::vector<std::set<std::string>> rowElems(n);
    for (int i = 0; i < n; ++i)
        for (auto& c : rows[i].cells) {
            auto u = c.uses();
            rowElems[i].insert(u.begin(), u.end());
            for (auto& k : c.calcs) elems(k.expr, rowElems[i]);
            elems(c.changeExpr, rowElems[i]);
        }
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            for (auto& e : rowElems[i])
                if (rowElems[j].count(e)) { comp[root(i)] = root(j); break; }
    std::map<int, std::vector<int>> groups;
    for (int i = 0; i < n; ++i) groups[root(i)].push_back(i);

    // ---- the answer's structure
    struct Col {
        int img = -1, field = -1;   // a checked field, or
        int calcRow = -1, calcField = -1, calcIdx = -1;  // a calc (row index into rows)
        std::string name;
        Field fd;
        bool show = true;
        bool desc = false;
        std::string agg;
        bool all = false;
    };
    std::vector<Col> cols;
    std::set<std::string> names;
    auto uniqueName = [&](std::string nm) {
        std::string base = nm;
        for (int k = 1; names.count(upper(nm)); ++k) nm = base + "-" + std::to_string(k);
        names.insert(upper(nm));
        return nm;
    };
    if (!anyOp && !anyChange) {
        for (int i = 0; i < (int)q.size(); ++i)
            for (int f = 0; f < (int)tabs[i]->fields.size(); ++f) {
                int ck = CK_NONE;
                for (auto& r : rows)
                    if (r.img == i && r.check[f] != CK_NONE) {
                        if (ck == CK_NONE || ck == CK_GROUP) ck = r.check[f];
                        else if (r.check[f] != CK_GROUP) ck = std::max(ck, r.check[f]);
                    }
                if (ck == CK_NONE) continue;
                Col c;
                c.img = i, c.field = f;
                c.fd = tabs[i]->fields[f];
                c.show = ck != CK_GROUP;
                c.desc = ck == CK_DESC;
                if (c.show) c.name = c.fd.name = uniqueName(c.fd.name);
                cols.push_back(c);
            }
        int calcNo = 0;
        for (int ri = 0; ri < n; ++ri)
            for (int f = 0; f < (int)rows[ri].cells.size(); ++f)
                for (int k = 0; k < (int)rows[ri].cells[f].calcs.size(); ++k) {
                    const Calc& cc = rows[ri].cells[f].calcs[k];
                    std::string nm = cc.as;
                    const Field& src = rows[ri].t->fields[f];
                    if (nm.empty()) {
                        if (!cc.agg.empty()) {
                            std::string a = cc.agg;
                            a[0] = (char)std::toupper((unsigned char)a[0]);
                            nm = a + " of " + src.name;
                        } else
                            nm = "Calc " + std::to_string(++calcNo);
                    }
                    // the same name in another row (alternatives) is the same column
                    bool found = false;
                    for (auto& c : cols)
                        if (c.calcRow >= 0 && upper(c.name) == upper(nm)) found = true;
                    if (found) continue;
                    Col c;
                    c.calcRow = ri, c.calcField = f, c.calcIdx = k;
                    c.agg = cc.agg;
                    c.all = cc.all;
                    c.name = uniqueName(nm);
                    c.fd.name = c.name;
                    if (cc.agg == "count") c.fd.type = "N";
                    else if (!cc.agg.empty()) c.fd.type = src.kind() == 'A' && (cc.agg == "max" || cc.agg == "min") ? src.type : src.kind() == 'A' ? "N" : src.type == "S" && cc.agg == "average" ? "N" : src.type;
                    else c.fd.type = "";   // from the values
                    cols.push_back(c);
                }
        bool anyShown = false;
        for (auto& c : cols)
            if (c.show) anyShown = true;
        if (!anyShown) { res.err = "Nothing is checked: press F6 in the fields you want in the ANSWER table"; return res; }
        if (anyAgg)
            for (auto& c : cols)
                if (c.calcRow >= 0 && c.agg.empty()) {
                    res.err = "A query cannot mix summaries (calc sum ...) with other calculations";
                    return res;
                }
    }

    // ---- matching
    std::vector<std::vector<V>> out;               // answer rows (all columns, before grouping)
    std::vector<std::vector<V>> aggIn;             // per answer row: the aggregate inputs
    std::map<Table*, std::set<int>> hitRecs;       // delete / find / changeto: matched records
    std::map<std::pair<Table*, int>, std::vector<V>> changes;
    std::vector<std::pair<Table*, std::vector<V>>> inserts;
    std::string err;

    for (auto& g : groups) {
        std::vector<int> grp = g.second;
        // the images this component covers must include every image with output columns
        if (!anyOp && !anyChange) {
            std::set<int> imgs;
            for (int ri : grp) imgs.insert(rows[ri].img);
            for (auto& c : cols)
                if (c.img >= 0 && !imgs.count(c.img)) {
                    res.err = "The rows of " + tabs[c.img]->name + " and the other tables are not linked: use the same example element (F5) in fields that should match";
                    return res;
                }
        }
        // scan rows (insert rows only build records at the end)
        std::vector<int> scan;
        for (int ri : grp)
            if (rows[ri].op != "insert") scan.push_back(ri);
        // order: rows that bind elements others use come first (fewer deferred checks)
        std::stable_sort(scan.begin(), scan.end(), [&](int a, int b) {
            auto bindsOf = [&](int ri) {
                int k = 0;
                for (auto& c : rows[ri].cells) k += (int)c.binds().size();
                return k;
            };
            return bindsOf(a) > bindsOf(b);
        });
        std::vector<int> chosen(rows.size(), -1);
        Binds binds;
        std::function<void(size_t)> rec = [&](size_t lvl) {
            if (!err.empty()) return;
            if (lvl == scan.size()) {
                // every condition again, now that all elements are bound
                for (int ri : scan) {
                    const PRow& pr = rows[ri];
                    const auto& rv = pr.t->rows[chosen[ri]];
                    for (int f = 0; f < (int)pr.cells.size(); ++f) {
                        const Cell& c = pr.cells[f];
                        if (c.alts.empty()) continue;
                        for (auto& u : c.uses())
                            if (!binds.count(u)) {
                                err = "Example element " + u + " is not defined: it must also appear by itself in a field";
                                return;
                            }
                        bool any = false;
                        for (auto& alt : c.alts) {
                            bool all = true;
                            for (auto& it : alt)
                                if (!test(it, rv[f], pr.t->fields[f], binds, today)) { all = false; break; }
                            if (all) { any = true; break; }
                        }
                        if (!any) return;
                    }
                }
                // the result of this combination
                for (int ri : grp) {
                    const PRow& pr = rows[ri];
                    if (pr.op == "delete" || pr.op == "find") hitRecs[pr.t].insert(chosen[ri]);
                    if (pr.op == "insert") {
                        std::vector<V> nr = pr.t->blankRow();
                        for (int f = 0; f < (int)pr.cells.size(); ++f) {
                            const Cell& c = pr.cells[f];
                            if (c.alts.size() != 1 || c.alts[0].size() != 1) continue;
                            const Item& it = c.alts[0][0];
                            V v = it.k == Item::ELEM ? binds[it.elem] : (it.k == Item::CMP && it.op == "=") ? (it.rhs ? evalE(it.rhs, binds, today) : it.lit) : V();
                            // fit the field's type
                            std::string pe;
                            V fit;
                            if (!v.blank() && parse(v.t == 'A' ? v.s : v.t == 'D' ? dateStr(v.n) : editText(v, Field{"", "N"}), pr.t->fields[f], fit, pe)) nr[f] = fit;
                        }
                        inserts.push_back({pr.t, nr});
                    }
                    bool hasChange = false;
                    for (auto& c : pr.cells) hasChange = hasChange || c.change;
                    if (hasChange) {
                        auto key = std::make_pair(pr.t, chosen[ri]);
                        std::vector<V> nv = pr.t->rows[chosen[ri]];
                        for (int f = 0; f < (int)pr.cells.size(); ++f) {
                            const Cell& c = pr.cells[f];
                            if (!c.change) continue;
                            V v = c.changeIsLit ? c.changeLit : evalE(c.changeExpr, binds, today);
                            std::string pe;
                            V fit;
                            if (v.blank()) nv[f] = V();
                            else if (parse(v.t == 'A' ? v.s : v.t == 'D' ? dateStr(v.n) : editText(v, pr.t->fields[f].kind() == 'N' ? pr.t->fields[f] : Field{"", "N"}), pr.t->fields[f], fit, pe)) nv[f] = fit;
                        }
                        changes[key] = nv;
                    }
                }
                if (anyOp || anyChange) return;
                std::vector<V> o, ai;
                for (auto& c : cols) {
                    if (c.img >= 0) {
                        int ri = -1;
                        for (int r : grp)
                            if (rows[r].img == c.img && rows[r].op.empty()) { ri = r; break; }
                        o.push_back(ri >= 0 ? rows[ri].t->rows[chosen[ri]][c.field] : V());
                        ai.push_back(V());
                    } else {
                        // a calc of this component (alternatives repeat calcs by name)
                        V v;
                        bool mine = false;
                        for (int r : grp)
                            for (int f = 0; f < (int)rows[r].cells.size(); ++f)
                                for (auto& k : rows[r].cells[f].calcs) {
                                    std::string nm = k.as;
                                    if (mine) break;
                                    bool same = (r == c.calcRow && f == c.calcField) || (!nm.empty() && upper(nm) == upper(c.name));
                                    if (!same) continue;
                                    mine = true;
                                    if (k.agg.empty()) v = evalE(k.expr, binds, today);
                                    else v = rows[r].t->rows[chosen[r]][f];
                                }
                        if (c.agg.empty()) { o.push_back(v); ai.push_back(V()); }
                        else { o.push_back(V()); ai.push_back(mine ? v : V()); }
                    }
                }
                out.push_back(o);
                aggIn.push_back(ai);
                return;
            }
            int ri = scan[lvl];
            const PRow& pr = rows[ri];
            for (int r = 0; r < (int)pr.t->rows.size(); ++r) {
                const auto& rv = pr.t->rows[r];
                Binds saved = binds;
                bool ok = true;
                // bind or check plain elements first
                for (int f = 0; f < (int)pr.cells.size() && ok; ++f)
                    for (auto& e : pr.cells[f].binds()) {
                        auto it = binds.find(e);
                        if (it == binds.end()) {
                            if (rv[f].blank()) { ok = false; break; }   // blanks never link
                            binds[e] = rv[f];
                        } else if (compare(rv[f], it->second) != 0 || (rv[f].t == 'A' && rv[f].s != it->second.s))
                            ok = false;
                    }
                // conditions whose elements are bound now
                for (int f = 0; f < (int)pr.cells.size() && ok; ++f) {
                    const Cell& c = pr.cells[f];
                    if (c.alts.empty()) continue;
                    bool ready = true;
                    for (auto& u : c.uses())
                        if (!binds.count(u)) ready = false;
                    if (!ready) continue;
                    bool any = false;
                    for (auto& alt : c.alts) {
                        bool all = true;
                        for (auto& it : alt)
                            if (!test(it, rv[f], pr.t->fields[f], binds, today)) { all = false; break; }
                        if (all) { any = true; break; }
                    }
                    if (!any) ok = false;
                }
                if (ok) {
                    chosen[ri] = r;
                    rec(lvl + 1);
                    if (!err.empty()) return;
                }
                binds = saved;
            }
        };
        rec(0);
        if (!err.empty()) { res.err = err; return res; }
    }

    // ---- results
    if (anyOp && !inserts.empty()) {
        res.kind = "INSERTED";
        Table* t = inserts[0].first;
        res.answer.fields = t->fields;
        std::map<Table*, bool> touched;
        for (auto& ins : inserts) {
            Table* tt = ins.first;
            if (tt->keyCount && (tt->keyBlank(ins.second) || tt->findKey(ins.second) >= 0)) continue;  // key violations stay out
            tt->rows.push_back(ins.second);
            if (tt == t) res.answer.rows.push_back(ins.second);
            touched[tt] = true;
        }
        for (auto& tt : touched) {
            tt.first->sortByKey();
            tt.first->dirty = true;
            res.changedTables.push_back(tt.first->name);
        }
        res.count = (int)res.answer.rows.size();
    } else if (anyOp) {
        // delete or find
        std::string op;
        Table* t = nullptr;
        for (auto& r : rows)
            if (!r.op.empty()) { op = r.op; t = r.t; break; }
        std::set<int> hits = hitRecs[t];
        if (op == "find") {
            res.kind = "FIND";
            res.findTable = t->name;
            res.findRow = hits.empty() ? -1 : *hits.begin();
            res.count = (int)hits.size();
            // the matches as an ANSWER too (Paradox 3 shows them in the table itself)
            res.answer.fields = t->fields;
            for (int h : hits) res.answer.rows.push_back(t->rows[h]);
        } else {
            res.kind = "DELETED";
            res.answer.fields = t->fields;
            std::vector<std::vector<V>> keep;
            for (int i = 0; i < (int)t->rows.size(); ++i) {
                if (hits.count(i)) res.answer.rows.push_back(t->rows[i]);
                else keep.push_back(t->rows[i]);
            }
            if (!hits.empty()) {
                t->rows = keep;
                t->dirty = true;
                res.changedTables.push_back(t->name);
            }
            res.count = (int)hits.size();
        }
    } else if (anyChange) {
        res.kind = "CHANGED";
        std::map<Table*, bool> touched;
        for (auto& ch : changes) {
            Table* t = ch.first.first;
            if (res.answer.fields.empty()) res.answer.fields = t->fields;
            auto& row = t->rows[ch.first.second];
            if (t->keyCount) {
                // a change that makes a duplicate key is not made
                std::vector<V> trial = ch.second;
                if (t->keyBlank(trial) || t->findKey(trial, ch.first.second) >= 0) continue;
            }
            res.answer.rows.push_back(row);
            row = ch.second;
            touched[t] = true;
        }
        for (auto& tt : touched) {
            tt.first->sortByKey();
            tt.first->dirty = true;
            res.changedTables.push_back(tt.first->name);
        }
        res.count = (int)res.answer.rows.size();
    } else {
        res.kind = "ANSWER";
        bool plus = false;
        for (auto& r : rows)
            for (int ck : r.check)
                if (ck == CK_PLUS) plus = true;
        std::vector<std::vector<V>> final;
        if (anyAgg) {
            // group by the checked fields (shown or not)
            std::map<std::vector<std::string>, int> gi;
            std::vector<std::vector<V>> keys;
            std::vector<std::vector<std::vector<V>>> vals;   // group -> column -> inputs
            for (size_t i = 0; i < out.size(); ++i) {
                std::vector<std::string> k;
                std::vector<V> kv;
                for (size_t c = 0; c < cols.size(); ++c)
                    if (cols[c].img >= 0) {
                        const V& v = out[i][c];
                        k.push_back(std::string(1, v.t ? v.t : '0') + (v.t == 'A' ? v.s : std::to_string(v.n)));
                        kv.push_back(v);
                    }
                auto it = gi.find(k);
                int g;
                if (it == gi.end()) {
                    g = (int)keys.size();
                    gi[k] = g;
                    keys.push_back(out[i]);
                    vals.push_back(std::vector<std::vector<V>>(cols.size()));
                } else
                    g = it->second;
                for (size_t c = 0; c < cols.size(); ++c)
                    if (!cols[c].agg.empty()) vals[g][c].push_back(aggIn[i][c]);
            }
            for (size_t g = 0; g < keys.size(); ++g) {
                std::vector<V> row = keys[g];
                for (size_t c = 0; c < cols.size(); ++c) {
                    if (cols[c].agg.empty()) continue;
                    std::vector<V> in;
                    for (auto& v : vals[g][c])
                        if (!v.blank()) in.push_back(v);
                    if (!cols[c].all) {
                        std::vector<V> u;
                        for (auto& v : in) {
                            bool seen = false;
                            for (auto& w : u)
                                if (compare(v, w) == 0) seen = true;
                            if (!seen) u.push_back(v);
                        }
                        in = u;
                    }
                    const std::string& a = cols[c].agg;
                    V r;
                    if (a == "count") r = V::N((double)in.size());
                    else if (!in.empty()) {
                        if (a == "max" || a == "min") {
                            r = in[0];
                            for (auto& v : in)
                                if ((a == "max") == (compare(v, r) > 0)) r = v;
                        } else {
                            double s = 0;
                            for (auto& v : in) s += v.t == 'A' ? 0 : v.n;
                            r = V::N(a == "sum" ? s : s / in.size());
                        }
                    }
                    row[c] = r;
                }
                final.push_back(row);
            }
        } else
            final = out;
        // a plain check: no duplicates, sorted left to right (descending where marked)
        auto less = [&](const std::vector<V>& a, const std::vector<V>& b) {
            for (size_t c = 0; c < cols.size(); ++c) {
                if (!cols[c].show) continue;
                int k = compare(a[c], b[c]);
                if (k == 0 && a[c].t == 'A' && b[c].t == 'A' && a[c].s != b[c].s) k = a[c].s < b[c].s ? -1 : 1;
                if (k) return cols[c].desc ? k > 0 : k < 0;
            }
            return false;
        };
        if (!plus) {
            std::stable_sort(final.begin(), final.end(), less);
            std::vector<std::vector<V>> u;
            for (auto& r : final)
                if (u.empty() || less(u.back(), r) || less(r, u.back())) u.push_back(r);
            final = u;
        }
        // the shown columns only; calc column types from their values
        for (size_t c = 0; c < cols.size(); ++c) {
            if (!cols[c].show) continue;
            Field fd = cols[c].fd;
            if (fd.type.empty()) {
                char k = 0;
                size_t len = 1;
                for (auto& r : final)
                    if (!r[c].blank()) {
                        if (!k) k = r[c].t;
                        if (r[c].t == 'A') len = std::max(len, r[c].s.size());
                    }
                fd.type = k == 'D' ? "D" : k == 'A' ? "A" + std::to_string(std::min<size_t>(255, len)) : "N";
                // money in, money out
                if (k == 'N') {
                    const Calc& cc = rows[cols[c].calcRow].cells[cols[c].calcField].calcs[cols[c].calcIdx];
                    std::set<std::string> es;
                    elems(cc.expr, es);
                    bool money = false;
                    for (int r = 0; r < n && !money; ++r)
                        for (int f = 0; f < (int)rows[r].cells.size(); ++f)
                            for (auto& b : rows[r].cells[f].binds())
                                if (es.count(b) && rows[r].t->fields[f].type == "$") money = true;
                    if (money) fd.type = "$";
                }
            }
            res.answer.fields.push_back(fd);
        }
        for (auto& r : final) {
            std::vector<V> o;
            for (size_t c = 0; c < cols.size(); ++c)
                if (cols[c].show) {
                    V v = r[c];
                    if (res.answer.fields[o.size()].type == "$" && v.t == 'N') v.n = std::round(v.n * 100) / 100;
                    o.push_back(v);
                }
            res.answer.rows.push_back(o);
        }
        res.count = (int)res.answer.rows.size();
    }
    res.answer.name = res.kind == "FIND" ? "ANSWER" : res.kind;
    res.ok = true;
    return res;
}

// ================================================================ query text (QuerySave)
static const char* ckWord(int ck) {
    switch (ck) {
        case CK_CHECK: return "Check";
        case CK_PLUS: return "CheckPlus";
        case CK_DESC: return "CheckDescending";
        case CK_GROUP: return "GroupBy";
    }
    return "";
}
static std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '|' || c == '\\') o += '\\';
        o += c;
    }
    return o;
}
std::string queryText(const std::vector<QImage>& q) {
    std::string o = "Query\r\n\r\n";
    for (auto& im : q) {
        o += " " + im.table + " |";
        for (auto& f : im.fields) o += " " + esc(f.name) + " |";
        o += "\r\n";
        for (auto& r : im.rows) {
            bool any = !trim(r.op).empty();
            for (size_t f = 0; f < im.fields.size(); ++f)
                if ((f < r.check.size() && r.check[f]) || (f < r.text.size() && !trim(r.text[f]).empty())) any = true;
            if (!any) continue;
            o += " " + esc(r.op) + " |";
            for (size_t f = 0; f < im.fields.size(); ++f) {
                std::string cell;
                int ck = f < r.check.size() ? r.check[f] : 0;
                if (ck) cell = ckWord(ck);
                std::string t = f < r.text.size() ? r.text[f] : "";
                if (!trim(t).empty()) cell += (cell.empty() ? "" : " ") + t;
                o += " " + esc(cell) + " |";
            }
            o += "\r\n";
        }
        o += "\r\n";
    }
    return o + "Endquery\r\n";
}
static std::vector<std::string> splitBars(const std::string& ln) {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < ln.size(); ++i) {
        if (ln[i] == '\\' && i + 1 < ln.size()) { cur += ln[++i]; continue; }
        if (ln[i] == '|') { out.push_back(trim(cur)); cur.clear(); continue; }
        cur += ln[i];
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}
bool parseQueryText(const std::string& s, std::vector<QImage>& q, const Loader& load, std::string& err) {
    q.clear();
    std::vector<std::string> lines;
    size_t i = 0;
    while (i <= s.size()) {
        size_t e = s.find('\n', i);
        std::string ln = s.substr(i, e == std::string::npos ? std::string::npos : e - i);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        lines.push_back(ln);
        if (e == std::string::npos) break;
        i = e + 1;
    }
    QImage* cur = nullptr;
    std::vector<int> map;   // text column -> field
    for (auto& ln : lines) {
        std::string t = trim(ln);
        if (t.empty()) { cur = nullptr; continue; }
        std::string lt = lower(t);
        if (lt == "query" || lt == "endquery") { cur = nullptr; continue; }
        auto cells = splitBars(ln);
        if (cells.empty()) continue;
        if (!cur) {
            Table* tb = load(upper(cells[0]));
            if (!tb) { err = "Table " + upper(cells[0]) + " not found"; return false; }
            q.push_back(QImage());
            cur = &q.back();
            cur->table = tb->name;
            cur->fields = tb->fields;
            map.clear();
            for (size_t c = 1; c < cells.size(); ++c) {
                int f = tb->field(cells[c]);
                if (f < 0) { err = "Field " + cells[c] + " is not in " + tb->name; return false; }
                map.push_back(f);
            }
            continue;
        }
        QRow r;
        r.op = cells[0];
        r.check.assign(cur->fields.size(), CK_NONE);
        r.text.assign(cur->fields.size(), "");
        for (size_t c = 1; c < cells.size() && c - 1 < map.size(); ++c) {
            std::string cell = cells[c];
            static const std::pair<const char*, int> ws[] = {{"checkdescending", CK_DESC}, {"checkplus", CK_PLUS}, {"groupby", CK_GROUP}, {"check", CK_CHECK}};
            for (auto& w : ws)
                if (startsWordI(cell, w.first)) {
                    r.check[map[c - 1]] = w.second;
                    cell = trim(cell.substr(std::strlen(w.first)));
                    break;
                }
            r.text[map[c - 1]] = cell;
        }
        cur->rows.push_back(r);
    }
    if (q.empty()) { err = "No query in the script"; return false; }
    return true;
}

}  // namespace pdx
