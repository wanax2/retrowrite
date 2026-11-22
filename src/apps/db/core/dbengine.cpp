// dbengine.cpp - work areas, record movement, indexes, programs (.PRG) and the dot-prompt commands
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "xbase.h"

namespace xb {

bool xbReadFile(const std::string& p, std::string& out);
bool xbWriteFile(const std::string& p, const std::string& d);
bool xbFileExists(const std::string& p);
bool xbDeleteFile(const std::string& p);
std::string ndxBuild(const Index& ix);
bool ndxReadHeader(const std::string& path, std::string& expr, bool& unique);

namespace {
[[noreturn]] void fail(const std::string& m) { throw XbError{m}; }

// keyword match: the whole word, or at least its first four letters (dBASE abbreviations)
bool kw(const std::string& w, const char* full) {
    std::string u = upperS(w);
    size_t n = std::strlen(full);
    if (u == full) return true;
    return u.size() >= 4 && u.size() <= n && std::strncmp(full, u.c_str(), u.size()) == 0;
}

std::string trimBoth(const std::string& s) { return trimL(trimR(s)); }

// first word (letters, digits, _) and the rest
std::string firstWord(const std::string& s, std::string& rest) {
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    size_t a = i;
    while (i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '_')) ++i;
    rest = trimBoth(s.substr(i));
    return s.substr(a, i - a);
}

// splits "expr list FOR x WHILE y NEXT 5" into clauses at top-level keywords
struct Clauses {
    std::map<std::string, std::string> v;  // "" = the text before the first keyword
    bool has(const char* k) const { return v.count(k) != 0; }
    std::string get(const char* k) const {
        auto it = v.find(k);
        return it == v.end() ? "" : it->second;
    }
};
Clauses clauses(const std::string& s, const std::vector<const char*>& keys) {
    Clauses c;
    std::string curKey;
    std::string buf;
    int depth = 0;
    char quote = 0;
    size_t i = 0;
    auto flush = [&]() {
        std::string t = trimBoth(buf);
        if (c.v.count(curKey) && !t.empty()) c.v[curKey] += " " + t;
        else if (!c.v.count(curKey) || !t.empty()) c.v[curKey] = t;
        buf.clear();
    };
    while (i < s.size()) {
        char ch = s[i];
        if (quote) {
            if (ch == quote) quote = 0;
            buf += ch;
            ++i;
            continue;
        }
        if (ch == '"' || ch == '\'') { quote = ch; buf += ch; ++i; continue; }
        if (ch == '[' && depth == 0 && (buf.empty() || buf.back() == ' ' || buf.back() == '(' || buf.back() == ',')) { quote = ']'; buf += ch; ++i; continue; }
        if (ch == '(') ++depth;
        if (ch == ')') --depth;
        bool boundary = i == 0 || s[i - 1] == ' ' || s[i - 1] == ',';
        if (depth == 0 && boundary && std::isalpha((unsigned char)ch)) {
            size_t j = i;
            while (j < s.size() && (std::isalnum((unsigned char)s[j]) || s[j] == '_')) ++j;
            std::string w = upperS(s.substr(i, j - i));
            bool endOk = j >= s.size() || s[j] == ' ' || s[j] == ',';
            bool isKey = false;
            for (const char* k : keys)
                if (endOk && (w == k || (w.size() >= 4 && std::strncmp(k, w.c_str(), w.size()) == 0 && w.size() <= std::strlen(k)))) {
                    flush();
                    curKey = k;
                    if (!c.v.count(curKey)) c.v[curKey] = "";
                    i = j;
                    isKey = true;
                    break;
                }
            if (isKey) continue;
        }
        buf += ch;
        ++i;
    }
    flush();
    return c;
}

// splits at top-level commas
std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    int depth = 0;
    char quote = 0;
    for (char ch : s) {
        if (quote) {
            if (ch == quote) quote = 0;
            cur += ch;
            continue;
        }
        if (ch == '"' || ch == '\'') quote = ch;
        else if (ch == '[') quote = ']';
        else if (ch == '(') ++depth;
        else if (ch == ')') --depth;
        if (ch == ',' && depth == 0) {
            out.push_back(trimBoth(cur));
            cur.clear();
            continue;
        }
        cur += ch;
    }
    if (!trimBoth(cur).empty()) out.push_back(trimBoth(cur));
    return out;
}

bool hasExt(const std::string& p) {
    size_t dot = p.find_last_of('.'), sl = p.find_last_of("\\/:");
    return dot != std::string::npos && (sl == std::string::npos || dot > sl);
}
std::string baseName(const std::string& p) {
    size_t sl = p.find_last_of("\\/:");
    std::string b = sl == std::string::npos ? p : p.substr(sl + 1);
    size_t dot = b.find_last_of('.');
    return dot == std::string::npos ? b : b.substr(0, dot);
}
std::string fileName(const std::string& p) {
    size_t sl = p.find_last_of("\\/");
    return sl == std::string::npos ? p : p.substr(sl + 1);
}
std::string numStr(double v, int w, int d) {
    char b[64];
    std::snprintf(b, sizeof b, "%*.*f", w, d, v);
    return b;
}
}  // namespace

// ================================================================ set up
Engine::Engine() {
    areas.resize(10);
    con.scrollBottom = 21;
}

std::string Engine::curDrive() const {
    if (defaultDir.size() >= 2 && defaultDir[1] == ':') return upperS(defaultDir.substr(0, 2));
    return "C:";
}

std::string Engine::fullPath(const std::string& name0, const std::string& ext) const {
    std::string name = trimBoth(name0);
    if (name.size() >= 2 && (name[0] == '"' || name[0] == '\'') && name.back() == name[0]) name = name.substr(1, name.size() - 2);
    if (!ext.empty() && !hasExt(name)) name += ext;
    bool abs = name.size() >= 2 && (name[1] == ':' || name[0] == '\\' || name[0] == '/');
    if (abs || defaultDir.empty()) return name;
    std::string d = defaultDir;
    char sep = d.find('\\') == std::string::npos && d.find('/') != std::string::npos ? '/' : '\\';
    if (d.back() != '\\' && d.back() != '/') d += sep;
    return d + name;
}

void Engine::setVar(const std::string& name0, const Val& v) {
    std::string name = upperS(name0).substr(0, 10);
    Val x = v;
    x.w = 0;
    vars[name] = x;
}
bool Engine::getVar(const std::string& name0, Val& v) const {
    auto it = vars.find(upperS(name0).substr(0, 10));
    if (it == vars.end()) return false;
    v = it->second;
    return true;
}

int Engine::findArea(const std::string& s0) const {
    std::string s = upperS(trimBoth(s0));
    if (s.empty()) return -1;
    if (std::isdigit((unsigned char)s[0])) {
        int n = std::atoi(s.c_str());
        return n >= 1 && n <= 10 ? n - 1 : -1;
    }
    if (s.size() == 1 && s[0] >= 'A' && s[0] <= 'J') return s[0] - 'A';
    for (int i = 0; i < (int)areas.size(); ++i)
        if (areas[i].t && upperS(areas[i].t->alias) == s) return i;
    return -1;
}

void Engine::say(const std::string& line) {
    if (con.col > 0) con.newline();
    con.out(line);
    con.newline();
}

void Engine::outLines(const std::vector<std::string>& lines, bool page) {
    int room = con.scrollBottom - 1;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (page && room > 0 && (int)i > 0 && (int)i % room == 0) {
            pendingOut.assign(lines.begin() + i, lines.end());
            req = Request{};
            req.type = RQ_PAGE;
            req.prompt = "Press any key to continue...";
            return;
        }
        say(lines[i]);
    }
}

void Engine::error(const std::string& msg) {
    lastError = msg;
    if (con.col > 0) con.newline();
    con.out(msg);
    con.newline();
    if (!errorLine.empty()) {
        con.out("?");
        con.newline();
        con.out(errorLine);
        con.newline();
    }
    if (bell) message = "\a";
}

// ================================================================ work areas
bool Engine::use(const std::string& file, const std::vector<std::string>& ndx, const std::string& alias, std::string& err) {
    std::string p = fullPath(file, ".dbf");
    auto t = std::make_unique<Table>();
    if (!t->load(p, err)) {
        err = "File does not exist.";
        return false;
    }
    closeArea(cur);
    t->alias = alias.empty() ? upperS(baseName(p)) : upperS(alias);
    Area& a = A();
    a = Area{};
    a.t = std::move(t);
    for (const std::string& n : ndx) {
        Index ix;
        ix.path = fullPath(n, ".ndx");
        if (!ndxReadHeader(ix.path, ix.expr, ix.unique)) {
            err = "File does not exist.";
            closeArea(cur);
            return false;
        }
        a.idx.push_back(ix);
    }
    a.order = a.idx.empty() ? 0 : 1;
    for (auto& ix : a.idx) rebuildIndex(a, ix);
    top();
    return true;
}

void Engine::closeArea(int i) {
    Area& a = areas[i];
    if (a.t && a.t->dirty) {
        std::string err;
        a.t->save(err);
    }
    a = Area{};
}
void Engine::closeAll() {
    for (int i = 0; i < (int)areas.size(); ++i) closeArea(i);
    cur = 0;
}
void Engine::flushAll() {
    for (auto& a : areas)
        if (a.t && a.t->dirty) {
            std::string err;
            if (!a.t->save(err)) error(err);
            for (auto& ix : a.idx) {
                if (ix.stale) rebuildIndex(a, ix);
                xbWriteFile(ix.path, ndxBuild(ix));
            }
        }
}

// visible: not filtered out and not hidden by SET DELETED ON
bool Engine::visible(int rec) {
    Area& a = A();
    if (!a.t || rec < 1 || rec > a.t->count()) return false;
    if (deleted && a.t->deleted(rec)) return false;
    if (a.filterNode) {
        int keep = a.rec;
        bool keepEof = a.eof;
        a.rec = rec;
        a.eof = false;
        Val v;
        try {
            v = eval(a.filterNode);
        } catch (const XbError&) {
            v = Val::L(true);
        }
        a.rec = keep;
        a.eof = keepEof;
        if (v.t == 'L' && !v.b) return false;
    }
    return true;
}

static int posOf(const Area& a, int rec) {  // position of rec in the master index
    const Index& ix = a.idx[a.order - 1];
    for (int i = 0; i < (int)ix.order.size(); ++i)
        if (ix.order[i] == rec) return i;
    return -1;
}

void Engine::go(int rec) {
    Area& a = A();
    if (!a.t) return;
    if (rec < 1 || rec > a.t->count()) {
        a.rec = a.t->count() + 1;
        a.eof = true;
        return;
    }
    a.rec = rec;
    a.eof = false;
    a.bof = false;
}
void Engine::top() {
    Area& a = A();
    if (!a.t) return;
    a.bof = false;
    if (a.order) {
        Index& ix = a.idx[a.order - 1];
        if (ix.stale) rebuildIndex(a, ix);
        for (int r : ix.order)
            if (visible(r)) { go(r); return; }
    } else {
        for (int r = 1; r <= a.t->count(); ++r)
            if (visible(r)) { go(r); return; }
    }
    go(0);
    a.bof = true;
}
void Engine::bottom() {
    Area& a = A();
    if (!a.t) return;
    a.bof = false;
    if (a.order) {
        Index& ix = a.idx[a.order - 1];
        if (ix.stale) rebuildIndex(a, ix);
        for (int i = (int)ix.order.size() - 1; i >= 0; --i)
            if (visible(ix.order[i])) { go(ix.order[i]); return; }
    } else {
        for (int r = a.t->count(); r >= 1; --r)
            if (visible(r)) { go(r); return; }
    }
    go(0);
}
void Engine::skip(int n) {
    Area& a = A();
    if (!a.t) return;
    a.bof = false;
    int dir = n < 0 ? -1 : 1;
    int steps = std::abs(n);
    if (a.order) {
        Index& ix = a.idx[a.order - 1];
        if (ix.stale) rebuildIndex(a, ix);
        int p = a.eof ? (int)ix.order.size() : posOf(a, a.rec);
        if (p < 0) p = 0;
        while (steps > 0) {
            p += dir;
            if (p < 0) { a.bof = true; top(); a.bof = true; return; }
            if (p >= (int)ix.order.size()) { go(0); return; }
            if (visible(ix.order[p])) --steps;
        }
        go(ix.order[p]);
        return;
    }
    int r = a.eof ? a.t->count() + 1 : a.rec;
    while (steps > 0) {
        r += dir;
        if (r < 1) { top(); a.bof = true; return; }
        if (r > a.t->count()) { go(0); return; }
        if (visible(r)) --steps;
    }
    go(r);
}

void Engine::rebuildIndex(Area& a, Index& ix) {
    ix.order.clear();
    ix.ckeys.clear();
    ix.nkeys.clear();
    std::string err;
    NodeP key = parse(ix.expr, err);
    if (!key) {
        ix.stale = false;
        return;
    }
    int keepCur = cur;
    for (int i = 0; i < (int)areas.size(); ++i)
        if (&areas[i] == &a) cur = i;
    int keepRec = a.rec;
    bool keepEof = a.eof;
    struct K {
        int rec;
        std::string c;
        double n;
    };
    std::vector<K> ks;
    ix.keyType = 'C';
    for (int r = 1; r <= a.t->count(); ++r) {
        a.rec = r;
        a.eof = false;
        Val v;
        try {
            v = eval(key);
        } catch (const XbError&) {
            continue;
        }
        K k{r, "", 0};
        if (v.t == 'C') { k.c = v.s; ix.keyType = 'C'; }
        else if (v.t == 'N' || v.t == 'D') { k.n = v.n; ix.keyType = v.t; }
        else if (v.t == 'L') { k.c = v.b ? "T" : "F"; }
        ks.push_back(k);
    }
    a.rec = keepRec;
    a.eof = keepEof;
    cur = keepCur;
    int kl = 0;
    for (auto& k : ks) kl = std::max(kl, u8len(k.c));
    ix.keyLen = ix.keyType == 'C' ? std::max(1, std::min(kl, 100)) : 8;
    std::stable_sort(ks.begin(), ks.end(), [&](const K& x, const K& y) { return ix.keyType == 'C' ? x.c < y.c : x.n < y.n; });
    for (size_t i = 0; i < ks.size(); ++i) {
        if (ix.unique && i > 0 && (ix.keyType == 'C' ? ks[i].c == ks[i - 1].c : ks[i].n == ks[i - 1].n)) continue;
        ix.order.push_back(ks[i].rec);
        if (ix.keyType == 'C') ix.ckeys.push_back(padR(ks[i].c, ix.keyLen));
        else ix.nkeys.push_back(ks[i].n);
    }
    ix.stale = false;
}
void Engine::indexesChanged(Area& a) {
    for (auto& ix : a.idx) ix.stale = true;
}

bool Engine::seek(const Val& key) {
    Area& a = A();
    a.found = false;
    if (!a.t || !a.order) fail("Database is not indexed.");
    Index& ix = a.idx[a.order - 1];
    if (ix.stale) rebuildIndex(a, ix);
    int pos = -1;
    if (ix.keyType == 'C') {
        if (key.t != 'C') fail("Data type mismatch.");
        std::string k = key.s;
        auto it = std::lower_bound(ix.ckeys.begin(), ix.ckeys.end(), k);
        for (; it != ix.ckeys.end(); ++it) {
            int i = (int)(it - ix.ckeys.begin());
            bool match = exact ? trimR(*it) == trimR(k) : it->compare(0, k.size(), k) == 0;
            if (!match) break;
            if (visible(ix.order[i])) { pos = i; break; }
        }
    } else {
        if (key.t != 'N' && key.t != 'D') fail("Data type mismatch.");
        auto it = std::lower_bound(ix.nkeys.begin(), ix.nkeys.end(), key.n);
        for (; it != ix.nkeys.end() && *it == key.n; ++it) {
            int i = (int)(it - ix.nkeys.begin());
            if (visible(ix.order[i])) { pos = i; break; }
        }
    }
    if (pos < 0) {
        go(0);
        return false;
    }
    go(ix.order[pos]);
    a.found = true;
    return true;
}

// ================================================================ structure
bool Engine::createTable(const std::string& path, const std::vector<Field>& fields, std::string& err) {
    if (!Table::create(path, fields, err)) return false;
    return use(path, {}, "", err);
}
bool Engine::modifyStructure(const std::vector<Field>& fields, std::string& err) {
    Table* t = T();
    if (!t) {
        err = "No database is in USE.";
        return false;
    }
    // keep the old file as .BAK, copy the records over field by field (matching names)
    Table n;
    n.path = t->path;
    n.alias = t->alias;
    n.fields = fields;
    n.layout();
    for (int r = 1; r <= t->count(); ++r) {
        int nr = n.appendBlank();
        n.setDeleted(nr, t->deleted(r));
        for (int f = 0; f < (int)n.fields.size(); ++f) {
            int of = t->fieldIndex(n.fields[f].name);
            if (of < 0) continue;
            Val v = t->get(r, of);
            char want = n.fields[f].type;
            if (v.t == 'C' && want == 'N') v = Val::N(std::atof(v.s.c_str()));
            else if (v.t == 'N' && want == 'C') v = Val::C(trimL(numStr(v.n, 0, n.fields[f].dec)));
            else if (v.t == 'D' && want == 'C') v = Val::C(dateStr(v.n));
            else if (v.t == 'C' && want == 'D') v = Val::D(parseDate(v.s));
            else if (v.t == 'L' && want == 'C') v = Val::C(v.b ? "T" : "F");
            else if (v.t == 'C' && want == 'L') v = Val::L(!v.s.empty() && std::strchr("TtYy", v.s[0]));
            else if (v.t != want && !(want == 'M' && v.t == 'C')) continue;
            n.put(nr, f, v);
        }
    }
    std::string bak = t->path.substr(0, t->path.size() - (hasExt(t->path) ? 4 : 0)) + ".bak";
    std::string old;
    if (xbReadFile(t->path, old)) xbWriteFile(bak, old);
    if (!n.save(err)) return false;
    std::string p = t->path, alias = t->alias;
    std::vector<std::string> ndx;
    for (auto& ix : A().idx) ndx.push_back(ix.path);
    A().t->dirty = false;
    closeArea(cur);
    return use(p, ndx, alias, err);
}

void Engine::afterFullScreen() {
    Area& a = A();
    if (!a.t) return;
    indexesChanged(a);
    flushAll();
}

// GET buffers <-> values
std::string Engine::toEditText(const Val& v, char type, int len, int dec) {
    switch (type) {
        case 'N': {
            if (v.t != 'N') return std::string(len, ' ');
            std::string s = numStr(v.n, len, dec);
            if ((int)s.size() > len) s = std::string(len, '*');
            return s;
        }
        case 'D': return dateStr(v.t == 'D' ? v.n : 0);
        case 'L': return v.t == 'L' ? (v.b ? "T" : "F") : " ";
        default: return padR(v.t == 'C' ? v.s : "", len);
    }
}
Val Engine::fromText(const std::string& text, char type, int dec) {
    switch (type) {
        case 'N': {
            Val v = Val::N(std::atof(trimL(text).c_str()), dec);
            return v;
        }
        case 'D': return Val::D(parseDate(text));
        case 'L': return Val::L(!text.empty() && std::strchr("TtYy", text[0]));
        default: return Val::C(text);
    }
}
void Engine::writeGets(const std::vector<std::string>& values) {
    for (size_t i = 0; i < gets.size() && i < values.size(); ++i) {
        Get& g = gets[i];
        Val v = fromText(values[i], g.type, g.dec);
        if (g.area >= 0 && areas[g.area].t) {
            Area& a = areas[g.area];
            if (!a.eof) {
                a.t->put(a.rec, g.field, v);
                indexesChanged(a);
            }
        } else setVar(g.var, v);
    }
    gets.clear();
    flushAll();
}

// ================================================================ programs
static std::string stripComment(const std::string& l) {
    char quote = 0;
    for (size_t i = 0; i + 1 < l.size(); ++i) {
        char c = l[i];
        if (quote) {
            if (c == quote) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'') quote = c;
        if (c == '&' && l[i + 1] == '&') return trimR(l.substr(0, i));
    }
    return l;
}

void Engine::buildMatch(Frame& f) {
    size_t n = f.lines.size();
    f.match.assign(n, -1);
    f.loop.assign(n, -1);
    f.caseOf.assign(n, -1);
    std::vector<int> st;  // open IF / DO WHILE / DO CASE
    for (size_t i = 0; i < n; ++i) {
        std::string rest, w = firstWord(f.lines[i], rest);
        if (!rest.empty() && rest[0] == '=') w.clear();  // "other = 1" is an assignment, not OTHERWISE
        std::string rest2, w2 = firstWord(rest, rest2);
        int inLoop = -1;
        for (int j = (int)st.size() - 1; j >= 0; --j) {
            std::string r, k = firstWord(f.lines[st[j]], r), r2, k2 = firstWord(r, r2);
            if (kw(k, "DO") && kw(k2, "WHILE")) { inLoop = st[j]; break; }
        }
        f.loop[i] = inLoop;
        if (kw(w, "IF")) st.push_back((int)i);
        else if (kw(w, "DO") && (kw(w2, "WHILE") || kw(w2, "CASE"))) st.push_back((int)i);
        else if (kw(w, "ELSE") && !st.empty()) f.match[st.back()] = (int)i, f.match[i] = -2;  // fixed below
        else if ((kw(w, "CASE") || kw(w, "OTHERWISE")) && !st.empty()) f.caseOf[i] = st.back();
        else if ((kw(w, "ENDIF") || kw(w, "ENDDO") || kw(w, "ENDCASE")) && !st.empty()) {
            int o = st.back();
            st.pop_back();
            if (kw(w, "ENDIF")) {
                if (f.match[o] >= 0) f.match[f.match[o]] = (int)i;  // ELSE -> ENDIF
                else f.match[o] = (int)i;
            } else if (kw(w, "ENDDO")) {
                f.match[o] = (int)i;
                f.match[i] = o;
            } else {
                f.match[o] = (int)i;
                f.caseOf[i] = o;
                for (size_t k = o + 1; k < i; ++k)
                    if (f.caseOf[k] == o) f.match[k] = (int)i;
            }
            if (kw(w, "ENDDO")) f.loop[i] = o;
        }
    }
}

void Engine::startProgram(const std::string& path, const std::vector<Val>& args) {
    std::string text;
    if (!xbReadFile(path, text)) fail("File does not exist.");
    Frame f;
    f.path = path;
    f.args = args;
    std::string cur;
    int startLine = 1, ln = 0;
    size_t a = 0;
    bool inText = false;
    while (a <= text.size()) {
        size_t b = text.find('\n', a);
        std::string line = text.substr(a, b == std::string::npos ? std::string::npos : b - a);
        a = b == std::string::npos ? text.size() + 1 : b + 1;
        ++ln;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t z = line.find('\x1A');
        if (z != std::string::npos) line.resize(z);
        line = cp437ToUtf8(line);
        for (auto& c : line)
            if (c == '\t') c = ' ';
        if (inText) {
            std::string r, w = firstWord(line, r);
            if (kw(w, "ENDTEXT")) {
                inText = false;
                f.lines.push_back("ENDTEXT");
            } else f.lines.push_back("\x01" + line);  // a TEXT line, printed as it is
            f.lineNo.push_back(ln);
            continue;
        }
        std::string t = trimBoth(line);
        if (cur.empty()) startLine = ln;
        std::string tr, tw = firstWord(t, tr);
        if (cur.empty() && (t.empty() || t[0] == '*' || upperS(tw) == "NOTE")) continue;
        t = stripComment(t);
        if (!t.empty() && t.back() == ';') {
            t.pop_back();
            cur += t + " ";
            continue;
        }
        cur += t;
        if (cur.empty()) continue;
        std::string r, w = firstWord(cur, r);
        if (kw(w, "TEXT") && r.empty()) inText = true;
        f.lines.push_back(cur);
        f.lineNo.push_back(startLine);
        cur.clear();
    }
    buildMatch(f);
    frames.push_back(std::move(f));
}

void Engine::endProgram() {
    if (frames.empty()) return;
    for (const std::string& v : frames.back().privates) vars.erase(v);
    frames.pop_back();
    if (frames.empty()) flushAll();
}

void Engine::cancel() {
    if (!frames.empty()) {
        frames.clear();
        say("*** INTERRUPTED ***");
    }
    req = Request{};
    gets.clear();
    flushAll();
}

bool Engine::jump(Frame& f, int line) {
    if (line < 0) {
        error("Unbalanced control structure.");
        frames.clear();
        return false;
    }
    f.pc = line;
    return true;
}

// control flow inside a program; handled = it was one of these
bool Engine::execFlow(Frame& f, const std::string& line, bool& handled) {
    handled = true;
    int i = f.pc;
    if (line[0] == '\x01') {  // TEXT block line
        say(line.substr(1));
        f.pc++;
        return true;
    }
    std::string rest, w = firstWord(line, rest);
    if (!rest.empty() && rest[0] == '=' && !(rest.size() > 1 && rest[1] == '=')) {
        handled = false;  // an assignment
        return true;
    }
    std::string rest2, w2 = firstWord(rest, rest2);
    auto cond = [&](const std::string& e) {
        std::string err;
        Val v = evalStr(macro(e), err);
        if (!err.empty()) fail(err);
        if (v.t != 'L') fail("Not a Logical expression.");
        return v.b;
    };
    if (kw(w, "IF")) {
        if (cond(rest)) f.pc = i + 1;
        else {
            int m = f.match[i];
            if (m < 0) return jump(f, -1);
            f.pc = m + 1;  // after ELSE or ENDIF
        }
        return true;
    }
    if (kw(w, "ELSE")) {  // the IF part ran: skip to ENDIF
        return jump(f, f.match[i] < 0 ? -1 : f.match[i] + 1);
    }
    if (kw(w, "ENDIF") || kw(w, "ENDCASE")) {
        f.pc = i + 1;
        return true;
    }
    if (kw(w, "DO") && kw(w2, "WHILE")) {
        if (f.match[i] < 0) return jump(f, -1);
        if (cond(rest2)) f.pc = i + 1;
        else f.pc = f.match[i] + 1;
        return true;
    }
    if (kw(w, "ENDDO")) return jump(f, f.match[i]);
    if (kw(w, "LOOP")) return jump(f, f.loop[i]);
    if (kw(w, "EXIT")) {
        int l = f.loop[i];
        if (l < 0) return jump(f, -1);
        return jump(f, f.match[l] + 1);
    }
    if (kw(w, "DO") && kw(w2, "CASE")) {
        int end = f.match[i];
        if (end < 0) return jump(f, -1);
        for (int k = i + 1; k < end; ++k) {
            if (f.caseOf[k] != i) continue;
            std::string r, cw = firstWord(f.lines[k], r);
            if (kw(cw, "OTHERWISE") || cond(r)) {
                f.pc = k + 1;
                return true;
            }
        }
        f.pc = end + 1;
        return true;
    }
    if (kw(w, "CASE") || kw(w, "OTHERWISE")) return jump(f, f.match[i] < 0 ? -1 : f.match[i] + 1);
    if (kw(w, "RETURN")) {
        endProgram();
        return true;
    }
    if (kw(w, "PARAMETERS")) {
        auto names = splitList(rest);
        for (size_t k = 0; k < names.size(); ++k) {
            setVar(names[k], k < f.args.size() ? f.args[k] : Val::L(false));
            f.privates.push_back(upperS(names[k]).substr(0, 10));
        }
        f.pc++;
        return true;
    }
    if (kw(w, "PRIVATE")) {
        for (auto& n : splitList(rest))
            if (!kw(n, "ALL")) f.privates.push_back(upperS(n).substr(0, 10));
        f.pc++;
        return true;
    }
    if (kw(w, "PROCEDURE")) {  // falling into a procedure ends the program
        endProgram();
        return true;
    }
    handled = false;
    return true;
}

bool Engine::step(int budget) {
    while (budget-- > 0) {
        if (req.type != RQ_NONE) return false;
        if (frames.empty()) return false;
        Frame& f = frames.back();
        if (f.pc >= (int)f.lines.size()) {
            endProgram();
            continue;
        }
        std::string line = f.lines[f.pc];
        size_t depth = frames.size();
        errorLine = line[0] == '\x01' ? "" : line;
        try {
            bool handled;
            if (!execFlow(f, line, handled)) return false;
            if (handled) continue;
            f.pc++;
            if (!exec(line)) {
                // an error in a program: show where, then stop it
                if (!frames.empty()) {
                    say("Called from - " + upperS(fileName(frames.back().path)));
                    frames.clear();
                    flushAll();
                }
                return false;
            }
        } catch (const XbError& e) {
            error(e.msg);
            if (!frames.empty()) say("Called from - " + upperS(fileName(frames.back().path)));
            frames.clear();
            flushAll();
            return false;
        }
        (void)depth;
        if (quitRequested) return false;
    }
    return !frames.empty() && req.type == RQ_NONE;
}

void Engine::command(const std::string& line0) {
    std::string line = trimBoth(line0);
    if (line.empty()) return;
    history.push_back(line);
    if (history.size() > 20) history.erase(history.begin());
    errorLine = line;
    lastError.clear();
    try {
        if (exec(line)) {
            if (frames.empty()) flushAll();
        }
    } catch (const XbError& e) {
        error(e.msg);
        req = Request{};
        req.type = RQ_CONFIRM;
        req.prompt = "Do you want some help? (Y/N)";
        std::string first = firstWord(line, line);
        afterConfirm = [this, first](const std::string& a) {
            if (!a.empty() && (a[0] == 'Y' || a[0] == 'y')) {
                req = Request{};
                req.type = RQ_HELP;
                req.topic = upperS(first);
            }
        };
    }
    errorLine.clear();
}

void Engine::resume(const std::string& answer) {
    Request r = req;
    req = Request{};
    try {
        switch (r.type) {
            case RQ_WAIT:
                if (!r.var.empty()) setVar(r.var, Val::C(answer.substr(0, 1)));
                break;
            case RQ_ACCEPT:
                setVar(r.var, Val::C(answer));
                break;
            case RQ_INPUT: {
                std::string err;
                Val v = evalStr(answer, err);
                if (!err.empty() || answer.empty()) {  // asks again
                    req = r;
                    return;
                }
                setVar(r.var, v);
                break;
            }
            case RQ_PAGE: {
                std::vector<std::string> rest;
                rest.swap(pendingOut);
                outLines(rest, true);
                break;
            }
            case RQ_CONFIRM: {
                auto f = afterConfirm;
                afterConfirm = nullptr;
                if (f) f(answer);
                break;
            }
            case RQ_BROWSE:
            case RQ_EDIT:
            case RQ_APPEND:
            case RQ_READ:
                afterFullScreen();
                break;
            default: break;
        }
    } catch (const XbError& e) {
        error(e.msg);
        frames.clear();
    }
    if (frames.empty() && req.type == RQ_NONE) flushAll();
}

// &macro substitution
std::string Engine::macro(const std::string& line) {
    if (line.find('&') == std::string::npos) return line;
    std::string o;
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '&' && i + 1 < line.size() && line[i + 1] == '&') return o;  // comment
        if (c == '&' && i + 1 < line.size() && (std::isalpha((unsigned char)line[i + 1]) || line[i + 1] == '_')) {
            size_t j = i + 1;
            while (j < line.size() && (std::isalnum((unsigned char)line[j]) || line[j] == '_')) ++j;
            Val v;
            if (getVar(line.substr(i + 1, j - i - 1), v) && v.t == 'C') {
                o += trimR(v.s);
                if (j < line.size() && line[j] == '.') ++j;
                i = j - 1;
                continue;
            }
        }
        (void)quote;
        o += c;
    }
    return o;
}

// ================================================================ scopes
// ALL / NEXT n / RECORD n / REST, FOR and WHILE; each(rec) for every record in scope
bool Engine::scopeLoop(const std::string& rest, const std::function<bool(int)>& each, bool defaultAll, std::string* remaining) {
    Clauses c = clauses(rest, {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"});
    if (remaining) *remaining = c.get("");
    Area& a = A();
    if (!a.t) fail("No database is in USE. Enter filename:");
    std::string err;
    NodeP forN, whileN;
    if (c.has("FOR")) {
        forN = parse(c.get("FOR"), err);
        if (!forN) fail(err);
    }
    if (c.has("WHILE")) {
        whileN = parse(c.get("WHILE"), err);
        if (!whileN) fail(err);
    }
    auto test = [&](const NodeP& n) {
        Val v = eval(n);
        if (v.t != 'L') fail("Not a Logical expression.");
        return v.b;
    };
    long limit = -1;
    if (c.has("RECORD")) {
        int r = (int)eval(parse(c.get("RECORD"), err)).n;
        if (r < 1 || r > a.t->count()) fail("Record is out of range.");
        go(r);
        if (!forN || test(forN)) each(r);
        return true;
    }
    if (c.has("NEXT")) {
        NodeP nn = parse(c.get("NEXT"), err);
        if (!nn) fail(err);
        limit = (long)eval(nn).n;
    } else if (c.has("ALL") || (defaultAll && !c.has("REST") && !whileN) || (forN && !c.has("REST") && !whileN)) {
        top();
    } else if (!c.has("REST") && !whileN && !forN) {
        if (a.eof) return true;
        each(a.rec);  // just this record
        return true;
    }
    long n = 0;
    while (!a.eof && (limit < 0 || n < limit)) {
        if (whileN && !test(whileN)) break;
        if (!forN || test(forN)) {
            if (!each(a.rec)) break;
        }
        ++n;
        skip(1);
    }
    return true;
}

// ================================================================ commands
namespace {
int dispW(const Engine& e, const Field& f) {
    switch (f.type) {
        case 'D': return e.century ? 10 : 8;
        case 'L': return 3;
        case 'M': return 4;
        default: return f.len;
    }
}
}  // namespace

static std::string cellText(Engine& e, Table& t, int rec, int f) {
    const Field& fd = t.fields[f];
    switch (fd.type) {
        case 'C': return padR(t.raw(rec, f), fd.len);
        case 'N': {
            std::string r = t.raw(rec, f);
            return std::string(std::max(0, fd.len - u8len(r)), ' ') + r;
        }
        case 'D': return e.dateStr(t.get(rec, f).n);
        case 'L': return t.get(rec, f).b ? ".T." : ".F.";
        case 'M': return t.get(rec, f).s.empty() ? "memo" : "Memo";
    }
    return "";
}

bool Engine::doList(const std::string& rest0, bool display) {
    Clauses c = clauses(rest0, {"OFF", "TO", "FIELDS"});
    std::string rest = c.get("") + (c.has("FIELDS") ? " " + c.get("FIELDS") : "");
    bool off = c.has("OFF");
    // the scope clauses are found again by scopeLoop; what remains is the expression list
    Clauses sc = clauses(rest, {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"});
    std::string exprs = trimBoth(sc.get(""));
    Table* t = T();
    if (!t) fail("No database is in USE. Enter filename:");
    std::vector<NodeP> nodes;
    std::vector<std::string> heads;
    std::vector<int> fieldIdx;
    if (!exprs.empty()) {
        for (const std::string& x : splitList(exprs)) {
            int fi = t->fieldIndex(x);
            fieldIdx.push_back(fi);
            std::string err;
            NodeP n = fi >= 0 ? nullptr : parse(x, err);
            if (fi < 0 && !n) fail(err);
            nodes.push_back(n);
            heads.push_back(upperS(x));
        }
    } else {
        for (int i = 0; i < (int)t->fields.size(); ++i) {
            fieldIdx.push_back(i);
            nodes.push_back(nullptr);
            heads.push_back(t->fields[i].name);
        }
    }
    std::vector<std::vector<std::string>> rows;
    std::vector<int> recNo;
    std::vector<bool> del;
    bool listAll = !display || sc.has("ALL") || sc.has("NEXT") || sc.has("REST") || sc.has("FOR") || sc.has("WHILE") || sc.has("RECORD");
    std::string scopeText = rest;
    if (!display && !sc.has("ALL") && !sc.has("NEXT") && !sc.has("REST") && !sc.has("RECORD") && !sc.has("WHILE")) scopeText += " ALL";
    (void)listAll;
    scopeLoop(scopeText, [&](int r) {
        std::vector<std::string> cells;
        for (size_t i = 0; i < fieldIdx.size(); ++i) {
            if (fieldIdx[i] >= 0) cells.push_back(cellText(*this, *t, r, fieldIdx[i]));
            else cells.push_back(str(eval(nodes[i])));
        }
        rows.push_back(cells);
        recNo.push_back(r);
        del.push_back(t->deleted(r));
        return true;
    }, false);
    std::vector<int> w(heads.size(), 0);
    for (size_t i = 0; i < heads.size(); ++i) {
        w[i] = fieldIdx[i] >= 0 ? std::max(dispW(*this, t->fields[fieldIdx[i]]), u8len(heads[i])) : u8len(heads[i]);
        for (auto& r : rows) w[i] = std::max(w[i], u8len(r[i]));
    }
    auto isNum = [&](size_t i) { return fieldIdx[i] >= 0 && t->fields[fieldIdx[i]].type == 'N'; };
    std::vector<std::string> out;
    if (heading) {
        std::string h = off ? "" : "Record#  ";
        for (size_t i = 0; i < heads.size(); ++i) {
            std::string x = isNum(i) ? std::string(std::max(0, w[i] - u8len(heads[i])), ' ') + heads[i] : padR(heads[i], w[i]);
            h += x + (i + 1 < heads.size() ? " " : "");
        }
        out.push_back(trimR(h));
    }
    for (size_t k = 0; k < rows.size(); ++k) {
        char b[16];
        std::snprintf(b, sizeof b, "%7d ", recNo[k]);
        std::string l = off ? std::string(del[k] ? "*" : "") : std::string(b) + (del[k] ? "*" : " ");
        for (size_t i = 0; i < rows[k].size(); ++i) {
            const std::string& x = rows[k][i];
            bool right = isNum(i) || (fieldIdx[i] < 0 && !x.empty() && x[0] == ' ');
            l += (right ? std::string(std::max(0, w[i] - u8len(x)), ' ') + x : padR(x, w[i])) + (i + 1 < rows[k].size() ? " " : "");
        }
        out.push_back(trimR(l));
    }
    outLines(out, display);
    return true;
}

static void structureLines(Engine& e, std::vector<std::string>& out) {
    Table* t = e.T();
    out.push_back("Structure for database: " + e.curDrive() + fileName(t->path));
    char b[160];
    std::snprintf(b, sizeof b, "Number of data records: %7d", t->count());
    out.push_back(b);
    std::snprintf(b, sizeof b, "Date of last update   : %02d/%02d/%02d", t->lastUpdate[1], t->lastUpdate[2], t->lastUpdate[0] % 100);
    out.push_back(b);
    out.push_back("Field  Field Name  Type       Width    Dec");
    static const std::map<char, const char*> tn = {{'C', "Character"}, {'N', "Numeric"}, {'D', "Date"}, {'L', "Logical"}, {'M', "Memo"}};
    for (size_t i = 0; i < t->fields.size(); ++i) {
        const Field& f = t->fields[i];
        auto it = tn.find(f.type);
        std::string dec = f.type == 'N' ? std::to_string(f.dec) : "";
        std::snprintf(b, sizeof b, "%5d  %-10s  %-9s  %5d    %3s", (int)i + 1, f.name.c_str(), it == tn.end() ? "?" : it->second, f.len, dec.c_str());
        out.push_back(trimR(b));
    }
    std::snprintf(b, sizeof b, "** Total **                %6d", t->recLen);
    out.push_back(b);
}

// @ row,col SAY ... GET ... / CLEAR / TO
static bool atCommand(Engine& e, const std::string& s) {
    Clauses c = clauses(s, {"SAY", "GET", "CLEAR", "TO", "DOUBLE"});
    auto rc = splitList(c.get(""));
    if (rc.size() != 2) fail("Syntax error.");
    std::string err;
    Val r = e.evalStr(rc[0], err);
    if (!err.empty()) fail(err);
    Val col = e.evalStr(rc[1], err);
    if (!err.empty()) fail(err);
    int row = (int)r.n, cl = (int)col.n;
    if (c.has("TO")) {  // a box, or with CLEAR the area to clear
        auto to = splitList(c.get("TO"));
        if (to.size() != 2) fail("Syntax error.");
        int r2 = (int)e.evalStr(to[0], err).n, c2 = (int)e.evalStr(to[1], err).n;
        if (c.has("CLEAR")) e.con.clearRegion(row, cl, r2, c2);
        else e.con.box(row, cl, r2, c2, c.has("DOUBLE"), e.con.attr);
        return true;
    }
    if (c.has("CLEAR")) {
        e.con.clearRegion(row, cl, e.con.h - 1, e.con.w - 1);
        return true;
    }
    if (!c.has("SAY") && !c.has("GET")) {  // @ r,c alone clears to the end of the line
        e.con.clearRegion(row, cl, row, e.con.w - 1);
        e.con.row = row;
        e.con.col = cl;
        return true;
    }
    int x = cl;
    if (c.has("SAY")) {
        Clauses sc = clauses(c.get("SAY"), {"PICTURE", "FUNCTION"});
        Val v = e.evalStr(sc.get(""), err);
        if (!err.empty()) fail(err);
        std::string t = e.str(v, false);
        if (v.t == 'N' && sc.has("PICTURE")) {
            Val pv = e.evalStr(sc.get("PICTURE"), err);
            std::string pic = pv.s;
            int digits = 0, dec = -1;
            for (char ch : pic) {
                if (ch == '.') dec = 0;
                else if (ch == '9' || ch == '#') (dec >= 0 ? dec : digits)++;
            }
            char b[64];
            std::snprintf(b, sizeof b, "%*.*f", (int)pic.size(), std::max(0, dec), v.n);
            t = b;
        } else if (sc.has("PICTURE") || sc.has("FUNCTION")) {
            Val pv = e.evalStr(sc.has("PICTURE") ? sc.get("PICTURE") : sc.get("FUNCTION"), err);
            if (pv.s.find('!') != std::string::npos) t = upperS(t);
        }
        e.con.put(row, x, t, e.con.attr);
        x += u8len(t) + 1;
        e.con.row = row;
        e.con.col = x - 1;
    }
    if (c.has("GET")) {
        Clauses gc = clauses(c.get("GET"), {"PICTURE", "RANGE", "FUNCTION"});
        std::string name = trimBoth(gc.get(""));
        Get g;
        g.row = row;
        g.col = x;
        g.var = upperS(name);
        Val v;
        std::string alias, fld = name;
        size_t arrow = name.find("->");
        if (arrow != std::string::npos) {
            alias = trimBoth(name.substr(0, arrow));
            fld = trimBoth(name.substr(arrow + 2));
        }
        int ai = alias.empty() ? e.cur : e.findArea(alias);
        Table* t = ai >= 0 ? e.areas[ai].t.get() : nullptr;
        int fi = t ? t->fieldIndex(fld) : -1;
        if (fi >= 0) {
            g.area = ai;
            g.field = fi;
            g.type = t->fields[fi].type == 'M' ? 'C' : t->fields[fi].type;
            g.width = t->fields[fi].type == 'D' ? (e.century ? 10 : 8) : t->fields[fi].type == 'L' ? 1 : t->fields[fi].len;
            g.dec = t->fields[fi].dec;
            v = t->get(e.areas[ai].eof ? 0 : e.areas[ai].rec, fi);
        } else {
            if (!e.getVar(name, v)) fail("Variable not found.");
            g.type = v.t;
            g.dec = v.dec;
            g.width = v.t == 'C' ? std::max(1, u8len(v.s)) : v.t == 'N' ? 10 + (v.dec ? v.dec + 1 : 0) : v.t == 'D' ? (e.century ? 10 : 8) : 1;
        }
        if (gc.has("PICTURE")) {
            Val pv = e.evalStr(gc.get("PICTURE"), err);
            g.picture = pv.s;
            std::string pic = pv.s;
            if (!pic.empty() && pic[0] == '@') {
                size_t sp = pic.find(' ');
                pic = sp == std::string::npos ? "" : pic.substr(sp + 1);
            }
            if (!pic.empty() && g.type != 'D' && g.type != 'L') g.width = u8len(pic);
        }
        if (gc.has("FUNCTION")) g.picture = "@" + e.evalStr(gc.get("FUNCTION"), err).s;
        g.range = gc.get("RANGE");
        g.buf = e.toEditText(v, g.type, g.width, g.dec);
        if (g.type == 'C') g.buf = padR(v.s, g.width);
        e.con.put(row, x, g.buf, e.con.attrHi);
        e.gets.push_back(g);
    }
    return true;
}

static uint8_t colorOf(const std::string& spec0, uint8_t def) {
    // "W+/B" : foreground[+][*] / background; letters N B G BG R RB GR W
    std::string spec = upperS(trimBoth(spec0));
    if (spec.empty()) return def;
    auto code = [](std::string c) {
        bool bright = false;
        std::string t;
        for (char ch : c) {
            if (ch == '+') bright = true;
            else if (ch != '*' && ch != ' ') t += ch;
        }
        int v = 0;
        if (t == "N" || t.empty()) v = 0;
        else if (t == "B") v = 1;
        else if (t == "G") v = 2;
        else if (t == "BG" || t == "GB") v = 3;
        else if (t == "R") v = 4;
        else if (t == "RB" || t == "BR") v = 5;
        else if (t == "GR" || t == "RG") v = 6;
        else if (t == "W") v = 7;
        else if (t == "U") v = 1;
        else if (t == "I") v = 0x70;
        return v | (bright ? 8 : 0);
    };
    size_t sl = spec.find('/');
    int fg = code(spec.substr(0, sl));
    int bg = sl == std::string::npos ? (def >> 4) : code(spec.substr(sl + 1)) & 7;
    return (uint8_t)((bg << 4) | (fg & 15));
}

static std::string readText(const std::string& p, bool& ok) {
    std::string d;
    ok = xbReadFile(p, d);
    return d;
}

bool Engine::exec(const std::string& line0) {
    std::string line = trimBoth(macro(line0));
    if (line.empty()) return true;
    std::string err;
    auto ev = [&](const std::string& x) {
        Val v = evalStr(x, err);
        if (!err.empty()) fail(err);
        return v;
    };
    auto needTable = [&]() {
        if (!T()) fail("No database is in USE. Enter filename:");
        return T();
    };
    auto onOff = [&](const std::string& r) {
        std::string u = upperS(trimBoth(r));
        if (u == "ON") return true;
        if (u == "OFF") return false;
        fail("Syntax error.");
    };

    // ?, ??, @
    if (line[0] == '?') {
        bool two = line.size() > 1 && line[1] == '?';
        std::string rest = trimBoth(line.substr(two ? 2 : 1));
        if (!two) {
            if (con.col > 0) con.newline();
            if (rest.empty()) {
                con.newline();
                return true;
            }
        }
        auto items = splitList(rest);
        for (size_t i = 0; i < items.size(); ++i) {
            if (i) con.out(" ");
            con.out(str(ev(items[i])));
        }
        return true;
    }
    if (line[0] == '@') return atCommand(*this, line.substr(1));

    std::string rest, w = firstWord(line, rest);
    std::string W = upperS(w);
    if (w.empty()) fail("Unrecognized command verb.");
    // assignment: var = expr
    if (!rest.empty() && rest[0] == '=' && !(rest.size() > 1 && rest[1] == '=')) {
        setVar(w, ev(rest.substr(1)));
        return true;
    }
    // a bare record number: GOTO n
    if (std::isdigit((unsigned char)line[0])) {
        needTable();
        int r = (int)ev(line).n;
        if (r < 1 || r > T()->count()) fail("Record is out of range.");
        go(r);
        return true;
    }
    std::string rest2, w2 = firstWord(rest, rest2);

    if (kw(w, "USE")) {
        if (rest.empty()) {
            closeArea(cur);
            return true;
        }
        Clauses c = clauses(rest, {"INDEX", "ALIAS", "EXCLUSIVE"});
        std::vector<std::string> ndx;
        if (c.has("INDEX")) ndx = splitList(c.get("INDEX"));
        if (!use(c.get(""), ndx, c.get("ALIAS"), err)) fail(err);
        return true;
    }
    if (kw(w, "SELECT")) {
        int a = findArea(rest);
        if (a < 0) fail("ALIAS not found.");
        cur = a;
        return true;
    }
    if (kw(w, "CLOSE")) {
        if (kw(w2, "DATABASES") || kw(w2, "ALL")) {
            closeAll();
            if (kw(w2, "ALL")) con.altOn = false;
        } else if (kw(w2, "INDEX")) {
            A().idx.clear();
            A().order = 0;
        } else if (kw(w2, "ALTERNATE")) {
            con.altOn = false;
        }
        return true;
    }
    if (kw(w, "CREATE")) {
        if (kw(w2, "REPORT") || kw(w2, "LABEL") || kw(w2, "VIEW") || kw(w2, "QUERY") || kw(w2, "SCREEN"))
            fail("CREATE " + upperS(w2) + " is not available in this version.");
        req = Request{};
        req.type = RQ_CREATE;
        req.path = rest.empty() ? "" : fullPath(rest, ".dbf");
        return true;
    }
    if (kw(w, "MODIFY")) {
        if (kw(w2, "STRUCTURE")) {
            needTable();
            req = Request{};
            req.type = RQ_MODIFY_STRUCT;
            return true;
        }
        if (kw(w2, "COMMAND") || kw(w2, "FILE")) {
            if (rest2.empty()) fail("Syntax error.");
            req = Request{};
            req.type = RQ_MODIFY_FILE;
            req.path = fullPath(rest2, kw(w2, "COMMAND") ? ".prg" : "");
            return true;
        }
        fail("MODIFY " + upperS(w2) + " is not available in this version.");
    }
    if (kw(w, "APPEND")) {
        needTable();
        if (kw(w2, "BLANK")) {
            go(T()->appendBlank());
            indexesChanged(A());
            return true;
        }
        if (kw(w2, "FROM")) {
            Clauses c = clauses(rest2, {"FOR", "SDF", "DELIMITED", "WITH", "TYPE"});
            std::string file = trimBoth(c.get(""));
            bool sdf = c.has("SDF"), delim = c.has("DELIMITED");
            std::string p = fullPath(file, sdf || delim ? ".txt" : ".dbf");
            int added = 0;
            Table* t = T();
            if (!sdf && !delim) {
                Table src;
                if (!src.load(p, err)) fail("File does not exist.");
                for (int r = 1; r <= src.count(); ++r) {
                    if (src.deleted(r) && deleted) continue;
                    int nr = t->appendBlank();
                    for (int f = 0; f < (int)t->fields.size(); ++f) {
                        int sf = src.fieldIndex(t->fields[f].name);
                        if (sf >= 0 && src.fields[sf].type == t->fields[f].type) t->put(nr, f, src.get(r, sf));
                    }
                    if (c.has("FOR")) {
                        go(nr);
                        if (!ev(c.get("FOR")).b) {
                            t->recs.pop_back();
                            continue;
                        }
                    }
                    ++added;
                }
            } else {
                bool ok;
                std::string text = readText(p, ok);
                if (!ok) fail("File does not exist.");
                char sep = ',';
                if (delim && c.has("WITH")) {
                    std::string ws = upperS(trimBoth(c.get("WITH")));
                    sep = ws == "BLANK" ? ' ' : ws.empty() ? ',' : ws[0];
                }
                size_t a = 0;
                while (a < text.size()) {
                    size_t b = text.find('\n', a);
                    std::string l = text.substr(a, b == std::string::npos ? std::string::npos : b - a);
                    a = b == std::string::npos ? text.size() : b + 1;
                    if (!l.empty() && l.back() == '\r') l.pop_back();
                    if (l.empty() || l == "\x1A") continue;
                    l = cp437ToUtf8(l);
                    int nr = t->appendBlank();
                    if (sdf) {
                        int pos = 0;
                        for (int f = 0; f < (int)t->fields.size(); ++f) {
                            int len = t->fields[f].type == 'M' ? 0 : t->fields[f].len;
                            std::string v = u8sub(l, pos, len);
                            pos += len;
                            char ty = t->fields[f].type;
                            if (ty == 'D') {
                                std::string ds = trimBoth(v);
                                if (ds.size() == 8) t->put(nr, f, Val::D(julian(std::atoi(ds.substr(0, 4).c_str()), std::atoi(ds.substr(4, 2).c_str()), std::atoi(ds.substr(6, 2).c_str()))));
                            } else if (ty != 'M') t->put(nr, f, fromText(ty == 'C' ? v : trimBoth(v), ty, t->fields[f].dec));
                        }
                    } else {
                        std::vector<std::string> parts;
                        std::string curp;
                        bool q = false;
                        for (char ch : l) {
                            if (ch == '"') { q = !q; continue; }
                            if (ch == sep && !q) { parts.push_back(curp); curp.clear(); continue; }
                            curp += ch;
                        }
                        parts.push_back(curp);
                        for (int f = 0; f < (int)t->fields.size() && f < (int)parts.size(); ++f) {
                            char ty = t->fields[f].type;
                            std::string v = parts[f];
                            if (ty == 'D') {
                                std::string ds = trimBoth(v);
                                if (ds.size() == 8 && std::isdigit((unsigned char)ds[0])) t->put(nr, f, Val::D(julian(std::atoi(ds.substr(0, 4).c_str()), std::atoi(ds.substr(4, 2).c_str()), std::atoi(ds.substr(6, 2).c_str()))));
                                else t->put(nr, f, Val::D(parseDate(ds)));
                            } else t->put(nr, f, fromText(v, ty, t->fields[f].dec));
                        }
                    }
                    ++added;
                }
            }
            indexesChanged(A());
            bottom();
            if (talk) say(numStr(added, 7, 0) + " records added");
            return true;
        }
        req = Request{};
        req.type = RQ_APPEND;
        return true;
    }
    if (kw(w, "INSERT")) {
        needTable();
        if (kw(w2, "BLANK") || true) {
            go(T()->appendBlank());
            indexesChanged(A());
            if (!kw(w2, "BLANK")) {
                req = Request{};
                req.type = RQ_EDIT;
                req.rec = A().rec;
            }
        }
        return true;
    }
    if (kw(w, "EDIT") || kw(w, "CHANGE")) {
        needTable();
        Clauses c = clauses(rest, {"FIELDS", "RECORD"});
        std::string n = c.has("RECORD") ? c.get("RECORD") : c.get("");
        if (!trimBoth(n).empty()) {
            int r = (int)ev(n).n;
            if (r < 1 || r > T()->count()) fail("Record is out of range.");
            go(r);
        }
        if (A().eof && T()->count() > 0) top();
        req = Request{};
        req.type = RQ_EDIT;
        req.rec = A().rec;
        if (c.has("FIELDS")) req.fields = splitList(c.get("FIELDS"));
        return true;
    }
    if (kw(w, "BROWSE")) {
        needTable();
        Clauses c = clauses(rest, {"FIELDS", "NOAPPEND", "LOCK", "FREEZE", "NOFOLLOW", "NOMENU", "WIDTH"});
        if (A().eof) top();
        req = Request{};
        req.type = RQ_BROWSE;
        req.rec = A().rec;
        if (c.has("FIELDS")) req.fields = splitList(c.get("FIELDS"));
        req.noAppend = c.has("NOAPPEND");
        return true;
    }
    if (kw(w, "LIST") || kw(w, "DISPLAY")) {
        bool display = kw(w, "DISPLAY");
        if (kw(w2, "STRUCTURE")) {
            needTable();
            std::vector<std::string> out;
            structureLines(*this, out);
            outLines(out, display);
            return true;
        }
        if (kw(w2, "MEMORY")) {
            std::vector<std::string> out;
            long bytes = 0;
            for (auto& kv : vars) {
                std::string l = padR(kv.first, 10) + "  pub   " + std::string(1, kv.second.t) + "  ";
                if (kv.second.t == 'C') { l += "\"" + kv.second.s + "\""; bytes += (long)kv.second.s.size() + 2; }
                else if (kv.second.t == 'N') {
                    l += numStr(kv.second.n, 12, kv.second.dec) + "  (" + numStr(kv.second.n, 20, 8) + ")";
                    bytes += 9;
                } else if (kv.second.t == 'D') { l += dateStr(kv.second.n); bytes += 9; }
                else { l += kv.second.b ? ".T." : ".F."; bytes += 2; }
                out.push_back(l);
            }
            out.push_back(numStr((double)vars.size(), 4, 0) + " variables defined, " + numStr(bytes, 7, 0) + " bytes used");
            out.push_back(numStr(256.0 - vars.size(), 4, 0) + " variables available, " + numStr(6000.0 - bytes, 7, 0) + " bytes available");
            outLines(out, display);
            return true;
        }
        if (kw(w2, "STATUS")) {
            std::vector<std::string> out;
            for (int i = 0; i < (int)areas.size(); ++i) {
                Area& a = areas[i];
                if (!a.t) continue;
                out.push_back(std::string(i == cur ? "Currently Selected Database:" : ""));
                out.push_back("Select area: " + std::to_string(i + 1) + ", Database in Use: " + curDrive() + fileName(a.t->path) +
                              "    Alias: " + a.t->alias);
                for (size_t k = 0; k < a.idx.size(); ++k)
                    out.push_back(std::string(k + 1 == (size_t)a.order ? "    Master index file: " : "           Index file: ") +
                                  curDrive() + fileName(a.idx[k].path) + " Key: " + a.idx[k].expr);
                if (!a.filter.empty()) out.push_back("    Filter: " + a.filter);
            }
            out.push_back("");
            out.push_back("File search path:");
            out.push_back("Default disk drive: " + curDrive());
            out.push_back("Print destination: PRN:");
            out.push_back("Margin =    0");
            out.push_back("Current work area =    " + std::to_string(cur + 1));
            out.push_back(std::string("ALTERNATE - ") + (con.altOn ? "ON " : "OFF") + "  DELETED   - " + (deleted ? "ON " : "OFF") +
                          "  EXACT     - " + (exact ? "ON " : "OFF") + "  SAFETY    - " + (safety ? "ON" : "OFF"));
            out.push_back(std::string("BELL      - ") + (bell ? "ON " : "OFF") + "  CENTURY   - " + (century ? "ON " : "OFF") +
                          "  HEADING   - " + (heading ? "ON " : "OFF") + "  TALK      - " + (talk ? "ON" : "OFF"));
            out.push_back(std::string("CONFIRM   - ") + (confirm ? "ON " : "OFF") + "  ESCAPE    - " + (escape ? "ON " : "OFF") +
                          "  MENU      - " + (menu ? "ON " : "OFF") + "  STATUS    - " + (status ? "ON" : "OFF"));
            out.push_back("Date format: " + dateFmt + "   Decimals: " + std::to_string(decimals));
            outLines(out, display);
            return true;
        }
        if (kw(w2, "HISTORY")) {
            std::vector<std::string> out(history.begin(), history.end());
            outLines(out, display);
            return true;
        }
        if (kw(w2, "FILES")) {
            Clauses c = clauses(rest2, {"LIKE", "ON"});
            return exec("DIR " + c.get("LIKE"));
        }
        return doList(rest, display);
    }
    if (kw(w, "DIR")) {
        std::string pat = trimBoth(rest);
        std::vector<std::string> out;
        std::string dir = defaultDir.empty() ? "." : defaultDir;
        if (pat.empty()) {
            out.push_back("Database Files    # Records    Last Update     Size");
            long total = 0;
            int n = 0;
            for (const std::string& f : listFiles ? listFiles(dir, "*.dbf") : std::vector<std::string>()) {
                Table t;
                std::string e2;
                std::string p = fullPath(f, "");
                std::string bytes;
                xbReadFile(p, bytes);
                if (!t.load(p, e2)) continue;
                char b[160];
                std::snprintf(b, sizeof b, "%-16s %10d    %02d/%02d/%02d    %9ld", upperS(f).c_str(), t.count(), t.lastUpdate[1],
                              t.lastUpdate[2], t.lastUpdate[0] % 100, (long)bytes.size());
                out.push_back(b);
                total += (long)bytes.size();
                ++n;
            }
            out.push_back("");
            out.push_back(numStr(total, 7, 0) + " bytes in " + numStr(n, 4, 0) + " files.");
        } else {
            std::vector<std::string> files = listFiles ? listFiles(dir, pat) : std::vector<std::string>();
            std::string l;
            for (const std::string& f : files) {
                l += padR(upperS(f), 16);
                if (l.size() >= 64) { out.push_back(l); l.clear(); }
            }
            if (!l.empty()) out.push_back(l);
            out.push_back("");
            out.push_back(numStr((double)files.size(), 7, 0) + " files.");
        }
        outLines(out, false);
        return true;
    }
    if (kw(w, "GO") || kw(w, "GOTO")) {
        needTable();
        if (kw(w2, "TOP")) top();
        else if (kw(w2, "BOTTOM")) bottom();
        else {
            std::string n = kw(w2, "RECORD") ? rest2 : rest;
            int r = (int)ev(n).n;
            if (r < 1 || r > T()->count()) fail("Record is out of range.");
            go(r);
        }
        return true;
    }
    if (kw(w, "SKIP")) {
        needTable();
        int n = rest.empty() ? 1 : (int)ev(rest).n;
        if (n > 0 && A().eof) fail("End of file encountered.");
        if (n < 0 && A().bof) fail("Beginning of file encountered.");
        skip(n);
        if (talk && !running()) say("Record no. " + numStr(A().eof ? T()->count() + 1 : A().rec, 6, 0));
        return true;
    }
    if (kw(w, "LOCATE") || kw(w, "CONTINUE")) {
        needTable();
        Area& a = A();
        if (kw(w, "LOCATE")) {
            Clauses c = clauses(rest, {"FOR", "WHILE", "ALL", "NEXT", "REST"});
            a.locateFor = c.get("FOR");
            a.locateWhile = c.get("WHILE");
            if (a.locateFor.empty()) a.locateFor = ".T.";
            if (!c.has("REST") && !c.has("NEXT") && !c.has("WHILE")) top();
        } else {
            if (a.locateFor.empty()) fail("CONTINUE without LOCATE.");
            skip(1);
        }
        NodeP fn = parse(a.locateFor, err);
        if (!fn) fail(err);
        NodeP wn = a.locateWhile.empty() ? nullptr : parse(a.locateWhile, err);
        a.found = false;
        while (!a.eof) {
            if (wn && !eval(wn).b) break;
            Val v = eval(fn);
            if (v.t != 'L') fail("Not a Logical expression.");
            if (v.b) {
                a.found = true;
                break;
            }
            skip(1);
        }
        if (!a.found && !wn) go(0);
        if (talk && !running()) say(a.found ? "Record = " + numStr(a.rec, 7, 0) : "End of LOCATE scope");
        return true;
    }
    if (kw(w, "FIND") || kw(w, "SEEK")) {
        needTable();
        Val key;
        if (kw(w, "FIND")) {
            std::string k = trimBoth(rest);
            if (k.size() >= 2 && (k[0] == '"' || k[0] == '\'') && k.back() == k[0]) k = k.substr(1, k.size() - 2);
            Area& a = A();
            char kt = a.order ? a.idx[a.order - 1].keyType : 'C';
            if (a.order && a.idx[a.order - 1].stale) {
                rebuildIndex(a, a.idx[a.order - 1]);
                kt = a.idx[a.order - 1].keyType;
            }
            key = kt == 'C' ? Val::C(k) : kt == 'D' ? Val::D(parseDate(k)) : Val::N(std::atof(k.c_str()));
        } else key = ev(rest);
        if (!seek(key) && talk) say("No find.");
        return true;
    }
    if (kw(w, "REPLACE")) {
        Table* t = needTable();
        // f WITH e [, f2 WITH e2] plus scope
        Clauses c = clauses(rest, {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"});
        std::string assigns = c.get("");
        std::string scope = rest.substr(std::min(rest.size(), assigns.size()));
        // rebuild the scope text from the clauses
        scope.clear();
        for (const char* k : {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"})
            if (c.has(k)) scope += std::string(" ") + k + " " + c.get(k);
        struct As {
            int f;
            NodeP e;
        };
        std::vector<As> as;
        for (const std::string& part : splitList(assigns)) {
            Clauses p = clauses(part, {"WITH"});
            std::string fname = trimBoth(p.get(""));
            size_t arrow = fname.find("->");
            if (arrow != std::string::npos) fname = trimBoth(fname.substr(arrow + 2));
            int fi = t->fieldIndex(fname);
            if (fi < 0) fail("Variable not found.");
            NodeP e = parse(p.get("WITH"), err);
            if (!e) fail(err);
            as.push_back({fi, e});
        }
        int n = 0;
        scopeLoop(scope, [&](int r) {
            std::vector<Val> vals;
            for (auto& x : as) vals.push_back(eval(x.e));
            for (size_t i = 0; i < as.size(); ++i) {
                Val v = vals[i];
                char ty = t->fields[as[i].f].type;
                if ((ty == 'M' ? 'C' : ty) != v.t) fail("Data type mismatch.");
                t->put(r, as[i].f, v);
            }
            ++n;
            return true;
        }, false);
        indexesChanged(A());
        if (talk && !running()) say(numStr(n, 7, 0) + (n == 1 ? " record replaced" : " records replaced"));
        return true;
    }
    if (kw(w, "DELETE") || kw(w, "RECALL")) {
        if (kw(w, "DELETE") && kw(w2, "FILE")) return exec("ERASE " + rest2);
        Table* t = needTable();
        bool del = kw(w, "DELETE");
        int n = 0;
        scopeLoop(rest, [&](int r) {
            if (t->deleted(r) != del) {
                t->setDeleted(r, del);
                ++n;
            }
            return true;
        }, false);
        if (talk && !running()) say(numStr(n, 7, 0) + (n == 1 ? (del ? " record deleted" : " record recalled") : (del ? " records deleted" : " records recalled")));
        return true;
    }
    if (kw(w, "PACK")) {
        Table* t = needTable();
        std::vector<std::string> keep;
        std::map<long long, std::string> memo;
        int nr = 0;
        for (int r = 1; r <= t->count(); ++r) {
            if (t->deleted(r)) continue;
            keep.push_back(t->recs[r - 1]);
            ++nr;
            for (int f = 0; f < (int)t->fields.size(); ++f) {
                auto it = t->memo.find((long long)r << 8 | f);
                if (it != t->memo.end()) memo[(long long)nr << 8 | f] = it->second;
            }
        }
        t->recs.swap(keep);
        t->memo.swap(memo);
        t->dirty = true;
        indexesChanged(A());
        top();
        if (talk) say(numStr(t->count(), 7, 0) + " records copied");
        return true;
    }
    if (kw(w, "ZAP")) {
        Table* t = needTable();
        auto doZap = [this, t]() {
            t->recs.clear();
            t->memo.clear();
            t->dirty = true;
            indexesChanged(A());
            go(0);
        };
        if (safety && !running()) {
            req = Request{};
            req.type = RQ_CONFIRM;
            req.prompt = "Zap " + curDrive() + fileName(t->path) + "? (Y/N)";
            afterConfirm = [doZap](const std::string& a) {
                if (!a.empty() && (a[0] == 'Y' || a[0] == 'y')) doZap();
            };
            return true;
        }
        doZap();
        return true;
    }
    if (kw(w, "INDEX")) {
        needTable();
        Clauses c = clauses(rest, {"ON", "TO", "UNIQUE"});
        if (!c.has("ON") || !c.has("TO")) fail("Syntax error.");
        Index ix;
        ix.expr = trimBoth(c.get("ON"));
        ix.path = fullPath(c.get("TO"), ".ndx");
        ix.unique = c.has("UNIQUE");
        if (!parse(ix.expr, err)) fail(err);
        Area& a = A();
        rebuildIndex(a, ix);
        if (!xbWriteFile(ix.path, ndxBuild(ix))) fail("Unable to write the index file.");
        a.idx.clear();
        a.idx.push_back(ix);
        a.order = 1;
        top();
        if (talk) say("100% indexed " + numStr((double)ix.order.size(), 10, 0) + " Records indexed");
        return true;
    }
    if (kw(w, "REINDEX")) {
        needTable();
        for (auto& ix : A().idx) {
            rebuildIndex(A(), ix);
            xbWriteFile(ix.path, ndxBuild(ix));
            if (talk) say("Rebuilding index - " + curDrive() + fileName(ix.path) + "\n100% indexed " +
                          numStr((double)ix.order.size(), 10, 0) + " Records indexed");
        }
        return true;
    }
    if (kw(w, "SORT")) {
        Table* t = needTable();
        Clauses c = clauses(rest, {"TO", "ON", "ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE", "ASCENDING", "DESCENDING"});
        std::string out = fullPath(c.get("TO"), ".dbf");
        struct Key {
            int f;
            bool desc, nocase;
        };
        std::vector<Key> keys;
        for (std::string k : splitList(c.get("ON"))) {
            bool d = c.has("DESCENDING"), nc = false;
            size_t sl = k.find('/');
            if (sl != std::string::npos) {
                std::string o = upperS(k.substr(sl + 1));
                k = trimBoth(k.substr(0, sl));
                d = o.find('D') != std::string::npos;
                nc = o.find('C') != std::string::npos;
            }
            int fi = t->fieldIndex(k);
            if (fi < 0) fail("Variable not found.");
            keys.push_back({fi, d, nc});
        }
        if (keys.empty()) fail("Syntax error.");
        std::vector<int> recs;
        std::string scope;
        for (const char* k : {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"})
            if (c.has(k)) scope += std::string(" ") + k + " " + c.get(k);
        int keepOrder = A().order;
        A().order = 0;
        scopeLoop(scope, [&](int r) { recs.push_back(r); return true; }, true);
        A().order = keepOrder;
        std::stable_sort(recs.begin(), recs.end(), [&](int x, int y) {
            for (const Key& k : keys) {
                Val a = t->get(x, k.f), b = t->get(y, k.f);
                int cmp;
                if (a.t == 'C') {
                    std::string p = k.nocase ? upperS(a.s) : a.s, q = k.nocase ? upperS(b.s) : b.s;
                    cmp = p < q ? -1 : p > q ? 1 : 0;
                } else if (a.t == 'L') cmp = (int)a.b - (int)b.b;
                else cmp = a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
                if (cmp) return k.desc ? cmp > 0 : cmp < 0;
            }
            return false;
        });
        Table o;
        o.path = out;
        o.fields = t->fields;
        o.layout();
        for (int r : recs) {
            int nr = o.appendBlank();
            o.recs[nr - 1] = t->recs[r - 1];
            for (int f = 0; f < (int)t->fields.size(); ++f) {
                auto it = t->memo.find((long long)r << 8 | f);
                if (it != t->memo.end()) o.memo[(long long)nr << 8 | f] = it->second;
            }
        }
        if (!o.save(err)) fail(err);
        if (talk) say("100% Sorted " + numStr((double)recs.size(), 10, 0) + " Records sorted");
        return true;
    }
    if (kw(w, "COPY")) {
        if (kw(w2, "FILE")) {
            Clauses c = clauses(rest2, {"TO"});
            std::string d;
            if (!xbReadFile(fullPath(c.get(""), ""), d)) fail("File does not exist.");
            if (!xbWriteFile(fullPath(c.get("TO"), ""), d)) fail("Unable to write the file.");
            return true;
        }
        Table* t = needTable();
        bool structure = kw(w2, "STRUCTURE");
        std::string body = structure ? rest2 : rest;
        Clauses c = clauses(body, {"TO", "FIELDS", "ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE", "SDF", "DELIMITED", "WITH", "TYPE"});
        std::vector<int> flds;
        if (c.has("FIELDS"))
            for (const std::string& f : splitList(c.get("FIELDS"))) {
                int fi = t->fieldIndex(f);
                if (fi < 0) fail("Variable not found.");
                flds.push_back(fi);
            }
        else
            for (int i = 0; i < (int)t->fields.size(); ++i) flds.push_back(i);
        bool sdf = c.has("SDF"), delim = c.has("DELIMITED");
        std::string out = fullPath(c.get("TO"), sdf || delim ? ".txt" : ".dbf");
        auto doCopy = [=]() mutable {
            if (structure) {
                std::vector<Field> f2;
                for (int i : flds) f2.push_back(t->fields[i]);
                std::string e2;
                if (!Table::create(out, f2, e2)) fail(e2);
                return;
            }
            std::string scope;
            for (const char* k : {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"})
                if (c.has(k)) scope += std::string(" ") + k + " " + c.get(k);
            int n = 0;
            if (sdf || delim) {
                std::string text;
                char sep = ',';
                if (delim && c.has("WITH")) {
                    std::string ws = upperS(trimBoth(c.get("WITH")));
                    sep = ws == "BLANK" ? ' ' : ws.empty() ? ',' : ws[0];
                }
                scopeLoop(scope, [&](int r) {
                    std::string l;
                    for (size_t i = 0; i < flds.size(); ++i) {
                        const Field& fd = t->fields[flds[i]];
                        Val v = t->get(r, flds[i]);
                        std::string x;
                        if (fd.type == 'D') {
                            if (v.n > 0) {
                                int y, m, d;
                                fromJulian(v.n, y, m, d);
                                char b[16];
                                std::snprintf(b, sizeof b, "%04d%02d%02d", y, m, d);
                                x = b;
                            } else x = sdf ? "        " : "";
                        } else if (fd.type == 'L') x = v.b ? "T" : "F";
                        else if (fd.type == 'M') continue;
                        else x = t->raw(r, flds[i]);
                        if (sdf) l += x;
                        else {
                            if (i) l += sep;
                            if (fd.type == 'C') l += "\"" + trimR(x) + "\"";
                            else l += trimL(trimR(x));
                        }
                    }
                    text += utf8ToCp437(l) + "\r\n";
                    ++n;
                    return true;
                }, true);
                text += '\x1A';
                if (!xbWriteFile(out, text)) fail("Unable to write the file.");
            } else {
                Table o;
                o.path = out;
                for (int i : flds) o.fields.push_back(t->fields[i]);
                o.layout();
                scopeLoop(scope, [&](int r) {
                    int nr = o.appendBlank();
                    o.setDeleted(nr, t->deleted(r));
                    for (size_t i = 0; i < flds.size(); ++i) o.put(nr, (int)i, t->get(r, flds[i]));
                    ++n;
                    return true;
                }, true);
                std::string e2;
                if (!o.save(e2)) fail(e2);
            }
            if (talk) say(numStr(n, 7, 0) + " records copied");
        };
        if (safety && xbFileExists(out) && !running()) {
            req = Request{};
            req.type = RQ_CONFIRM;
            req.prompt = upperS(fileName(out)) + " already exists, overwrite it? (Y/N)";
            afterConfirm = [doCopy](const std::string& a) mutable {
                if (!a.empty() && (a[0] == 'Y' || a[0] == 'y')) doCopy();
            };
            return true;
        }
        doCopy();
        return true;
    }
    if (kw(w, "COUNT") || kw(w, "SUM") || kw(w, "AVERAGE")) {
        Table* t = needTable();
        Clauses c = clauses(rest, {"TO", "ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"});
        std::string scope;
        for (const char* k : {"ALL", "NEXT", "RECORD", "REST", "FOR", "WHILE"})
            if (c.has(k)) scope += std::string(" ") + k + " " + c.get(k);
        std::vector<std::string> targets = c.has("TO") ? splitList(c.get("TO")) : std::vector<std::string>();
        if (kw(w, "COUNT")) {
            int n = 0;
            scopeLoop(scope, [&](int) { ++n; return true; }, true);
            if (talk) say(numStr(n, 7, 0) + (n == 1 ? " record" : " records"));
            if (!targets.empty()) setVar(targets[0], Val::N(n));
            return true;
        }
        std::vector<std::string> exprs = splitList(c.get(""));
        if (exprs.empty())
            for (const Field& f : t->fields)
                if (f.type == 'N') exprs.push_back(f.name);
        std::vector<NodeP> ns;
        for (auto& x : exprs) {
            NodeP n = parse(x, err);
            if (!n) fail(err);
            ns.push_back(n);
        }
        std::vector<double> sums(ns.size(), 0);
        std::vector<int> decs(ns.size(), 0);
        int n = 0;
        scopeLoop(scope, [&](int) {
            for (size_t i = 0; i < ns.size(); ++i) {
                Val v = eval(ns[i]);
                if (v.t != 'N') fail("Data type mismatch.");
                sums[i] += v.n;
                decs[i] = std::max(decs[i], v.dec);
            }
            ++n;
            return true;
        }, true);
        bool avg = kw(w, "AVERAGE");
        for (size_t i = 0; i < sums.size(); ++i) {
            if (avg) {
                sums[i] = n ? sums[i] / n : 0;
                decs[i] = std::max(decs[i], decimals);
            }
            if (i < targets.size()) setVar(targets[i], Val::N(sums[i], decs[i]));
        }
        if (talk) {
            say(numStr(n, 7, 0) + (avg ? " records averaged" : " records summed"));
            std::string h, v;
            for (size_t i = 0; i < sums.size(); ++i) {
                std::string x = numStr(sums[i], 0, decs[i]);
                int wd = std::max(u8len(exprs[i]), (int)x.size()) + 1;
                h += std::string(wd - u8len(exprs[i]), ' ') + upperS(exprs[i]);
                v += std::string(wd - x.size(), ' ') + x;
            }
            say(h);
            say(v);
        }
        return true;
    }
    if (kw(w, "STORE")) {
        Clauses c = clauses(rest, {"TO"});
        Val v = ev(c.get(""));
        for (const std::string& n : splitList(c.get("TO"))) setVar(n, v);
        return true;
    }
    if (kw(w, "RELEASE")) {
        if (kw(w2, "ALL")) {
            Clauses c = clauses(rest2, {"LIKE", "EXCEPT"});
            std::string pat = upperS(trimBoth(c.has("LIKE") ? c.get("LIKE") : c.get("EXCEPT")));
            auto match = [&](const std::string& n) {
                std::function<bool(size_t, size_t)> g = [&](size_t i, size_t j) -> bool {
                    if (j == pat.size()) return i == n.size();
                    if (pat[j] == '*') return g(i, j + 1) || (i < n.size() && g(i + 1, j));
                    if (i < n.size() && (pat[j] == '?' || pat[j] == n[i])) return g(i + 1, j + 1);
                    return false;
                };
                return g(0, 0);
            };
            for (auto it = vars.begin(); it != vars.end();) {
                bool rel = pat.empty() || (c.has("LIKE") ? match(it->first) : !match(it->first));
                it = rel ? vars.erase(it) : std::next(it);
            }
            return true;
        }
        for (const std::string& n : splitList(rest)) vars.erase(upperS(n).substr(0, 10));
        return true;
    }
    if (kw(w, "PUBLIC") || kw(w, "PRIVATE")) {
        for (const std::string& n : splitList(rest)) {
            Val v;
            if (!kw(n, "ALL") && !getVar(n, v)) setVar(n, Val::L(false));
        }
        return true;
    }
    if (kw(w, "ACCEPT") || kw(w, "INPUT")) {
        Clauses c = clauses(rest, {"TO"});
        std::string p = trimBoth(c.get(""));
        if (!p.empty()) p = ev(p).s;
        if (con.col > 0) con.newline();
        con.out(p);
        req = Request{};
        req.type = kw(w, "ACCEPT") ? RQ_ACCEPT : RQ_INPUT;
        req.prompt = p;
        req.var = trimBoth(c.get("TO"));
        if (req.var.empty()) fail("Syntax error.");
        return true;
    }
    if (kw(w, "WAIT")) {
        Clauses c = clauses(rest, {"TO"});
        std::string p = trimBoth(c.get(""));
        p = p.empty() ? "Press any key to continue..." : ev(p).s;
        if (con.col > 0) con.newline();
        con.out(p);
        req = Request{};
        req.type = RQ_WAIT;
        req.prompt = p;
        req.var = trimBoth(c.get("TO"));
        return true;
    }
    if (kw(w, "READ")) {
        if (gets.empty()) return true;
        req = Request{};
        req.type = RQ_READ;
        return true;
    }
    if (kw(w, "CLEAR")) {
        if (kw(w2, "GETS")) gets.clear();
        else if (kw(w2, "MEMORY")) vars.clear();
        else if (kw(w2, "ALL")) {
            closeAll();
            vars.clear();
            gets.clear();
        } else if (kw(w2, "TYPEAHEAD")) {
        } else {
            con.clear();
            gets.clear();
        }
        return true;
    }
    if (kw(w, "DO")) {
        Clauses c = clauses(rest, {"WITH"});
        std::vector<Val> args;
        if (c.has("WITH"))
            for (const std::string& a : splitList(c.get("WITH"))) args.push_back(ev(a));
        startProgram(fullPath(c.get(""), ".prg"), args);
        return true;
    }
    if (kw(w, "RETURN")) {
        if (!frames.empty()) endProgram();
        return true;
    }
    if (kw(w, "CANCEL")) {
        frames.clear();
        flushAll();
        return true;
    }
    if (kw(w, "QUIT")) {
        flushAll();
        closeAll();
        frames.clear();
        quitRequested = true;
        req = Request{};
        req.type = RQ_QUIT;
        return true;
    }
    if (kw(w, "ERASE")) {
        std::string p = fullPath(rest, "");
        if (!xbFileExists(p)) fail("File does not exist.");
        if (!xbDeleteFile(p)) fail("Unable to erase the file.");
        if (talk) say("File has been deleted.");
        return true;
    }
    if (kw(w, "RENAME")) {
        Clauses c = clauses(rest, {"TO"});
        std::string a = fullPath(c.get(""), ""), b = fullPath(c.get("TO"), "");
        if (!xbFileExists(a)) fail("File does not exist.");
        if (xbFileExists(b)) fail("File already exists.");
        std::string d;
        xbReadFile(a, d);
        if (!xbWriteFile(b, d)) fail("Unable to write the file.");
        xbDeleteFile(a);
        return true;
    }
    if (kw(w, "TYPE")) {
        bool ok;
        std::string d = readText(fullPath(rest, ""), ok);
        if (!ok) fail("File does not exist.");
        std::vector<std::string> out;
        size_t a = 0;
        while (a < d.size()) {
            size_t b = d.find('\n', a);
            std::string l = d.substr(a, b == std::string::npos ? std::string::npos : b - a);
            a = b == std::string::npos ? d.size() : b + 1;
            if (!l.empty() && l.back() == '\r') l.pop_back();
            out.push_back(cp437ToUtf8(l));
        }
        outLines(out, false);
        return true;
    }
    if (kw(w, "ASSIST")) {
        req = Request{};
        req.type = RQ_ASSIST;
        return true;
    }
    if (kw(w, "HELP")) {
        req = Request{};
        req.type = RQ_HELP;
        req.topic = upperS(trimBoth(rest));
        return true;
    }
    if (kw(w, "EJECT") || kw(w, "SUSPEND") || kw(w, "RESUME") || kw(w, "NOTE") || W == "*") return true;
    if (kw(w, "TEXT")) return true;  // handled while reading the program
    if (kw(w, "ENDTEXT")) return true;
    if (kw(w, "SET")) {
        std::string r3, w3 = firstWord(rest2, r3);
        std::string arg = trimBoth(rest2);
        std::string toArg = kw(w3, "TO") ? r3 : arg;
        if (w2.empty()) fail("The full-screen SET menu is not available; type SET option ON/OFF.");
        if (kw(w2, "TALK")) talk = onOff(arg);
        else if (kw(w2, "BELL")) bell = onOff(arg);
        else if (kw(w2, "SAFETY")) safety = onOff(arg);
        else if (kw(w2, "DELETED")) deleted = onOff(arg);
        else if (kw(w2, "EXACT")) exact = onOff(arg);
        else if (kw(w2, "HEADING")) heading = onOff(arg);
        else if (kw(w2, "STATUS")) status = onOff(arg);
        else if (kw(w2, "CONFIRM")) confirm = onOff(arg);
        else if (kw(w2, "CENTURY")) century = onOff(arg);
        else if (kw(w2, "ESCAPE")) escape = onOff(arg);
        else if (kw(w2, "MENUS") || kw(w2, "MENU")) menu = onOff(arg);
        else if (kw(w2, "INTENSITY")) intensity = onOff(arg);
        else if (kw(w2, "ECHO")) echo = onOff(arg);
        else if (kw(w2, "UNIQUE") || kw(w2, "PRINT") || kw(w2, "CONSOLE") || kw(w2, "DEBUG") || kw(w2, "STEP") ||
                 kw(w2, "FIXED") || kw(w2, "DOHISTORY") || kw(w2, "HISTORY") || kw(w2, "SCOREBOARD") || kw(w2, "CARRY") ||
                 kw(w2, "FUNCTION") || kw(w2, "MARGIN") || kw(w2, "PATH") || kw(w2, "PROCEDURE") || kw(w2, "FORMAT") ||
                 kw(w2, "FIELDS") || kw(w2, "VIEW") || kw(w2, "MEMOWIDTH") || kw(w2, "TYPEAHEAD") || kw(w2, "DELIMITERS")) {
            // accepted; no effect here
        } else if (kw(w2, "DECIMALS")) decimals = std::max(0, std::min(14, (int)ev(toArg).n));
        else if (kw(w2, "DATE")) {
            std::string f = upperS(trimBoth(arg));
            if (f == "USA") f = "AMERICAN";
            static const char* ok[] = {"AMERICAN", "ANSI", "BRITISH", "FRENCH", "GERMAN", "ITALIAN"};
            bool good = false;
            for (const char* o : ok) good = good || f == o;
            if (!good) fail("Syntax error.");
            dateFmt = f;
        } else if (kw(w2, "DEFAULT")) {
            std::string d = trimBoth(toArg);
            while (!d.empty() && (d.back() == '\\' || d.back() == '/')) d.pop_back();
            if (d.size() == 1) d += ":";
            defaultDir = d;
        } else if (kw(w2, "COLOR") || kw(w2, "COLOUR")) {
            auto parts = splitList(toArg);
            if (!parts.empty()) con.attr = colorOf(parts[0], con.attr);
            if (parts.size() > 1) con.attrHi = colorOf(parts[1], con.attrHi);
        } else if (kw(w2, "ALTERNATE")) {
            std::string u = upperS(arg);
            if (u == "ON") con.altOn = true;
            else if (u == "OFF") con.altOn = false;
            else {
                con.alternate.clear();
                con.altLine.clear();
                pendingVar = fullPath(toArg, ".txt");  // remembered: written at CLOSE ALTERNATE
            }
        } else if (kw(w2, "INDEX")) {
            needTable();
            Area& a = A();
            a.idx.clear();
            a.order = 0;
            for (const std::string& n : splitList(toArg)) {
                Index ix;
                ix.path = fullPath(n, ".ndx");
                if (!ndxReadHeader(ix.path, ix.expr, ix.unique)) fail("File does not exist.");
                rebuildIndex(a, ix);
                a.idx.push_back(ix);
            }
            a.order = a.idx.empty() ? 0 : 1;
            top();
        } else if (kw(w2, "ORDER")) {
            needTable();
            int n = trimBoth(toArg).empty() ? 0 : (int)ev(toArg).n;
            if (n < 0 || n > (int)A().idx.size()) fail("Invalid index number.");
            A().order = n;
        } else if (kw(w2, "FILTER")) {
            needTable();
            std::string f = trimBoth(toArg);
            A().filter = f;
            A().filterNode = f.empty() ? nullptr : parse(f, err);
            if (!f.empty() && !A().filterNode) fail(err);
        } else if (kw(w2, "RELATION")) {
            fail("SET RELATION is not available in this version.");
        } else fail("Unrecognized phrase/keyword in command.");
        if (kw(w2, "ALTERNATE") && upperS(arg) == "OFF" && !pendingVar.empty()) {
            std::string text;
            for (auto& l : con.alternate) text += utf8ToCp437(l) + "\r\n";
            xbWriteFile(pendingVar, text);
        }
        return true;
    }
    if (kw(w, "JOIN") || kw(w, "UPDATE") || kw(w, "TOTAL") || kw(w, "REPORT") || kw(w, "LABEL") || kw(w, "IMPORT") ||
        kw(w, "EXPORT") || kw(w, "LOAD") || kw(w, "CALL") || kw(w, "RUN") || W == "!")
        fail(W + " is not available in this version.");
    fail("Unrecognized command verb.");
}

}  // namespace xb
