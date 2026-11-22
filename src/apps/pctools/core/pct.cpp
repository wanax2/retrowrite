// pct.cpp - PC Tools Desktop's calculators (see pct.h)
#include "pct.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_E
#define M_E 2.71828182845904523536
#endif

namespace pct {

// ================================================================ financial
static double growth(double r, double n) { return std::pow(1 + r, n); }
// the balance equation: zero when the five values agree
static double tvmF(double n, double r, double pv, double pmt, double fv) {
    if (std::fabs(r) < 1e-12) return pv + pmt * n + fv;
    double g = growth(r, n);
    return pv * g + pmt * (g - 1) / r + fv;
}
double Tvm::get(int w) const {
    switch (w) {
        case TV_N: return n;
        case TV_I: return i;
        case TV_PV: return pv;
        case TV_PMT: return pmt;
        default: return fv;
    }
}
void Tvm::set(int w, double v) {
    switch (w) {
        case TV_N: n = v; break;
        case TV_I: i = v; break;
        case TV_PV: pv = v; break;
        case TV_PMT: pmt = v; break;
        default: fv = v; break;
    }
}
bool Tvm::solve(int which) {
    double r = i / 100;
    switch (which) {
        case TV_FV:
            if (n < 0) return false;
            fv = -(std::fabs(r) < 1e-12 ? pv + pmt * n : pv * growth(r, n) + pmt * (growth(r, n) - 1) / r);
            return std::isfinite(fv);
        case TV_PV: {
            if (n < 0) return false;
            if (std::fabs(r) < 1e-12) pv = -(fv + pmt * n);
            else {
                double g = growth(r, n);
                pv = -(fv + pmt * (g - 1) / r) / g;
            }
            return std::isfinite(pv);
        }
        case TV_PMT: {
            if (n <= 0) return false;
            if (std::fabs(r) < 1e-12) pmt = -(pv + fv) / n;
            else {
                double g = growth(r, n);
                if (std::fabs(g - 1) < 1e-15) return false;
                pmt = -(fv + pv * g) * r / (g - 1);
            }
            return std::isfinite(pmt);
        }
        case TV_N: {
            if (std::fabs(r) < 1e-12) {
                if (pmt == 0) return false;
                n = -(pv + fv) / pmt;
                return n >= 0 && std::isfinite(n);
            }
            double den = pv + pmt / r;
            if (den == 0) return false;
            double g = (pmt / r - fv) / den;
            if (g <= 0 || r <= -1) return false;
            n = std::log(g) / std::log(1 + r);
            return std::isfinite(n) && n >= 0;
        }
        case TV_I: {
            if (n <= 0) return false;
            // Newton's method from a few starting points, then bisection over a wide bracket
            for (double r0 : {0.01, 0.1, 0.001, 0.5}) {
                double x = r0;
                for (int it = 0; it < 100; ++it) {
                    double f = tvmF(n, x, pv, pmt, fv), h = std::max(1e-7, std::fabs(x) * 1e-6);
                    double d = (tvmF(n, x + h, pv, pmt, fv) - f) / h;
                    if (d == 0 || !std::isfinite(d)) break;
                    double nx = x - f / d;
                    if (nx <= -0.999999) nx = (x - 0.999999) / 2;
                    if (std::fabs(nx - x) < 1e-12) {
                        x = nx;
                        break;
                    }
                    x = nx;
                }
                if (std::isfinite(x) && x > -1 && std::fabs(tvmF(n, x, pv, pmt, fv)) < 1e-6 * (1 + std::fabs(pv) + std::fabs(fv) + std::fabs(pmt) * n)) {
                    i = x * 100;
                    return true;
                }
            }
            double lo = -0.9999, hi = 10;
            double flo = tvmF(n, lo, pv, pmt, fv), fhi = tvmF(n, hi, pv, pmt, fv);
            if (flo * fhi > 0) return false;
            for (int it = 0; it < 200; ++it) {
                double mid = (lo + hi) / 2, fm = tvmF(n, mid, pv, pmt, fv);
                if ((fm < 0) == (flo < 0)) {
                    lo = mid;
                    flo = fm;
                } else hi = mid;
            }
            i = (lo + hi) / 2 * 100;
            return true;
        }
    }
    return false;
}
void amortize(double pv, double ratePct, double pmt, int k, double& interest, double& principal, double& balance) {
    double r = ratePct / 100, bal = pv;
    interest = principal = 0;
    for (int j = 1; j <= k; ++j) {
        interest = bal * r;
        principal = -pmt - interest;
        bal -= principal;
    }
    balance = bal;
}

// ================================================================ programmer's
static int64_t clamp32(int64_t v) { return (int64_t)(int32_t)(uint32_t)(uint64_t)v; }
std::string toBase(int64_t v, int base) {
    if (base == 10) return std::to_string(v);
    uint32_t u = (uint32_t)(int32_t)v;
    if (u == 0) return "0";
    std::string s;
    while (u) {
        int d = (int)(u % (uint32_t)base);
        s.insert(s.begin(), (char)(d < 10 ? '0' + d : 'A' + d - 10));
        u /= (uint32_t)base;
    }
    return s;
}
void Prog::apply() {
    int64_t b = cur;
    switch (op) {
        case 0: acc = b; break;
        case '+': acc += b; break;
        case '-': acc -= b; break;
        case '*': acc *= b; break;
        case '/':
            if (!b) {
                err = true;
                return;
            }
            acc /= b;
            break;
        case '%':
            if (!b) {
                err = true;
                return;
            }
            acc %= b;
            break;
        case '&': acc &= b; break;
        case '|': acc |= b; break;
        case '^': acc ^= b; break;
        case '<': acc = (int64_t)((uint32_t)acc << (b & 31)); break;
        case '>': acc = (int64_t)((uint32_t)acc >> (b & 31)); break;
    }
    acc = clamp32(acc);
}
void Prog::key(char k0) {
    char k = (char)toupper((unsigned char)k0);
    if (err && k != '#') return;
    int d = -1;
    if (k >= '0' && k <= '9') d = k - '0';
    else if (k >= 'A' && k <= 'F' && base == 16) d = k - 'A' + 10;
    if (d >= 0) {
        if (d >= base) return;
        if (!entering) {
            cur = 0;
            entering = true;
        }
        int64_t nv = cur * base + d;
        if (base == 10 ? nv > 2147483647LL : nv > 0xFFFFFFFFLL) return;  // 32 bits
        cur = nv;
        return;
    }
    switch (k) {
        case '+': case '-': case '*': case '/': case '%': case '&': case '|': case '^': case '<': case '>':
            if (entering) apply();
            entering = false;
            op = k;
            return;
        case '=': case '\r':
            if (entering) apply();
            else if (op) {  // = again: nothing new typed, keep the result
            }
            entering = false;
            op = 0;
            return;
        case '~':
            if (entering) cur = clamp32(~cur);
            else acc = clamp32(~acc);
            return;
        case '_':
            if (entering) cur = clamp32(-cur);
            else acc = clamp32(-acc);
            return;
        case '#':
            acc = cur = 0;
            op = 0;
            entering = false;
            err = false;
            return;
        case '@':
            cur = 0;
            entering = true;
            return;
        case '\b':
            if (entering) cur /= base;
            return;
    }
}
std::string Prog::display() const { return err ? "Error" : toBase(entering ? clamp32(cur) : acc, base); }
std::string Prog::in(int b) const { return err ? "Error" : toBase(entering ? clamp32(cur) : acc, b); }

// ================================================================ scientific
namespace {
struct Parser {
    const std::string& s;
    size_t p = 0;
    bool deg;
    double ans;
    std::string err;
    Parser(const std::string& x, bool d, double a) : s(x), deg(d), ans(a) {}
    void ws() {
        while (p < s.size() && isspace((unsigned char)s[p])) ++p;
    }
    bool eat(char c) {
        ws();
        if (p < s.size() && s[p] == c) {
            ++p;
            return true;
        }
        return false;
    }
    double expr() {
        double v = term();
        for (;;) {
            if (eat('+')) v += term();
            else if (eat('-')) v -= term();
            else return v;
        }
    }
    double term() {
        double v = power();
        for (;;) {
            if (eat('*')) v *= power();
            else if (eat('/')) {
                double d = power();
                if (d == 0 && err.empty()) err = "Division by zero";
                v /= d;
            } else return v;
        }
    }
    double power() {
        double b = unary();
        if (eat('^')) return std::pow(b, power());  // right-associative
        return b;
    }
    double unary() {
        if (eat('-')) return -unary();
        if (eat('+')) return unary();
        return postfix();
    }
    double postfix() {
        double v = atom();
        while (eat('!')) v = fact(v);
        return v;
    }
    double fact(double v) {
        if (v < 0 || v > 170 || v != std::floor(v)) {
            if (err.empty()) err = "Factorial of a whole number 0-170 only";
            return 0;
        }
        double r = 1;
        for (int k = 2; k <= (int)v; ++k) r *= k;
        return r;
    }
    double atom() {
        ws();
        if (eat('(')) {
            double v = expr();
            if (!eat(')') && err.empty()) err = "Missing )";
            return v;
        }
        if (p < s.size() && (isdigit((unsigned char)s[p]) || s[p] == '.')) {
            size_t a = p;
            while (p < s.size() && (isdigit((unsigned char)s[p]) || s[p] == '.')) ++p;
            if (p < s.size() && (s[p] == 'e' || s[p] == 'E') && p + 1 < s.size() &&
                (isdigit((unsigned char)s[p + 1]) || ((s[p + 1] == '-' || s[p + 1] == '+') && p + 2 < s.size() && isdigit((unsigned char)s[p + 2])))) {
                p += 2;
                while (p < s.size() && isdigit((unsigned char)s[p])) ++p;
            }
            return atof(s.substr(a, p - a).c_str());
        }
        if (p < s.size() && isalpha((unsigned char)s[p])) {
            size_t a = p;
            while (p < s.size() && isalnum((unsigned char)s[p])) ++p;
            std::string name = s.substr(a, p - a);
            for (char& c : name) c = (char)tolower((unsigned char)c);
            if (name == "pi") return M_PI;
            if (name == "e") return M_E;
            if (name == "ans") return ans;
            if (!eat('(')) {
                if (err.empty()) err = "Unknown name: " + name;
                return 0;
            }
            double x = expr();
            if (!eat(')') && err.empty()) err = "Missing )";
            double k = deg ? M_PI / 180 : 1;
            if (name == "sin") return std::sin(x * k);
            if (name == "cos") return std::cos(x * k);
            if (name == "tan") return std::tan(x * k);
            if (name == "asin") return std::asin(x) / k;
            if (name == "acos") return std::acos(x) / k;
            if (name == "atan") return std::atan(x) / k;
            if (name == "ln") return std::log(x);
            if (name == "log") return std::log10(x);
            if (name == "sqrt") return std::sqrt(x);
            if (name == "exp") return std::exp(x);
            if (name == "abs") return std::fabs(x);
            if (name == "int") return std::trunc(x);
            if (name == "fact") return fact(x);
            if (err.empty()) err = "Unknown function: " + name;
            return 0;
        }
        if (err.empty()) err = p < s.size() ? std::string("Unexpected ") + s[p] : "Incomplete expression";
        return 0;
    }
};
}  // namespace

double eval(const std::string& e, bool degrees, double ans, std::string& err) {
    Parser P(e, degrees, ans);
    double v = P.expr();
    P.ws();
    if (P.err.empty() && P.p < e.size()) P.err = std::string("Unexpected ") + e[P.p];
    if (P.err.empty() && !std::isfinite(v)) P.err = "Not a number";
    err = P.err;
    return v;
}

std::string fmt(double v, int digits) {
    if (!std::isfinite(v)) return "Error";
    if (v == 0) return "0";
    double a = std::fabs(v);
    char b[64];
    if (a >= 1e12 || a < 1e-9) snprintf(b, sizeof b, "%.*e", digits - 4, v);
    else {
        int intDigits = a < 1 ? 1 : (int)std::floor(std::log10(a)) + 1;
        snprintf(b, sizeof b, "%.*f", std::max(0, digits - intDigits), v);
        std::string s = b;
        if (s.find('.') != std::string::npos) {
            while (s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
        }
        if (s == "-0") s = "0";
        return s;
    }
    return b;
}

std::string commas(unsigned long long v) {
    std::string s = std::to_string(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ",");
    return s;
}

}  // namespace pct
