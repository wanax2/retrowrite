// pct.h - the arithmetic of PC Tools Desktop's calculators (no UI, no Windows): the financial
// calculator's time-value-of-money (any one of N, I%, PV, PMT, FV from the other four), the
// programmer's calculator (hex / decimal / octal / binary, 32-bit integer arithmetic and bit
// operations) and the scientific calculator's expression evaluator. The algebraic calculator is
// prod::Calc (apps/prod/core) with its paper tape. tests/test_pct.cpp tests this.
#pragma once
#include <cstdint>
#include <string>

namespace pct {

// ---------------------------------------------------------------- financial
// payments at the end of each period; i is the rate per period in percent. The convention is
// the calculator's: money paid out is negative (a loan: PV +, PMT -).
enum TvmVar { TV_N = 0, TV_I, TV_PV, TV_PMT, TV_FV };
struct Tvm {
    double n = 0, i = 0, pv = 0, pmt = 0, fv = 0;
    // computes `which` from the others; false if it cannot be done (no solution, bad input)
    bool solve(int which);
    double get(int which) const;
    void set(int which, double v);
};
// amortization: the interest and principal of payment k (1-based) of a loan
void amortize(double pv, double ratePct, double pmt, int k, double& interest, double& principal, double& balance);

// ---------------------------------------------------------------- programmer's
class Prog {
public:
    int base = 10;            // 16, 10, 8, 2
    // keys: digits 0-9 A-F (in the base), + - * / % (mod), & | ^ (and, or, xor), ~ (not),
    // < > (shift left / right), = or Enter, # (clear), @ (clear entry), \b (backspace), _ (negate)
    // (C, E and B are hex digits)
    void key(char k);
    std::string display() const;              // in the current base
    std::string in(int b) const;              // the value shown in another base
    int64_t value() const { return entering ? cur : acc; }
    bool error() const { return err; }
private:
    int64_t acc = 0, cur = 0;
    char op = 0;
    bool entering = false, err = false;
    void apply();
};
std::string toBase(int64_t v, int base);      // 32-bit two's complement for negatives in 16 / 8 / 2

// ---------------------------------------------------------------- scientific
// "2*sin(30)+sqrt(16)^2": + - * / ^ ( ), unary -, pi, e, sin cos tan asin acos atan (degrees
// or radians), ln log sqrt exp abs int fact; "ans" is the last result
double eval(const std::string& expr, bool degrees, double ans, std::string& err);
std::string fmt(double v, int digits = 12);   // a calculator's display: no trailing zeros

std::string commas(unsigned long long v);     // 1,234,567

}  // namespace pct
