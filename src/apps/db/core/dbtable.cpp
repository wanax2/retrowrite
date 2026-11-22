// dbtable.cpp - dBASE III PLUS files: .DBF tables, .DBT memo files, .NDX index files; the text
// screen (Console); dates and string helpers
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "xbase.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace xb {

// ================================================================ strings
std::string upperS(std::string s) {
    for (auto& c : s)
        if (c >= 'a' && c <= 'z') c -= 32;
    return s;
}
std::string trimR(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
    return s;
}
std::string trimL(std::string s) {
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return s.substr(i);
}
int u8len(const std::string& s) {
    int n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}
static size_t u8off(const std::string& s, int chars) {
    size_t i = 0;
    while (i < s.size() && chars > 0) {
        ++i;
        while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) ++i;
        --chars;
    }
    return i;
}
std::string u8sub(const std::string& s, int from, int n) {
    if (from < 0) from = 0;
    size_t a = u8off(s, from);
    if (n < 0) return s.substr(a);
    std::string rest = s.substr(a);
    return rest.substr(0, u8off(rest, n));
}
std::string padR(const std::string& s, int w) {
    int n = u8len(s);
    if (n >= w) return u8sub(s, 0, w);
    return s + std::string(w - n, ' ');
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
static void putU8(std::string& o, char32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
}
static char32_t nextU8(const std::string& s, size_t& i) {
    unsigned char c = s[i];
    char32_t u;
    int n = 1;
    if (c < 0x80) u = c;
    else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { u = (c & 31) << 6 | (s[i + 1] & 63); n = 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { u = (c & 15) << 12 | (s[i + 1] & 63) << 6 | (s[i + 2] & 63); n = 3; }
    else if (i + 3 < s.size()) { u = (c & 7) << 18 | (s[i + 1] & 63) << 12 | (s[i + 2] & 63) << 6 | (s[i + 3] & 63); n = 4; }
    else u = '?';
    i += n;
    return u;
}
std::string cp437ToUtf8(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c < 0x80) o += (char)c;
        else putU8(o, kCp437[c - 0x80]);
    }
    return o;
}
std::string utf8ToCp437(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        char32_t u = nextU8(s, i);
        if (u < 0x80) { o += (char)u; continue; }
        char m = '?';
        for (int k = 0; k < 128; ++k)
            if (kCp437[k] == u) { m = (char)(0x80 + k); break; }
        o += m;
    }
    return o;
}

// ================================================================ dates
double julian(int y, int m, int d) {
    if (m < 1 || m > 12 || d < 1 || d > 31 || y < 1) return 0;
    static const int md[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (d > md[m - 1] + (m == 2 && leap ? 1 : 0)) return 0;
    long a = (14 - m) / 12, yy = y + 4800 - a, mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}
void fromJulian(double jdd, int& y, int& m, int& d) {
    long jd = (long)jdd;
    if (jd <= 0) { y = m = d = 0; return; }
    long a = jd + 32044, b = (4 * a + 3) / 146097, c = a - 146097 * b / 4;
    long dd = (4 * c + 3) / 1461, e = c - 1461 * dd / 4, mm = (5 * e + 2) / 153;
    d = (int)(e - (153 * mm + 2) / 5 + 1);
    m = (int)(mm + 3 - 12 * (mm / 10));
    y = (int)(100 * b + dd - 4800 + mm / 10);
}
int dow(double jd) { return (int)(((long)jd + 1) % 7) + 1; }

// ================================================================ console
void Console::resize(int W, int H) {
    // keep what fits; the bottom rows stay at the bottom (the dot prompt lives there)
    std::vector<char32_t> och = ch;
    std::vector<uint8_t> oat = at;
    int ow = w, oh = h;
    w = W;
    h = H;
    ch.assign((size_t)w * h, U' ');
    at.assign((size_t)w * h, attr);
    int shift = std::max(0, oh - h);
    if (och.size() != (size_t)ow * oh) oh = 0;  // nothing yet
    for (int r = 0; r < std::min(oh, h); ++r)
        for (int c = 0; c < std::min(ow, w); ++c) {
            ch[(size_t)r * w + c] = och[(size_t)(r + shift) * ow + c];
            at[(size_t)r * w + c] = oat[(size_t)(r + shift) * ow + c];
        }
    row = std::max(0, row - shift);
    scrollBottom = std::min(scrollBottom, h - 1);
    row = std::min(row, h - 1);
    col = std::min(col, w - 1);
}
void Console::clear() {
    std::fill(ch.begin(), ch.end(), U' ');
    std::fill(at.begin(), at.end(), attr);
    row = col = 0;
}
void Console::clearRegion(int r1, int c1, int r2, int c2) {
    for (int r = std::max(0, r1); r <= std::min(h - 1, r2); ++r)
        for (int c = std::max(0, c1); c <= std::min(w - 1, c2); ++c) {
            ch[(size_t)r * w + c] = U' ';
            at[(size_t)r * w + c] = attr;
        }
}
void Console::put(int r, int c, const std::string& s, uint8_t a) {
    if (r < 0 || r >= h) return;
    for (size_t i = 0; i < s.size();) {
        char32_t u = nextU8(s, i);
        if (c >= 0 && c < w) {
            ch[(size_t)r * w + c] = u;
            at[(size_t)r * w + c] = a;
        }
        ++c;
    }
}
void Console::newline() {
    if (altOn) {
        alternate.push_back(altLine);
        altLine.clear();
    }
    col = 0;
    if (row < scrollBottom) {
        ++row;
        return;
    }
    // scroll rows 0..scrollBottom up one
    for (int r = 0; r < scrollBottom; ++r)
        for (int c = 0; c < w; ++c) {
            ch[(size_t)r * w + c] = ch[(size_t)(r + 1) * w + c];
            at[(size_t)r * w + c] = at[(size_t)(r + 1) * w + c];
        }
    for (int c = 0; c < w; ++c) {
        ch[(size_t)scrollBottom * w + c] = U' ';
        at[(size_t)scrollBottom * w + c] = attr;
    }
    row = scrollBottom;
}
void Console::out(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        char32_t u = nextU8(s, i);
        if (u == '\n') {
            newline();
            continue;
        }
        if (u == '\r') continue;
        if (col >= w) newline();
        ch[(size_t)row * w + col] = u;
        at[(size_t)row * w + col] = attr;
        ++col;
        if (altOn) putU8(altLine, u);
    }
}
void Console::box(int r1, int c1, int r2, int c2, bool dbl, uint8_t a) {
    char32_t H = dbl ? 0x2550 : 0x2500, V = dbl ? 0x2551 : 0x2502;
    auto set = [&](int r, int c, char32_t u) {
        if (r >= 0 && r < h && c >= 0 && c < w) {
            ch[(size_t)r * w + c] = u;
            at[(size_t)r * w + c] = a;
        }
    };
    if (r1 == r2) {
        for (int c = c1; c <= c2; ++c) set(r1, c, H);
        return;
    }
    if (c1 == c2) {
        for (int r = r1; r <= r2; ++r) set(r, c1, V);
        return;
    }
    for (int c = c1 + 1; c < c2; ++c) { set(r1, c, H); set(r2, c, H); }
    for (int r = r1 + 1; r < r2; ++r) { set(r, c1, V); set(r, c2, V); }
    set(r1, c1, dbl ? 0x2554 : 0x250C);
    set(r1, c2, dbl ? 0x2557 : 0x2510);
    set(r2, c1, dbl ? 0x255A : 0x2514);
    set(r2, c2, dbl ? 0x255D : 0x2518);
}

// ================================================================ files
static FILE* openFile(const std::string& path, const char* mode) {
#ifdef _WIN32
    std::wstring w;
    for (size_t i = 0; i < path.size();) {
        char32_t u = nextU8(path, i);
        if (u >= 0x10000) {
            u -= 0x10000;
            w += (wchar_t)(0xD800 + (u >> 10));
            w += (wchar_t)(0xDC00 + (u & 0x3FF));
        } else w += (wchar_t)u;
    }
    std::wstring m;
    for (const char* p = mode; *p; ++p) m += (wchar_t)*p;
    return _wfopen(w.c_str(), m.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}
static bool readFile(const std::string& path, std::string& out) {
    FILE* f = openFile(path, "rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
static bool writeFile(const std::string& path, const std::string& d) {
    FILE* f = openFile(path, "wb");
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}
bool xbReadFile(const std::string& p, std::string& out) { return readFile(p, out); }
bool xbWriteFile(const std::string& p, const std::string& d) { return writeFile(p, d); }
bool xbDeleteFile(const std::string& p) {
#ifdef _WIN32
    std::wstring w;
    for (size_t i = 0; i < p.size();) {
        char32_t u = nextU8(p, i);
        if (u >= 0x10000) { u -= 0x10000; w += (wchar_t)(0xD800 + (u >> 10)); w += (wchar_t)(0xDC00 + (u & 0x3FF)); }
        else w += (wchar_t)u;
    }
    return DeleteFileW(w.c_str()) != 0;
#else
    return std::remove(p.c_str()) == 0;
#endif
}
bool xbFileExists(const std::string& p) {
    FILE* f = openFile(p, "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

static std::string memoPath(const std::string& dbf) {
    size_t dot = dbf.find_last_of('.');
    size_t slash = dbf.find_last_of("\\/");
    std::string base = (dot != std::string::npos && (slash == std::string::npos || dot > slash)) ? dbf.substr(0, dot) : dbf;
    return base + ".dbt";
}

// ================================================================ tables
bool Table::hasMemo() const {
    for (const Field& f : fields)
        if (f.type == 'M') return true;
    return false;
}
int Table::fieldIndex(const std::string& name) const {
    std::string u = upperS(name);
    for (int i = 0; i < (int)fields.size(); ++i)
        if (fields[i].name == u) return i;
    return -1;
}
void Table::layout() {
    int off = 1;
    for (Field& f : fields) {
        if (f.type == 'D') f.len = 8, f.dec = 0;
        if (f.type == 'L') f.len = 1, f.dec = 0;
        if (f.type == 'M') f.len = 10, f.dec = 0;
        if (f.type == 'C') f.dec = 0;
        f.offset = off;
        off += f.len;
    }
    recLen = off;
}
std::string Table::blankRecord() const { return std::string(recLen, ' '); }
int Table::appendBlank() {
    recs.push_back(blankRecord());
    dirty = true;
    return count();
}
void Table::setDeleted(int rec, bool d) {
    if (rec < 1 || rec > count()) return;
    recs[rec - 1][0] = d ? '*' : ' ';
    dirty = true;
}
std::string Table::raw(int rec, int f) const {
    if (rec < 1 || rec > count() || f < 0 || f >= (int)fields.size()) return "";
    const Field& fd = fields[f];
    return cp437ToUtf8(recs[rec - 1].substr(fd.offset, fd.len));
}
Val Table::get(int rec, int f) const {
    const Field& fd = fields[f];
    bool past = rec < 1 || rec > count();
    std::string r = past ? std::string(fd.len, ' ') : recs[rec - 1].substr(fd.offset, fd.len);
    switch (fd.type) {
        case 'N': {
            std::string t = trimL(trimR(r));
            Val v = Val::N(t.empty() ? 0 : std::atof(t.c_str()), fd.dec);
            return v;
        }
        case 'D': {
            if (trimR(r).empty()) return Val::D(0);
            int y = std::atoi(r.substr(0, 4).c_str()), m = std::atoi(r.substr(4, 2).c_str()), d = std::atoi(r.substr(6, 2).c_str());
            return Val::D(julian(y, m, d));
        }
        case 'L': return Val::L(r[0] == 'T' || r[0] == 't' || r[0] == 'Y' || r[0] == 'y');
        case 'M': {
            auto it = memo.find((long long)rec << 8 | f);
            return Val::C(it == memo.end() ? "" : it->second);
        }
        default: return Val::C(cp437ToUtf8(r));
    }
}
void Table::put(int rec, int f, const Val& v) {
    if (rec < 1 || rec > count()) return;
    const Field& fd = fields[f];
    std::string out;
    switch (fd.type) {
        case 'N': {
            double n = v.t == 'N' ? v.n : std::atof(v.s.c_str());
            char b[64];
            std::snprintf(b, sizeof b, "%*.*f", fd.len, fd.dec, n);
            out = b;
            if ((int)out.size() > fd.len) out = std::string(fd.len, '*');
            break;
        }
        case 'D': {
            if (v.t != 'D' || v.n <= 0) out = "        ";
            else {
                int y, m, d;
                fromJulian(v.n, y, m, d);
                char b[16];
                std::snprintf(b, sizeof b, "%04d%02d%02d", y, m, d);
                out = b;
            }
            break;
        }
        case 'L': out = v.t == 'L' ? (v.b ? "T" : "F") : " "; break;
        case 'M': {
            long long k = (long long)rec << 8 | f;
            if (v.s.empty()) memo.erase(k);
            else memo[k] = v.s;
            out = std::string(10, ' ');  // the block number is written when the file is saved
            break;
        }
        default: {
            std::string c = utf8ToCp437(v.t == 'C' ? v.s : "");
            if ((int)c.size() > fd.len) c.resize(fd.len);
            out = c + std::string(fd.len - c.size(), ' ');
        }
    }
    recs[rec - 1].replace(fd.offset, fd.len, out);
    dirty = true;
}

static int rd16(const unsigned char* p) { return p[0] | p[1] << 8; }
static long rd32(const unsigned char* p) { return (long)(p[0] | p[1] << 8 | p[2] << 16 | (unsigned long)p[3] << 24); }
static void w16(std::string& o, int v) { o += (char)(v & 255); o += (char)((v >> 8) & 255); }
static void w32(std::string& o, long v) { for (int i = 0; i < 4; ++i) o += (char)((v >> (8 * i)) & 255); }

bool Table::load(const std::string& p, std::string& err) {
    std::string d;
    if (!readFile(p, d)) {
        err = "File does not exist.";
        return false;
    }
    const unsigned char* b = (const unsigned char*)d.data();
    if (d.size() < 33 || (b[0] != 0x03 && b[0] != 0x83 && b[0] != 0x30 && b[0] != 0xF5 && b[0] != 0x8B)) {
        err = "Not a dBASE database.";
        return false;
    }
    path = p;
    long n = rd32(b + 4);
    int hdr = rd16(b + 8), rl = rd16(b + 10);
    lastUpdate[0] = b[1];
    lastUpdate[1] = b[2];
    lastUpdate[2] = b[3];
    fields.clear();
    for (size_t o = 32; o + 32 <= d.size() && b[o] != 0x0D; o += 32) {
        Field f;
        f.name = upperS(std::string((const char*)b + o, strnlen((const char*)b + o, 11)));
        f.type = (char)b[o + 11];
        f.len = b[o + 16];
        f.dec = b[o + 17];
        if (f.type == 'C') f.len = b[o + 16] | b[o + 17] << 8, f.dec = 0;  // Clipper's long character fields
        fields.push_back(f);
    }
    layout();
    if (recLen != rl) recLen = rl;
    recs.clear();
    memo.clear();
    for (long i = 0; i < n; ++i) {
        size_t o = (size_t)hdr + (size_t)i * rl;
        if (o + rl > d.size()) break;
        recs.push_back(d.substr(o, rl));
    }
    // memos
    if (hasMemo()) {
        std::string m;
        if (readFile(memoPath(p), m)) {
            for (int r = 1; r <= count(); ++r)
                for (int f = 0; f < (int)fields.size(); ++f) {
                    if (fields[f].type != 'M') continue;
                    long blk = std::atol(trimL(recs[r - 1].substr(fields[f].offset, 10)).c_str());
                    if (blk <= 0) continue;
                    size_t o = (size_t)blk * 512;
                    if (o >= m.size()) continue;
                    size_t e = m.find('\x1A', o);
                    std::string t = m.substr(o, e == std::string::npos ? std::string::npos : e - o);
                    std::string u;
                    for (size_t i = 0; i < t.size(); ++i) {  // soft returns (0x8D 0x0A) become spaces
                        if ((unsigned char)t[i] == 0x8D && i + 1 < t.size() && t[i + 1] == '\n') { u += ' '; ++i; continue; }
                        u += t[i];
                    }
                    memo[(long long)r << 8 | f] = cp437ToUtf8(u);
                }
        }
    }
    dirty = false;
    return true;
}

bool Table::save(std::string& err) {
    std::string o;
    bool hm = hasMemo();
    // memo file first: block numbers go into the records
    if (hm) {
        std::string m(512, '\0');
        long next = 1;
        for (int r = 1; r <= count(); ++r)
            for (int f = 0; f < (int)fields.size(); ++f) {
                if (fields[f].type != 'M') continue;
                auto it = memo.find((long long)r << 8 | f);
                std::string blk(10, ' ');
                if (it != memo.end() && !it->second.empty()) {
                    char b[16];
                    std::snprintf(b, sizeof b, "%10ld", next);
                    blk = b;
                    std::string t = utf8ToCp437(it->second) + "\x1A\x1A";
                    size_t blocks = (t.size() + 511) / 512;
                    t.resize(blocks * 512, '\0');
                    m += t;
                    next += (long)blocks;
                }
                recs[r - 1].replace(fields[f].offset, 10, blk);
            }
        std::string h;
        w32(h, next);
        m.replace(0, 4, h);
        if (!writeFile(memoPath(path), m)) {
            err = "Unable to write the memo file.";
            return false;
        }
    }
    time_t now = time(nullptr);
    struct tm* lt = localtime(&now);
    o += (char)(hm ? 0x83 : 0x03);
    o += (char)(lt ? lt->tm_year : 126);
    o += (char)(lt ? lt->tm_mon + 1 : 1);
    o += (char)(lt ? lt->tm_mday : 1);
    w32(o, count());
    w16(o, 32 + 32 * (int)fields.size() + 1);
    w16(o, recLen);
    o.append(20, '\0');
    for (const Field& f : fields) {
        std::string nm = f.name.substr(0, 10);
        o += nm;
        o.append(11 - nm.size(), '\0');
        o += f.type;
        o.append(4, '\0');
        o += (char)(f.len & 255);
        o += (char)(f.type == 'C' ? (f.len >> 8) : f.dec);
        o.append(14, '\0');
    }
    o += '\x0D';
    for (const auto& r : recs) o += r;
    o += '\x1A';
    if (!writeFile(path, o)) {
        err = "Unable to write the database file.";
        return false;
    }
    if (lt) {
        lastUpdate[0] = lt->tm_year;
        lastUpdate[1] = lt->tm_mon + 1;
        lastUpdate[2] = lt->tm_mday;
    }
    dirty = false;
    return true;
}

bool Table::create(const std::string& p, const std::vector<Field>& f, std::string& err) {
    Table t;
    t.path = p;
    t.fields = f;
    t.layout();
    return t.save(err);
}

// ================================================================ .NDX
// header page: root page, page count, key length, keys per page, key type (0 C, 1 N/D), key
// record size, unique flag, key expression. Pages: key count, then (left page, record, key) entries;
// a branch page has one more left-page pointer than keys.
std::string ndxBuild(const Index& ix) {
    int kl = ix.keyType == 'C' ? std::max(1, ix.keyLen) : 8;
    int recSize = ((kl + 8) + 3) / 4 * 4;
    int perPage = (512 - 4) / recSize;
    int n = (int)ix.order.size();
    std::string pages;  // page 1..
    auto key = [&](int i) {
        std::string k;
        if (ix.keyType == 'C') {
            k = utf8ToCp437(ix.ckeys[i]);
            k.resize(kl, ' ');
        } else {
            unsigned char b[8];
            double v = ix.nkeys[i];
            std::memcpy(b, &v, 8);
            k.assign((const char*)b, 8);
        }
        k.resize(recSize - 8, '\0');
        return k;
    };
    struct Ent {
        long page;
        int first;  // index of the smallest key under it
        int last;   // largest
    };
    std::vector<Ent> level;
    long pageNo = 1;
    // leaves
    for (int i = 0; i < std::max(n, 1); i += perPage) {
        std::string pg;
        int cnt = std::min(perPage, n - i);
        if (cnt < 0) cnt = 0;
        w32(pg, cnt);
        for (int k = 0; k < cnt; ++k) {
            w32(pg, 0);
            w32(pg, ix.order[i + k]);
            pg += key(i + k);
        }
        pg.resize(512, '\0');
        pages += pg;
        level.push_back({pageNo++, i, std::max(i, i + cnt - 1)});
        if (n == 0) break;
    }
    while (level.size() > 1) {
        std::vector<Ent> up;
        for (size_t i = 0; i < level.size(); i += perPage + 1) {
            size_t cnt = std::min((size_t)perPage + 1, level.size() - i);
            std::string pg;
            w32(pg, (long)cnt - 1);
            for (size_t k = 0; k < cnt; ++k) {
                w32(pg, level[i + k].page);
                w32(pg, 0);
                if (k + 1 < cnt) pg += key(level[i + k].last);
            }
            pg.resize(512, '\0');
            pages += pg;
            up.push_back({pageNo++, level[i].first, level[i + cnt - 1].last});
        }
        level.swap(up);
    }
    std::string h;
    w32(h, level[0].page);
    w32(h, pageNo);
    w32(h, 0);
    w16(h, kl);
    w16(h, perPage);
    w16(h, ix.keyType == 'C' ? 0 : 1);
    w16(h, recSize);
    h += std::string(3, '\0');
    h += (char)(ix.unique ? 1 : 0);  // offset 23; the key expression starts at 24
    h += utf8ToCp437(ix.expr);
    h += '\0';
    h.resize(512, '\0');
    return h + pages;
}
bool ndxReadHeader(const std::string& path, std::string& expr, bool& unique) {
    std::string d;
    if (!readFile(path, d) || d.size() < 512) return false;
    const char* e = d.data() + 24;
    expr = cp437ToUtf8(std::string(e, strnlen(e, 488)));
    unique = d[23] != 0;
    return !expr.empty();
}

}  // namespace xb
