// salt.cpp - SALT: lexer, parser (to a tree) and a tree-walking interpreter run as a coroutine.
#include "salt.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <functional>
#include "xfer.h"

using namespace salt;

namespace salt {

// ------------------------------------------------------------------ tokens
enum Tk { T_EOF, T_NUM, T_STR, T_ID, T_OP };
struct Tok {
    Tk t = T_EOF;
    std::string s;       // identifier (lower case), operator, string value
    long long n = 0;
    int line = 1;
};
struct CompileError {
    int line;
    std::string msg;
};

std::vector<Tok> lex(const std::string& src) {
    std::vector<Tok> out;
    int line = 1;
    size_t i = 0, n = src.size();
    auto err = [&](const std::string& m) { throw CompileError{line, m}; };
    while (i < n) {
        char c = src[i];
        if (c == '\n') {
            ++line;
            ++i;
            continue;
        }
        if (isspace((unsigned char)c)) {
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            while (i < n && src[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) {
                if (src[i] == '\n') ++line;
                ++i;
            }
            if (i + 1 >= n) err("comment not closed");
            i += 2;
            continue;
        }
        Tok t;
        t.line = line;
        if (isdigit((unsigned char)c)) {
            size_t j = i;
            if (c == '0' && i + 1 < n && (src[i + 1] == 'x' || src[i + 1] == 'X')) {
                j = i + 2;
                while (j < n && isxdigit((unsigned char)src[j])) ++j;
                t.n = std::stoll(src.substr(i + 2, j - i - 2), nullptr, 16);
            } else {
                while (j < n && isdigit((unsigned char)src[j])) ++j;
                t.n = std::stoll(src.substr(i, j - i));
            }
            t.t = T_NUM;
            i = j;
            out.push_back(t);
            continue;
        }
        if (isalpha((unsigned char)c) || c == '_') {
            size_t j = i;
            while (j < n && (isalnum((unsigned char)src[j]) || src[j] == '_')) ++j;
            t.t = T_ID;
            t.s = src.substr(i, j - i);
            for (auto& ch : t.s) ch = (char)tolower((unsigned char)ch);
            i = j;
            out.push_back(t);
            continue;
        }
        if (c == '"' || c == '\'') {
            char q = c;
            std::string v;
            ++i;
            while (i < n && src[i] != q) {
                char d = src[i];
                if (d == '\n') err("string not closed");
                if (d == '\\' && i + 1 < n) {
                    char e = src[++i];
                    switch (e) {
                        case 'n': v += '\n'; break;
                        case 'r': v += '\r'; break;
                        case 't': v += '\t'; break;
                        case '0': v += '\0'; break;
                        default: v += e; break;
                    }
                    ++i;
                    continue;
                }
                if (d == '^' && i + 1 < n && q == '"') {
                    char e = src[i + 1];
                    if (e == '^') v += '^';
                    else if (isalpha((unsigned char)e) || (e >= '@' && e <= '_')) v += (char)(toupper((unsigned char)e) & 0x1F);
                    else v += '^', --i;
                    i += 2;
                    continue;
                }
                v += d;
                ++i;
            }
            if (i >= n) err("string not closed");
            ++i;
            if (q == '\'') {
                t.t = T_NUM;
                t.n = v.empty() ? 0 : (unsigned char)v[0];
            } else {
                t.t = T_STR;
                t.s = v;
            }
            out.push_back(t);
            continue;
        }
        static const char* ops2[] = {"==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/="};
        bool two = false;
        for (const char* o : ops2)
            if (i + 1 < n && src[i] == o[0] && src[i + 1] == o[1]) {
                t.t = T_OP;
                t.s = o;
                i += 2;
                two = true;
                break;
            }
        if (!two) {
            if (!strchr("+-*/%<>=!(){}[],;&|", c)) err(std::string("unexpected character '") + c + "'");
            t.t = T_OP;
            t.s = std::string(1, c);
            ++i;
        }
        out.push_back(t);
    }
    Tok e;
    e.line = line;
    out.push_back(e);
    return out;
}

// ------------------------------------------------------------------ the tree
enum NK {
    N_NUM, N_STR, N_VAR, N_CALL, N_UN, N_BIN, N_AND, N_OR, N_ASSIGN, N_PRE, N_POST,
    S_EXPR, S_DECL, S_IF, S_WHILE, S_DO, S_FOR, S_RET, S_BREAK, S_CONT, S_BLOCK, S_EMPTY
};
struct Node {
    int k = 0, line = 0;
    std::string name;     // variable, function, operator
    long long num = 0;
    std::string str;
    bool isStr = false;   // declarations
    std::vector<std::unique_ptr<Node>> kids;
};
using NP = std::unique_ptr<Node>;
struct Param {
    std::string name;
    bool isStr;
};
struct Func {
    std::string name;
    bool retStr = false;
    std::vector<Param> params;
    NP body;
    int line = 0;
};
struct Unit {
    std::map<std::string, Func> funcs;
    std::vector<NP> globals;   // S_DECL nodes
};

class Parser {
public:
    explicit Parser(std::vector<Tok> t) : T(std::move(t)) {}
    std::unique_ptr<Unit> unit() {
        auto u = std::make_unique<Unit>();
        while (cur().t != T_EOF) {
            // [int|str|void] name ( ... ) { ... }    or    int|str a [= x], b ... ;
            int line = cur().line;
            std::string type;
            if (isType()) type = take().s;
            if (cur().t != T_ID) fail("a name expected");
            std::string nm = take().s;
            if (isOp("(")) {
                Func f;
                f.name = nm;
                f.line = line;
                f.retStr = type == "str";
                take();
                while (!isOp(")")) {
                    if (!isType()) fail("a parameter type (int or str) expected");
                    Param p;
                    p.isStr = take().s == "str";
                    if (cur().t != T_ID) fail("a parameter name expected");
                    p.name = take().s;
                    if (isOp("[")) {   // str s[] in a parameter list
                        take();
                        if (cur().t == T_NUM) take();
                        need("]");
                    }
                    f.params.push_back(p);
                    if (isOp(",")) take();
                    else if (!isOp(")")) fail("',' or ')' expected");
                }
                take();
                if (!isOp("{")) fail("'{' expected");
                f.body = block();
                if (u->funcs.count(nm)) throw CompileError{line, "function " + nm + " defined twice"};
                u->funcs[nm] = std::move(f);
                continue;
            }
            if (type.empty() || type == "void") fail("a declaration or a function expected");
            pos--;  // back to the name
            u->globals.push_back(decl(type == "str"));
        }
        if (!u->funcs.count("main")) throw CompileError{1, "there is no main()"};
        return u;
    }

private:
    std::vector<Tok> T;
    size_t pos = 0;
    const Tok& cur() const { return T[pos]; }
    Tok take() { return T[pos < T.size() - 1 ? pos++ : pos]; }
    bool isOp(const char* o) const { return cur().t == T_OP && cur().s == o; }
    bool isType() const { return cur().t == T_ID && (cur().s == "int" || cur().s == "str" || cur().s == "void"); }
    [[noreturn]] void fail(const std::string& m) const { throw CompileError{cur().line, m}; }
    void need(const char* o) {
        if (!isOp(o)) fail(std::string("'") + o + "' expected");
        take();
    }
    NP node(int k) {
        auto n = std::make_unique<Node>();
        n->k = k;
        n->line = cur().line;
        return n;
    }
    // int a, b = 2;   str s[80] = "x";
    NP decl(bool isStr) {
        auto d = node(S_DECL);
        for (;;) {
            if (cur().t != T_ID) fail("a variable name expected");
            auto v = node(N_VAR);
            v->name = take().s;
            v->isStr = isStr;
            if (isOp("[")) {
                take();
                if (cur().t == T_NUM) v->num = take().n;
                need("]");
            }
            if (isOp("=")) {
                take();
                v->kids.push_back(expr());
            }
            d->kids.push_back(std::move(v));
            if (isOp(",")) {
                take();
                continue;
            }
            need(";");
            return d;
        }
    }
    NP block() {
        auto b = node(S_BLOCK);
        need("{");
        while (!isOp("}")) {
            if (cur().t == T_EOF) fail("'}' expected");
            b->kids.push_back(stmt());
        }
        take();
        return b;
    }
    NP stmt() {
        if (isOp("{")) return block();
        if (isOp(";")) {
            auto e = node(S_EMPTY);
            take();
            return e;
        }
        if (cur().t == T_ID) {
            const std::string& w = cur().s;
            if (w == "int" || w == "str") {
                bool s = take().s == "str";
                return decl(s);
            }
            if (w == "if") {
                auto n = node(S_IF);
                take();
                need("(");
                n->kids.push_back(expr());
                need(")");
                n->kids.push_back(stmt());
                if (cur().t == T_ID && cur().s == "else") {
                    take();
                    n->kids.push_back(stmt());
                }
                return n;
            }
            if (w == "while") {
                auto n = node(S_WHILE);
                take();
                need("(");
                n->kids.push_back(expr());
                need(")");
                n->kids.push_back(stmt());
                return n;
            }
            if (w == "do") {
                auto n = node(S_DO);
                take();
                n->kids.push_back(stmt());
                if (!(cur().t == T_ID && cur().s == "while")) fail("'while' expected after do");
                take();
                need("(");
                n->kids.push_back(expr());
                need(")");
                need(";");
                return n;
            }
            if (w == "for") {
                auto n = node(S_FOR);
                take();
                need("(");
                for (int part = 0; part < 3; ++part) {
                    const char* end = part < 2 ? ";" : ")";
                    if (isOp(end)) n->kids.push_back(node(S_EMPTY));
                    else n->kids.push_back(expr());
                    need(end);
                }
                n->kids.push_back(stmt());
                return n;
            }
            if (w == "return") {
                auto n = node(S_RET);
                take();
                if (!isOp(";")) n->kids.push_back(expr());
                need(";");
                return n;
            }
            if (w == "break" || w == "continue") {
                auto n = node(w == "break" ? S_BREAK : S_CONT);
                take();
                need(";");
                return n;
            }
        }
        auto n = node(S_EXPR);
        n->kids.push_back(expr());
        need(";");
        return n;
    }
    // ---- expressions, lowest first
    NP expr() { return assign(); }
    NP assign() {
        NP l = orExpr();
        if (isOp("=") || isOp("+=") || isOp("-=") || isOp("*=") || isOp("/=")) {
            if (l->k != N_VAR) fail("only a variable can be assigned to");
            auto n = node(N_ASSIGN);
            n->name = take().s;
            n->kids.push_back(std::move(l));
            n->kids.push_back(assign());
            return n;
        }
        return l;
    }
    NP binary(NP l, const std::string& op, NP r, int k = N_BIN) {
        auto n = std::make_unique<Node>();
        n->k = k;
        n->line = l->line;
        n->name = op;
        n->kids.push_back(std::move(l));
        n->kids.push_back(std::move(r));
        return n;
    }
    NP orExpr() {
        NP l = andExpr();
        while (isOp("||")) {
            take();
            l = binary(std::move(l), "||", andExpr(), N_OR);
        }
        return l;
    }
    NP andExpr() {
        NP l = eqExpr();
        while (isOp("&&")) {
            take();
            l = binary(std::move(l), "&&", eqExpr(), N_AND);
        }
        return l;
    }
    NP eqExpr() {
        NP l = relExpr();
        while (isOp("==") || isOp("!=")) {
            std::string o = take().s;
            l = binary(std::move(l), o, relExpr());
        }
        return l;
    }
    NP relExpr() {
        NP l = addExpr();
        while (isOp("<") || isOp(">") || isOp("<=") || isOp(">=")) {
            std::string o = take().s;
            l = binary(std::move(l), o, addExpr());
        }
        return l;
    }
    NP addExpr() {
        NP l = mulExpr();
        while (isOp("+") || isOp("-")) {
            std::string o = take().s;
            l = binary(std::move(l), o, mulExpr());
        }
        return l;
    }
    NP mulExpr() {
        NP l = unary();
        while (isOp("*") || isOp("/") || isOp("%") || isOp("&") || isOp("|")) {
            std::string o = take().s;
            l = binary(std::move(l), o, unary());
        }
        return l;
    }
    NP unary() {
        if (isOp("-") || isOp("!")) {
            auto n = node(N_UN);
            n->name = take().s;
            n->kids.push_back(unary());
            return n;
        }
        if (isOp("+")) {
            take();
            return unary();
        }
        if (isOp("++") || isOp("--")) {
            auto n = node(N_PRE);
            n->name = take().s;
            NP v = unary();
            if (v->k != N_VAR) fail("++ and -- need a variable");
            n->kids.push_back(std::move(v));
            return n;
        }
        return postfix();
    }
    NP postfix() {
        NP p = primary();
        if ((isOp("++") || isOp("--")) && p->k == N_VAR) {
            auto n = node(N_POST);
            n->name = take().s;
            n->kids.push_back(std::move(p));
            return n;
        }
        return p;
    }
    NP primary() {
        if (cur().t == T_NUM) {
            auto n = node(N_NUM);
            n->num = take().n;
            return n;
        }
        if (cur().t == T_STR) {
            auto n = node(N_STR);
            n->str = take().s;
            // "a" "b" joins, as in C
            while (cur().t == T_STR) n->str += take().s;
            return n;
        }
        if (isOp("(")) {
            take();
            NP e = expr();
            need(")");
            return e;
        }
        if (cur().t == T_ID) {
            auto n = node(N_VAR);
            n->name = take().s;
            if (isOp("(")) {
                n->k = N_CALL;
                take();
                while (!isOp(")")) {
                    n->kids.push_back(expr());
                    if (isOp(",")) take();
                    else if (!isOp(")")) fail("',' or ')' expected");
                }
                take();
            }
            return n;
        }
        fail(cur().t == T_EOF ? "unexpected end of the script" : "unexpected '" + cur().s + "'");
    }
};

}  // namespace salt

// ================================================================== running
namespace {
struct StopEx {};
struct RunError {
    int line;
    std::string msg;
};
using VP = std::shared_ptr<Val>;
std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
std::string upperS(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
}  // namespace

struct SaltExec {
    Salt& S;
    Unit& U;
    std::map<std::string, VP> globals;
    std::vector<std::vector<std::map<std::string, VP>>> frames;   // per call: scopes
    enum Flow { F_NORMAL, F_BREAK, F_CONT, F_RET };
    Val retVal;
    int depth = 0;
    SaltExec(Salt& s, Unit& u) : S(s), U(u) {}

    [[noreturn]] void fail(const Node* n, const std::string& m) { throw RunError{n ? n->line : S.curLine, m}; }
    void wait() { S.yield(); }
    bool truth(const Val& v) { return v.isStr ? !v.s.empty() : v.i != 0; }

    VP find(const std::string& nm) {
        if (!frames.empty()) {
            auto& sc = frames.back();
            for (auto it = sc.rbegin(); it != sc.rend(); ++it) {
                auto f = it->find(nm);
                if (f != it->end()) return f->second;
            }
        }
        auto g = globals.find(nm);
        return g == globals.end() ? nullptr : g->second;
    }
    VP var(const Node* n) {
        VP v = find(n->name);
        if (!v) fail(n, "unknown variable " + n->name);
        return v;
    }
    void declare(const Node* d, std::map<std::string, VP>& into) {
        for (auto& v : d->kids) {
            auto p = std::make_shared<Val>();
            p->isStr = v->isStr;
            if (!v->kids.empty()) {
                Val x = eval(v->kids[0].get());
                if (x.isStr != p->isStr) fail(v.get(), "the value doesn't fit " + v->name + (p->isStr ? " (a str)" : " (an int)"));
                *p = x;
            }
            into[v->name] = p;
        }
    }
    void run() {
        for (auto& g : U.globals) declare(g.get(), globals);
        // what the dialing directory gives the script
        for (auto& kv : S.vars) globals[lower(kv.first)] = std::make_shared<Val>(Val::str(kv.second));
        Node none;
        call(U.funcs["main"], {}, &none);
    }
    Val call(Func& f, const std::vector<Node*>& args, const Node* at) {
        if (args.size() != f.params.size())
            fail(at, f.name + "() takes " + std::to_string(f.params.size()) + " argument(s), not " + std::to_string(args.size()));
        if (++depth > 400) fail(at, "too many calls inside each other (" + f.name + ")");
        std::map<std::string, VP> scope;
        for (size_t i = 0; i < args.size(); ++i) {
            const Param& p = f.params[i];
            if (p.isStr && args[i]->k == N_VAR) {
                VP v = var(args[i]);
                if (!v->isStr) fail(args[i], p.name + " needs a str");
                scope[p.name] = v;   // by reference
                continue;
            }
            Val x = eval(args[i]);
            if (x.isStr != p.isStr) fail(args[i], "argument " + std::to_string(i + 1) + " of " + f.name + "() should be " + (p.isStr ? "a str" : "an int"));
            scope[p.name] = std::make_shared<Val>(x);
        }
        frames.push_back({scope});
        Val r = f.retStr ? Val::str("") : Val::num(0);
        if (exec(f.body.get()) == F_RET && retVal.isStr == r.isStr) r = retVal;
        frames.pop_back();
        --depth;
        return r;
    }

    // ---------------------------------------------------------------- statements
    Flow exec(const Node* n) {
        S.curLine = n->line;
        switch (n->k) {
            case S_EMPTY: return F_NORMAL;
            case S_EXPR: eval(n->kids[0].get()); return F_NORMAL;
            case S_DECL: declare(n, frames.back().back()); return F_NORMAL;
            case S_BLOCK: {
                frames.back().emplace_back();
                for (auto& k : n->kids) {
                    Flow f = exec(k.get());
                    if (f != F_NORMAL) {
                        frames.back().pop_back();
                        return f;
                    }
                }
                frames.back().pop_back();
                return F_NORMAL;
            }
            case S_IF:
                if (truth(eval(n->kids[0].get()))) return exec(n->kids[1].get());
                if (n->kids.size() > 2) return exec(n->kids[2].get());
                return F_NORMAL;
            case S_WHILE:
                while (truth(eval(n->kids[0].get()))) {
                    Flow f = exec(n->kids[1].get());
                    if (f == F_BREAK) break;
                    if (f == F_RET) return f;
                    guard();
                }
                return F_NORMAL;
            case S_DO:
                do {
                    Flow f = exec(n->kids[0].get());
                    if (f == F_BREAK) break;
                    if (f == F_RET) return f;
                    guard();
                } while (truth(eval(n->kids[1].get())));
                return F_NORMAL;
            case S_FOR: {
                if (n->kids[0]->k != S_EMPTY) eval(n->kids[0].get());
                for (;;) {
                    if (n->kids[1]->k != S_EMPTY && !truth(eval(n->kids[1].get()))) break;
                    Flow f = exec(n->kids[3].get());
                    if (f == F_BREAK) break;
                    if (f == F_RET) return f;
                    if (n->kids[2]->k != S_EMPTY) eval(n->kids[2].get());
                    guard();
                }
                return F_NORMAL;
            }
            case S_RET:
                if (!n->kids.empty()) {
                    Val v = eval(n->kids[0].get());
                    retVal = v;
                }
                return F_RET;
            case S_BREAK: return F_BREAK;
            case S_CONT: return F_CONT;
        }
        return F_NORMAL;
    }
    // a loop that never waits would hang the program: let the rest of it run now and then
    int spins = 0;
    void guard() {
        if (++spins >= 20000) {
            spins = 0;
            wait();
        }
    }

    // ---------------------------------------------------------------- expressions
    Val eval(const Node* n) {
        switch (n->k) {
            case N_NUM: return Val::num(n->num);
            case N_STR: return Val::str(n->str);
            case N_VAR: return *var(n);
            case N_CALL: return callNamed(n);
            case N_UN: {
                Val v = eval(n->kids[0].get());
                if (n->name == "!") return Val::num(!truth(v));
                if (v.isStr) fail(n, "- needs a number");
                return Val::num(-v.i);
            }
            case N_AND: return Val::num(truth(eval(n->kids[0].get())) && truth(eval(n->kids[1].get())));
            case N_OR: return Val::num(truth(eval(n->kids[0].get())) || truth(eval(n->kids[1].get())));
            case N_BIN: {
                Val a = eval(n->kids[0].get()), b = eval(n->kids[1].get());
                const std::string& o = n->name;
                if (a.isStr || b.isStr) {
                    if (a.isStr && b.isStr) {
                        if (o == "==") return Val::num(a.s == b.s);
                        if (o == "!=") return Val::num(a.s != b.s);
                        if (o == "+") return Val::str(a.s + b.s);
                        if (o == "<") return Val::num(a.s < b.s);
                        if (o == ">") return Val::num(a.s > b.s);
                    }
                    fail(n, "'" + o + "' doesn't work on strings here (use strcmpi, strcat ...)");
                }
                long long x = a.i, y = b.i;
                if (o == "+") return Val::num(x + y);
                if (o == "-") return Val::num(x - y);
                if (o == "*") return Val::num(x * y);
                if (o == "/" || o == "%") {
                    if (y == 0) fail(n, "division by zero");
                    return Val::num(o == "/" ? x / y : x % y);
                }
                if (o == "&") return Val::num(x & y);
                if (o == "|") return Val::num(x | y);
                if (o == "==") return Val::num(x == y);
                if (o == "!=") return Val::num(x != y);
                if (o == "<") return Val::num(x < y);
                if (o == ">") return Val::num(x > y);
                if (o == "<=") return Val::num(x <= y);
                if (o == ">=") return Val::num(x >= y);
                fail(n, "unknown operator " + o);
            }
            case N_ASSIGN: {
                VP v = var(n->kids[0].get());
                Val x = eval(n->kids[1].get());
                if (x.isStr != v->isStr) fail(n, n->kids[0]->name + (v->isStr ? " is a str" : " is an int"));
                if (n->name == "=") *v = x;
                else if (v->isStr) {
                    if (n->name != "+=") fail(n, n->name + " on a str");
                    v->s += x.s;
                } else if (n->name == "+=") v->i += x.i;
                else if (n->name == "-=") v->i -= x.i;
                else if (n->name == "*=") v->i *= x.i;
                else {
                    if (x.i == 0) fail(n, "division by zero");
                    v->i /= x.i;
                }
                return *v;
            }
            case N_PRE:
            case N_POST: {
                VP v = var(n->kids[0].get());
                if (v->isStr) fail(n, "++ and -- need an int");
                long long old = v->i;
                v->i += n->name == "++" ? 1 : -1;
                return Val::num(n->k == N_PRE ? v->i : old);
            }
        }
        fail(n, "can't evaluate this");
    }

    // ---------------------------------------------------------------- calls
    Val callNamed(const Node* n) {
        auto f = U.funcs.find(n->name);
        if (f != U.funcs.end()) {
            std::vector<Node*> a;
            for (auto& k : n->kids) a.push_back(k.get());
            Val r = call(f->second, a, n);
            S.curLine = n->line;
            return r;
        }
        return builtin(n);
    }
    // argument helpers
    Val arg(const Node* n, size_t i) {
        if (i >= n->kids.size()) fail(n, n->name + "() needs more arguments");
        return eval(n->kids[i].get());
    }
    std::string sArg(const Node* n, size_t i) {
        Val v = arg(n, i);
        if (!v.isStr) fail(n, "argument " + std::to_string(i + 1) + " of " + n->name + "() should be a str");
        return v.s;
    }
    long long iArg(const Node* n, size_t i) {
        Val v = arg(n, i);
        if (v.isStr) fail(n, "argument " + std::to_string(i + 1) + " of " + n->name + "() should be an int");
        return v.i;
    }
    VP sRef(const Node* n, size_t i) {   // a str variable the function writes to
        if (i >= n->kids.size()) fail(n, n->name + "() needs more arguments");
        const Node* a = n->kids[i].get();
        if (a->k != N_VAR) fail(n, "argument " + std::to_string(i + 1) + " of " + n->name + "() must be a str variable");
        VP v = var(a);
        if (!v->isStr) fail(n, a->name + " should be a str");
        return v;
    }
    void count(const Node* n, size_t k) {
        if (n->kids.size() != k) fail(n, n->name + "() takes " + std::to_string(k) + " argument(s)");
    }
    static int protoOf(long long c) {
        char k = (char)toupper((int)c);
        int p = protoByKey(k);
        if (p >= 0) return p;
        switch (k) {
            case 'X': return XP_XMODEM;
            case '1': return XP_XMODEM_1K;
            case 'G': return XP_YMODEM_G;
            case 'Y': return XP_YMODEM;
            case 'K': return XP_KERMIT;
            case 'A': return XP_ASCII;
        }
        return XP_ZMODEM;
    }
    Val builtin(const Node* n) {
        const std::string& f = n->name;
        ScriptHost& H = S.host;
        // ---- the line
        if (f == "cputs") {
            count(n, 1);
            H.scriptSend(sArg(n, 0));
            return Val::num(1);
        }
        if (f == "cputc") {
            count(n, 1);
            H.scriptSend(std::string(1, (char)iArg(n, 0)));
            return Val::num(1);
        }
        if (f == "cgetc") {
            if (S.rx.empty()) return Val::num(-1);
            int c = S.rx.front();
            S.rx.pop_front();
            return Val::num(c);
        }
        if (f == "cgetct") {
            count(n, 1);
            long long until = S.now + iArg(n, 0) * 100;
            S.status = "Waiting for a character";
            while (S.rx.empty() && S.now < until) wait();
            if (S.rx.empty()) return Val::num(-1);
            int c = S.rx.front();
            S.rx.pop_front();
            return Val::num(c);
        }
        if (f == "cinp_cnt") return Val::num((long long)S.rx.size());
        if (f == "flushbuf") {
            S.rx.clear();
            S.recent.clear();
            return Val::num(1);
        }
        if (f == "waitfor") {
            count(n, 2);
            std::string want = lower(sArg(n, 0));
            long long secs = iArg(n, 1);
            long long until = S.now + secs * 1000;
            S.status = "Waiting for \"" + sArg(n, 0) + "\"";
            for (;;) {
                size_t p = lower(S.recent).find(want);
                if (p != std::string::npos) {
                    S.recent.erase(0, p + want.size());
                    S.status.clear();
                    return Val::num(1);
                }
                if (S.now >= until) {
                    S.status.clear();
                    return Val::num(0);
                }
                wait();
            }
        }
        if (f == "track") {
            count(n, 2);
            Salt::Track t;
            t.text = lower(sArg(n, 0));
            for (size_t i = 0; i < S.tracks.size(); ++i)
                if (!S.tracks[i].used) {
                    S.tracks[i] = t;
                    S.tracks[i].used = true;
                    return Val::num((long long)i + 1);
                }
            t.used = true;
            S.tracks.push_back(t);
            return Val::num((long long)S.tracks.size());
        }
        if (f == "track_hit") {
            count(n, 1);
            long long h = iArg(n, 0);
            for (size_t i = 0; i < S.tracks.size(); ++i) {
                Salt::Track& t = S.tracks[i];
                if (t.used && t.hit && (h == 0 || h == (long long)i + 1)) {
                    t.hit = false;
                    return Val::num((long long)i + 1);
                }
            }
            return Val::num(0);
        }
        if (f == "track_free") {
            count(n, 1);
            long long h = iArg(n, 0);
            for (size_t i = 0; i < S.tracks.size(); ++i)
                if (h == 0 || h == (long long)i + 1) S.tracks[i].used = false;
            return Val::num(1);
        }
        // ---- the screen
        if (f == "prints" || f == "printsc") {
            count(n, 1);
            std::string t = sArg(n, 0) + (f == "prints" ? "\r\n" : "");
            S.output.push_back(t);
            H.scriptDisplay(t);
            return Val::num(1);
        }
        if (f == "printc") {
            count(n, 1);
            std::string t(1, (char)iArg(n, 0));
            S.output.push_back(t);
            H.scriptDisplay(t);
            return Val::num(1);
        }
        if (f == "printn") {
            count(n, 1);
            std::string t = std::to_string(iArg(n, 0));
            S.output.push_back(t);
            H.scriptDisplay(t);
            return Val::num(1);
        }
        if (f == "clear_scr") {
            H.scriptClear();
            return Val::num(1);
        }
        if (f == "status_wind") {
            H.scriptMessage(sArg(n, 0));
            return Val::num(1);
        }
        if (f == "alarm") {
            H.scriptBeep();
            return Val::num(1);
        }
        if (f == "log" || f == "usagelog") {
            H.scriptLog(sArg(n, 0));
            return Val::num(1);
        }
        // ---- calls and transfers
        if (f == "dial") {
            std::string what = sArg(n, 0), first = what;
            // the first of a list of entry numbers ("3 5 7"); anything else is a name or an address
            if (!what.empty() && what.find_first_not_of("0123456789 ") == std::string::npos) {
                size_t a = what.find_first_not_of(' ');
                size_t b = what.find(' ', a == std::string::npos ? 0 : a);
                if (a != std::string::npos) first = what.substr(a, b == std::string::npos ? std::string::npos : b - a);
            }
            if (!H.scriptDial(first)) return Val::num(0);
            S.status = "Dialing " + first;
            while (H.scriptDialState() == 0) wait();
            S.status.clear();
            return Val::num(H.scriptDialState() == 1 ? 1 : 0);
        }
        if (f == "carrier" || f == "online") return Val::num(H.scriptConnected() ? 1 : 0);
        if (f == "hangup") {
            H.scriptHangup();
            return Val::num(1);
        }
        if (f == "send" || f == "receive") {
            count(n, 2);
            int p = protoOf(iArg(n, 0));
            std::string file = sArg(n, 1);
            bool up = f == "send";
            std::vector<std::string> files;
            if (!file.empty()) files.push_back(file);
            if (!H.scriptTransfer(p, up, files)) return Val::num(0);
            S.status = std::string(up ? "Sending " : "Receiving ") + (file.empty() ? "" : file + " ") + "(" + protoName(p) + ")";
            while (H.scriptTransferState() == 0) wait();
            S.status.clear();
            return Val::num(H.scriptTransferState() == 1 ? 1 : 0);
        }
        if (f == "capture") {
            count(n, 1);
            std::string file = sArg(n, 0);
            if (upperS(file) == "*CLOSE*") H.scriptCapture(false, "");
            else H.scriptCapture(true, file);
            return Val::num(1);
        }
        // ---- time and the keyboard
        if (f == "delay") {
            count(n, 1);
            long long until = S.now + iArg(n, 0) * 100;
            S.status = "Pausing";
            while (S.now < until) wait();
            S.status.clear();
            return Val::num(1);
        }
        if (f == "inkey") {
            S.keysWanted = true;
            if (S.keys.empty()) return Val::num(0);
            int c = S.keys.front();
            S.keys.pop_front();
            return Val::num(c);
        }
        if (f == "inkeyw") {
            S.keysWanted = true;
            S.status = "Waiting for a key";
            while (S.keys.empty()) wait();
            S.status.clear();
            int c = S.keys.front();
            S.keys.pop_front();
            return Val::num(c);
        }
        if (f == "gets") {
            VP v = sRef(n, 0);
            long long max = n->kids.size() > 1 ? iArg(n, 1) : 80;
            S.haveAnswer = false;
            S.waitAsk = true;
            H.scriptAsk("", false);
            S.status = "Waiting for an answer";
            while (!S.haveAnswer) wait();
            S.waitAsk = false;
            S.status.clear();
            v->s = S.answerText.substr(0, (size_t)std::max(0LL, max));
            return Val::num((long long)v->s.size());
        }
        if (f == "terminal") {
            wait();
            return Val::num(1);
        }
        if (f == "curtime") return Val::num((long long)time(nullptr));
        if (f == "date" || f == "time") {
            count(n, 2);
            time_t t = (time_t)iArg(n, 0);
            VP v = sRef(n, 1);
            struct tm tmv;
#ifdef _WIN32
            localtime_s(&tmv, &t);
#else
            localtime_r(&t, &tmv);
#endif
            char buf[32];
            if (f == "date") snprintf(buf, sizeof buf, "%02d-%02d-%02d", tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_year % 100);
            else snprintf(buf, sizeof buf, "%02d:%02d:%02d", tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
            v->s = buf;
            return Val::num(1);
        }
        if (f == "exit" || f == "_exit") throw StopEx{};
        // ---- strings
        if (f == "strlen") {
            count(n, 1);
            return Val::num((long long)sArg(n, 0).size());
        }
        if (f == "strcat") {
            count(n, 2);
            VP d = sRef(n, 0);
            d->s += sArg(n, 1);
            return Val::num((long long)d->s.size());
        }
        if (f == "strcpy") {
            count(n, 2);
            VP d = sRef(n, 0);
            d->s = sArg(n, 1);
            return Val::num((long long)d->s.size());
        }
        if (f == "strupper" || f == "strlower") {
            count(n, 1);
            VP d = sRef(n, 0);
            d->s = f == "strupper" ? upperS(d->s) : lower(d->s);
            return Val::num(1);
        }
        if (f == "strcmpi" || f == "strcmp") {
            count(n, 2);
            std::string a = sArg(n, 0), b = sArg(n, 1);
            if (f == "strcmpi") a = lower(a), b = lower(b);
            return Val::num(a < b ? -1 : a > b ? 1 : 0);
        }
        if (f == "substr") {   // substr(src, pos, len, dest)
            count(n, 4);
            std::string s = sArg(n, 0);
            long long p = iArg(n, 1), l = iArg(n, 2);
            VP d = sRef(n, 3);
            d->s = p < 0 || p >= (long long)s.size() || l <= 0 ? "" : s.substr((size_t)p, (size_t)l);
            return Val::num((long long)d->s.size());
        }
        if (f == "strposi" || f == "strpos") {   // strposi(str, sub, start) -> position or -1
            std::string s = sArg(n, 0), sub = sArg(n, 1);
            long long st = n->kids.size() > 2 ? iArg(n, 2) : 0;
            if (f == "strposi") s = lower(s), sub = lower(sub);
            size_t p = st < 0 || st > (long long)s.size() ? std::string::npos : s.find(sub, (size_t)st);
            return Val::num(p == std::string::npos ? -1 : (long long)p);
        }
        if (f == "subchr") {
            count(n, 2);
            std::string s = sArg(n, 0);
            long long p = iArg(n, 1);
            return Val::num(p >= 0 && p < (long long)s.size() ? (unsigned char)s[(size_t)p] : 0);
        }
        if (f == "setchr") {
            count(n, 3);
            VP d = sRef(n, 0);
            long long p = iArg(n, 1), c = iArg(n, 2);
            if (p < 0) fail(n, "setchr() position below 0");
            if ((size_t)p >= d->s.size()) d->s.resize((size_t)p + 1, ' ');
            d->s[(size_t)p] = (char)c;
            return Val::num(1);
        }
        if (f == "itos") {
            count(n, 2);
            long long v = iArg(n, 0);
            VP d = sRef(n, 1);
            d->s = std::to_string(v);
            return Val::num(1);
        }
        if (f == "stoi") {
            count(n, 1);
            std::string s = sArg(n, 0);
            try {
                return Val::num(std::stoll(s));
            } catch (...) {
                return Val::num(0);
            }
        }
        if (f == "toupper" || f == "tolower") {
            count(n, 1);
            long long c = iArg(n, 0);
            return Val::num(f == "toupper" ? toupper((int)c) : tolower((int)c));
        }
        fail(n, "unknown function " + f + "()");
    }
};

// ================================================================== the coroutine
Salt::Salt(ScriptHost& h) : host(h) {}
Salt::~Salt() { stop(); }

bool Salt::load(const std::string& text, const std::string& nm, std::string& err) {
    stop();
    name = nm;
    error.clear();
    try {
        salt::Parser p(salt::lex(text));
        unit = p.unit();
    } catch (salt::CompileError& e) {
        err = nm + " line " + std::to_string(e.line) + ": " + e.msg;
        error = err;
        unit.reset();
        return false;
    }
    return true;
}

void Salt::resume() {
    std::unique_lock<std::mutex> l(mu);
    scriptTurn = true;
    cv.notify_all();
    cv.wait(l, [this] { return !scriptTurn; });
}
void Salt::yield() {
    std::unique_lock<std::mutex> l(mu);
    if (stopping) throw StopEx{};
    scriptTurn = false;
    cv.notify_all();
    cv.wait(l, [this] { return scriptTurn; });
    if (stopping) throw StopEx{};
}
void Salt::body() {
    {
        std::unique_lock<std::mutex> l(mu);
        cv.wait(l, [this] { return scriptTurn; });
    }
    try {
        if (!stopping) {
            SaltExec ex(*this, *unit);
            ex.run();
        }
        status = "Finished";
    } catch (StopEx&) {
        status = stopWhy.empty() ? "Stopped" : stopWhy;
    } catch (RunError& e) {
        error = name + " line " + std::to_string(e.line) + ": " + e.msg;
        status = "Error";
        host.scriptMessage(error);
    }
    std::unique_lock<std::mutex> l(mu);
    finished = true;
    run = false;
    scriptTurn = false;
    cv.notify_all();
}
void Salt::start(const std::string& pending) {
    if (!unit) return;
    stop();
    now = 0;
    recent = pending;
    rx.clear();
    keys.clear();
    tracks.clear();
    output.clear();
    keysWanted = waitAsk = haveAnswer = false;
    stopping = finished = false;
    stopWhy.clear();
    status.clear();
    error.clear();
    run = true;
    th = std::thread([this] { body(); });
    resume();
    if (finished && th.joinable()) th.join();
}
void Salt::stop(const std::string& why) {
    if (th.joinable() && std::this_thread::get_id() == th.get_id()) {
        // from inside the script (a host call that ends the script): it stops at its next wait
        stopping = true;
        stopWhy = why;
        status = why;
        return;
    }
    if (th.joinable()) {
        if (!finished) {
            stopping = true;
            stopWhy = why;
            resume();
        }
        th.join();
        if (run || status != "Finished") status = why;
    }
    run = false;
    waitAsk = false;
}
void Salt::tick(int ms) {
    if (!run) {
        if (th.joinable() && finished) th.join();
        return;
    }
    now += ms;
    resume();
    if (finished && th.joinable()) th.join();
}
void Salt::feed(const char* d, size_t n) {
    if (!run) return;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)d[i];
        rx.push_back(c);
        recent += (char)c;
        char lc = (char)tolower(c);
        for (Track& t : tracks) {
            if (!t.used || t.text.empty()) continue;
            if (t.text[t.got] == lc) {
                if (++t.got == t.text.size()) {
                    t.hit = true;
                    t.got = 0;
                }
            } else t.got = t.text[0] == lc ? 1 : 0;
        }
    }
    if (rx.size() > 65536) rx.erase(rx.begin(), rx.begin() + (rx.size() - 65536));
    if (recent.size() > 65536) recent.erase(0, recent.size() - 32768);
}
void Salt::answer(const std::string& text) {
    answerText = text;
    haveAnswer = true;
}
void Salt::key(int c) { keys.push_back(c); }
