// fcdb.cpp - see fcdb.h
#include "fcdb.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fc {

static std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
// characters (UTF-8 aware) - the form is laid out in screen columns
static std::vector<std::string> chars(const std::string& s) {
    std::vector<std::string> v;
    for (size_t i = 0; i < s.size();) {
        size_t n = 1;
        unsigned char c = (unsigned char)s[i];
        if (c >= 0xF0) n = 4;
        else if (c >= 0xE0) n = 3;
        else if (c >= 0xC0) n = 2;
        v.push_back(s.substr(i, n));
        i += n;
    }
    return v;
}

std::vector<Field> parseForm(const std::vector<std::string>& lines) {
    std::vector<Field> out;
    for (int ln = 0; ln < (int)lines.size(); ++ln) {
        std::vector<std::string> c = chars(lines[ln]);
        int n = (int)c.size();
        // the colons that end labels
        std::vector<int> colons;
        for (int i = 0; i < n; ++i)
            if (c[i] == ":") colons.push_back(i);
        int segStart = 0;
        std::vector<Field> lineFields;
        for (size_t k = 0; k < colons.size(); ++k) {
            int col = colons[k];
            // the label starts after the last run of two or more spaces before the colon
            int ls = segStart;
            for (int i = col - 1; i > segStart; --i)
                if (c[i] == " " && c[i - 1] == " ") {
                    ls = i + 1;
                    break;
                }
            std::string label;
            for (int i = ls; i < col; ++i) label += c[i];
            label = trim(label);
            if (label.empty()) {
                segStart = col + 1;
                continue;
            }
            // the previous field ends where this label starts
            if (!lineFields.empty()) {
                Field& p = lineFields.back();
                p.width = std::max(1, ls - 1 - p.col);
            }
            Field f;
            f.name = label;
            f.line = ln;
            f.col = col + 2 <= n ? col + 2 : col + 1;  // a space after the colon
            f.width = 1;
            lineFields.push_back(f);
            segStart = col + 1;
        }
        if (!lineFields.empty()) lineFields.back().width = std::max(1, 78 - lineFields.back().col);
        for (auto& f : lineFields) out.push_back(f);
    }
    // the same name twice: number them
    std::map<std::string, int> seen;
    for (auto& f : out) {
        int& k = seen[lower(f.name)];
        if (k++) f.name += " " + std::to_string(k);
    }
    return out;
}

bool Db::setForm(const std::vector<std::string>& lines, std::string& err) {
    std::vector<Field> nf = parseForm(lines);
    if (nf.empty()) {
        err = "The form has no fields: end each field's name with a colon (Name:)";
        return false;
    }
    std::vector<std::vector<std::string>> nr;
    for (auto& r : recs) {
        std::vector<std::string> v(nf.size());
        for (size_t i = 0; i < nf.size(); ++i) {
            int old = field(nf[i].name);
            if (old >= 0 && old < (int)r.size()) v[i] = r[old];
        }
        nr.push_back(v);
    }
    form = lines;
    fields = nf;
    recs = nr;
    dirty = true;
    return true;
}

int Db::field(const std::string& name) const {
    std::string n = lower(trim(name));
    for (int i = 0; i < (int)fields.size(); ++i)
        if (lower(fields[i].name) == n) return i;
    return -1;
}

static bool isNum(const std::string& s, double& v) {
    std::string t;
    for (char c : s)
        if (c != ',' && c != '$' && c != ' ') t += c;
    if (t.empty()) return false;
    char* e = nullptr;
    v = std::strtod(t.c_str(), &e);
    return e && *e == 0;
}
// dates as m/d/y compare as dates
static bool isDate(const std::string& s, long& key) {
    int m, d, y;
    char a, b;
    if (std::sscanf(s.c_str(), "%d%c%d%c%d", &m, &a, &d, &b, &y) == 5 && (a == '/' || a == '-') && a == b && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
        if (y < 100) y += y < 50 ? 2000 : 1900;
        key = y * 10000L + m * 100 + d;
        return true;
    }
    return false;
}
static int cmpVal(const std::string& a, const std::string& b) {
    double x, y;
    long dx, dy;
    if (isNum(a, x) && isNum(b, y)) return x < y ? -1 : x > y ? 1 : 0;
    if (isDate(a, dx) && isDate(b, dy)) return dx < dy ? -1 : dx > dy ? 1 : 0;
    std::string la = lower(trim(a)), lb = lower(trim(b));
    return la < lb ? -1 : la > lb ? 1 : 0;
}

bool Db::matches(const std::string& value0, const std::string& crit0) {
    std::string crit = trim(crit0), value = trim(value0);
    if (crit.empty()) return true;
    if (crit[0] == '/') return !matches(value, crit.substr(1));
    size_t r = crit.find("->");
    if (r != std::string::npos) {
        std::string lo = trim(crit.substr(0, r)), hi = trim(crit.substr(r + 2));
        if (value.empty()) return false;
        return (lo.empty() || cmpVal(value, lo) >= 0) && (hi.empty() || cmpVal(value, hi) <= 0);
    }
    if (crit.rfind(">=", 0) == 0) return !value.empty() && cmpVal(value, crit.substr(2)) >= 0;
    if (crit.rfind("<=", 0) == 0) return !value.empty() && cmpVal(value, crit.substr(2)) <= 0;
    if (crit[0] == '>') return !value.empty() && cmpVal(value, crit.substr(1)) > 0;
    if (crit[0] == '<') return !value.empty() && cmpVal(value, crit.substr(1)) < 0;
    if (crit[0] == '=') crit = trim(crit.substr(1));
    // .. wildcards
    std::string lv = lower(value), lc = lower(crit);
    if (lc.find("..") == std::string::npos) {
        double a, b;
        if (isNum(lv, a) && isNum(lc, b)) return a == b;
        return lv == lc;
    }
    std::vector<std::string> parts;
    size_t s = 0;
    for (;;) {
        size_t e = lc.find("..", s);
        parts.push_back(lc.substr(s, e == std::string::npos ? std::string::npos : e - s));
        if (e == std::string::npos) break;
        s = e + 2;
    }
    size_t pos = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const std::string& p = parts[i];
        if (p.empty()) continue;
        if (i == 0) {
            if (lv.compare(0, p.size(), p) != 0) return false;
            pos = p.size();
            continue;
        }
        if (i == parts.size() - 1) {
            return lv.size() >= pos + p.size() && lv.compare(lv.size() - p.size(), p.size(), p) == 0;
        }
        size_t f = lv.find(p, pos);
        if (f == std::string::npos) return false;
        pos = f + p.size();
    }
    return true;
}

std::vector<int> Db::search(const std::vector<std::string>& crit) const {
    std::vector<int> r;
    for (int i = 0; i < (int)recs.size(); ++i) {
        bool ok = true;
        for (size_t f = 0; f < crit.size() && f < fields.size() && ok; ++f)
            if (!crit[f].empty() && !matches(f < recs[i].size() ? recs[i][f] : "", crit[f])) ok = false;
        if (ok) r.push_back(i);
    }
    return r;
}

void Db::sort(int f, bool desc) {
    if (f < 0 || f >= (int)fields.size()) return;
    std::stable_sort(recs.begin(), recs.end(), [&](const std::vector<std::string>& a, const std::vector<std::string>& b) {
        std::string x = f < (int)a.size() ? a[f] : "", y = f < (int)b.size() ? b[f] : "";
        if (x.empty() != y.empty()) return y.empty();  // blanks last
        int c = cmpVal(x, y);
        return desc ? c > 0 : c < 0;
    });
    dirty = true;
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

bool Db::save(std::string& err) {
    if (path.empty()) {
        err = "The database has no file name";
        return false;
    }
    std::ostringstream o;
    o << "RWFIRSTCHOICE\t1\n";
    for (auto& l : form) o << "L\t" << esc(l) << "\n";
    for (auto& r : recs) {
        o << "R";
        for (size_t i = 0; i < fields.size(); ++i) o << "\t" << esc(i < r.size() ? r[i] : "");
        o << "\n";
    }
    std::string d = o.str();
    FILE* f = openU(path, "wb");
    if (!f) {
        err = "Cannot write " + path;
        return false;
    }
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    ok = std::fclose(f) == 0 && ok;
    if (!ok) {
        err = "Disk full?";
        return false;
    }
    dirty = false;
    return true;
}

bool Db::load(const std::string& p, std::string& err) {
    FILE* f = openU(p, "rb");
    if (!f) {
        err = "Cannot open " + p;
        return false;
    }
    std::string data;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    std::fclose(f);
    if (data.compare(0, 14, "RWFIRSTCHOICE\t") != 0) {
        err = "Not a First Choice database";
        return false;
    }
    std::vector<std::string> lines;
    std::vector<std::vector<std::string>> rs;
    std::istringstream in(data);
    std::string l;
    std::getline(in, l);
    while (std::getline(in, l)) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.compare(0, 2, "L\t") == 0) lines.push_back(unesc(l.substr(2)));
        else if (!l.empty() && l[0] == 'R') {
            std::vector<std::string> v;
            size_t s = 1;
            while (s < l.size() && l[s] == '\t') {
                size_t e = l.find('\t', s + 1);
                v.push_back(unesc(l.substr(s + 1, e == std::string::npos ? std::string::npos : e - s - 1)));
                if (e == std::string::npos) break;
                s = e;
            }
            rs.push_back(v);
        }
    }
    std::vector<Field> nf = parseForm(lines);
    if (nf.empty()) {
        err = "The database's form has no fields";
        return false;
    }
    for (auto& r : rs) r.resize(nf.size());
    form = lines;
    fields = nf;
    recs = rs;
    path = p;
    dirty = false;
    return true;
}

void Db::sample() {
    std::string err;
    setForm({"",
             "  Name: ..........................          Phone: ...............",
             "",
             "  Company: ..........................",
             "  Address: ..........................",
             "  City: ...................   State: ...   Zip: ..........",
             "",
             "  Last contact: ........   Amount: ........",
             "",
             "  Notes: ...................................................."},
            err);
    // the dots only show how wide the fields are
    for (auto& l : form)
        for (auto& c : l)
            if (c == '.') c = ' ';
    fields = parseForm(form);
    recs = {
        {"Sarah Lee", "(555) 010-0101", "Lee & Partners", "12 Elm Street", "Boston", "MA", "02110", "09/14/26", "1,250", "Wants the new catalogue"},
        {"Bob Grant", "(555) 010-0144", "Grant Hardware", "400 Main Street", "Chicago", "IL", "60601", "10/02/26", "320", ""},
        {"Lisa Park", "(555) 010-0190", "Park Design", "77 Pine Avenue", "Denver", "CO", "80202", "08/21/26", "2,900", "Call before the 15th"},
        {"Tom Reyes", "(555) 010-0133", "Reyes Imports", "5 Harbor Road", "Boston", "MA", "02109", "10/11/26", "75", ""},
    };
    for (auto& r : recs) r.resize(fields.size());
    dirty = false;
}

std::string Db::csv() const {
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
    for (size_t i = 0; i < fields.size(); ++i) o += (i ? "," : "") + q(fields[i].name);
    o += "\r\n";
    for (auto& r : recs) {
        for (size_t i = 0; i < fields.size(); ++i) o += (i ? "," : "") + q(i < r.size() ? r[i] : "");
        o += "\r\n";
    }
    return o;
}

}  // namespace fc
