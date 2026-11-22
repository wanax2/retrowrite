// wk1.cpp - Lotus 1-2-3 worksheet files: .WK1 (Release 2) and .WKS (Release 1A).
// Records are type(2) length(2) body, little-endian. Formulas are stored as reverse-Polish code
// (see the Lotus "Worksheet File Format" specification); relative references keep the offset
// from the formula's cell with bit 15 set (columns sign-extended from 8 bits, rows from 14).
#include <algorithm>
#include <cmath>
#include <cstring>
#include "sheet.h"

namespace sheet {

namespace {

enum {
    R_BOF = 0x00, R_EOF = 0x01, R_CALCMODE = 0x02, R_CALCORDER = 0x03, R_RANGE = 0x06, R_WINDOW1 = 0x07,
    R_COLW1 = 0x08, R_NAME = 0x0B, R_BLANK = 0x0C, R_INTEGER = 0x0D, R_NUMBER = 0x0E, R_LABEL = 0x0F,
    R_FORMULA = 0x10, R_PROTEC = 0x24, R_LABELFMT = 0x29, R_HIDCOL = 0x64, R_STRING = 0x33,
};

struct Out {
    std::string b;
    void u8(int v) { b += (char)(v & 0xFF); }
    void u16(int v) { u8(v); u8(v >> 8); }
    void dbl(double d) {
        unsigned char x[8];
        std::memcpy(x, &d, 8);
        b.append((const char*)x, 8);
    }
    void rec(int type, const std::string& body) {
        u16(type);
        u16((int)body.size());
        b += body;
    }
};

int rd16(const unsigned char* p) { return p[0] | p[1] << 8; }
int rds16(const unsigned char* p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }
double rddbl(const unsigned char* p) {
    double d;
    std::memcpy(&d, p, 8);
    return d;
}

// ---------------------------------------------------------------- formula code
void encRef(Out& o, const Ref& r, int fc, int fr) {
    if (r.bad) {  // nothing better: a far-away absolute cell
        o.u16(MAXCOL - 1);
        o.u16(MAXROW - 1);
        return;
    }
    if (r.absC) o.u16(r.col);
    else o.u16(0x8000 | ((r.col - fc) & 0xFF));
    if (r.absR) o.u16(r.row);
    else o.u16(0x8000 | ((r.row - fr) & 0x3FFF));
}
Ref decRef(const unsigned char* p, int fc, int fr) {
    int c = rd16(p), r = rd16(p + 2);
    Ref o;
    if (c & 0x8000) {
        int off = c & 0xFF;
        if (off & 0x80) off -= 0x100;
        o.col = fc + off;
    } else {
        o.col = c & 0xFF;
        o.absC = true;
    }
    if (r & 0x8000) {
        int off = r & 0x3FFF;
        if (off & 0x2000) off -= 0x4000;
        o.row = fr + off;
    } else {
        o.row = r & 0x3FFF;
        o.absR = true;
    }
    if (o.col < 0 || o.col >= MAXCOL || o.row < 0 || o.row >= MAXROW) o.bad = true;
    return o;
}

bool encNode(Out& o, const Node& n, int fc, int fr, const Sheet& sh) {
    static const int binop[] = {0, 0, 0, 0, 0, 0x08, 0x17, 0x16, 0x04, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x18,
                                0x0E, 0x0F, 0x12, 0x13, 0x10, 0x11, 0x14, 0x15};
    switch (n.op) {
        case N_NUM:
            if (n.num == std::floor(n.num) && std::fabs(n.num) < 32768) {
                o.u8(0x05);
                o.u16((int)n.num);
            } else {
                o.u8(0x00);
                o.dbl(n.num);
            }
            return true;
        case N_STR:
            o.u8(0x06);
            o.b += utf8ToCp437(n.str);
            o.u8(0);
            return true;
        case N_REF:
            o.u8(0x01);
            encRef(o, n.a, fc, fr);
            return true;
        case N_RANGE:
            o.u8(0x02);
            encRef(o, n.a, fc, fr);
            encRef(o, n.b, fc, fr);
            return true;
        case N_NAME: {  // stored as the range it names (1-2-3 does the same)
            int i = sh.findName(n.str);
            if (i < 0) return false;
            const Range& r = sh.names[i].r;
            Ref a, b;
            a.col = r.c1; a.row = r.r1; a.absC = a.absR = true;
            b.col = r.c2; b.row = r.r2; b.absC = b.absR = true;
            if (r.c1 == r.c2 && r.r1 == r.r2) { o.u8(0x01); encRef(o, a, fc, fr); }
            else { o.u8(0x02); encRef(o, a, fc, fr); encRef(o, b, fc, fr); }
            return true;
        }
        case N_FUNC: {
            const FuncInfo& f = functions()[n.fn];
            if (f.wk1 < 0) return false;
            for (const NodeP& k : n.kids)
                if (!encNode(o, *k, fc, fr, sh)) return false;
            o.u8(f.wk1);
            if (f.wk1Count) o.u8((int)n.kids.size());
            return true;
        }
        default:
            for (const NodeP& k : n.kids)
                if (!encNode(o, *k, fc, fr, sh)) return false;
            o.u8(binop[n.op]);
            return true;
    }
}

int funcByCode(int code) {
    const auto& f = functions();
    for (int i = 0; i < (int)f.size(); ++i)
        if (f[i].wk1 == code) return i;
    return -1;
}

NodeP decode(const unsigned char* p, int len, int fc, int fr) {
    std::vector<NodeP> st;
    auto mk = [](NodeOp op) {
        auto n = std::make_shared<Node>();
        n->op = op;
        return n;
    };
    int i = 0;
    while (i < len) {
        int op = p[i++];
        switch (op) {
            case 0x00: {
                if (i + 8 > len) return nullptr;
                auto n = mk(N_NUM);
                n->num = rddbl(p + i);
                i += 8;
                st.push_back(n);
                break;
            }
            case 0x01: {
                if (i + 4 > len) return nullptr;
                auto n = mk(N_REF);
                n->a = decRef(p + i, fc, fr);
                i += 4;
                st.push_back(n);
                break;
            }
            case 0x02: {
                if (i + 8 > len) return nullptr;
                auto n = mk(N_RANGE);
                n->a = decRef(p + i, fc, fr);
                n->b = decRef(p + i + 4, fc, fr);
                i += 8;
                st.push_back(n);
                break;
            }
            case 0x03: i = len; break;
            case 0x04: {
                if (st.empty()) return nullptr;
                auto n = mk(N_PAREN);
                n->kids = {st.back()};
                st.back() = n;
                break;
            }
            case 0x05: {
                if (i + 2 > len) return nullptr;
                auto n = mk(N_NUM);
                n->num = rds16(p + i);
                i += 2;
                st.push_back(n);
                break;
            }
            case 0x06: {
                std::string s;
                while (i < len && p[i]) s += (char)p[i++];
                ++i;
                auto n = mk(N_STR);
                n->str = cp437ToUtf8(s);
                st.push_back(n);
                break;
            }
            case 0x08: case 0x16: case 0x17: {
                if (st.empty()) return nullptr;
                auto n = mk(op == 0x08 ? N_NEG : op == 0x16 ? N_NOT : N_POS);
                n->kids = {st.back()};
                st.back() = n;
                break;
            }
            default: {
                static const struct { int code; NodeOp op; } bins[] = {
                    {0x09, N_ADD}, {0x0A, N_SUB}, {0x0B, N_MUL}, {0x0C, N_DIV}, {0x0D, N_POW}, {0x0E, N_EQ},
                    {0x0F, N_NE}, {0x10, N_LE}, {0x11, N_GE}, {0x12, N_LT}, {0x13, N_GT}, {0x14, N_AND},
                    {0x15, N_OR}, {0x18, N_CAT}};
                bool done = false;
                for (const auto& b : bins)
                    if (b.code == op) {
                        if (st.size() < 2) return nullptr;
                        auto n = mk(b.op);
                        n->kids = {st[st.size() - 2], st.back()};
                        st.pop_back();
                        st.back() = n;
                        done = true;
                    }
                if (done) break;
                int f = funcByCode(op);
                if (f < 0) return nullptr;
                const FuncInfo& fi = functions()[f];
                int argc = fi.minArgs;
                if (fi.wk1Count) {
                    if (i >= len) return nullptr;
                    argc = p[i++];
                }
                if ((int)st.size() < argc) return nullptr;
                auto n = mk(N_FUNC);
                n->fn = f;
                n->kids.assign(st.end() - argc, st.end());
                st.resize(st.size() - argc);
                st.push_back(n);
            }
        }
    }
    if (st.size() != 1) return nullptr;
    return st[0];
}

}  // namespace

// ================================================================ save
std::string Sheet::saveWK1(bool quattro) const {
    Out o;
    auto body = [](std::initializer_list<int> v16) {
        Out b;
        for (int x : v16) b.u16(x);
        return b.b;
    };
    o.rec(R_BOF, body({quattro ? 0x5120 : 0x0406}));
    Range ext = extent();
    o.rec(R_RANGE, body({0, 0, ext.c2, ext.r2}));
    o.rec(R_CALCMODE, std::string(1, autoCalc ? (char)0xFF : (char)0x00));
    o.rec(R_CALCORDER, std::string(1, '\0'));
    {  // WINDOW1: cursor, global format, column width, the screen's corner
        Out w;
        w.u16(curC); w.u16(curR);
        w.u8(globalFmt | 0x80); w.u8(0);
        w.u16(globalWidth);
        w.u16(8); w.u16(20);      // columns / rows on screen
        w.u16(leftC); w.u16(topR);
        w.u16(titleCols); w.u16(titleRows);
        w.u16(titleC); w.u16(titleR);
        w.u16(4); w.u16(4);       // border widths
        w.u16(72);                // window width
        w.u8(0);
        o.rec(R_WINDOW1, w.b);
    }
    for (int c = 0; c < MAXCOL; ++c)
        if (width[c]) {
            Out w;
            w.u16(c);
            w.u8(width[c]);
            o.rec(R_COLW1, w.b);
        }
    {
        bool any = false;
        Out h;
        for (int i = 0; i < 32; ++i) {
            int byte = 0;
            for (int k = 0; k < 8; ++k)
                if (hidden[i * 8 + k]) { byte |= 1 << k; any = true; }
            h.u8(byte);
        }
        if (any) o.rec(R_HIDCOL, h.b);
    }
    o.rec(R_PROTEC, std::string(1, protect ? (char)1 : (char)0));
    o.rec(R_LABELFMT, std::string(1, labelPrefix));
    for (const NamedRange& n : names) {
        Out b;
        std::string nm = n.name.substr(0, 15);
        b.b += nm;
        b.b.append(16 - nm.size(), '\0');
        b.u16(n.r.c1); b.u16(n.r.r1); b.u16(n.r.c2); b.u16(n.r.r2);
        o.rec(R_NAME, b.b);
    }
    // cells: 1-2-3 writes them row by row
    std::vector<uint32_t> keys;
    for (const auto& kv : cells) keys.push_back(kv.first);
    std::sort(keys.begin(), keys.end(), [](uint32_t a, uint32_t b) {
        return (a & 0xFFFF) != (b & 0xFFFF) ? (a & 0xFFFF) < (b & 0xFFFF) : (a >> 16) < (b >> 16);
    });
    for (uint32_t k : keys) {
        const Cell& cl = cells.at(k);
        int c = (int)(k >> 16), r = (int)(k & 0xFFFF);
        Out b;
        b.u8(cl.fmt);
        b.u16(c);
        b.u16(r);
        switch (cl.kind) {
            case C_EMPTY: o.rec(R_BLANK, b.b); break;
            case C_NUM:
                if (cl.num == std::floor(cl.num) && std::fabs(cl.num) < 32768 && !(cl.num == 0 && std::signbit(cl.num))) {
                    b.u16((int)cl.num);
                    o.rec(R_INTEGER, b.b);
                } else {
                    b.dbl(cl.num);
                    o.rec(R_NUMBER, b.b);
                }
                break;
            case C_LABEL:
                b.u8(cl.prefix == '|' ? '|' : cl.prefix);
                b.b += utf8ToCp437(cl.text).substr(0, 240);
                b.u8(0);
                o.rec(R_LABEL, b.b);
                break;
            case C_FORMULA: {
                Out code;
                if (!encNode(code, *cl.expr, c, r, *this)) {  // not expressible: keep the value
                    if (cl.val.t == V_STR) {
                        b.u8('\'');
                        b.b += utf8ToCp437(cl.val.s).substr(0, 240);
                        b.u8(0);
                        o.rec(R_LABEL, b.b);
                    } else {
                        b.dbl(cl.val.t == V_NUM ? cl.val.n : 0);
                        o.rec(R_NUMBER, b.b);
                    }
                    break;
                }
                code.u8(0x03);
                b.dbl(cl.val.t == V_NUM ? cl.val.n : 0);
                b.u16((int)code.b.size());
                b.b += code.b;
                o.rec(R_FORMULA, b.b);
                break;
            }
        }
    }
    o.rec(R_EOF, "");
    return o.b;
}

// ================================================================ load
bool Sheet::loadWK1(const std::string& bytes, std::string& err) {
    const unsigned char* p = (const unsigned char*)bytes.data();
    size_t n = bytes.size();
    if (n < 6 || rd16(p) != R_BOF || rd16(p + 2) != 2) {
        err = "Not a 1-2-3 worksheet file";
        return false;
    }
    int ver = rd16(p + 4);
    if ((ver < 0x0404 || ver > 0x0406) && ver != 0x5120) {  // 1-2-3 1A/2, or Quattro Pro .WQ1
        err = ver >= 0x1000 ? "1-2-3 Release 3 and later files (.WK3/.WK4) are not supported" : "Not a 1-2-3 worksheet file";
        return false;
    }
    Sheet s;
    size_t i = 0;
    int badFormulas = 0;
    while (i + 4 <= n) {
        int type = rd16(p + i), len = rd16(p + i + 2);
        const unsigned char* b = p + i + 4;
        if (i + 4 + len > n) break;
        i += 4 + len;
        auto cellHead = [&](int& c, int& r, uint8_t& fmt) {
            fmt = b[0];
            c = rd16(b + 1);
            r = rd16(b + 3);
            return c < MAXCOL && r < MAXROW;
        };
        int c, r;
        uint8_t fmt;
        switch (type) {
            case R_EOF: i = n; break;
            case R_CALCMODE: if (len >= 1) s.autoCalc = b[0] != 0; break;
            case R_WINDOW1:
                if (len >= 8) {
                    s.curC = std::min(rd16(b), MAXCOL - 1);
                    s.curR = std::min(rd16(b + 2), MAXROW - 1);
                    s.globalFmt = b[4] & 0x7F;
                    if (s.globalFmt == F_DEFAULT) s.globalFmt = F_GENERAL;
                    int w = rd16(b + 6);
                    if (w >= 1 && w <= 240) s.globalWidth = w;
                }
                if (len >= 20) {
                    s.leftC = std::min(rd16(b + 12), MAXCOL - 1);
                    s.topR = std::min(rd16(b + 14), MAXROW - 1);
                    s.titleCols = std::min(rd16(b + 16), 64);
                    s.titleRows = std::min(rd16(b + 18), 64);
                }
                if (len >= 24) {
                    s.titleC = std::min(rd16(b + 20), MAXCOL - 1);
                    s.titleR = std::min(rd16(b + 22), MAXROW - 1);
                }
                break;
            case R_COLW1:
                if (len >= 3 && rd16(b) < MAXCOL) s.width[rd16(b)] = b[2];
                break;
            case R_HIDCOL:
                for (int k = 0; k < len && k < 32; ++k)
                    for (int bit = 0; bit < 8; ++bit)
                        if (b[k] & (1 << bit)) s.hidden[k * 8 + bit] = true;
                break;
            case R_PROTEC: if (len >= 1) s.protect = b[0] != 0; break;
            case R_LABELFMT:
                if (len >= 1 && std::strchr("'\"^", b[0])) s.labelPrefix = (char)b[0];
                break;
            case R_NAME:
                if (len >= 24) {
                    std::string nm((const char*)b, strnlen((const char*)b, 16));
                    NamedRange nr;
                    for (char ch : nm) nr.name += (char)std::toupper((unsigned char)ch);
                    nr.r = Range(rd16(b + 16), rd16(b + 18), rd16(b + 20), rd16(b + 22));
                    if (nr.r.c2 < MAXCOL && nr.r.r2 < MAXROW && !nr.name.empty()) s.names.push_back(nr);
                }
                break;
            case R_BLANK:
                if (len >= 5 && cellHead(c, r, fmt) && fmt != (F_DEFAULT | F_PROT)) s.at(c, r).fmt = fmt;
                break;
            case R_INTEGER:
                if (len >= 7 && cellHead(c, r, fmt)) {
                    Cell& cl = s.at(c, r);
                    cl.fmt = fmt;
                    cl.kind = C_NUM;
                    cl.num = rds16(b + 5);
                }
                break;
            case R_NUMBER:
                if (len >= 13 && cellHead(c, r, fmt)) {
                    Cell& cl = s.at(c, r);
                    cl.fmt = fmt;
                    cl.kind = C_NUM;
                    cl.num = rddbl(b + 5);
                }
                break;
            case R_LABEL:
                if (len >= 6 && cellHead(c, r, fmt)) {
                    Cell& cl = s.at(c, r);
                    cl.fmt = fmt;
                    cl.kind = C_LABEL;
                    char pre = (char)b[5];
                    cl.prefix = std::strchr("'\"^\\|", pre) && pre ? pre : '\'';
                    std::string t((const char*)b + 6, strnlen((const char*)b + 6, len - 6));
                    if (!std::strchr("'\"^\\|", pre) || !pre) t = std::string(1, pre) + t;
                    cl.text = cp437ToUtf8(t);
                }
                break;
            case R_FORMULA:
                if (len >= 15 && cellHead(c, r, fmt)) {
                    int clen = rd16(b + 13);
                    if (15 + clen > len) clen = len - 15;
                    NodeP e = decode(b + 15, clen, c, r);
                    Cell& cl = s.at(c, r);
                    cl.fmt = fmt;
                    if (e) {
                        cl.kind = C_FORMULA;
                        cl.expr = e;
                        cl.val = Value::num(rddbl(b + 5));
                    } else {  // an @function this program does not know: keep the value
                        ++badFormulas;
                        cl.kind = C_NUM;
                        cl.num = rddbl(b + 5);
                        if (!std::isfinite(cl.num)) cl.num = 0;
                    }
                }
                break;
            default: break;
        }
    }
    s.recalc();
    *this = std::move(s);
    err = badFormulas ? std::to_string(badFormulas) + " formula(s) used unknown functions and were kept as values" : "";
    return true;
}

}  // namespace sheet
