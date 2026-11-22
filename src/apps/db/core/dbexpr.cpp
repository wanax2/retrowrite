// dbexpr.cpp - xBase expressions: parsing (dBASE III PLUS precedence) and evaluation, the
// functions, and how values print
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "xbase.h"

namespace xb {

bool xbFileExists(const std::string& p);

enum Op {
    E_NUM, E_STR, E_LOGIC, E_IDENT, E_FUNC,
    E_NEG, E_POS, E_NOT,
    E_ADD, E_SUB, E_MUL, E_DIV, E_POW,
    E_EQ, E_NE, E_LT, E_GT, E_LE, E_GE, E_SUBSTR,
    E_AND, E_OR
};
struct Node {
    Op op = E_NUM;
    double num = 0;
    int dec = 0;
    std::string str;     // E_STR text; E_IDENT / E_FUNC name (upper case)
    std::string alias;   // E_IDENT: alias->name
    bool b = false;
    std::vector<NodeP> kids;
};

namespace {
[[noreturn]] void fail(const std::string& m) { throw XbError{m}; }

struct Parser {
    const std::string& s;
    size_t p = 0;
    explicit Parser(const std::string& src) : s(src) {}
    void ws() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p;
    }
    bool at(const char* t) {
        ws();
        size_t n = std::strlen(t);
        if (s.size() - p < n) return false;
        for (size_t i = 0; i < n; ++i)
            if (std::toupper((unsigned char)s[p + i]) != t[i]) return false;
        return true;
    }
    bool eat(const char* t) {
        if (!at(t)) return false;
        p += std::strlen(t);
        return true;
    }
    static NodeP mk(Op op) {
        auto n = std::make_shared<Node>();
        n->op = op;
        return n;
    }
    static NodeP bin(Op op, NodeP a, NodeP b) {
        auto n = mk(op);
        n->kids = {a, b};
        return n;
    }
    NodeP orExpr() {
        NodeP l = andExpr();
        while (eat(".OR.")) l = bin(E_OR, l, andExpr());
        return l;
    }
    NodeP andExpr() {
        NodeP l = notExpr();
        while (eat(".AND.")) l = bin(E_AND, l, notExpr());
        return l;
    }
    NodeP notExpr() {
        if (eat(".NOT.") || (at("!") && !at("!=") && eat("!"))) {
            auto n = mk(E_NOT);
            n->kids = {notExpr()};
            return n;
        }
        return rel();
    }
    NodeP rel() {
        NodeP l = add();
        for (;;) {
            ws();
            Op op;
            size_t len = 1;
            if (at("<>")) { op = E_NE; len = 2; }
            else if (at("!=")) { op = E_NE; len = 2; }
            else if (at("<=")) { op = E_LE; len = 2; }
            else if (at(">=")) { op = E_GE; len = 2; }
            else if (at("==")) { op = E_EQ; len = 2; }
            else if (at("=")) op = E_EQ;
            else if (at("#")) op = E_NE;
            else if (at("<")) op = E_LT;
            else if (at(">")) op = E_GT;
            else if (at("$")) op = E_SUBSTR;
            else break;
            p += len;
            l = bin(op, l, add());
        }
        return l;
    }
    NodeP add() {
        NodeP l = mul();
        for (;;) {
            ws();
            if (p < s.size() && s[p] == '+') { ++p; l = bin(E_ADD, l, mul()); }
            else if (p < s.size() && s[p] == '-' && !(p + 1 < s.size() && s[p + 1] == '>')) { ++p; l = bin(E_SUB, l, mul()); }
            else break;
        }
        return l;
    }
    NodeP mul() {
        NodeP l = pow();
        for (;;) {
            ws();
            if (p < s.size() && s[p] == '*' && !(p + 1 < s.size() && s[p + 1] == '*')) { ++p; l = bin(E_MUL, l, pow()); }
            else if (p < s.size() && s[p] == '/') { ++p; l = bin(E_DIV, l, pow()); }
            else break;
        }
        return l;
    }
    NodeP pow() {
        NodeP l = unary();
        ws();
        if (eat("**") || eat("^")) return bin(E_POW, l, pow());
        return l;
    }
    NodeP unary() {
        ws();
        if (p < s.size() && (s[p] == '-' || s[p] == '+')) {
            Op op = s[p] == '-' ? E_NEG : E_POS;
            ++p;
            auto n = mk(op);
            n->kids = {unary()};
            return n;
        }
        return primary();
    }
    NodeP primary() {
        ws();
        if (p >= s.size()) fail("Syntax error.");
        char c = s[p];
        if (std::isdigit((unsigned char)c) || (c == '.' && p + 1 < s.size() && std::isdigit((unsigned char)s[p + 1]))) {
            size_t a = p;
            while (p < s.size() && std::isdigit((unsigned char)s[p])) ++p;
            int dec = 0;
            if (p < s.size() && s[p] == '.' && p + 1 < s.size() && std::isdigit((unsigned char)s[p + 1])) {
                ++p;
                while (p < s.size() && std::isdigit((unsigned char)s[p])) { ++p; ++dec; }
            }
            auto n = mk(E_NUM);
            n->num = std::atof(s.substr(a, p - a).c_str());
            n->dec = dec;
            return n;
        }
        if (c == '"' || c == '\'' || c == '[') {
            char close = c == '[' ? ']' : c;
            size_t e = s.find(close, p + 1);
            if (e == std::string::npos) fail("Unterminated string.");
            auto n = mk(E_STR);
            n->str = s.substr(p + 1, e - p - 1);
            p = e + 1;
            return n;
        }
        if (c == '(') {
            ++p;
            NodeP n = orExpr();
            if (!eat(")")) fail("Unbalanced parenthesis.");
            return n;
        }
        if (c == '.') {
            for (const char* t : {".T.", ".F.", ".Y.", ".N."})
                if (eat(t)) {
                    auto n = mk(E_LOGIC);
                    n->b = t[1] == 'T' || t[1] == 'Y';
                    return n;
                }
            fail("Syntax error.");
        }
        if (std::isalpha((unsigned char)c) || c == '_') {
            size_t a = p;
            while (p < s.size() && (std::isalnum((unsigned char)s[p]) || s[p] == '_')) ++p;
            std::string name = upperS(s.substr(a, p - a));
            ws();
            if (p + 1 < s.size() && s[p] == '-' && s[p + 1] == '>') {  // alias->field
                p += 2;
                ws();
                size_t b = p;
                while (p < s.size() && (std::isalnum((unsigned char)s[p]) || s[p] == '_')) ++p;
                auto n = mk(E_IDENT);
                n->alias = name;
                n->str = upperS(s.substr(b, p - b));
                if (n->str.empty()) fail("Syntax error.");
                return n;
            }
            if (p < s.size() && s[p] == '(') {
                ++p;
                auto n = mk(E_FUNC);
                n->str = name;
                ws();
                if (p < s.size() && s[p] == ')') { ++p; return n; }
                for (;;) {
                    n->kids.push_back(orExpr());
                    if (eat(",")) continue;
                    if (eat(")")) break;
                    fail("Unbalanced parenthesis.");
                }
                return n;
            }
            auto n = mk(E_IDENT);
            n->str = name;
            return n;
        }
        fail("Syntax error.");
    }
};

std::string fmtNum(double v, int dec) {
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", std::max(0, dec), v);
    return b;
}
}  // namespace

NodeP Engine::parse(const std::string& src, std::string& err) {
    err.clear();
    try {
        Parser ps(src);
        NodeP n = ps.orExpr();
        ps.ws();
        if (ps.p != src.size()) fail("Syntax error.");
        return n;
    } catch (const XbError& e) {
        err = e.msg;
        return nullptr;
    }
}

Val Engine::evalStr(const std::string& src, std::string& err) {
    NodeP n = parse(src, err);
    if (!n) return Val{};
    try {
        return eval(n);
    } catch (const XbError& e) {
        err = e.msg;
        return Val{};
    }
}

std::string Engine::dateStr(double jd) const {
    int y, m, d;
    bool blank = jd <= 0;
    if (!blank) fromJulian(jd, y, m, d);
    auto two = [](int v) { char b[8]; std::snprintf(b, sizeof b, "%02d", v); return std::string(b); };
    std::string yy = blank ? (century ? "    " : "  ") : century ? std::to_string(y) : two(y % 100);
    std::string mm = blank ? "  " : two(m), dd = blank ? "  " : two(d);
    const std::string& f = dateFmt;
    if (f == "BRITISH" || f == "FRENCH") return dd + "/" + mm + "/" + yy;
    if (f == "GERMAN") return dd + "." + mm + "." + yy;
    if (f == "ITALIAN") return dd + "-" + mm + "-" + yy;
    if (f == "ANSI") return yy + "." + mm + "." + dd;
    return mm + "/" + dd + "/" + yy;  // AMERICAN
}

double Engine::parseDate(const std::string& s0) const {
    std::string s = trimL(trimR(s0));
    int a, b, c;
    char s1, s2;
    if (std::sscanf(s.c_str(), "%d%c%d%c%d", &a, &s1, &b, &s2, &c) != 5) return 0;
    int y, m, d;
    const std::string& f = dateFmt;
    if (f == "ANSI") { y = a; m = b; d = c; }
    else if (f == "BRITISH" || f == "FRENCH" || f == "GERMAN" || f == "ITALIAN") { d = a; m = b; y = c; }
    else { m = a; d = b; y = c; }
    if (y < 100) y += 1900;
    return julian(y, m, d);
}

std::string Engine::str(const Val& v, bool forPrint) {
    switch (v.t) {
        case 'C': return v.s;
        case 'D': return dateStr(v.n);
        case 'L': return v.b ? ".T." : ".F.";
        case 'N': {
            std::string t = fmtNum(v.n, v.dec);
            if (!forPrint) return t;
            int w = v.w ? v.w : 10 + (v.dec ? v.dec + 1 : 0);
            if ((int)t.size() < w) t = std::string(w - t.size(), ' ') + t;
            return t;
        }
        default: return "";
    }
}

static const char* kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                "September", "October", "November", "December"};
static const char* kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

Val Engine::eval(const NodeP& np) {
    const Node& n = *np;
    auto num = [&](const NodeP& k) {
        Val v = eval(k);
        if (v.t != 'N') fail("Data type mismatch.");
        return v;
    };
    auto strv = [&](const NodeP& k) {
        Val v = eval(k);
        if (v.t != 'C') fail("Data type mismatch.");
        return v.s;
    };
    switch (n.op) {
        case E_NUM: return Val::N(n.num, n.dec);
        case E_STR: return Val::C(n.str);
        case E_LOGIC: return Val::L(n.b);
        case E_IDENT: {
            if (!n.alias.empty() && n.alias != "M") {
                int ai = findArea(n.alias);
                if (ai < 0 || !areas[ai].t) fail("ALIAS not found.");
                Area& a = areas[ai];
                int f = a.t->fieldIndex(n.str);
                if (f < 0) fail("Variable not found.");
                Val v = a.t->get(a.eof ? 0 : a.rec, f);
                v.w = a.t->fields[f].type == 'N' ? a.t->fields[f].len : 0;
                return v;
            }
            if (n.alias.empty() && T()) {
                int f = T()->fieldIndex(n.str);
                if (f >= 0) {
                    Val v = T()->get(A().eof ? 0 : A().rec, f);
                    v.w = T()->fields[f].type == 'N' ? T()->fields[f].len : 0;
                    return v;
                }
            }
            Val v;
            if (getVar(n.str, v)) return v;
            fail("Variable not found.");
        }
        case E_NEG: {
            Val v = num(n.kids[0]);
            v.n = -v.n;
            v.w = 0;
            return v;
        }
        case E_POS: return eval(n.kids[0]);
        case E_NOT: {
            Val v = eval(n.kids[0]);
            if (v.t != 'L') fail("Data type mismatch.");
            return Val::L(!v.b);
        }
        case E_AND:
        case E_OR: {
            Val a = eval(n.kids[0]);
            if (a.t != 'L') fail("Data type mismatch.");
            if (n.op == E_AND && !a.b) return Val::L(false);
            if (n.op == E_OR && a.b) return Val::L(true);
            Val b = eval(n.kids[1]);
            if (b.t != 'L') fail("Data type mismatch.");
            return Val::L(b.b);
        }
        case E_FUNC: break;
        default: {
            Val a = eval(n.kids[0]), b = eval(n.kids[1]);
            switch (n.op) {
                case E_ADD:
                    if (a.t == 'C' && b.t == 'C') return Val::C(a.s + b.s);
                    if (a.t == 'N' && b.t == 'N') return Val::N(a.n + b.n, std::max(a.dec, b.dec));
                    if (a.t == 'D' && b.t == 'N') return Val::D(a.n + std::floor(b.n));
                    if (a.t == 'N' && b.t == 'D') return Val::D(b.n + std::floor(a.n));
                    fail("Data type mismatch.");
                case E_SUB:
                    if (a.t == 'C' && b.t == 'C') {  // trailing blanks of the left move to the end
                        std::string l = trimR(a.s);
                        return Val::C(l + b.s + std::string(a.s.size() - l.size(), ' '));
                    }
                    if (a.t == 'N' && b.t == 'N') return Val::N(a.n - b.n, std::max(a.dec, b.dec));
                    if (a.t == 'D' && b.t == 'N') return Val::D(a.n - std::floor(b.n));
                    if (a.t == 'D' && b.t == 'D') return Val::N(a.n - b.n);
                    fail("Data type mismatch.");
                case E_MUL:
                    if (a.t != 'N' || b.t != 'N') fail("Data type mismatch.");
                    return Val::N(a.n * b.n, a.dec + b.dec);
                case E_DIV:
                    if (a.t != 'N' || b.t != 'N') fail("Data type mismatch.");
                    if (b.n == 0) fail("Division by zero.");
                    return Val::N(a.n / b.n, std::max(decimals, std::max(a.dec, b.dec)));
                case E_POW:
                    if (a.t != 'N' || b.t != 'N') fail("Data type mismatch.");
                    return Val::N(std::pow(a.n, b.n), std::max(decimals, a.dec));
                case E_SUBSTR:
                    if (a.t != 'C' || b.t != 'C') fail("Data type mismatch.");
                    return Val::L(b.s.find(a.s) != std::string::npos);
                default: break;
            }
            // comparisons
            if (a.t != b.t) fail("Data type mismatch.");
            int cmp = 0;
            if (a.t == 'C') {
                std::string l = a.s, r = b.s;
                if (!exact && (n.op == E_EQ || n.op == E_NE || n.op == E_LE || n.op == E_GE)) {
                    // SET EXACT OFF: "Smith" = "Sm" is true (compare to the length of the right side)
                    if (r.size() <= l.size()) l = l.substr(0, r.size());
                }
                if (exact) { l = trimR(l); r = trimR(r); }
                cmp = l < r ? -1 : l > r ? 1 : 0;
            } else if (a.t == 'L') cmp = (int)a.b - (int)b.b;
            else cmp = a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
            switch (n.op) {
                case E_EQ: return Val::L(cmp == 0);
                case E_NE: return Val::L(cmp != 0);
                case E_LT: return Val::L(cmp < 0);
                case E_GT: return Val::L(cmp > 0);
                case E_LE: return Val::L(cmp <= 0);
                default: return Val::L(cmp >= 0);
            }
        }
    }
    // ---------------------------------------------------------------- functions
    const std::string& f = n.str;
    const auto& k = n.kids;
    auto need = [&](size_t lo, size_t hi) {
        if (k.size() < lo || k.size() > hi) fail("Wrong number of parameters.");
    };
    auto dateArg = [&](size_t i) {
        Val v = eval(k[i]);
        if (v.t != 'D') fail("Data type mismatch.");
        return v.n;
    };
    if (f == "ABS") { need(1, 1); Val v = num(k[0]); v.n = std::fabs(v.n); v.w = 0; return v; }
    if (f == "INT") { need(1, 1); return Val::N(std::trunc(num(k[0]).n)); }
    if (f == "ROUND") {
        need(2, 2);
        Val v = num(k[0]);
        int d = (int)num(k[1]).n;
        double p = std::pow(10.0, d);
        return Val::N(std::round(v.n * p) / p, std::max(0, d));
    }
    if (f == "SQRT") { need(1, 1); double v = num(k[0]).n; if (v < 0) fail("Illegal value."); return Val::N(std::sqrt(v), decimals); }
    if (f == "EXP") { need(1, 1); return Val::N(std::exp(num(k[0]).n), decimals); }
    if (f == "LOG") { need(1, 1); double v = num(k[0]).n; if (v <= 0) fail("Illegal value."); return Val::N(std::log(v), decimals); }
    if (f == "MOD") { need(2, 2); double a = num(k[0]).n, b = num(k[1]).n; if (b == 0) fail("Division by zero."); double r = std::fmod(a, b); if (r != 0 && ((r < 0) != (b < 0))) r += b; return Val::N(r); }
    if (f == "MAX" || f == "MIN") {
        need(2, 2);
        Val a = eval(k[0]), b = eval(k[1]);
        if (a.t != b.t || (a.t != 'N' && a.t != 'D')) fail("Data type mismatch.");
        bool first = f == "MAX" ? a.n >= b.n : a.n <= b.n;
        return first ? a : b;
    }
    if (f == "LEN") { need(1, 1); return Val::N(u8len(strv(k[0]))); }
    if (f == "UPPER") { need(1, 1); return Val::C(upperS(strv(k[0]))); }
    if (f == "LOWER") {
        need(1, 1);
        std::string s = strv(k[0]);
        for (auto& c : s)
            if (c >= 'A' && c <= 'Z') c += 32;
        return Val::C(s);
    }
    if (f == "TRIM" || f == "RTRIM") { need(1, 1); return Val::C(trimR(strv(k[0]))); }
    if (f == "LTRIM") { need(1, 1); return Val::C(trimL(strv(k[0]))); }
    if (f == "ALLTRIM") { need(1, 1); return Val::C(trimL(trimR(strv(k[0])))); }
    if (f == "SUBSTR") {
        need(2, 3);
        std::string s = strv(k[0]);
        int st = (int)num(k[1]).n;
        int len = k.size() > 2 ? (int)num(k[2]).n : -1;
        if (st < 1) st = 1;
        return Val::C(u8sub(s, st - 1, len));
    }
    if (f == "LEFT") { need(2, 2); return Val::C(u8sub(strv(k[0]), 0, std::max(0, (int)num(k[1]).n))); }
    if (f == "RIGHT") {
        need(2, 2);
        std::string s = strv(k[0]);
        int c = std::max(0, (int)num(k[1]).n), l = u8len(s);
        return Val::C(c >= l ? s : u8sub(s, l - c, c));
    }
    if (f == "AT") {
        need(2, 2);
        std::string a = strv(k[0]), b = strv(k[1]);
        size_t p = b.find(a);
        return Val::N(p == std::string::npos || a.empty() ? 0 : u8len(b.substr(0, p)) + 1);
    }
    if (f == "SPACE") { need(1, 1); int c = (int)num(k[0]).n; return Val::C(std::string(std::max(0, std::min(c, 65535)), ' ')); }
    if (f == "REPLICATE") {
        need(2, 2);
        std::string s = strv(k[0]), o;
        int c = (int)num(k[1]).n;
        for (int i = 0; i < c && o.size() < 65535; ++i) o += s;
        return Val::C(o);
    }
    if (f == "STUFF") {
        need(4, 4);
        std::string s = strv(k[0]), r = strv(k[3]);
        int st = std::max(1, (int)num(k[1]).n), c = std::max(0, (int)num(k[2]).n);
        return Val::C(u8sub(s, 0, st - 1) + r + u8sub(s, st - 1 + c, -1));
    }
    if (f == "STR") {
        need(1, 3);
        double v = num(k[0]).n;
        int len = k.size() > 1 ? (int)num(k[1]).n : 10, d = k.size() > 2 ? (int)num(k[2]).n : 0;
        char b[64];
        std::snprintf(b, sizeof b, "%*.*f", len, std::max(0, d), v);
        std::string s = b;
        if ((int)s.size() > len) s = std::string(std::max(0, len), '*');
        return Val::C(s);
    }
    if (f == "VAL") {
        need(1, 1);
        std::string s = trimL(strv(k[0]));
        double v = std::atof(s.c_str());
        size_t dot = s.find('.');
        int d = 0;
        if (dot != std::string::npos)
            while (dot + 1 + d < s.size() && std::isdigit((unsigned char)s[dot + 1 + d])) ++d;
        return Val::N(v, std::max(d, decimals));
    }
    if (f == "CHR") {
        need(1, 1);
        int c = (int)num(k[0]).n;
        if (c < 0 || c > 255) fail("Illegal value.");
        return Val::C(cp437ToUtf8(std::string(1, (char)c)));
    }
    if (f == "ASC") {
        need(1, 1);
        std::string s = strv(k[0]);
        if (s.empty()) return Val::N(0);
        return Val::N((unsigned char)utf8ToCp437(u8sub(s, 0, 1))[0]);
    }
    if (f == "ISALPHA" || f == "ISUPPER" || f == "ISLOWER") {
        need(1, 1);
        std::string s = strv(k[0]);
        unsigned char c = s.empty() ? 0 : (unsigned char)s[0];
        bool r = f == "ISALPHA" ? std::isalpha(c) != 0 : f == "ISUPPER" ? (c >= 'A' && c <= 'Z') : (c >= 'a' && c <= 'z');
        return Val::L(r);
    }
    if (f == "IIF") {
        need(3, 3);
        Val c = eval(k[0]);
        if (c.t != 'L') fail("Data type mismatch.");
        return eval(k[c.b ? 1 : 2]);
    }
    if (f == "DATE") { need(0, 0); return Val::D(today ? today() : 0); }
    if (f == "TIME") { need(0, 0); return Val::C(clock ? clock() : "00:00:00"); }
    if (f == "CTOD") { need(1, 1); return Val::D(parseDate(strv(k[0]))); }
    if (f == "DTOC") { need(1, 1); return Val::C(dateStr(dateArg(0))); }
    if (f == "DTOS") {
        need(1, 1);
        double jd = dateArg(0);
        if (jd <= 0) return Val::C("        ");
        int y, m, d;
        fromJulian(jd, y, m, d);
        char b[16];
        std::snprintf(b, sizeof b, "%04d%02d%02d", y, m, d);
        return Val::C(b);
    }
    if (f == "DAY" || f == "MONTH" || f == "YEAR" || f == "DOW" || f == "CMONTH" || f == "CDOW") {
        need(1, 1);
        double jd = dateArg(0);
        if (jd <= 0) return f[0] == 'C' ? Val::C("") : Val::N(0);
        int y, m, d;
        fromJulian(jd, y, m, d);
        if (f == "DAY") return Val::N(d);
        if (f == "MONTH") return Val::N(m);
        if (f == "YEAR") return Val::N(y);
        if (f == "DOW") return Val::N(dow(jd));
        if (f == "CMONTH") return Val::C(kMonths[m - 1]);
        return Val::C(kDays[dow(jd) - 1]);
    }
    if (f == "RECNO") { need(0, 0); return Val::N(T() ? A().rec : 0); }
    if (f == "RECCOUNT") { need(0, 0); return Val::N(T() ? T()->count() : 0); }
    if (f == "RECSIZE") { need(0, 0); return Val::N(T() ? T()->recLen : 0); }
    if (f == "EOF") { need(0, 0); return Val::L(!T() || A().eof); }
    if (f == "BOF") { need(0, 0); return Val::L(!T() || A().bof); }
    if (f == "FOUND") { need(0, 0); return Val::L(T() && A().found); }
    if (f == "DELETED") { need(0, 0); return Val::L(T() && !A().eof && T()->deleted(A().rec)); }
    if (f == "DBF") {
        need(0, 0);
        if (!T()) return Val::C("");
        std::string p = T()->path;
        size_t sl = p.find_last_of("\\/");
        return Val::C(upperS(sl == std::string::npos ? p : p.substr(sl + 1)));
    }
    if (f == "FIELD") {
        need(1, 1);
        int i = (int)num(k[0]).n;
        if (!T() || i < 1 || i > (int)T()->fields.size()) return Val::C("");
        return Val::C(T()->fields[i - 1].name);
    }
    if (f == "NDX") {
        need(1, 1);
        int i = (int)num(k[0]).n;
        if (!T() || i < 1 || i > (int)A().idx.size()) return Val::C("");
        return Val::C(upperS(A().idx[i - 1].path));
    }
    if (f == "LUPDATE") {
        need(0, 0);
        if (!T()) return Val::D(0);
        return Val::D(julian(1900 + T()->lastUpdate[0], T()->lastUpdate[1], T()->lastUpdate[2]));
    }
    if (f == "FILE") { need(1, 1); return Val::L(xbFileExists(fullPath(strv(k[0]), ""))); }
    if (f == "TYPE") {
        need(1, 1);
        std::string e = strv(k[0]), err;
        Val v = evalStr(e, err);
        if (!err.empty()) return Val::C("U");
        if (T()) {
            int fi = T()->fieldIndex(trimL(trimR(e)));
            if (fi >= 0 && T()->fields[fi].type == 'M') return Val::C("M");
        }
        return Val::C(std::string(1, v.t));
    }
    if (f == "ROW") { need(0, 0); return Val::N(con.row); }
    if (f == "COL") { need(0, 0); return Val::N(con.col); }
    if (f == "PROW" || f == "PCOL" || f == "INKEY" || f == "READKEY" || f == "ERROR") return Val::N(0);
    if (f == "ISCOLOR") return Val::L(true);
    if (f == "OS") return Val::C("MS-DOS 3.30");
    if (f == "VERSION") return Val::C("dBASE III PLUS version 1.1 (RetroWrite)");
    if (f == "GETENV") {
        need(1, 1);
        const char* v = std::getenv(strv(k[0]).c_str());
        return Val::C(v ? v : "");
    }
    if (f == "DISKSPACE") return Val::N(32 * 1024 * 1024);
    if (f == "TRANSFORM") {
        need(2, 2);
        Val v = eval(k[0]);
        std::string pic = strv(k[1]);
        if (v.t == 'N') {  // "999,999.99" style
            int digits = 0, dec = -1;
            bool commas = pic.find(',') != std::string::npos;
            for (char c : pic) {
                if (c == '.') dec = 0;
                else if (c == '9' || c == '#') (dec >= 0 ? dec : digits)++;
            }
            std::string t = fmtNum(v.n, std::max(0, dec));
            if (commas) {
                size_t dot = t.find('.');
                std::string ip = t.substr(0, dot), fp = dot == std::string::npos ? "" : t.substr(dot);
                bool neg = !ip.empty() && ip[0] == '-';
                if (neg) ip.erase(0, 1);
                std::string o;
                for (size_t i = 0; i < ip.size(); ++i) {
                    o += ip[i];
                    if ((ip.size() - i - 1) % 3 == 0 && i + 1 < ip.size()) o += ',';
                }
                t = (neg ? "-" : "") + o + fp;
            }
            int w = (int)pic.size();
            if ((int)t.size() < w) t = std::string(w - t.size(), ' ') + t;
            return Val::C(t);
        }
        std::string s = str(v, false);
        if (pic == "@!" || pic.find('!') != std::string::npos) s = upperS(s);
        return Val::C(s);
    }
    fail("Unrecognized function.");
}

}  // namespace xb
