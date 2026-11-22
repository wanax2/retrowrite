// frames.cpp - see frames.h
#include "frames.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fw {

const char* typeName(int t) {
    static const char* n[] = {"Empty", "Word", "Spreadsheet", "Database", "Graph", "Outline"};
    return t >= 0 && t < FT_COUNT ? n[t] : "?";
}
const char* graphName(int k) {
    static const char* n[] = {"Bar", "Stacked bar", "Line", "Pie"};
    return k >= 0 && k < GK_COUNT ? n[k] : "?";
}

static std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// ---------------------------------------------------------------- base64
std::string b64enc(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        unsigned v = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8 | (unsigned char)in[i + 2];
        o += t[v >> 18];
        o += t[(v >> 12) & 63];
        o += t[(v >> 6) & 63];
        o += t[v & 63];
    }
    if (i + 1 == in.size()) {
        unsigned v = (unsigned char)in[i] << 16;
        o += t[v >> 18];
        o += t[(v >> 12) & 63];
        o += "==";
    } else if (i + 2 == in.size()) {
        unsigned v = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8;
        o += t[v >> 18];
        o += t[(v >> 12) & 63];
        o += t[(v >> 6) & 63];
        o += '=';
    }
    return o;
}
std::string b64dec(const std::string& in) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string o;
    unsigned buf = 0;
    int bits = 0;
    for (char c : in) {
        int v = val(c);
        if (v < 0) continue;
        buf = buf << 6 | (unsigned)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            o += (char)((buf >> bits) & 255);
        }
    }
    return o;
}

// ---------------------------------------------------------------- the desktop
Desktop::Desktop() { clear(); }

void Desktop::clear() {
    frames.clear();
    order.clear();
    path.clear();
    dirty = false;
}

Frame* Desktop::get(int id) {
    if (id < 0 || id >= (int)frames.size() || !frames[id] || frames[id]->deleted) return nullptr;
    return frames[id].get();
}

int Desktop::create(int type, const std::string& label, int parent) {
    auto f = std::make_unique<Frame>();
    f->id = (int)frames.size();
    f->type = type;
    f->label = label;
    f->parent = parent;
    if (type == FT_SHEET) {
        f->sheet = std::make_unique<sheet::Sheet>();
        f->w = 46;
        f->h = 12;
    }
    if (type == FT_DB) {
        f->fields = {"Name", "Phone", "City"};
        f->w = 50;
        f->h = 10;
    }
    if (type == FT_GRAPH) {
        f->w = 40;
        f->h = 12;
    }
    if (type == FT_OUTLINE) {
        f->w = 36;
        f->h = 10;
    }
    // cascade from the last frame
    if (parent < 0 && !order.empty()) {
        Frame* last = get(order.back());
        if (last) {
            f->x = last->x + 3;
            f->y = last->y + 2;
        }
        if (f->x > 40) f->x = 2;
        if (f->y > 12) f->y = 1;
    }
    int id = f->id;
    frames.push_back(std::move(f));
    if (parent < 0) order.push_back(id);
    else if (Frame* p = get(parent)) p->kids.push_back(id);
    dirty = true;
    return id;
}

void Desktop::remove(int id) {
    Frame* f = get(id);
    if (!f) return;
    for (int k : std::vector<int>(f->kids)) remove(k);
    f->deleted = true;
    order.erase(std::remove(order.begin(), order.end(), id), order.end());
    if (f->parent >= 0)
        if (Frame* p = get(f->parent)) p->kids.erase(std::remove(p->kids.begin(), p->kids.end(), id), p->kids.end());
    for (auto& g : frames)
        if (g && !g->deleted && g->type == FT_GRAPH && g->source == id) g->source = -1;
    dirty = true;
}

int Desktop::copy(int id) {
    Frame* f = get(id);
    if (!f) return -1;
    int n = create(f->type, f->label + " copy", -1);
    Frame* c = get(n);
    f = get(id);
    c->x = std::min(f->x + 2, 70);
    c->y = std::min(f->y + 1, 18);
    c->w = f->w;
    c->h = f->h;
    c->text = f->text;
    if (f->sheet) {
        std::string err;
        c->sheet->loadWK1(f->sheet->saveWK1(), err);
    }
    c->fields = f->fields;
    c->rows = f->rows;
    c->graphKind = f->graphKind;
    c->source = f->source;
    c->range = f->range;
    c->rowsAreSeries = f->rowsAreSeries;
    for (int k : f->kids) {  // an outline: copy its entries too
        int kc = copy(k);
        if (kc < 0) continue;
        Frame* kf = get(kc);
        order.erase(std::remove(order.begin(), order.end(), kc), order.end());
        kf->parent = n;
        kf->label = get(k)->label;
        get(n)->kids.push_back(kc);
    }
    return n;
}

void Desktop::toFront(int id) {
    auto it = std::find(order.begin(), order.end(), id);
    if (it == order.end()) return;
    order.erase(it);
    order.push_back(id);
}
void Desktop::toBack(int id) {
    auto it = std::find(order.begin(), order.end(), id);
    if (it == order.end()) return;
    order.erase(it);
    order.insert(order.begin(), id);
}

int Desktop::find(const std::string& label) const {
    std::string l = lower(label);
    for (const auto& f : frames)
        if (f && !f->deleted && lower(f->label) == l) return f->id;
    return -1;
}

std::vector<int> Desktop::live() const {
    std::vector<int> r;
    for (const auto& f : frames)
        if (f && !f->deleted) r.push_back(f->id);
    return r;
}

std::string Desktop::number(int id) const {
    std::string n;
    int cur = id;
    while (cur >= 0 && cur < (int)frames.size() && frames[cur] && frames[cur]->parent >= 0) {
        const Frame& p = *frames[frames[cur]->parent];
        int i = (int)(std::find(p.kids.begin(), p.kids.end(), cur) - p.kids.begin()) + 1;
        n = std::to_string(i) + (n.empty() ? "" : "." + n);
        cur = p.id;
    }
    return n;
}

bool Desktop::graphData(const Frame& g, std::vector<std::vector<double>>& series, std::vector<std::string>& labels, std::string& err) {
    series.clear();
    labels.clear();
    Frame* src = get(g.source);
    if (!src || !src->sheet) {
        err = "No spreadsheet frame for this graph (Graphs: choose a range in a spreadsheet frame)";
        return false;
    }
    sheet::Range r;
    if (!src->sheet->rangeOf(g.range, r)) {
        err = "The graph's range is not valid: " + g.range;
        return false;
    }
    const sheet::Sheet& s = *src->sheet;
    // along columns: the first column holds labels when it is text
    bool across = g.rowsAreSeries;
    int nItems = across ? r.cols() : r.rows();
    int nSeries = across ? r.rows() : r.cols();
    auto cell = [&](int item, int ser) { return across ? s.value(r.c1 + item, r.r1 + ser) : s.value(r.c1 + ser, r.r1 + item); };
    int firstSer = 0;
    bool labelCol = true;
    for (int i = 0; i < nItems; ++i)
        if (cell(i, 0).t == sheet::V_NUM) labelCol = false;
    if (labelCol && nSeries > 1) firstSer = 1;
    for (int i = 0; i < nItems; ++i) {
        sheet::Value v = cell(i, 0);
        labels.push_back(firstSer ? (v.t == sheet::V_STR ? v.s : std::string()) : std::to_string(i + 1));
    }
    for (int k = firstSer; k < nSeries; ++k) {
        std::vector<double> v;
        for (int i = 0; i < nItems; ++i) {
            sheet::Value x = cell(i, k);
            v.push_back(x.t == sheet::V_NUM ? x.n : 0);
        }
        series.push_back(v);
    }
    if (series.empty()) {
        err = "No numbers in " + g.range;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- printing / export
std::vector<std::string> Desktop::printLines(int id, int width) {
    std::vector<std::string> out;
    Frame* f = get(id);
    if (!f) return out;
    auto wrapPara = [&](const std::string& para, const std::string& indent) {
        std::string line;
        std::istringstream in(para);
        std::string w;
        while (in >> w) {
            if (!line.empty() && (int)(line.size() + 1 + w.size() + indent.size()) > width) {
                out.push_back(indent + line);
                line.clear();
            }
            line += (line.empty() ? "" : " ") + w;
        }
        out.push_back(indent + line);
    };
    switch (f->type) {
        case FT_WORD:
        case FT_EMPTY: {
            std::istringstream in(f->text);
            std::string p;
            while (std::getline(in, p)) wrapPara(p, "");
            break;
        }
        case FT_SHEET: {
            if (f->sheet->empty()) break;
            out = f->sheet->printLines(f->sheet->extent(), false);
            break;
        }
        case FT_DB: {
            std::vector<size_t> w(f->fields.size(), 4);
            for (size_t i = 0; i < f->fields.size(); ++i) w[i] = std::max(w[i], f->fields[i].size());
            for (auto& r : f->rows)
                for (size_t i = 0; i < r.size() && i < w.size(); ++i) w[i] = std::max(w[i], r[i].size());
            auto row = [&](const std::vector<std::string>& v) {
                std::string l;
                for (size_t i = 0; i < w.size(); ++i) {
                    std::string c = i < v.size() ? v[i] : "";
                    l += c + std::string(w[i] - std::min(w[i], c.size()) + 2, ' ');
                }
                while (!l.empty() && l.back() == ' ') l.pop_back();
                return l;
            };
            out.push_back(row(f->fields));
            std::string rule;
            for (size_t i = 0; i < w.size(); ++i) rule += std::string(w[i], '-') + "  ";
            out.push_back(rule);
            for (auto& r : f->rows) out.push_back(row(r));
            break;
        }
        case FT_GRAPH: {
            std::vector<std::vector<double>> s;
            std::vector<std::string> l;
            std::string err;
            out.push_back(std::string(graphName(f->graphKind)) + " graph of " + f->range);
            if (graphData(*f, s, l, err))
                for (size_t i = 0; i < l.size(); ++i) {
                    std::string line = "  " + (l[i].empty() ? std::to_string(i + 1) : l[i]) + ":";
                    for (auto& ser : s) {
                        char b[32];
                        std::snprintf(b, sizeof b, " %g", i < ser.size() ? ser[i] : 0.0);
                        line += b;
                    }
                    out.push_back(line);
                }
            else out.push_back("  " + err);
            break;
        }
        case FT_OUTLINE: {
            if (!f->text.empty()) {
                std::istringstream in(f->text);
                std::string p;
                while (std::getline(in, p)) wrapPara(p, "");
                out.push_back("");
            }
            for (int k : f->kids) {
                Frame* kf = get(k);
                if (!kf) continue;
                out.push_back(number(k) + "  " + kf->label);
                for (const std::string& l : printLines(k, width - 4)) out.push_back("    " + l);
                out.push_back("");
            }
            break;
        }
    }
    return out;
}

std::string Desktop::csv(int id) {
    Frame* f = get(id);
    if (!f) return "";
    auto q = [](const std::string& s) {
        if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
        std::string o = "\"";
        for (char c : s) {
            if (c == '"') o += "\"\"";
            else o += c;
        }
        return o + "\"";
    };
    std::string o;
    if (f->type == FT_DB) {
        for (size_t i = 0; i < f->fields.size(); ++i) o += (i ? "," : "") + q(f->fields[i]);
        o += "\r\n";
        for (auto& r : f->rows) {
            for (size_t i = 0; i < f->fields.size(); ++i) o += (i ? "," : "") + q(i < r.size() ? r[i] : "");
            o += "\r\n";
        }
        return o;
    }
    if (f->sheet && !f->sheet->empty()) return f->sheet->saveCSV(f->sheet->extent());
    return o;
}

// ---------------------------------------------------------------- files
namespace {
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\t') o += "\\t";
        else if (c == '\n') o += "\\n";
        else if (c != '\r') o += c;
    }
    return o;
}
std::string unesc(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            o += n == 't' ? '\t' : n == 'n' ? '\n' : n;
        } else {
            o += s[i];
        }
    }
    return o;
}
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> f;
    size_t s = 0;
    for (;;) {
        size_t e = line.find('\t', s);
        f.push_back(unesc(line.substr(s, e == std::string::npos ? std::string::npos : e - s)));
        if (e == std::string::npos) break;
        s = e + 1;
    }
    return f;
}
FILE* openU(const std::string& p, const char* mode) {
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, p.c_str(), -1, &w[0], n);
    std::wstring m(mode, mode + std::strlen(mode));
    return _wfopen(w.c_str(), m.c_str());
#else
    return std::fopen(p.c_str(), mode);
#endif
}
}  // namespace

bool Desktop::save(std::string& err) {
    if (path.empty()) {
        err = "The desktop has no file name";
        return false;
    }
    std::ostringstream o;
    o << "RWFRAMEWORK\t1\n";
    for (int id : live()) {
        Frame& f = *frames[id];
        o << "F\t" << f.id << "\t" << f.parent << "\t" << f.type << "\t" << f.x << "\t" << f.y << "\t" << f.w << "\t" << f.h << "\t"
          << esc(f.label) << "\t" << f.graphKind << "\t" << f.source << "\t" << esc(f.range) << "\t" << (f.rowsAreSeries ? 1 : 0) << "\n";
        if (!f.text.empty()) o << "T\t" << esc(f.text) << "\n";
        if (!f.kids.empty()) {
            o << "K";
            for (int k : f.kids) o << "\t" << k;
            o << "\n";
        }
        if (f.type == FT_DB) {
            o << "DBF";
            for (auto& x : f.fields) o << "\t" << esc(x);
            o << "\n";
            for (auto& r : f.rows) {
                o << "DBR";
                for (auto& x : r) o << "\t" << esc(x);
                o << "\n";
            }
        }
        if (f.sheet) o << "WK1\t" << b64enc(f.sheet->saveWK1()) << "\n";
    }
    o << "O";
    for (int id : order) o << "\t" << id;
    o << "\n";
    std::string data = o.str();
    FILE* fp = openU(path, "wb");
    if (!fp) {
        err = "Cannot write " + path;
        return false;
    }
    bool ok = std::fwrite(data.data(), 1, data.size(), fp) == data.size();
    ok = std::fclose(fp) == 0 && ok;
    if (!ok) {
        err = "Disk full?";
        return false;
    }
    dirty = false;
    return true;
}

bool Desktop::saveAs(const std::string& p, std::string& err) {
    std::string old = path;
    path = p;
    if (!save(err)) {
        path = old;
        return false;
    }
    return true;
}

bool Desktop::load(const std::string& p, std::string& err) {
    FILE* fp = openU(p, "rb");
    if (!fp) {
        err = "Cannot open " + p;
        return false;
    }
    std::string data;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, fp)) > 0) data.append(buf, n);
    std::fclose(fp);
    if (data.compare(0, 12, "RWFRAMEWORK\t") != 0) {
        err = "Not a Framework desktop file";
        return false;
    }
    Desktop d;
    std::map<int, int> idmap;
    struct Pending {
        int id, parent, source;
        std::vector<int> kids;
    };
    std::vector<Pending> pend;
    std::vector<int> ord;
    Frame* cur = nullptr;
    std::istringstream in(data);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> f = fields(line);
        auto num = [&](size_t i) { return i < f.size() ? std::atoi(f[i].c_str()) : 0; };
        const std::string& t = f[0];
        if (t == "F") {
            auto fr = std::make_unique<Frame>();
            fr->id = (int)d.frames.size();
            idmap[num(1)] = fr->id;
            fr->type = std::clamp(num(3), 0, FT_COUNT - 1);
            fr->x = num(4);
            fr->y = num(5);
            fr->w = std::max(8, num(6));
            fr->h = std::max(3, num(7));
            fr->label = f.size() > 8 ? f[8] : "";
            fr->graphKind = std::clamp(num(9), 0, GK_COUNT - 1);
            fr->range = f.size() > 11 ? f[11] : "";
            fr->rowsAreSeries = num(12) != 0;
            if (fr->type == FT_SHEET) fr->sheet = std::make_unique<sheet::Sheet>();
            pend.push_back({fr->id, num(2), num(10), {}});
            cur = fr.get();
            d.frames.push_back(std::move(fr));
        } else if (t == "T" && cur) {
            cur->text = f.size() > 1 ? f[1] : "";
        } else if (t == "K" && cur) {
            for (size_t i = 1; i < f.size(); ++i) pend.back().kids.push_back(std::atoi(f[i].c_str()));
        } else if (t == "DBF" && cur) {
            cur->fields.assign(f.begin() + 1, f.end());
        } else if (t == "DBR" && cur) {
            cur->rows.emplace_back(f.begin() + 1, f.end());
        } else if (t == "WK1" && cur && cur->sheet) {
            std::string e;
            if (f.size() > 1 && !cur->sheet->loadWK1(b64dec(f[1]), e)) {
                err = "A spreadsheet frame could not be read: " + e;
                return false;
            }
        } else if (t == "O") {
            for (size_t i = 1; i < f.size(); ++i) ord.push_back(std::atoi(f[i].c_str()));
        }
    }
    auto mapId = [&](int old) {
        auto it = idmap.find(old);
        return it == idmap.end() ? -1 : it->second;
    };
    for (const Pending& pd : pend) {
        Frame& fr = *d.frames[pd.id];
        fr.parent = pd.parent < 0 ? -1 : mapId(pd.parent);
        fr.source = pd.source < 0 ? -1 : mapId(pd.source);
        for (int k : pd.kids) {
            int m = mapId(k);
            if (m >= 0) fr.kids.push_back(m);
        }
    }
    for (int o : ord) {
        int m = mapId(o);
        if (m >= 0 && d.frames[m]->parent < 0) d.order.push_back(m);
    }
    for (auto& fr : d.frames)  // top-level frames missing from the order
        if (fr->parent < 0 && std::find(d.order.begin(), d.order.end(), fr->id) == d.order.end()) d.order.push_back(fr->id);
    d.path = p;
    d.dirty = false;
    frames = std::move(d.frames);
    order = std::move(d.order);
    path = d.path;
    dirty = false;
    return true;
}

// ---------------------------------------------------------------- the starter desktop
void Desktop::sample() {
    clear();
    int memo = create(FT_WORD, "Memo");
    Frame* m = get(memo);
    m->x = 2;
    m->y = 1;
    m->w = 38;
    m->h = 9;
    m->text = "To: All staff\nRe: Third quarter\n\nSales are up in every region. The Budget frame has the figures and "
              "the chart beside it draws them; change a number and the chart follows.\n\nPress Enter (or +) to go into a "
              "frame, Esc (or -) to come back out.";
    int bud = create(FT_SHEET, "Budget");
    Frame* b = get(bud);
    b->x = 42;
    b->y = 1;
    b->w = 36;
    b->h = 9;
    std::string e;
    sheet::Sheet& s = *b->sheet;
    const char* rows[][2] = {{"Region", "Sales"}, {"North", "120"}, {"South", "95"}, {"East", "143"}, {"West", "88"}};
    for (int r = 0; r < 5; ++r) {
        s.enter(0, r, std::string("'") + rows[r][0], e);
        s.enter(1, r, r == 0 ? std::string("\"") + rows[r][1] : rows[r][1], e);
    }
    s.enter(0, 6, "'Total", e);
    s.enter(1, 6, "@SUM(B2..B5)", e);
    s.recalc();
    int g = create(FT_GRAPH, "Sales chart");
    Frame* gr = get(g);
    gr->x = 42;
    gr->y = 11;
    gr->w = 36;
    gr->h = 11;
    gr->source = bud;
    gr->range = "A2..B5";
    int out = create(FT_OUTLINE, "Report");
    Frame* o = get(out);
    o->x = 2;
    o->y = 11;
    o->w = 38;
    o->h = 11;
    int intro = create(FT_WORD, "Introduction", out);
    get(intro)->text = "This report covers the third quarter.";
    int contacts = create(FT_DB, "Contacts", out);
    Frame* c = get(contacts);
    c->fields = {"Name", "Phone", "City"};
    c->rows = {{"Sarah Lee", "555-0101", "Boston"}, {"Bob Grant", "555-0144", "Chicago"}, {"Lisa Park", "555-0190", "Denver"}};
    create(FT_EMPTY, "Next steps", out);
    dirty = false;
}

}  // namespace fw
