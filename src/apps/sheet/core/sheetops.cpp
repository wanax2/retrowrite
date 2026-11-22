// sheetops.cpp - worksheet commands: copy, move, insert/delete with reference adjustment,
// formats, fill, sort, transpose, and the text formats (.CSV, printed lines)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "sheet.h"

namespace sheet {

// a copy of the formula tree with every reference passed through one() (single cells) or
// two() (the corners of a range). Trees are never changed in place: undo keeps old ones.
static NodeP mapNode(const NodeP& n, const std::function<void(Ref&)>& one, const std::function<void(Ref&, Ref&)>& two) {
    auto o = std::make_shared<Node>(*n);
    if (o->op == N_REF) one(o->a);
    else if (o->op == N_RANGE) two(o->a, o->b);
    for (auto& k : o->kids) k = mapNode(k, one, two);
    return o;
}

NodeP shiftNode(const NodeP& n, int dc, int dr) {
    auto one = [&](Ref& r) {
        if (r.bad) return;
        if (!r.absC) r.col += dc;
        if (!r.absR) r.row += dr;
        if (r.col < 0 || r.col >= MAXCOL || r.row < 0 || r.row >= MAXROW) r.bad = true;
    };
    return mapNode(n, one, [&](Ref& a, Ref& b) { one(a); one(b); });
}

// every formula and named/print/graph range passes through the same edit
void forEachRefHolder(Sheet& sh, const std::function<void(Ref&)>& one, const std::function<void(Ref&, Ref&)>& two) {
    for (auto& kv : sh.cells)
        if (kv.second.kind == C_FORMULA) kv.second.expr = mapNode(kv.second.expr, one, two);
    auto fixRange = [&](Range& r, bool& has) {
        Ref a, b;
        a.col = r.c1; a.row = r.r1; b.col = r.c2; b.row = r.r2;
        two(a, b);
        if (a.bad || b.bad) { has = false; return; }
        r = Range(a.col, a.row, b.col, b.row);
    };
    for (size_t i = 0; i < sh.names.size();) {
        bool ok = true;
        fixRange(sh.names[i].r, ok);
        if (!ok) sh.names.erase(sh.names.begin() + i);
        else ++i;
    }
    auto fixGraph = [&](GraphSet& g) {
        if (g.hasX) fixRange(g.x, g.hasX);
        for (int i = 0; i < 6; ++i)
            if (g.has[i]) fixRange(g.ser[i], g.has[i]);
    };
    fixGraph(sh.graph);
    for (auto& g : sh.graphs) fixGraph(g);
    if (sh.print.hasRange) fixRange(sh.print.range, sh.print.hasRange);
}

// ---------------------------------------------------------------- insert / delete
namespace {
struct Axis {
    bool rows;
    int at, n;
    bool del;
    int lim() const { return rows ? MAXROW : MAXCOL; }
    int& of(Ref& r) const { return rows ? r.row : r.col; }
    void one(Ref& r) const {
        if (r.bad) return;
        int& v = of(r);
        if (!del) {
            if (v >= at) v += n;
            if (v >= lim()) r.bad = true;
        } else {
            if (v >= at && v < at + n) r.bad = true;
            else if (v >= at + n) v -= n;
        }
    }
    void two(Ref& a, Ref& b) const {
        if (a.bad || b.bad) return;
        int& va = of(a);
        int& vb = of(b);
        bool aLow = va <= vb;
        int lo = std::min(va, vb), hi = std::max(va, vb);
        if (!del) {
            if (lo >= at) lo += n;
            if (hi >= at) hi += n;
            if (hi >= lim()) hi = lim() - 1;
            if (lo >= lim()) { a.bad = b.bad = true; return; }
        } else {
            int e = at + n - 1;
            if (lo >= at && hi <= e) { a.bad = b.bad = true; return; }
            lo = lo < at ? lo : lo <= e ? at : lo - n;
            hi = hi < at ? hi : hi <= e ? at - 1 : hi - n;
        }
        if (aLow) { va = lo; vb = hi; } else { va = hi; vb = lo; }
    }
};
}  // namespace

static void shiftCells(Sheet& sh, const Axis& ax) {
    std::map<uint32_t, Cell> out;
    for (auto& kv : sh.cells) {
        int c = (int)(kv.first >> 16), r = (int)(kv.first & 0xFFFF);
        int& v = ax.rows ? r : c;
        if (!ax.del) {
            if (v >= ax.at) v += ax.n;
            if (v >= ax.lim()) continue;
        } else {
            if (v >= ax.at && v < ax.at + ax.n) continue;
            if (v >= ax.at + ax.n) v -= ax.n;
        }
        out[Sheet::key(c, r)] = std::move(kv.second);
    }
    sh.cells.swap(out);
}

static void edit(Sheet& sh, const Axis& ax) {
    forEachRefHolder(sh, [&](Ref& r) { ax.one(r); }, [&](Ref& a, Ref& b) { ax.two(a, b); });
    shiftCells(sh, ax);
    if (!ax.rows) {  // column widths move with their columns
        auto shiftVec = [&](auto& v, auto def) {
            if (!ax.del) {
                v.insert(v.begin() + ax.at, ax.n, def);
                v.resize(MAXCOL);
            } else {
                v.erase(v.begin() + ax.at, v.begin() + std::min(MAXCOL, ax.at + ax.n));
                v.resize(MAXCOL, def);
            }
        };
        shiftVec(sh.width, 0);
        shiftVec(sh.hidden, false);
    }
    sh.changed();
}

void Sheet::insertRows(int at, int n) { edit(*this, Axis{true, at, n, false}); }
void Sheet::deleteRows(int at, int n) { edit(*this, Axis{true, at, n, true}); }
void Sheet::insertCols(int at, int n) { edit(*this, Axis{false, at, n, false}); }
void Sheet::deleteCols(int at, int n) { edit(*this, Axis{false, at, n, true}); }

// ---------------------------------------------------------------- copy / move
static std::vector<std::pair<uint32_t, Cell>> grab(const Sheet& sh, const Range& f) {
    std::vector<std::pair<uint32_t, Cell>> v;
    for (int c = f.c1; c <= f.c2; ++c) {
        auto it = sh.cells.lower_bound(Sheet::key(c, f.r1));
        auto end = sh.cells.upper_bound(Sheet::key(c, f.r2));
        for (; it != end; ++it) v.push_back(*it);
    }
    return v;
}
static void clearArea(Sheet& sh, const Range& d) {
    for (int c = d.c1; c <= d.c2; ++c) {
        auto it = sh.cells.lower_bound(Sheet::key(c, d.r1));
        auto end = sh.cells.upper_bound(Sheet::key(c, d.r2));
        sh.cells.erase(it, end);
    }
}

void Sheet::copy(const Range& f, int toC, int toR) {
    int dc = toC - f.c1, dr = toR - f.r1;
    auto src = grab(*this, f);
    Range d(f.c1 + dc, f.r1 + dr, std::min(MAXCOL - 1, f.c2 + dc), std::min(MAXROW - 1, f.r2 + dr));
    clearArea(*this, d);
    for (auto& kv : src) {
        int c = (int)(kv.first >> 16) + dc, r = (int)(kv.first & 0xFFFF) + dr;
        if (c >= MAXCOL || r >= MAXROW) continue;
        Cell cl = kv.second;
        if (cl.kind == C_FORMULA) cl.expr = shiftNode(cl.expr, dc, dr);
        cells[key(c, r)] = cl;
    }
}

void Sheet::copyTo(const Range& f, const Range& t) {
    int repR = f.rows() == 1 ? t.rows() : 1;
    int repC = f.cols() == 1 ? t.cols() : 1;
    for (int i = 0; i < repR; ++i)
        for (int j = 0; j < repC; ++j) copy(f, t.c1 + j, t.r1 + i);
    changed();
}

void Sheet::move(const Range& f, int toC, int toR) {
    int dc = toC - f.c1, dr = toR - f.r1;
    if (!dc && !dr) return;
    Range d(f.c1 + dc, f.r1 + dr, std::min(MAXCOL - 1, f.c2 + dc), std::min(MAXROW - 1, f.r2 + dr));
    auto src = grab(*this, f);
    clearArea(*this, f);
    clearArea(*this, d);
    for (auto& kv : src) {
        int c = (int)(kv.first >> 16) + dc, r = (int)(kv.first & 0xFFFF) + dr;
        if (c < MAXCOL && r < MAXROW) cells[key(c, r)] = kv.second;
    }
    auto one = [&](Ref& r) {
        if (r.bad) return;
        if (f.contains(r.col, r.row)) {
            r.col += dc;
            r.row += dr;
            if (r.col >= MAXCOL || r.row >= MAXROW) r.bad = true;
        } else if (d.contains(r.col, r.row)) r.bad = true;  // its cell was written over
    };
    auto two = [&](Ref& a, Ref& b) {
        if (a.bad || b.bad) return;
        if (f.contains(a.col, a.row) && f.contains(b.col, b.row)) { one(a); one(b); return; }
        bool ia = f.contains(a.col, a.row), ib = f.contains(b.col, b.row);
        if (ia) { a.col += dc; a.row += dr; }
        if (ib) { b.col += dc; b.row += dr; }
    };
    forEachRefHolder(*this, one, two);
    changed();
}

// ---------------------------------------------------------------- range commands
void Sheet::eraseRange(const Range& rg) {
    for (int c = rg.c1; c <= rg.c2; ++c) {
        auto it = cells.lower_bound(key(c, rg.r1));
        auto end = cells.upper_bound(key(c, rg.r2));
        std::vector<int> rows;
        for (; it != end; ++it) rows.push_back((int)(it->first & 0xFFFF));
        for (int r : rows) erase(c, r);
    }
    changed();
}

void Sheet::formatRange(const Range& rg, uint8_t fmt) {
    for (int c = rg.c1; c <= rg.c2; ++c)
        for (int r = rg.r1; r <= rg.r2; ++r) {
            if ((fmt & 0x7F) == F_DEFAULT) {
                Cell* cl = getMut(c, r);
                if (!cl) continue;
                cl->fmt = (uint8_t)((cl->fmt & F_PROT) | F_DEFAULT);
                if (cl->kind == C_EMPTY && cl->fmt == (F_DEFAULT | F_PROT)) cells.erase(key(c, r));
                continue;
            }
            Cell& cl = at(c, r);
            cl.fmt = (uint8_t)((cl.fmt & F_PROT) | (fmt & 0x7F));
        }
}

void Sheet::protectRange(const Range& rg, bool on) {
    for (int c = rg.c1; c <= rg.c2; ++c)
        for (int r = rg.r1; r <= rg.r2; ++r) {
            if (on) {
                Cell* cl = getMut(c, r);
                if (!cl) continue;
                cl->fmt |= F_PROT;
                if (cl->kind == C_EMPTY && cl->fmt == (F_DEFAULT | F_PROT)) cells.erase(key(c, r));
            } else at(c, r).fmt &= (uint8_t)~F_PROT;
        }
}

void Sheet::labelRange(const Range& rg, char prefix) {
    for (int c = rg.c1; c <= rg.c2; ++c) {
        auto it = cells.lower_bound(key(c, rg.r1));
        auto end = cells.upper_bound(key(c, rg.r2));
        for (; it != end; ++it)
            if (it->second.kind == C_LABEL) it->second.prefix = prefix;
    }
}

static Cell valueCell(const Cell& s) {
    Cell o;
    o.fmt = s.fmt;
    if (s.kind != C_FORMULA) return s;
    switch (s.val.t) {
        case V_NUM: o.kind = C_NUM; o.num = s.val.n; break;
        case V_STR: o.kind = C_LABEL; o.text = s.val.s; o.prefix = '\''; break;
        case V_EMPTY: o.kind = C_NUM; o.num = 0; break;
        default: {  // ERR / NA stay as @ERR / @NA
            o.kind = C_FORMULA;
            auto n = std::make_shared<Node>();
            n->op = N_FUNC;
            n->fn = findFunction(s.val.t == V_NA ? "NA" : "ERR");
            o.expr = n;
            o.val = s.val;
        }
    }
    return o;
}

void Sheet::valuesOf(const Range& f, int toC, int toR) {
    int dc = toC - f.c1, dr = toR - f.r1;
    auto src = grab(*this, f);
    clearArea(*this, Range(toC, toR, std::min(MAXCOL - 1, f.c2 + dc), std::min(MAXROW - 1, f.r2 + dr)));
    for (auto& kv : src) {
        int c = (int)(kv.first >> 16) + dc, r = (int)(kv.first & 0xFFFF) + dr;
        if (c < MAXCOL && r < MAXROW) cells[key(c, r)] = valueCell(kv.second);
    }
    changed();
}

void Sheet::transpose(const Range& f, int toC, int toR) {
    auto src = grab(*this, f);
    clearArea(*this, Range(toC, toR, std::min(MAXCOL - 1, toC + f.rows() - 1), std::min(MAXROW - 1, toR + f.cols() - 1)));
    for (auto& kv : src) {
        int c = (int)(kv.first >> 16), r = (int)(kv.first & 0xFFFF);
        int nc = toC + (r - f.r1), nr = toR + (c - f.c1);
        if (nc < MAXCOL && nr < MAXROW) cells[key(nc, nr)] = valueCell(kv.second);
    }
    changed();
}

void Sheet::fill(const Range& rg, double start, double step, double stop) {
    double v = start;
    for (int c = rg.c1; c <= rg.c2; ++c)
        for (int r = rg.r1; r <= rg.r2; ++r) {
            if ((step >= 0 && v > stop) || (step < 0 && v < stop)) goto done;
            {
                Cell& cl = at(c, r);
                uint8_t f = cl.fmt;
                cl = Cell{};
                cl.fmt = f;
                cl.kind = C_NUM;
                cl.num = v;
            }
            v += step;
        }
done:
    changed();
}

void Sheet::sort(const Range& data, int key1, bool asc1, int key2, bool asc2) {
    int n = data.rows();
    struct K {
        int kind;  // 0 blank, 1 number, 2 label
        double n;
        std::string s;
    };
    auto keyOf = [&](int col, int r) {
        K k{0, 0, ""};
        if (col < 0) return k;
        Value v = value(col, r);
        if (v.t == V_NUM) { k.kind = 1; k.n = v.n; }
        else if (v.t == V_STR) {
            k.kind = 2;
            for (char ch : v.s) k.s += (char)std::toupper((unsigned char)ch);
        } else if (v.t == V_ERR || v.t == V_NA) { k.kind = 1; k.n = -1e300; }
        return k;
    };
    auto cmp = [](const K& a, const K& b) {
        if (a.kind != b.kind) return a.kind < b.kind ? -1 : 1;
        if (a.kind == 1) return a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
        if (a.kind == 2) return a.s < b.s ? -1 : a.s > b.s ? 1 : 0;
        return 0;
    };
    std::vector<int> perm(n);
    std::vector<K> k1(n), k2(n);
    for (int i = 0; i < n; ++i) {
        perm[i] = i;
        k1[i] = keyOf(key1, data.r1 + i);
        k2[i] = keyOf(key2, data.r1 + i);
    }
    std::stable_sort(perm.begin(), perm.end(), [&](int a, int b) {
        int c = cmp(k1[a], k1[b]);
        if (c) return asc1 ? c < 0 : c > 0;
        c = cmp(k2[a], k2[b]);
        if (c) return asc2 ? c < 0 : c > 0;
        return false;
    });
    auto src = grab(*this, data);
    std::vector<std::vector<std::pair<int, Cell>>> rows(n);
    for (auto& kv : src) rows[(kv.first & 0xFFFF) - data.r1].push_back({(int)(kv.first >> 16), kv.second});
    clearArea(*this, data);
    for (int i = 0; i < n; ++i) {
        int from = perm[i];
        for (auto& pc : rows[from]) {
            Cell cl = pc.second;
            if (cl.kind == C_FORMULA) cl.expr = shiftNode(cl.expr, 0, i - from);
            cells[key(pc.first, data.r1 + i)] = cl;
        }
    }
    changed();
}

void Sheet::clear() { *this = Sheet(); }

// ---------------------------------------------------------------- text formats
static std::vector<std::string> csvFields(const std::string& line, char sep, std::vector<bool>* quoted) {
    std::vector<std::string> out;
    std::string cell;
    bool q = false, wasQ = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char ch = line[i];
        if (ch == '"') {
            if (q && i + 1 < line.size() && line[i + 1] == '"') { cell += '"'; ++i; }
            else { q = !q; wasQ = true; }
        } else if (ch == sep && !q) {
            out.push_back(cell);
            if (quoted) quoted->push_back(wasQ);
            cell.clear();
            wasQ = false;
        } else cell += ch;
    }
    out.push_back(cell);
    if (quoted) quoted->push_back(wasQ);
    return out;
}

bool Sheet::loadCSV(const std::string& t0, int atC, int atR, bool asText) {
    std::string t = t0;
    if (t.size() >= 3 && (unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB) t.erase(0, 3);
    // not UTF-8? take it as Windows ANSI / DOS: keep bytes < 0x80, map the rest via CP437
    bool utf8 = true;
    for (size_t i = 0; i < t.size(); ++i) {
        unsigned char ch = t[i];
        if (ch < 0x80) continue;
        int n = (ch & 0xE0) == 0xC0 ? 1 : (ch & 0xF0) == 0xE0 ? 2 : (ch & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || i + n >= t.size() + 0) { utf8 = false; break; }
        for (int k = 1; k <= n; ++k)
            if (i + k >= t.size() || ((unsigned char)t[i + k] & 0xC0) != 0x80) utf8 = false;
        if (!utf8) break;
        i += n;
    }
    if (!utf8) t = cp437ToUtf8(t);
    int r = atR, rowsRead = 0;
    size_t a = 0;
    while (a < t.size() && r < MAXROW) {
        size_t b = t.find('\n', a);
        std::string line = t.substr(a, b == std::string::npos ? std::string::npos : b - a);
        a = b == std::string::npos ? t.size() : b + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        ++rowsRead;
        if (asText) {
            if (!line.empty()) {
                Cell& cl = at(atC, r);
                cl.kind = C_LABEL;
                cl.prefix = '\'';
                cl.text = line.substr(0, 240);
            }
            ++r;
            continue;
        }
        char sep = line.find('\t') != std::string::npos ? '\t'
                   : (line.find(';') != std::string::npos && line.find(',') == std::string::npos) ? ';' : ',';
        std::vector<bool> qd;
        auto f = csvFields(line, sep, &qd);
        for (size_t i = 0; i < f.size() && atC + (int)i < MAXCOL; ++i) {
            std::string v = f[i];
            if (v.empty()) continue;
            Cell& cl = at(atC + (int)i, r);
            uint8_t fm = cl.fmt;
            cl = Cell{};
            cl.fmt = fm;
            std::string n;
            for (char ch : v)
                if (ch != ' ' && ch != ',' && ch != '$') n += ch;
            char* e = nullptr;
            double d = n.empty() ? 0 : std::strtod(n.c_str(), &e);
            if (!qd[i] && !n.empty() && e && *e == 0) {
                cl.kind = C_NUM;
                cl.num = d;
            } else {
                cl.kind = C_LABEL;
                cl.prefix = '\'';
                cl.text = v.substr(0, 240);
            }
        }
        ++r;
    }
    changed();
    return rowsRead > 0;
}

std::string Sheet::saveCSV(const Range& rg) const {
    std::string o;
    for (int r = rg.r1; r <= rg.r2; ++r) {
        std::string line;
        for (int c = rg.c1; c <= rg.c2; ++c) {
            if (c > rg.c1) line += ',';
            Value v = value(c, r);
            if (v.t == V_NUM) {
                char b[40];
                std::snprintf(b, sizeof b, "%.15g", v.n);
                line += b;
            } else if (v.t == V_STR) {
                bool q = v.s.find_first_of(",\"\n\r") != std::string::npos || (!v.s.empty() && (v.s[0] == ' ' || v.s.back() == ' '));
                if (!q) {  // text that looks like a number keeps its quotes so it stays text
                    char* e = nullptr;
                    std::strtod(v.s.c_str(), &e);
                    q = !v.s.empty() && e && *e == 0;
                }
                if (q) {
                    line += '"';
                    for (char ch : v.s) line += ch == '"' ? std::string("\"\"") : std::string(1, ch);
                    line += '"';
                } else line += v.s;
            } else if (v.t == V_ERR) line += "ERR";
            else if (v.t == V_NA) line += "NA";
        }
        o += line + "\r\n";
    }
    return o;
}

std::vector<std::string> Sheet::printLines(const Range& rg, bool asFormulas) const {
    std::vector<std::string> out;
    if (asFormulas) {
        for (int r = rg.r1; r <= rg.r2; ++r)
            for (int c = rg.c1; c <= rg.c2; ++c) {
                const Cell* cl = get(c, r);
                if (!cl || cl->kind == C_EMPTY) continue;
                std::string l = cellName(c, r) + ": ";
                std::string ft = formatTag(cl->fmt);
                if (!ft.empty()) l += ft + " ";
                if (width[c]) l += "[W" + std::to_string(width[c]) + "] ";
                out.push_back(l + contents(c, r));
            }
        return out;
    }
    for (int r = rg.r1; r <= rg.r2; ++r) {
        std::string l = rowText(r, rg.c1, rg.c2);
        while (!l.empty() && l.back() == ' ') l.pop_back();
        out.push_back(l);
    }
    return out;
}

}  // namespace sheet
