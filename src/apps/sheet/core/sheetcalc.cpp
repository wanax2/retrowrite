// sheetcalc.cpp - evaluating formulas: operators, the @functions, natural-order recalculation
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unordered_map>
#include "sheet.h"

namespace sheet {

NodeP shiftNode(const NodeP& n, int dc, int dr);  // sheetops.cpp: relative refs moved by (dc, dr)

namespace {

std::string upperS(std::string s) {
    for (auto& c : s)
        if (c >= 'a' && c <= 'z') c -= 32;
    return s;
}
std::string lowerS(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}
bool isBad(const Value& v) { return v.t == V_ERR || v.t == V_NA; }
Value numOrErr(double v) { return std::isfinite(v) ? Value::num(v) : Value::err(); }

struct Ctx {
    const Sheet& sh;
    int c, r;  // the formula's cell
};

bool rangeOfNode(const Sheet& sh, const Node& n, Range& out) {
    if (n.op == N_RANGE) {
        if (n.a.bad || n.b.bad) return false;
        out = Range(n.a.col, n.a.row, n.b.col, n.b.row);
        return true;
    }
    if (n.op == N_REF) {
        if (n.a.bad) return false;
        out = Range(n.a.col, n.a.row, n.a.col, n.a.row);
        return true;
    }
    if (n.op == N_NAME) {
        int i = sh.findName(n.str);
        if (i < 0) return false;
        out = sh.names[i].r;
        return true;
    }
    if (n.op == N_PAREN) return rangeOfNode(sh, *n.kids[0], out);
    return false;
}

// every non-empty cell of a range, column by column
template <class F>
void eachCell(const Sheet& sh, const Range& rg, F f) {
    for (int c = rg.c1; c <= rg.c2; ++c) {
        auto it = sh.cells.lower_bound(Sheet::key(c, rg.r1));
        auto end = sh.cells.upper_bound(Sheet::key(c, rg.r2));
        for (; it != end; ++it)
            if (it->second.kind != C_EMPTY) f(c, (int)(it->first & 0xFFFF), it->second);
    }
}

Value cellVal(const Cell& cl) {
    switch (cl.kind) {
        case C_NUM: return Value::num(cl.num);
        case C_LABEL: return Value::str(cl.text);
        case C_FORMULA: return cl.val;
        default: return Value{};
    }
}

Value ev(const Ctx& x, const Node& n);

double num(const Value& v) { return v.t == V_NUM ? v.n : 0; }

// numeric argument: ERR/NA pass up through `bad`
bool argNum(const Ctx& x, const Node& n, double& out, Value& bad) {
    Value v = ev(x, n);
    if (isBad(v)) { bad = v; return false; }
    if (v.t == V_STR) {
        // a label in a cell counts as 0; a string expression is an error
        if (n.op == N_REF || n.op == N_RANGE || n.op == N_NAME) { out = 0; return true; }
        bad = Value::err();
        return false;
    }
    out = num(v);
    return true;
}
bool argStr(const Ctx& x, const Node& n, std::string& out, Value& bad) {
    Value v = ev(x, n);
    if (isBad(v)) { bad = v; return false; }
    if (v.t == V_NUM) { bad = Value::err(); return false; }
    out = v.s;
    return true;
}

// the values a list function sees: every non-empty cell of ranges, scalars as they are
bool listValues(const Ctx& x, const Node& f, std::vector<double>& vals, int& count, Value& bad) {
    count = 0;
    for (const NodeP& k : f.kids) {
        Range rg;
        if ((k->op == N_RANGE || k->op == N_NAME) && rangeOfNode(x.sh, *k, rg)) {
            bool err = false;
            eachCell(x.sh, rg, [&](int, int, const Cell& cl) {
                Value v = cellVal(cl);
                if (isBad(v)) { if (!err) bad = v; err = true; return; }
                ++count;
                vals.push_back(num(v));  // labels count as 0
            });
            if (err) return false;
            continue;
        }
        if (k->op == N_RANGE || k->op == N_NAME) { bad = Value::err(); return false; }
        Value v = ev(x, *k);
        if (isBad(v)) { bad = v; return false; }
        ++count;
        vals.push_back(num(v));
    }
    return true;
}

std::string fmtFixed(double v, int d) {
    char b[400];
    std::snprintf(b, sizeof b, "%.*f", std::clamp(d, 0, 15), v);
    return b;
}

bool parseDateText(const std::string& s0, double& out) {
    static const char* mon[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    std::string s = upperS(s0);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s[0] == ' ') s.erase(0, 1);
    int d, y, m;
    char mb[8];
    time_t now = time(nullptr);
    struct tm* lt = localtime(&now);
    int thisYear = lt ? lt->tm_year : 126;
    auto fixY = [](int y) { return y < 100 ? 1900 + y : y; };
    auto monthOf = [&](const char* t) {
        for (int i = 0; i < 12; ++i)
            if (std::strncmp(t, mon[i], 3) == 0) return i + 1;
        return 0;
    };
    if (std::sscanf(s.c_str(), "%d-%3[A-Z]-%d", &d, mb, &y) == 3 && (m = monthOf(mb))) {
        out = dateSerial(fixY(y), m, d);
        return true;
    }
    if (std::sscanf(s.c_str(), "%d-%3[A-Z]", &d, mb) == 2 && (m = monthOf(mb))) {
        out = dateSerial(1900 + thisYear, m, d);
        return true;
    }
    if (std::sscanf(s.c_str(), "%3[A-Z]-%d", mb, &y) == 2 && (m = monthOf(mb))) {
        out = dateSerial(fixY(y), m, 1);
        return true;
    }
    if (std::sscanf(s.c_str(), "%d/%d/%d", &m, &d, &y) == 3) {
        out = dateSerial(fixY(y), m, d);
        return true;
    }
    if (std::sscanf(s.c_str(), "%d/%d", &m, &d) == 2) {
        out = dateSerial(1900 + thisYear, m, d);
        return true;
    }
    return false;
}
bool parseTimeText(const std::string& s0, double& out) {
    std::string s = upperS(s0);
    int h = 0, m = 0, sec = 0;
    int n = std::sscanf(s.c_str(), "%d:%d:%d", &h, &m, &sec);
    if (n < 2) return false;
    bool pm = s.find("PM") != std::string::npos, am = s.find("AM") != std::string::npos;
    if (pm && h < 12) h += 12;
    if (am && h == 12) h = 0;
    if (h > 23 || m > 59 || sec > 59) return false;
    out = (h * 3600 + m * 60 + sec) / 86400.0;
    return true;
}

// database criteria: does record row `rr` of `input` match the criteria range?
bool dbMatch(const Ctx& x, const Range& input, int rr, const Range& crit) {
    if (crit.rows() < 2) return true;
    for (int cr = crit.r1 + 1; cr <= crit.r2; ++cr) {  // rows are OR'd
        bool rowOk = true, any = false;
        for (int cc = crit.c1; cc <= crit.c2 && rowOk; ++cc) {  // cells are AND'd
            const Cell* cond = x.sh.get(cc, cr);
            if (!cond || cond->kind == C_EMPTY) continue;
            any = true;
            // which input column?
            std::string field = upperS(x.sh.value(cc, crit.r1).s);
            int col = -1;
            for (int ic = input.c1; ic <= input.c2; ++ic)
                if (upperS(x.sh.value(ic, input.r1).s) == field) col = ic;
            if (cond->kind == C_FORMULA) {  // written for the first record; slide it down
                NodeP e = shiftNode(cond->expr, 0, rr - (input.r1 + 1));
                Ctx y{x.sh, cc, cr};
                Value v = ev(y, *e);
                if (v.t != V_NUM || v.n == 0) rowOk = false;
                continue;
            }
            if (col < 0) { rowOk = false; continue; }
            Value v = x.sh.value(col, rr);
            if (cond->kind == C_NUM) {
                rowOk = v.t == V_NUM && v.n == cond->num;
            } else {
                std::string pat = upperS(cond->text), t = upperS(v.t == V_STR ? v.s : "");
                bool neg = !pat.empty() && pat[0] == '~';
                if (neg) pat.erase(0, 1);
                bool m;
                if (!pat.empty() && pat.back() == '*') m = t.compare(0, pat.size() - 1, pat, 0, pat.size() - 1) == 0;
                else {
                    m = t.size() == pat.size();
                    for (size_t i = 0; m && i < pat.size(); ++i)
                        if (pat[i] != '?' && pat[i] != t[i]) m = false;
                }
                rowOk = v.t == V_STR && (m != neg);
            }
        }
        if (rowOk && any) return true;
        if (!any) return true;  // an empty criteria row matches everything
    }
    return false;
}

Value callFunc(const Ctx& x, const Node& f) {
    const std::string name = functions()[f.fn].name;
    const auto& k = f.kids;
    Value bad;
    double a = 0, b = 0, c = 0, d = 0;
    auto n1 = [&]() { return argNum(x, *k[0], a, bad); };
    auto n2 = [&]() { return n1() && argNum(x, *k[1], b, bad); };
    auto n3 = [&]() { return n2() && argNum(x, *k[2], c, bad); };
    auto n4 = [&]() { return n3() && argNum(x, *k[3], d, bad); };
    const double kPi = 3.14159265358979323846;

    // ---- no arguments
    if (name == "NA") return Value::na();
    if (name == "ERR") return Value::err();
    if (name == "PI") return Value::num(kPi);
    if (name == "TRUE") return Value::num(1);
    if (name == "FALSE") return Value::num(0);
    if (name == "RAND") return Value::num(std::rand() / (RAND_MAX + 1.0));
    if (name == "NOW" || name == "TODAY") {
        time_t t = time(nullptr);
        struct tm* lt = localtime(&t);
        if (!lt) return Value::err();
        double v = dateSerial(lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday);
        if (name == "NOW") v += (lt->tm_hour * 3600 + lt->tm_min * 60 + lt->tm_sec) / 86400.0;
        return Value::num(v);
    }
    // ---- logic and errors (look at the value, errors included)
    if (name == "ISERR" || name == "ISNA" || name == "ISNUMBER" || name == "ISSTRING") {
        Value v = ev(x, *k[0]);
        if (name == "ISERR") return Value::num(v.t == V_ERR);
        if (name == "ISNA") return Value::num(v.t == V_NA);
        if (name == "ISNUMBER") return Value::num(v.t == V_NUM || v.t == V_EMPTY);
        return Value::num(v.t == V_STR);
    }
    if (name == "IF") {
        if (!n1()) return bad;
        return ev(x, *k[a != 0 ? 1 : 2]);
    }
    if (name == "CHOOSE") {
        if (!n1()) return bad;
        int i = (int)a;
        if (i < 0 || i + 1 >= (int)k.size()) return Value::err();
        return ev(x, *k[i + 1]);
    }
    // ---- statistics over lists
    if (name == "SUM" || name == "AVG" || name == "COUNT" || name == "MIN" || name == "MAX" || name == "VAR" || name == "STD") {
        std::vector<double> v;
        int cnt;
        if (!listValues(x, f, v, cnt, bad)) return bad;
        if (name == "COUNT") return Value::num(cnt);
        double s = 0;
        for (double q : v) s += q;
        if (name == "SUM") return numOrErr(s);
        if (v.empty()) return name == "AVG" ? Value::err() : Value::num(0);
        if (name == "AVG") return numOrErr(s / v.size());
        if (name == "MIN") return Value::num(*std::min_element(v.begin(), v.end()));
        if (name == "MAX") return Value::num(*std::max_element(v.begin(), v.end()));
        double m = s / v.size(), ss = 0;
        for (double q : v) ss += (q - m) * (q - m);
        double var = ss / v.size();  // 1-2-3 uses the population variance
        return numOrErr(name == "VAR" ? var : std::sqrt(var));
    }
    // ---- maths
    if (name == "ABS") return n1() ? Value::num(std::fabs(a)) : bad;
    if (name == "INT") return n1() ? Value::num(std::trunc(a)) : bad;
    if (name == "SQRT") return n1() ? (a < 0 ? Value::err() : Value::num(std::sqrt(a))) : bad;
    if (name == "LOG") return n1() ? (a <= 0 ? Value::err() : Value::num(std::log10(a))) : bad;
    if (name == "LN") return n1() ? (a <= 0 ? Value::err() : Value::num(std::log(a))) : bad;
    if (name == "EXP") return n1() ? numOrErr(std::exp(a)) : bad;
    if (name == "SIN") return n1() ? Value::num(std::sin(a)) : bad;
    if (name == "COS") return n1() ? Value::num(std::cos(a)) : bad;
    if (name == "TAN") return n1() ? numOrErr(std::tan(a)) : bad;
    if (name == "ASIN") return n1() ? (std::fabs(a) > 1 ? Value::err() : Value::num(std::asin(a))) : bad;
    if (name == "ACOS") return n1() ? (std::fabs(a) > 1 ? Value::err() : Value::num(std::acos(a))) : bad;
    if (name == "ATAN") return n1() ? Value::num(std::atan(a)) : bad;
    if (name == "ATAN2") return n2() ? (a == 0 && b == 0 ? Value::err() : Value::num(std::atan2(b, a))) : bad;
    if (name == "MOD") return n2() ? (b == 0 ? Value::err() : Value::num(std::fmod(a, b))) : bad;
    if (name == "ROUND") {
        if (!n2()) return bad;
        double p = std::pow(10.0, (int)b);
        return numOrErr(std::round(a * p) / p);
    }
    // ---- dates and times
    if (name == "DATE") {
        if (!n3()) return bad;
        int y = (int)a, m = (int)b, dd = (int)c;
        if (y < 1900) y += 1900;
        if (m < 1 || m > 12 || dd < 1 || dd > 31 || y > 2099) return Value::err();
        double s = dateSerial(y, m, dd);
        int yy, mm, d2;
        serialToDate(s, yy, mm, d2);
        if (mm != m) return Value::err();  // 31-Feb
        return Value::num(s);
    }
    if (name == "DAY" || name == "MONTH" || name == "YEAR") {
        if (!n1()) return bad;
        if (a < 1 || a > 73050) return Value::err();
        int y, m, dd;
        serialToDate(a, y, m, dd);
        return Value::num(name == "DAY" ? dd : name == "MONTH" ? m : y - 1900);
    }
    if (name == "TIME") {
        if (!n3()) return bad;
        if (a < 0 || a > 23 || b < 0 || b > 59 || c < 0 || c > 59) return Value::err();
        return Value::num(((int)a * 3600 + (int)b * 60 + (int)c) / 86400.0);
    }
    if (name == "HOUR" || name == "MINUTE" || name == "SECOND") {
        if (!n1()) return bad;
        long s = (long)std::round((a - std::floor(a)) * 86400) % 86400;
        return Value::num(name == "HOUR" ? s / 3600 : name == "MINUTE" ? s / 60 % 60 : s % 60);
    }
    if (name == "DATEVALUE" || name == "TIMEVALUE") {
        std::string s;
        if (!argStr(x, *k[0], s, bad)) return bad;
        double v;
        if (name == "DATEVALUE" ? parseDateText(s, v) : parseTimeText(s, v)) return Value::num(v);
        return Value::err();
    }
    // ---- financial
    if (name == "PMT") return n3() ? (b == 0 ? numOrErr(a / c) : numOrErr(a * b / (1 - std::pow(1 + b, -c)))) : bad;
    if (name == "PV") return n3() ? (b == 0 ? numOrErr(a * c) : numOrErr(a * (1 - std::pow(1 + b, -c)) / b)) : bad;
    if (name == "FV") return n3() ? (b == 0 ? numOrErr(a * c) : numOrErr(a * (std::pow(1 + b, c) - 1) / b)) : bad;
    if (name == "RATE") return n3() ? (b == 0 || c == 0 ? Value::err() : numOrErr(std::pow(a / b, 1 / c) - 1)) : bad;
    if (name == "TERM") return n3() ? numOrErr(std::log(1 + c * b / a) / std::log(1 + b)) : bad;
    if (name == "CTERM") return n3() ? numOrErr(std::log(b / c) / std::log(1 + a)) : bad;
    if (name == "SLN") return n3() ? (c == 0 ? Value::err() : Value::num((a - b) / c)) : bad;
    if (name == "SYD") return n4() ? (c <= 0 || d < 1 || d > c ? Value::err() : Value::num((a - b) * (c - d + 1) / (c * (c + 1) / 2))) : bad;
    if (name == "DDB") {
        if (!n4()) return bad;
        if (c <= 0 || d < 1 || d > c) return Value::err();
        double book = a, dep = 0;
        for (int i = 1; i <= (int)d; ++i) {
            dep = std::min(book * 2 / c, std::max(0.0, book - b));
            book -= dep;
        }
        return Value::num(dep);
    }
    if (name == "NPV" || name == "IRR") {
        if (!n1()) return bad;
        Range rg;
        if (!rangeOfNode(x.sh, *k[1], rg)) return Value::err();
        std::vector<double> cf;
        bool err = false;
        for (int rr = rg.r1; rr <= rg.r2; ++rr)  // row by row, then across: one row or column in practice
            for (int cc = rg.c1; cc <= rg.c2; ++cc) {
                Value v = x.sh.value(cc, rr);
                if (isBad(v)) err = true;
                cf.push_back(num(v));
            }
        if (err) return Value::err();
        auto npv = [&](double rate) {
            double s = 0;
            for (size_t i = 0; i < cf.size(); ++i) s += cf[i] / std::pow(1 + rate, (double)i + 1);
            return s;
        };
        if (name == "NPV") return numOrErr(npv(a));
        double rate = a;  // IRR: Newton's method on sum cf_i / (1+r)^i, i from 0
        for (int it = 0; it < 30; ++it) {
            double f0 = 0, f1 = 0;
            for (size_t i = 0; i < cf.size(); ++i) {
                f0 += cf[i] / std::pow(1 + rate, (double)i);
                f1 -= i * cf[i] / std::pow(1 + rate, (double)i + 1);
            }
            if (f1 == 0) return Value::err();
            double nr = rate - f0 / f1;
            if (!std::isfinite(nr)) return Value::err();
            if (std::fabs(nr - rate) < 1e-10) return Value::num(nr);
            rate = nr;
        }
        return Value::err();
    }
    // ---- lookups and ranges
    if (name == "VLOOKUP" || name == "HLOOKUP") {
        Value key = ev(x, *k[0]);
        if (isBad(key)) return key;
        Range rg;
        if (!rangeOfNode(x.sh, *k[1], rg)) return Value::err();
        if (!argNum(x, *k[2], c, bad)) return bad;
        bool v = name == "VLOOKUP";
        int n = v ? rg.rows() : rg.cols(), off = (int)c;
        if (off < 0 || off >= (v ? rg.cols() : rg.rows())) return Value::err();
        int found = -1;
        for (int i = 0; i < n; ++i) {
            Value q = v ? x.sh.value(rg.c1, rg.r1 + i) : x.sh.value(rg.c1 + i, rg.r1);
            if (key.t == V_STR) {
                if (q.t == V_STR && upperS(q.s) == upperS(key.s)) { found = i; break; }
            } else if (q.t == V_NUM) {
                if (q.n <= num(key)) found = i;
                else break;
            }
        }
        if (found < 0) return Value::err();
        Value r = v ? x.sh.value(rg.c1 + off, rg.r1 + found) : x.sh.value(rg.c1 + found, rg.r1 + off);
        return r.t == V_EMPTY ? Value::num(0) : r;
    }
    if (name == "INDEX") {
        Range rg;
        if (!rangeOfNode(x.sh, *k[0], rg)) return Value::err();
        if (!argNum(x, *k[1], b, bad) || !argNum(x, *k[2], c, bad)) return bad;
        if (b < 0 || c < 0 || b >= rg.cols() || c >= rg.rows()) return Value::err();
        Value r = x.sh.value(rg.c1 + (int)b, rg.r1 + (int)c);
        return r.t == V_EMPTY ? Value::num(0) : r;
    }
    if (name == "COLS" || name == "ROWS") {
        Range rg;
        if (!rangeOfNode(x.sh, *k[0], rg)) return Value::err();
        return Value::num(name == "COLS" ? rg.cols() : rg.rows());
    }
    if (name == "S" || name == "N") {
        Range rg;
        if (!rangeOfNode(x.sh, *k[0], rg)) return Value::err();
        Value v = x.sh.value(rg.c1, rg.r1);
        if (name == "S") return Value::str(v.t == V_STR ? v.s : "");
        return isBad(v) ? v : Value::num(num(v));
    }
    if (name == "CELL" || name == "CELLPOINTER") {
        std::string attr;
        if (!argStr(x, *k[0], attr, bad)) return bad;
        attr = lowerS(attr);
        int cc = x.sh.curC, rr = x.sh.curR;
        if (name == "CELL") {
            Range rg;
            if (!rangeOfNode(x.sh, *k[1], rg)) return Value::err();
            cc = rg.c1;
            rr = rg.r1;
        }
        const Cell* cl = x.sh.get(cc, rr);
        if (attr == "address") return Value::str(cellName(cc, rr, true, true));
        if (attr == "row") return Value::num(rr + 1);
        if (attr == "col") return Value::num(cc + 1);
        if (attr == "width") return Value::num(x.sh.colWidth(cc));
        if (attr == "contents") return cl ? (cl->kind == C_LABEL ? Value::str(cl->text) : cl->kind == C_EMPTY ? Value::num(0) : x.sh.value(cc, rr)) : Value::num(0);
        if (attr == "type") return Value::str(!cl || cl->kind == C_EMPTY ? "b" : cl->kind == C_LABEL ? "l" : "v");
        if (attr == "prefix") return Value::str(cl && cl->kind == C_LABEL ? std::string(1, cl->prefix) : "");
        if (attr == "protect") return Value::num(cl ? (cl->fmt & F_PROT ? 1 : 0) : 1);
        if (attr == "format") {
            std::string t = cl ? formatTag(cl->fmt) : "";
            if (t.empty()) t = formatTag(x.sh.globalFmt);
            if (t.size() > 2) t = t.substr(1, t.size() - 2);
            return Value::str(t);
        }
        return Value::err();
    }
    if (name.size() > 1 && name[0] == 'D' && (name == "DSUM" || name == "DAVG" || name == "DCOUNT" || name == "DMIN" ||
                                              name == "DMAX" || name == "DVAR" || name == "DSTD")) {
        Range in, crit;
        if (!rangeOfNode(x.sh, *k[0], in) || !rangeOfNode(x.sh, *k[2], crit)) return Value::err();
        if (!argNum(x, *k[1], b, bad)) return bad;
        int col = in.c1 + (int)b;
        if (col > in.c2 || b < 0) return Value::err();
        std::vector<double> v;
        for (int rr = in.r1 + 1; rr <= in.r2; ++rr) {
            if (!dbMatch(x, in, rr, crit)) continue;
            Value q = x.sh.value(col, rr);
            if (isBad(q)) return q;
            if (name == "DCOUNT" ? q.t == V_EMPTY : false) continue;
            v.push_back(num(q));
        }
        if (name == "DCOUNT") return Value::num((double)v.size());
        double s = 0;
        for (double q : v) s += q;
        if (name == "DSUM") return Value::num(s);
        if (v.empty()) return name == "DAVG" ? Value::err() : Value::num(0);
        if (name == "DAVG") return Value::num(s / v.size());
        if (name == "DMIN") return Value::num(*std::min_element(v.begin(), v.end()));
        if (name == "DMAX") return Value::num(*std::max_element(v.begin(), v.end()));
        double m = s / v.size(), ss = 0;
        for (double q : v) ss += (q - m) * (q - m);
        return Value::num(name == "DVAR" ? ss / v.size() : std::sqrt(ss / v.size()));
    }
    // ---- strings
    std::string s1, s2;
    if (name == "LENGTH") return argStr(x, *k[0], s1, bad) ? Value::num(utf8Len(s1)) : bad;
    if (name == "UPPER") return argStr(x, *k[0], s1, bad) ? Value::str(upperS(s1)) : bad;
    if (name == "LOWER") return argStr(x, *k[0], s1, bad) ? Value::str(lowerS(s1)) : bad;
    if (name == "PROPER") {
        if (!argStr(x, *k[0], s1, bad)) return bad;
        bool start = true;
        for (auto& ch : s1) {
            bool letter = std::isalpha((unsigned char)ch);
            if (letter) ch = start ? (char)std::toupper((unsigned char)ch) : (char)std::tolower((unsigned char)ch);
            start = !letter;
        }
        return Value::str(s1);
    }
    if (name == "TRIM") {
        if (!argStr(x, *k[0], s1, bad)) return bad;
        std::string o;
        for (char ch : s1)
            if (ch != ' ' || (!o.empty() && o.back() != ' ')) o += ch;
        while (!o.empty() && o.back() == ' ') o.pop_back();
        return Value::str(o);
    }
    if (name == "CLEAN") {
        if (!argStr(x, *k[0], s1, bad)) return bad;
        std::string o;
        for (char ch : s1)
            if ((unsigned char)ch >= 32) o += ch;
        return Value::str(o);
    }
    if (name == "VALUE") {
        if (!argStr(x, *k[0], s1, bad)) return bad;
        std::string t;
        for (char ch : s1)
            if (ch != ' ' && ch != ',' && ch != '$') t += ch;
        bool pct = !t.empty() && t.back() == '%';
        if (pct) t.pop_back();
        char* e = nullptr;
        double v = std::strtod(t.c_str(), &e);
        if (t.empty() || !e || *e) return Value::err();
        return Value::num(pct ? v / 100 : v);
    }
    if (name == "STRING") return n2() ? Value::str(fmtFixed(a, (int)b)) : bad;
    if (name == "CHAR") {
        if (!n1()) return bad;
        if (a < 1 || a > 255) return Value::err();
        return Value::str(cp437ToUtf8(std::string(1, (char)(int)a)));
    }
    if (name == "CODE") {
        if (!argStr(x, *k[0], s1, bad)) return bad;
        if (s1.empty()) return Value::err();
        std::string c437 = utf8ToCp437(utf8Sub(s1, 0, 1));
        return Value::num((unsigned char)c437[0]);
    }
    if (name == "EXACT") {
        if (!argStr(x, *k[0], s1, bad) || !argStr(x, *k[1], s2, bad)) return bad;
        return Value::num(s1 == s2);
    }
    if (name == "REPEAT") {
        if (!argStr(x, *k[0], s1, bad) || !argNum(x, *k[1], b, bad)) return bad;
        if (b < 0 || b * s1.size() > 240) return Value::err();
        std::string o;
        for (int i = 0; i < (int)b; ++i) o += s1;
        return Value::str(o);
    }
    if (name == "LEFT" || name == "RIGHT") {
        if (!argStr(x, *k[0], s1, bad) || !argNum(x, *k[1], b, bad)) return bad;
        if (b < 0) return Value::err();
        int n = (int)b, len = utf8Len(s1);
        if (n > len) n = len;
        return Value::str(name == "LEFT" ? utf8Sub(s1, 0, n) : utf8Sub(s1, len - n, n));
    }
    if (name == "MID") {
        if (!argStr(x, *k[0], s1, bad) || !argNum(x, *k[1], b, bad) || !argNum(x, *k[2], c, bad)) return bad;
        if (b < 0 || c < 0) return Value::err();
        return Value::str(utf8Sub(s1, (int)b, (int)c));
    }
    if (name == "FIND") {
        if (!argStr(x, *k[0], s1, bad) || !argStr(x, *k[1], s2, bad) || !argNum(x, *k[2], c, bad)) return bad;
        if (c < 0 || c >= utf8Len(s2) + (s1.empty() ? 1 : 0)) return Value::err();
        std::string tail = utf8Sub(s2, (int)c, -1);
        size_t at = tail.find(s1);
        if (at == std::string::npos) return Value::err();
        return Value::num(c + utf8Len(tail.substr(0, at)));
    }
    if (name == "REPLACE") {
        std::string nw;
        if (!argStr(x, *k[0], s1, bad) || !argNum(x, *k[1], b, bad) || !argNum(x, *k[2], c, bad) || !argStr(x, *k[3], nw, bad)) return bad;
        if (b < 0 || c < 0) return Value::err();
        return Value::str(utf8Sub(s1, 0, (int)b) + nw + utf8Sub(s1, (int)(b + c), -1));
    }
    return Value::err();
}

Value compare(NodeOp op, const Value& l, const Value& r) {
    if (isBad(l)) return l;
    if (isBad(r)) return r;
    bool ls = l.t == V_STR, rs = r.t == V_STR;
    int cmp;
    if (ls && rs) {
        std::string a = upperS(l.s), b = upperS(r.s);
        cmp = a < b ? -1 : a > b ? 1 : 0;
    } else if (ls != rs && (op == N_EQ || op == N_NE)) {
        return Value::num(op == N_NE);
    } else if (ls || rs) {
        return Value::err();
    } else {
        double a = num(l), b = num(r);
        cmp = a < b ? -1 : a > b ? 1 : 0;
    }
    switch (op) {
        case N_EQ: return Value::num(cmp == 0);
        case N_NE: return Value::num(cmp != 0);
        case N_LT: return Value::num(cmp < 0);
        case N_GT: return Value::num(cmp > 0);
        case N_LE: return Value::num(cmp <= 0);
        default: return Value::num(cmp >= 0);
    }
}

Value ev(const Ctx& x, const Node& n) {
    switch (n.op) {
        case N_NUM: return Value::num(n.num);
        case N_STR: return Value::str(n.str);
        case N_REF: {
            if (n.a.bad) return Value::err();
            const Cell* cl = x.sh.get(n.a.col, n.a.row);
            return cl ? cellVal(*cl) : Value{};
        }
        case N_RANGE:
        case N_NAME: {
            Range rg;
            if (!rangeOfNode(x.sh, n, rg)) return Value::err();
            if (rg.c1 != rg.c2 || rg.r1 != rg.r2) return Value::err();
            const Cell* cl = x.sh.get(rg.c1, rg.r1);
            return cl ? cellVal(*cl) : Value{};
        }
        case N_PAREN: return ev(x, *n.kids[0]);
        case N_NEG:
        case N_POS:
        case N_NOT: {
            Value v = ev(x, *n.kids[0]);
            if (isBad(v)) return v;
            if (v.t == V_STR && n.op == N_POS) return v;  // +A1 of a label is the label
            if (v.t == V_STR && n.kids[0]->op != N_REF && n.kids[0]->op != N_NAME) return Value::err();
            double a = num(v);
            return Value::num(n.op == N_NEG ? -a : n.op == N_POS ? a : (a == 0 ? 1 : 0));
        }
        case N_FUNC: return callFunc(x, n);
        case N_CAT: {
            Value l = ev(x, *n.kids[0]), r = ev(x, *n.kids[1]);
            if (isBad(l)) return l;
            if (isBad(r)) return r;
            if (l.t == V_NUM || r.t == V_NUM) return Value::err();
            return Value::str(l.s + r.s);
        }
        case N_EQ: case N_NE: case N_LT: case N_GT: case N_LE: case N_GE:
            return compare(n.op, ev(x, *n.kids[0]), ev(x, *n.kids[1]));
        case N_AND:
        case N_OR: {
            Value l = ev(x, *n.kids[0]), r = ev(x, *n.kids[1]);
            if (isBad(l)) return l;
            if (isBad(r)) return r;
            bool a = num(l) != 0, b = num(r) != 0;
            return Value::num(n.op == N_AND ? (a && b) : (a || b));
        }
        default: break;
    }
    double a, b;
    Value bad;
    if (!argNum(x, *n.kids[0], a, bad) || !argNum(x, *n.kids[1], b, bad)) return bad;
    switch (n.op) {
        case N_ADD: return numOrErr(a + b);
        case N_SUB: return numOrErr(a - b);
        case N_MUL: return numOrErr(a * b);
        case N_DIV: return b == 0 ? Value::err() : numOrErr(a / b);
        case N_POW: return numOrErr(std::pow(a, b));
        default: return Value::err();
    }
}

// the cells a formula reads (whole ranges)
void collectDeps(const Sheet& sh, const Node& n, std::vector<Range>& out) {
    Range rg;
    if (n.op == N_REF || n.op == N_RANGE || n.op == N_NAME) {
        if (rangeOfNode(sh, n, rg)) out.push_back(rg);
        return;
    }
    for (const NodeP& k : n.kids) collectDeps(sh, *k, out);
}

}  // namespace

Value Sheet::eval(const Node& n, int c, int r) const {
    Ctx x{*this, c, r};
    return ev(x, n);
}

double Sheet::toNum(const Value& v, bool* ok) const {
    if (ok) *ok = v.t == V_NUM || v.t == V_EMPTY;
    return v.t == V_NUM ? v.n : 0;
}

void Sheet::recalc() {
    circular = false;
    needCalc = false;
    std::vector<uint32_t> formulas;
    for (const auto& kv : cells)
        if (kv.second.kind == C_FORMULA) formulas.push_back(kv.first);
    if (formulas.empty()) return;
    std::unordered_map<uint32_t, int> state;  // 1 on the stack, 2 done
    std::vector<uint32_t> order;
    order.reserve(formulas.size());
    struct Frame {
        uint32_t k;
        std::vector<uint32_t> deps;
        size_t i;
    };
    auto depsOf = [&](uint32_t k) {
        std::vector<uint32_t> d;
        std::vector<Range> rs;
        collectDeps(*this, *cells.at(k).expr, rs);
        for (const Range& rg : rs)
            for (int c = rg.c1; c <= rg.c2; ++c) {
                auto it = cells.lower_bound(key(c, rg.r1));
                auto end = cells.upper_bound(key(c, rg.r2));
                for (; it != end; ++it)
                    if (it->second.kind == C_FORMULA) d.push_back(it->first);
            }
        return d;
    };
    std::vector<Frame> st;
    for (uint32_t f : formulas) {
        if (state[f]) continue;
        state[f] = 1;
        st.push_back({f, depsOf(f), 0});
        while (!st.empty()) {
            Frame& fr = st.back();
            if (fr.i < fr.deps.size()) {
                uint32_t d = fr.deps[fr.i++];
                int& s = state[d];
                if (s == 0) {
                    s = 1;
                    st.push_back({d, depsOf(d), 0});  // invalidates fr
                } else if (s == 1) circular = true;
                continue;
            }
            state[fr.k] = 2;
            order.push_back(fr.k);
            st.pop_back();
        }
    }
    for (uint32_t k : order) {
        Cell& cl = cells[k];
        cl.val = eval(*cl.expr, (int)(k >> 16), (int)(k & 0xFFFF));
        if (cl.val.t == V_EMPTY) cl.val = Value::num(0);
    }
}

void Sheet::changed() {
    if (autoCalc) recalc();
    else needCalc = true;
}

}  // namespace sheet
