// sheet.cpp - the spreadsheet model: addresses, formats, formula parser and printer, cells.
// Evaluation and @functions are in sheetcalc.cpp, commands in sheetops.cpp, files in wk1.cpp.
#include "sheet.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sheet {

// ================================================================ text helpers
int utf8Len(const std::string& s) {
    int n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}
static size_t utf8Off(const std::string& s, int chars) {
    size_t i = 0;
    while (i < s.size() && chars > 0) {
        ++i;
        while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) ++i;
        --chars;
    }
    return i;
}
std::string utf8Sub(const std::string& s, int from, int n) {
    if (from < 0) from = 0;
    size_t a = utf8Off(s, from);
    if (n < 0) return s.substr(a);
    size_t b = a + utf8Off(s.substr(a), n);
    return s.substr(a, b - a);
}

static const char32_t kCp437[128] = {
    0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5,
    0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x20A7, 0x192,
    0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0x2310, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x3B1, 0xDF, 0x393, 0x3C0, 0x3A3, 0x3C3, 0xB5, 0x3C4, 0x3A6, 0x398, 0x3A9, 0x3B4, 0x221E, 0x3C6, 0x3B5, 0x2229,
    0x2261, 0xB1, 0x2265, 0x2264, 0x2320, 0x2321, 0xF7, 0x2248, 0xB0, 0x2219, 0xB7, 0x221A, 0x207F, 0xB2, 0x25A0, 0xA0};

static void putUtf8(std::string& o, char32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
}
std::string cp437ToUtf8(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c < 0x80) o += (char)c;
        else putUtf8(o, kCp437[c - 0x80]);
    }
    return o;
}
std::string utf8ToCp437(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        char32_t u;
        int n = 1;
        if (c < 0x80) u = c;
        else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { u = (c & 31) << 6 | (s[i + 1] & 63); n = 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { u = (c & 15) << 12 | (s[i + 1] & 63) << 6 | (s[i + 2] & 63); n = 3; }
        else if (i + 3 < s.size()) { u = (c & 7) << 18 | (s[i + 1] & 63) << 12 | (s[i + 2] & 63) << 6 | (s[i + 3] & 63); n = 4; }
        else u = '?';
        i += n;
        if (u < 0x80) { o += (char)u; continue; }
        char m = '?';
        for (int k = 0; k < 128; ++k)
            if (kCp437[k] == u) { m = (char)(0x80 + k); break; }
        o += m;
    }
    return o;
}

static std::string upperA(std::string s) {
    for (auto& c : s)
        if (c >= 'a' && c <= 'z') c -= 32;
    return s;
}

// ================================================================ addresses
Range::Range(int a, int b, int c, int d) {
    c1 = std::min(a, c);
    c2 = std::max(a, c);
    r1 = std::min(b, d);
    r2 = std::max(b, d);
}

std::string colName(int c) {
    std::string s;
    if (c >= 26) s += (char)('A' + c / 26 - 1);
    s += (char)('A' + c % 26);
    return s;
}
std::string cellName(int c, int r, bool absC, bool absR) {
    return (absC ? "$" : "") + colName(c) + (absR ? "$" : "") + std::to_string(r + 1);
}
std::string rangeName(const Range& r) {
    std::string a = cellName(r.c1, r.r1);
    if (r.c1 == r.c2 && r.r1 == r.r2) return a;
    return a + ".." + cellName(r.c2, r.r2);
}

bool parseRef(const std::string& s, size_t& pos, Ref& out) {
    size_t i = pos;
    Ref r;
    if (i < s.size() && s[i] == '$') { r.absC = true; ++i; }
    int letters = 0, col = 0;
    while (i < s.size() && std::isalpha((unsigned char)s[i]) && letters < 3) {
        col = col * 26 + (std::toupper((unsigned char)s[i]) - 'A' + 1);
        ++i;
        ++letters;
    }
    if (letters == 0 || letters > 2) return false;
    col -= 1;
    if (col >= MAXCOL) return false;
    if (i < s.size() && s[i] == '$') { r.absR = true; ++i; }
    if (i >= s.size() || !std::isdigit((unsigned char)s[i])) return false;
    long row = 0;
    int digits = 0;
    while (i < s.size() && std::isdigit((unsigned char)s[i])) {
        row = row * 10 + (s[i] - '0');
        ++i;
        if (++digits > 5) return false;
    }
    if (row < 1 || row > MAXROW) return false;
    if (i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '_')) return false;  // part of a longer name
    r.col = col;
    r.row = (int)row - 1;
    out = r;
    pos = i;
    return true;
}

bool parseRange(const std::string& s0, Range& out) {
    std::string s;
    for (char c : s0)
        if (c != ' ') s += c;
    size_t p = 0;
    Ref a, b;
    if (!parseRef(s, p, a)) return false;
    b = a;
    if (p < s.size()) {
        if (s[p] != '.') return false;
        while (p < s.size() && s[p] == '.') ++p;
        if (!parseRef(s, p, b)) return false;
    }
    if (p != s.size()) return false;
    out = Range(a.col, a.row, b.col, b.row);
    return true;
}

// ================================================================ formats
std::string formatTag(uint8_t f) {
    f &= 0x7F;
    int t = f & 0x70, d = f & 15;
    char b[16];
    switch (t) {
        case F_FIXED: std::snprintf(b, sizeof b, "(F%d)", d); return b;
        case F_SCI: std::snprintf(b, sizeof b, "(S%d)", d); return b;
        case F_CURRENCY: std::snprintf(b, sizeof b, "(C%d)", d); return b;
        case F_PERCENT: std::snprintf(b, sizeof b, "(P%d)", d); return b;
        case F_COMMA: std::snprintf(b, sizeof b, "(,%d)", d); return b;
        default: break;
    }
    switch (f) {
        case F_PLUSMINUS: return "(+)";
        case F_GENERAL: return "(G)";
        case F_D1: return "(D1)";
        case F_D2: return "(D2)";
        case F_D3: return "(D3)";
        case F_D4: return "(D4)";
        case F_D5: return "(D5)";
        case F_D6: return "(D6)";
        case F_D7: return "(D7)";
        case F_D8: return "(D8)";
        case F_D9: return "(D9)";
        case F_TEXT: return "(T)";
        case F_HIDDEN: return "(H)";
        default: return "";
    }
}

static long long daysFromCivil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
static void civilFromDays(long long z, int& y, int& m, int& d) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp < 10 ? mp + 3 : mp - 9);
    y = (int)(yy + (m <= 2));
}
// 1-2-3 counts 29-Feb-1900 (serial 60), a day that never was
double dateSerial(int y, int m, int d) {
    // normalise month overflow
    y += (m - 1) / 12;
    m = (m - 1) % 12 + 1;
    if (m <= 0) { m += 12; --y; }
    if (y == 1900 && m == 2 && d == 29) return 60;
    long long days = daysFromCivil(y, m, 1) + (d - 1) - daysFromCivil(1899, 12, 31);
    if (days >= 60) ++days;
    return (double)days;
}
void serialToDate(double s, int& y, int& m, int& d) {
    long long n = (long long)std::floor(s);
    if (n == 60) { y = 1900; m = 2; d = 29; return; }
    if (n > 60) --n;
    civilFromDays(daysFromCivil(1899, 12, 31) + n, y, m, d);
}

static const char* kMon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static std::string commas(const std::string& digits) {  // "1234567" -> "1,234,567"
    std::string o;
    int n = (int)digits.size();
    for (int i = 0; i < n; ++i) {
        o += digits[i];
        if ((n - i - 1) % 3 == 0 && i < n - 1) o += ',';
    }
    return o;
}
static std::string fixedStr(double v, int dec, bool withCommas) {  // |v|
    char b[400];
    std::snprintf(b, sizeof b, "%.*f", dec, std::fabs(v));
    std::string s = b;
    if (!withCommas) return s;
    size_t dot = s.find('.');
    std::string ip = s.substr(0, dot), fp = dot == std::string::npos ? "" : s.substr(dot);
    return commas(ip) + fp;
}
static std::string sciStr(double v, int dec) {
    if (v == 0) {
        std::string s = "0";
        if (dec) s += "." + std::string(dec, '0');
        return s + "E+00";
    }
    int e = (int)std::floor(std::log10(std::fabs(v)));
    double m = v / std::pow(10.0, e);
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", dec, m);
    if (std::fabs(std::atof(b)) >= 10) {  // rounding carried: 9.99 -> 10.0
        ++e;
        m = v / std::pow(10.0, e);
        std::snprintf(b, sizeof b, "%.*f", dec, m);
    }
    char x[16];
    std::snprintf(x, sizeof x, "E%c%02d", e < 0 ? '-' : '+', std::abs(e));
    return std::string(b) + x;
}
// General: as many digits as fit, then scientific
static std::string generalStr(double v, int room) {
    if (room < 1) room = 1;
    if (v == 0) return "0";
    double a = std::fabs(v);
    if (a < 1e15) {
        int ip = a < 1 ? 1 : (int)std::floor(std::log10(a)) + 1;
        int maxDec = std::max(0, std::min(15 - (a < 1 ? 0 : ip), room));
        for (int dec = maxDec; dec >= 0; --dec) {
            char b[400];
            std::snprintf(b, sizeof b, "%.*f", dec, v);
            std::string s = b;
            if (s.find('.') != std::string::npos) {
                while (s.back() == '0') s.pop_back();
                if (s.back() == '.') s.pop_back();
            }
            if (s == "0" || s == "-0") break;  // all the digits gone: scientific instead
            if ((int)s.size() <= room) return s;
        }
    }
    for (int dec = std::max(0, std::min(14, room - 6 - (v < 0 ? 1 : 0))); dec >= 0; --dec) {
        std::string s = (v < 0 ? "-" : "") + sciStr(a, dec);
        if ((int)s.size() <= room) return s;
    }
    return std::string(room, '*');
}

std::string formatNumber(double v, uint8_t fmt, int width, bool* fits) {
    if (fits) *fits = true;
    fmt &= 0x7F;
    int t = fmt & 0x70, d = fmt & 15;
    bool neg = v < 0;
    std::string core;
    bool paren = false;
    if (!std::isfinite(v)) core = "ERR";
    else if (t != F_SPECIAL) {
        // round first so -0.001 in F2 is "0.00" not "-0.00"
        double rv = std::round(v * std::pow(10.0, t == F_PERCENT ? d + 2 : d)) / std::pow(10.0, t == F_PERCENT ? d + 2 : d);
        if (rv == 0) neg = false;
        switch (t) {
            case F_FIXED: core = (neg ? "-" : "") + fixedStr(v, d, false); break;
            case F_SCI: core = (neg ? "-" : "") + sciStr(std::fabs(v), d); neg = v < 0; break;
            case F_CURRENCY: core = (neg ? "(" : "") + std::string("$") + fixedStr(v, d, true); paren = neg; break;
            case F_COMMA: core = (neg ? "(" : "") + fixedStr(v, d, true); paren = neg; break;
            case F_PERCENT: core = (neg ? "-" : "") + fixedStr(v * 100, d, false) + "%"; break;
            default: core = generalStr(v, width - 1); break;
        }
    } else {
        int y, m, dd;
        switch (fmt) {
            case F_PLUSMINUS: {
                int n = (int)std::fabs(std::trunc(v));
                if (n > width - 1) { core = std::string(width, '*'); if (fits) *fits = false; return core; }
                core = n == 0 ? "." : std::string(n, v < 0 ? '-' : '+');
                break;
            }
            case F_D1: case F_D2: case F_D3: case F_D4: case F_D5: {
                if (v < 1 || v > 73050) { core = "*"; break; }  // 1-2-3 dates run to 31-Dec-2099
                serialToDate(v, y, m, dd);
                char b[32];
                if (fmt == F_D1) std::snprintf(b, sizeof b, "%02d-%s-%02d", dd, kMon[m - 1], y % 100);
                else if (fmt == F_D2) std::snprintf(b, sizeof b, "%02d-%s", dd, kMon[m - 1]);
                else if (fmt == F_D3) std::snprintf(b, sizeof b, "%s-%02d", kMon[m - 1], y % 100);
                else if (fmt == F_D4) std::snprintf(b, sizeof b, "%02d/%02d/%02d", m, dd, y % 100);
                else std::snprintf(b, sizeof b, "%02d/%02d", m, dd);
                core = b;
                break;
            }
            case F_D6: case F_D7: case F_D8: case F_D9: {
                double fr = v - std::floor(v);
                long secs = (long)std::round(fr * 86400) % 86400;
                int h = (int)(secs / 3600), mi = (int)(secs / 60 % 60), s = (int)(secs % 60);
                char b[32];
                int h12 = h % 12 == 0 ? 12 : h % 12;
                const char* ap = h < 12 ? "AM" : "PM";
                if (fmt == F_D6) std::snprintf(b, sizeof b, "%02d:%02d:%02d %s", h12, mi, s, ap);
                else if (fmt == F_D7) std::snprintf(b, sizeof b, "%02d:%02d %s", h12, mi, ap);
                else if (fmt == F_D8) std::snprintf(b, sizeof b, "%02d:%02d:%02d", h, mi, s);
                else std::snprintf(b, sizeof b, "%02d:%02d", h, mi);
                core = b;
                break;
            }
            case F_HIDDEN: return std::string(width, ' ');
            default: core = generalStr(v, width - 1); break;
        }
    }
    std::string s = core + (paren ? ")" : " ");
    if (utf8Len(s) > width) {
        if (fits) *fits = false;
        return std::string(width, '*');
    }
    return std::string(width - utf8Len(s), ' ') + s;
}

// ================================================================ functions
const std::vector<FuncInfo>& functions() {
    static const std::vector<FuncInfo> v = {
        {"NA", 0, 0, 0x1F, false}, {"ERR", 0, 0, 0x20, false}, {"ABS", 1, 1, 0x21, false},
        {"INT", 1, 1, 0x22, false}, {"SQRT", 1, 1, 0x23, false}, {"LOG", 1, 1, 0x24, false},
        {"LN", 1, 1, 0x25, false}, {"PI", 0, 0, 0x26, false}, {"SIN", 1, 1, 0x27, false},
        {"COS", 1, 1, 0x28, false}, {"TAN", 1, 1, 0x29, false}, {"ATAN2", 2, 2, 0x2A, false},
        {"ATAN", 1, 1, 0x2B, false}, {"ASIN", 1, 1, 0x2C, false}, {"ACOS", 1, 1, 0x2D, false},
        {"EXP", 1, 1, 0x2E, false}, {"MOD", 2, 2, 0x2F, false}, {"CHOOSE", 2, -1, 0x30, true},
        {"ISNA", 1, 1, 0x31, false}, {"ISERR", 1, 1, 0x32, false}, {"FALSE", 0, 0, 0x33, false},
        {"TRUE", 0, 0, 0x34, false}, {"RAND", 0, 0, 0x35, false}, {"DATE", 3, 3, 0x36, false},
        {"NOW", 0, 0, 0x37, false}, {"PMT", 3, 3, 0x38, false}, {"PV", 3, 3, 0x39, false},
        {"FV", 3, 3, 0x3A, false}, {"IF", 3, 3, 0x3B, false}, {"DAY", 1, 1, 0x3C, false},
        {"MONTH", 1, 1, 0x3D, false}, {"YEAR", 1, 1, 0x3E, false}, {"ROUND", 2, 2, 0x3F, false},
        {"TIME", 3, 3, 0x40, false}, {"HOUR", 1, 1, 0x41, false}, {"MINUTE", 1, 1, 0x42, false},
        {"SECOND", 1, 1, 0x43, false}, {"ISNUMBER", 1, 1, 0x44, false}, {"ISSTRING", 1, 1, 0x45, false},
        {"LENGTH", 1, 1, 0x46, false}, {"VALUE", 1, 1, 0x47, false}, {"STRING", 2, 2, 0x48, false},
        {"MID", 3, 3, 0x49, false}, {"CHAR", 1, 1, 0x4A, false}, {"CODE", 1, 1, 0x4B, false},
        {"FIND", 3, 3, 0x4C, false}, {"DATEVALUE", 1, 1, 0x4D, false}, {"TIMEVALUE", 1, 1, 0x4E, false},
        {"CELLPOINTER", 1, 1, 0x4F, false}, {"SUM", 1, -1, 0x50, true}, {"AVG", 1, -1, 0x51, true},
        {"COUNT", 1, -1, 0x52, true}, {"MIN", 1, -1, 0x53, true}, {"MAX", 1, -1, 0x54, true},
        {"VLOOKUP", 3, 3, 0x55, false}, {"NPV", 2, 2, 0x56, false}, {"VAR", 1, -1, 0x57, true},
        {"STD", 1, -1, 0x58, true}, {"IRR", 2, 2, 0x59, false}, {"HLOOKUP", 3, 3, 0x5A, false},
        {"DSUM", 3, 3, 0x5B, false}, {"DAVG", 3, 3, 0x5C, false}, {"DCOUNT", 3, 3, 0x5D, false},
        {"DMIN", 3, 3, 0x5E, false}, {"DMAX", 3, 3, 0x5F, false}, {"DVAR", 3, 3, 0x60, false},
        {"DSTD", 3, 3, 0x61, false}, {"INDEX", 3, 3, 0x62, false}, {"COLS", 1, 1, 0x63, false},
        {"ROWS", 1, 1, 0x64, false}, {"REPEAT", 2, 2, 0x65, false}, {"UPPER", 1, 1, 0x66, false},
        {"LOWER", 1, 1, 0x67, false}, {"LEFT", 2, 2, 0x68, false}, {"RIGHT", 2, 2, 0x69, false},
        {"REPLACE", 4, 4, 0x6A, false}, {"PROPER", 1, 1, 0x6B, false}, {"CELL", 2, 2, 0x6C, false},
        {"TRIM", 1, 1, 0x6D, false}, {"CLEAN", 1, 1, 0x6E, false}, {"S", 1, 1, 0x6F, false},
        {"N", 1, 1, 0x70, false}, {"EXACT", 2, 2, 0x71, false},
        {"RATE", 3, 3, 0x74, false}, {"TERM", 3, 3, 0x75, false}, {"CTERM", 3, 3, 0x76, false},
        {"SLN", 3, 3, 0x77, false}, {"SYD", 4, 4, 0x78, false}, {"DDB", 4, 4, 0x79, false},
        {"TODAY", 0, 0, 0x37, false},  // the Release 1A name of @NOW
    };
    return v;
}
int findFunction(const std::string& n) {
    const auto& f = functions();
    for (int i = 0; i < (int)f.size(); ++i)
        if (n == f[i].name) return i;
    if (n == "CHR") return findFunction("CHAR");
    if (n == "ASCII") return findFunction("CODE");
    if (n == "STREQ") return findFunction("EXACT");
    return -1;
}

// ================================================================ parser
namespace {
struct Parser {
    const Sheet& sh;
    const std::string& s;
    size_t p = 0;
    std::string err;
    Parser(const Sheet& a, const std::string& b) : sh(a), s(b) {}

    void ws() {
        while (p < s.size() && s[p] == ' ') ++p;
    }
    bool eat(const char* t) {
        ws();
        size_t n = std::strlen(t);
        if (s.size() - p >= n) {
            bool ok = true;
            for (size_t i = 0; i < n; ++i)
                if (std::toupper((unsigned char)s[p + i]) != t[i]) ok = false;
            if (ok) { p += n; return true; }
        }
        return false;
    }
    NodeP fail(const char* m) {
        if (err.empty()) err = m;
        return nullptr;
    }
    static NodeP mk(NodeOp op) {
        auto n = std::make_shared<Node>();
        n->op = op;
        return n;
    }
    static NodeP mk2(NodeOp op, NodeP a, NodeP b) {
        auto n = mk(op);
        n->kids = {a, b};
        return n;
    }

    // precedence: ^ 7; unary -+ 6; * / 5; + - 4; = <> < > <= >= 3; #NOT# 2; #AND# #OR# & 1
    int binop(NodeOp& op, size_t& len) {
        ws();
        if (p >= s.size()) return -1;
        char c = s[p];
        auto two = [&](const char* t) { return s.compare(p, std::strlen(t), t) == 0; };
        len = 1;
        switch (c) {
            case '^': op = N_POW; return 7;
            case '*': op = N_MUL; return 5;
            case '/': op = N_DIV; return 5;
            case '+': op = N_ADD; return 4;
            case '-': op = N_SUB; return 4;
            case '&': op = N_CAT; return 1;
            case '=': op = N_EQ; return 3;
            case '<':
                if (two("<>")) { op = N_NE; len = 2; return 3; }
                if (two("<=")) { op = N_LE; len = 2; return 3; }
                op = N_LT; return 3;
            case '>':
                if (two(">=")) { op = N_GE; len = 2; return 3; }
                op = N_GT; return 3;
            case '#': {
                std::string w = upperA(s.substr(p, 5));
                if (w == "#AND#") { op = N_AND; len = 5; return 1; }
                if (w.substr(0, 4) == "#OR#") { op = N_OR; len = 4; return 1; }
                return -1;
            }
            default: return -1;
        }
    }

    NodeP expr(int minPrec) {
        NodeP lhs = unary();
        if (!lhs) return nullptr;
        for (;;) {
            NodeOp op;
            size_t len;
            int pr = binop(op, len);
            if (pr < 0 || pr < minPrec) break;
            p += len;
            NodeP rhs = expr(pr + 1);
            if (!rhs) return nullptr;
            lhs = mk2(op, lhs, rhs);
        }
        return lhs;
    }
    NodeP unary() {
        ws();
        if (p < s.size() && (s[p] == '-' || s[p] == '+')) {
            NodeOp op = s[p] == '-' ? N_NEG : N_POS;
            ++p;
            NodeP a = expr(6);
            if (!a) return nullptr;
            auto n = mk(op);
            n->kids = {a};
            return n;
        }
        if (eat("#NOT#")) {
            NodeP a = expr(2);
            if (!a) return nullptr;
            auto n = mk(N_NOT);
            n->kids = {a};
            return n;
        }
        return primary();
    }
    NodeP number() {
        size_t a = p;
        while (p < s.size() && std::isdigit((unsigned char)s[p])) ++p;
        if (p < s.size() && s[p] == '.' && !(p + 1 < s.size() && s[p + 1] == '.')) {
            ++p;
            while (p < s.size() && std::isdigit((unsigned char)s[p])) ++p;
        }
        if (p == a || (p == a + 1 && s[a] == '.')) return fail("Bad number");
        if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
            size_t q = p + 1;
            if (q < s.size() && (s[q] == '+' || s[q] == '-')) ++q;
            if (q < s.size() && std::isdigit((unsigned char)s[q])) {
                p = q;
                while (p < s.size() && std::isdigit((unsigned char)s[p])) ++p;
            }
        }
        auto n = mk(N_NUM);
        n->num = std::strtod(s.substr(a, p - a).c_str(), nullptr);
        if (p < s.size() && s[p] == '%') {
            ++p;
            n->num /= 100;
        }
        return n;
    }
    NodeP primary() {
        ws();
        if (p >= s.size()) return fail("Incomplete formula");
        char c = s[p];
        if (std::isdigit((unsigned char)c) || (c == '.' && p + 1 < s.size() && std::isdigit((unsigned char)s[p + 1])))
            return number();
        if (c == '"') {
            ++p;
            std::string t;
            while (p < s.size() && s[p] != '"') t += s[p++];
            if (p >= s.size()) return fail("Missing closing quote");
            ++p;
            auto n = mk(N_STR);
            n->str = t;
            return n;
        }
        if (c == '(') {
            ++p;
            NodeP a = expr(0);
            if (!a) return nullptr;
            if (!eat(")")) return fail("Missing )");
            auto n = mk(N_PAREN);
            n->kids = {a};
            return n;
        }
        if (c == '@') {
            ++p;
            size_t a = p;
            while (p < s.size() && (std::isalnum((unsigned char)s[p]) || s[p] == '_')) ++p;
            std::string name = upperA(s.substr(a, p - a));
            int f = findFunction(name);
            if (f < 0) return fail("Unknown @function");
            const FuncInfo& fi = functions()[f];
            auto n = mk(N_FUNC);
            n->fn = f;
            ws();
            if (p < s.size() && s[p] == '(') {
                ++p;
                ws();
                if (p < s.size() && s[p] == ')') ++p;
                else
                    for (;;) {
                        NodeP arg = expr(0);
                        if (!arg) return nullptr;
                        n->kids.push_back(arg);
                        if (eat(",") || eat(";")) continue;
                        if (eat(")")) break;
                        return fail("Missing ) or ,");
                    }
            }
            int na = (int)n->kids.size();
            if (na < fi.minArgs || (fi.maxArgs >= 0 && na > fi.maxArgs)) return fail("Wrong number of arguments");
            return n;
        }
        if (c == '$' || std::isalpha((unsigned char)c)) {
            Ref a;
            size_t q = p;
            if (parseRef(s, q, a)) {
                p = q;
                if (p < s.size() && s[p] == '.') {
                    while (p < s.size() && s[p] == '.') ++p;
                    Ref b;
                    if (!parseRef(s, p, b)) return fail("Bad range");
                    auto n = mk(N_RANGE);
                    n->a = a;
                    n->b = b;
                    return n;
                }
                auto n = mk(N_REF);
                n->a = a;
                return n;
            }
            size_t b = p;
            while (p < s.size() && (std::isalnum((unsigned char)s[p]) || s[p] == '_')) ++p;
            std::string name = upperA(s.substr(b, p - b));
            if (sh.findName(name) < 0) return fail("Unknown range name");
            auto n = mk(N_NAME);
            n->str = name;
            return n;
        }
        return fail("Syntax error");
    }
};
}  // namespace

NodeP Sheet::parse(const std::string& src, std::string& err) const {
    Parser ps(*this, src);
    NodeP n = ps.expr(0);
    ps.ws();
    if (n && ps.p != src.size()) {
        n = nullptr;
        ps.err = "Syntax error";
    }
    err = ps.err;
    return n;
}

static std::string numText(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.15g", v);
    std::string s = b;
    size_t e = s.find('e');
    if (e != std::string::npos) {  // 1e+20 -> 1E+20, 1e-05 -> 1E-05
        s[e] = 'E';
    }
    return s;
}
static std::string refText(const Ref& r) {
    if (r.bad) return "ERR";
    return cellName(r.col, r.row, r.absC, r.absR);
}

static std::string ftext(const Sheet& sh, const Node& n) {
    static const char* ops[] = {"", "", "", "", "", "-", "+", "#NOT#", "", "+", "-", "*", "/", "^", "&",
                                "=", "<>", "<", ">", "<=", ">=", "#AND#", "#OR#", ""};
    switch (n.op) {
        case N_NUM: return numText(n.num);
        case N_STR: return "\"" + n.str + "\"";
        case N_REF: return refText(n.a);
        case N_RANGE: return refText(n.a) + ".." + refText(n.b);
        case N_NAME: return n.str;
        case N_NEG: case N_POS: case N_NOT: return ops[n.op] + ftext(sh, *n.kids[0]);
        case N_PAREN: return "(" + ftext(sh, *n.kids[0]) + ")";
        case N_FUNC: {
            std::string o = "@" + std::string(functions()[n.fn].name);
            if (n.kids.empty() && functions()[n.fn].minArgs == 0) return o;
            o += "(";
            for (size_t i = 0; i < n.kids.size(); ++i) o += (i ? "," : "") + ftext(sh, *n.kids[i]);
            return o + ")";
        }
        default: return ftext(sh, *n.kids[0]) + ops[n.op] + ftext(sh, *n.kids[1]);
    }
}
std::string Sheet::formulaText(const Node& n) const {
    std::string t = ftext(*this, n);
    if (!t.empty() && (std::isalpha((unsigned char)t[0]) || t[0] == '$')) t = "+" + t;
    return t;
}

// ================================================================ the sheet
Sheet::Sheet() {
    width.assign(MAXCOL, 0);
    hidden.assign(MAXCOL, false);
}

const Cell* Sheet::get(int c, int r) const {
    auto it = cells.find(key(c, r));
    return it == cells.end() ? nullptr : &it->second;
}
Cell* Sheet::getMut(int c, int r) {
    auto it = cells.find(key(c, r));
    return it == cells.end() ? nullptr : &it->second;
}
Cell& Sheet::at(int c, int r) { return cells[key(c, r)]; }
void Sheet::erase(int c, int r) {
    auto it = cells.find(key(c, r));
    if (it == cells.end()) return;
    Cell& cl = it->second;
    if (cl.fmt == (F_DEFAULT | F_PROT)) {
        cells.erase(it);
        return;
    }
    uint8_t f = cl.fmt;
    cl = Cell{};
    cl.fmt = f;
}
int Sheet::colWidth(int c) const {
    if (c < 0 || c >= MAXCOL) return 0;
    if (hidden[c]) return 0;
    return width[c] ? width[c] : globalWidth;
}
void Sheet::setWidth(int c, int w) {
    if (c >= 0 && c < MAXCOL) width[c] = w;
}
Range Sheet::extent() const {
    if (cells.empty()) return Range(0, 0, 0, 0);
    int c2 = 0, r2 = 0;
    for (const auto& kv : cells) {
        if (kv.second.kind == C_EMPTY) continue;
        c2 = std::max(c2, (int)(kv.first >> 16));
        r2 = std::max(r2, (int)(kv.first & 0xFFFF));
    }
    return Range(0, 0, c2, r2);
}

int Sheet::findName(const std::string& n) const {
    std::string u = upperA(n);
    for (int i = 0; i < (int)names.size(); ++i)
        if (names[i].name == u) return i;
    return -1;
}
bool Sheet::rangeOf(const std::string& t, Range& r) const {
    if (parseRange(t, r)) return true;
    int i = findName(t);
    if (i < 0) return false;
    r = names[i].r;
    return true;
}

uint8_t Sheet::effFmt(const Cell& cl) const {
    uint8_t f = cl.fmt & 0x7F;
    return f == F_DEFAULT ? globalFmt : f;
}

bool Sheet::enter(int c, int r, const std::string& typed, std::string& err) {
    err.clear();
    if (typed.empty()) return true;
    char f = typed[0];
    bool value = std::isdigit((unsigned char)f) || std::strchr("+-.(@#$", f);
    Cell& cl = at(c, r);
    uint8_t fmt = cl.fmt;
    if (!value) {
        cl = Cell{};
        cl.fmt = fmt;
        cl.kind = C_LABEL;
        if (std::strchr("'\"^\\|", f)) {
            cl.prefix = f;
            cl.text = typed.substr(1);
        } else {
            cl.prefix = labelPrefix;
            cl.text = typed;
        }
        changed();
        return true;
    }
    NodeP n = parse(typed, err);
    if (!n) {
        if (cl.kind == C_EMPTY && cl.fmt == (F_DEFAULT | F_PROT)) cells.erase(key(c, r));
        return false;
    }
    cl = Cell{};
    cl.fmt = fmt;
    if (n->op == N_NUM) {
        cl.kind = C_NUM;
        cl.num = n->num;
    } else if (n->op == N_NEG && n->kids[0]->op == N_NUM) {
        cl.kind = C_NUM;
        cl.num = -n->kids[0]->num;
    } else {
        cl.kind = C_FORMULA;
        cl.expr = n;
    }
    changed();
    return true;
}

std::string Sheet::contents(int c, int r) const {
    const Cell* cl = get(c, r);
    if (!cl) return "";
    switch (cl->kind) {
        case C_NUM: return numText(cl->num);
        case C_LABEL: return std::string(1, cl->prefix) + cl->text;
        case C_FORMULA: return formulaText(*cl->expr);
        default: return "";
    }
}

Value Sheet::value(int c, int r) const {
    const Cell* cl = get(c, r);
    if (!cl) return Value{};
    switch (cl->kind) {
        case C_NUM: return Value::num(cl->num);
        case C_LABEL: return Value::str(cl->text);
        case C_FORMULA: return cl->val;
        default: return Value{};
    }
}

std::string Sheet::display(int c, int r, int w, int* align) const {
    if (align) *align = 1;
    const Cell* cl = get(c, r);
    if (!cl || cl->kind == C_EMPTY || w <= 0) return std::string(std::max(0, w), ' ');
    uint8_t f = effFmt(*cl);
    if (f == F_HIDDEN) return std::string(w, ' ');
    if (cl->kind == C_LABEL) {
        if (align) *align = cl->prefix == '"' ? 1 : cl->prefix == '^' ? 2 : cl->prefix == '\\' ? 3 : 0;
        if (cl->prefix == '|') return "";
        return cl->text;
    }
    if (cl->kind == C_FORMULA && f == F_TEXT) {
        if (align) *align = 0;
        return formulaText(*cl->expr);
    }
    Value v = cl->kind == C_NUM ? Value::num(cl->num) : cl->val;
    switch (v.t) {
        case V_STR:
            if (align) *align = 0;
            return v.s;
        case V_ERR: return std::string(std::max(0, w - 4), ' ') + std::string("ERR ").substr(0, w);
        case V_NA: return std::string(std::max(0, w - 3), ' ') + std::string("NA ").substr(0, w);
        case V_EMPTY: return std::string(w, ' ');
        default: break;
    }
    if (zeroBlank && v.n == 0) return std::string(w, ' ');
    return formatNumber(v.n, f == F_TEXT ? F_GENERAL : f, w, nullptr);
}

std::string Sheet::rowText(int r, int c1, int c2, std::vector<int>* colX) const {
    // widths first
    std::vector<int> cols, xs;
    int x = 0;
    for (int c = c1; c <= c2 && c < MAXCOL; ++c) {
        int w = colWidth(c);
        if (w <= 0) continue;
        cols.push_back(c);
        xs.push_back(x);
        x += w;
    }
    std::vector<char32_t> line(x, U' ');
    std::vector<bool> used(x, false);  // a cell's own area that holds something
    // decode utf8 into code points
    auto toU = [](const std::string& s) {
        std::u32string o;
        for (size_t i = 0; i < s.size();) {
            unsigned char ch = s[i];
            char32_t u;
            int n = 1;
            if (ch < 0x80) u = ch;
            else if ((ch & 0xE0) == 0xC0 && i + 1 < s.size()) { u = (ch & 31) << 6 | (s[i + 1] & 63); n = 2; }
            else if ((ch & 0xF0) == 0xE0 && i + 2 < s.size()) { u = (ch & 15) << 12 | (s[i + 1] & 63) << 6 | (s[i + 2] & 63); n = 3; }
            else if (i + 3 < s.size()) { u = (ch & 7) << 18 | (s[i + 1] & 63) << 12 | (s[i + 2] & 63) << 6 | (s[i + 3] & 63); n = 4; }
            else u = '?';
            o += u;
            i += n;
        }
        return o;
    };
    std::vector<std::u32string> texts(cols.size());
    std::vector<int> aligns(cols.size(), 1);
    std::vector<bool> filled(cols.size(), false);
    for (size_t i = 0; i < cols.size(); ++i) {
        const Cell* cl = get(cols[i], r);
        filled[i] = cl && cl->kind != C_EMPTY;
        if (filled[i]) texts[i] = toU(display(cols[i], r, colWidth(cols[i]), &aligns[i]));
    }
    for (size_t i = 0; i < cols.size(); ++i) {
        if (!filled[i]) continue;
        int w = colWidth(cols[i]), x0 = xs[i];
        const std::u32string& t = texts[i];
        int len = (int)t.size();
        int a = aligns[i];
        if (a == 3) {  // repeat
            for (int k = 0; k < w && len; ++k) line[x0 + k] = t[k % len];
            continue;
        }
        int start = x0;
        if (len < w) {
            if (a == 1) start = x0 + w - 1 - len;     // right, leaving the last column blank
            else if (a == 2) start = x0 + (w - len) / 2;
            if (start < x0) start = x0;
        }
        // how far may it run? into following empty cells
        int limit = x0 + w;
        if (len > w && a != 1) {
            for (size_t j = i + 1; j < cols.size() && !filled[j]; ++j) limit = xs[j] + colWidth(cols[j]);
        } else if (len > w && a == 1) {
            // a numeric-looking string too wide: just cut
        }
        for (int k = 0; k < len && start + k < limit; ++k) line[start + k] = t[k];
    }
    std::string o;
    for (char32_t ch : line) putUtf8(o, ch);
    if (colX) {  // by column - c1; -1 for a hidden column; the last entry is the total width
        colX->assign(c2 - c1 + 2, -1);
        for (size_t i = 0; i < cols.size(); ++i) (*colX)[cols[i] - c1] = xs[i];
        colX->back() = x;
    }
    (void)used;
    return o;
}

}  // namespace sheet
