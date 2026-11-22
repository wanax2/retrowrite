// pascal.cpp - Turbo Pascal: the scanner, the parser (into a tree) and the tree-walking
// interpreter. See pascal.h.
#include "pascal.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>

namespace pas {

std::string errorText(int code) {
    switch (code) {
        case 2: return "Identifier expected";
        case 3: return "Unknown identifier";
        case 4: return "Duplicate identifier";
        case 5: return "Syntax error";
        case 6: return "Error in real constant";
        case 7: return "Error in integer constant";
        case 8: return "String constant exceeds line";
        case 10: return "Unexpected end of file";
        case 12: return "Type identifier expected";
        case 15: return "File not found";
        case 20: return "Variable identifier expected";
        case 21: return "Error in type";
        case 26: return "Type mismatch";
        case 29: return "Ordinal type expected";
        case 31: return "Constant expected";
        case 34: return "Invalid function result type";
        case 36: return "BEGIN expected";
        case 37: return "END expected";
        case 38: return "Integer expression expected";
        case 40: return "Boolean expression expected";
        case 41: return "Operand types do not match operator";
        case 42: return "Error in expression";
        case 43: return "Illegal assignment";
        case 44: return "Field identifier expected";
        case 50: return "DO expected";
        case 54: return "OF expected";
        case 57: return "THEN expected";
        case 58: return "TO or DOWNTO expected";
        case 62: return "Division by zero";
        case 64: return "Cannot Read or Write variables of this type";
        case 76: return "Constant out of range";
        case 85: return "\";\" expected";
        case 86: return "\":\" expected";
        case 87: return "\",\" expected";
        case 88: return "\"(\" expected";
        case 89: return "\")\" expected";
        case 90: return "\"=\" expected";
        case 91: return "\":=\" expected";
        case 92: return "\"[\" expected";
        case 93: return "\"]\" expected";
        case 94: return "\".\" expected";
        case 95: return "\"..\" expected";
        case 113: return "Error in statement";
        case 122: return "Invalid variable reference";
        case 123: return "Invalid function reference";
        case 127: return "BREAK or CONTINUE out of loop";
        default: return "Error";
    }
}
std::string runtimeText(int code) {
    switch (code) {
        case 2: return "File not found";
        case 106: return "Invalid numeric format";
        case 200: return "Division by zero";
        case 201: return "Range check error";
        case 202: return "Stack overflow error";
        case 204: return "Invalid pointer operation";
        case 205: return "Floating point overflow";
        case 207: return "Invalid floating point operation";
        default: return "Runtime error";
    }
}

namespace {

std::string up(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

// ================================================================ tokens
enum Tok {
    T_EOF, T_ID, T_INT, T_REAL, T_STR,
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE, T_ASSIGN, T_COLON, T_SEMI,
    T_COMMA, T_DOT, T_DOTDOT, T_LP, T_RP, T_LB, T_RB, T_CARET, T_AT,
    // keywords
    K_AND, K_ARRAY, K_BEGIN, K_CASE, K_CONST, K_DIV, K_DO, K_DOWNTO, K_ELSE, K_END, K_FOR, K_FORWARD,
    K_FUNCTION, K_IF, K_IN, K_MOD, K_NOT, K_OF, K_OR, K_OTHERWISE, K_PROCEDURE, K_PROGRAM, K_RECORD,
    K_REPEAT, K_SET, K_SHL, K_SHR, K_STRING, K_THEN, K_TO, K_TYPE, K_UNTIL, K_USES, K_VAR, K_WHILE, K_WITH,
    K_XOR, K_PACKED, K_LABEL, K_GOTO
};
struct Token {
    int t = T_EOF;
    std::string s;     // identifier (upper case) / string literal
    std::string raw;   // identifier as written
    long long i = 0;
    double r = 0;
    int line = 1, col = 1;
};
struct CErr {
    int code, line, col;
    std::string extra;
};

class Lexer {
public:
    explicit Lexer(const std::string& s) : src(s) {}
    Token next() {
        skip();
        Token t;
        t.line = line;
        t.col = col;
        if (pos >= src.size()) return t;
        char c = src[pos];
        if (std::isalpha((unsigned char)c) || c == '_') {
            size_t b = pos;
            while (pos < src.size() && (std::isalnum((unsigned char)src[pos]) || src[pos] == '_')) adv();
            t.raw = src.substr(b, pos - b);
            t.s = up(t.raw);
            t.t = keyword(t.s);
            return t;
        }
        if (std::isdigit((unsigned char)c) || c == '$') {
            size_t b = pos;
            if (c == '$') {
                adv();
                size_t hb = pos;
                while (pos < src.size() && std::isxdigit((unsigned char)src[pos])) adv();
                if (pos == hb) throw CErr{7, t.line, t.col, ""};
                t.t = T_INT;
                t.i = std::strtoll(src.substr(hb, pos - hb).c_str(), nullptr, 16);
                return t;
            }
            while (pos < src.size() && std::isdigit((unsigned char)src[pos])) adv();
            bool real = false;
            if (pos + 1 < src.size() && src[pos] == '.' && std::isdigit((unsigned char)src[pos + 1])) {
                real = true;
                adv();
                while (pos < src.size() && std::isdigit((unsigned char)src[pos])) adv();
            }
            if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
                size_t save = pos;
                int sl = line, sc = col;
                adv();
                if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) adv();
                if (pos < src.size() && std::isdigit((unsigned char)src[pos])) {
                    real = true;
                    while (pos < src.size() && std::isdigit((unsigned char)src[pos])) adv();
                } else {
                    pos = save;
                    line = sl;
                    col = sc;
                }
            }
            std::string num = src.substr(b, pos - b);
            if (real) {
                t.t = T_REAL;
                t.r = std::strtod(num.c_str(), nullptr);
            } else {
                t.t = T_INT;
                if (num.size() > 18) throw CErr{7, t.line, t.col, ""};
                t.i = std::strtoll(num.c_str(), nullptr, 10);
            }
            return t;
        }
        if (c == '\'' || c == '#') {
            // 'text', 'it''s', #13#10, 'a'#9'b'
            t.t = T_STR;
            while (pos < src.size() && (src[pos] == '\'' || src[pos] == '#')) {
                if (src[pos] == '#') {
                    adv();
                    size_t b = pos;
                    if (pos < src.size() && src[pos] == '$') {
                        adv();
                        while (pos < src.size() && std::isxdigit((unsigned char)src[pos])) adv();
                        t.s += (char)std::strtol(src.substr(b + 1, pos - b - 1).c_str(), nullptr, 16);
                    } else {
                        while (pos < src.size() && std::isdigit((unsigned char)src[pos])) adv();
                        if (pos == b) throw CErr{5, line, col, ""};
                        t.s += (char)std::atoi(src.substr(b, pos - b).c_str());
                    }
                    continue;
                }
                adv();
                for (;;) {
                    if (pos >= src.size() || src[pos] == '\n') throw CErr{8, t.line, t.col, ""};
                    if (src[pos] == '\'') {
                        if (pos + 1 < src.size() && src[pos + 1] == '\'') {
                            t.s += '\'';
                            adv();
                            adv();
                            continue;
                        }
                        adv();
                        break;
                    }
                    t.s += src[pos];
                    adv();
                }
            }
            return t;
        }
        adv();
        auto two = [&](char n, int a, int b) {
            if (pos < src.size() && src[pos] == n) {
                adv();
                return a;
            }
            return b;
        };
        switch (c) {
            case '+': t.t = T_PLUS; break;
            case '-': t.t = T_MINUS; break;
            case '*': t.t = T_STAR; break;
            case '/': t.t = T_SLASH; break;
            case '=': t.t = T_EQ; break;
            case '<':
                if (pos < src.size() && src[pos] == '>') {
                    adv();
                    t.t = T_NE;
                } else t.t = two('=', T_LE, T_LT);
                break;
            case '>': t.t = two('=', T_GE, T_GT); break;
            case ':': t.t = two('=', T_ASSIGN, T_COLON); break;
            case ';': t.t = T_SEMI; break;
            case ',': t.t = T_COMMA; break;
            case '.':
                if (pos < src.size() && src[pos] == ')') {
                    adv();
                    t.t = T_RB;
                } else t.t = two('.', T_DOTDOT, T_DOT);
                break;
            case '(':
                if (pos < src.size() && src[pos] == '.') {
                    adv();
                    t.t = T_LB;
                } else t.t = T_LP;
                break;
            case ')': t.t = T_RP; break;
            case '[': t.t = T_LB; break;
            case ']': t.t = T_RB; break;
            case '^': t.t = T_CARET; break;
            case '@': t.t = T_AT; break;
            default: throw CErr{5, t.line, t.col, ""};
        }
        return t;
    }
    int lines() const { return line; }

private:
    const std::string& src;
    size_t pos = 0;
    int line = 1, col = 1;
    void adv() {
        if (pos < src.size()) {
            if (src[pos] == '\n') {
                ++line;
                col = 1;
            } else ++col;
            ++pos;
        }
    }
    void skip() {
        for (;;) {
            while (pos < src.size() && (std::isspace((unsigned char)src[pos]) || src[pos] == 26)) adv();
            if (pos >= src.size()) return;
            if (src[pos] == '{') {
                int l = line, c = col;
                while (pos < src.size() && src[pos] != '}') adv();
                if (pos >= src.size()) throw CErr{10, l, c, ""};
                adv();
                continue;
            }
            if (src[pos] == '(' && pos + 1 < src.size() && src[pos + 1] == '*') {
                int l = line, c = col;
                adv();
                adv();
                while (pos + 1 < src.size() && !(src[pos] == '*' && src[pos + 1] == ')')) adv();
                if (pos + 1 >= src.size()) throw CErr{10, l, c, ""};
                adv();
                adv();
                continue;
            }
            if (src[pos] == '/' && pos + 1 < src.size() && src[pos + 1] == '/') {
                while (pos < src.size() && src[pos] != '\n') adv();
                continue;
            }
            return;
        }
    }
    static int keyword(const std::string& s) {
        static const std::map<std::string, int> k = {
            {"AND", K_AND}, {"ARRAY", K_ARRAY}, {"BEGIN", K_BEGIN}, {"CASE", K_CASE}, {"CONST", K_CONST},
            {"DIV", K_DIV}, {"DO", K_DO}, {"DOWNTO", K_DOWNTO}, {"ELSE", K_ELSE}, {"END", K_END}, {"FOR", K_FOR},
            {"FORWARD", K_FORWARD}, {"FUNCTION", K_FUNCTION}, {"IF", K_IF}, {"IN", K_IN}, {"MOD", K_MOD},
            {"NOT", K_NOT}, {"OF", K_OF}, {"OR", K_OR}, {"OTHERWISE", K_OTHERWISE}, {"PROCEDURE", K_PROCEDURE},
            {"PROGRAM", K_PROGRAM}, {"RECORD", K_RECORD}, {"REPEAT", K_REPEAT}, {"SET", K_SET}, {"SHL", K_SHL},
            {"SHR", K_SHR}, {"STRING", K_STRING}, {"THEN", K_THEN}, {"TO", K_TO}, {"TYPE", K_TYPE},
            {"UNTIL", K_UNTIL}, {"USES", K_USES}, {"VAR", K_VAR}, {"WHILE", K_WHILE}, {"WITH", K_WITH},
            {"XOR", K_XOR}, {"PACKED", K_PACKED}, {"LABEL", K_LABEL}, {"GOTO", K_GOTO}};
        auto it = k.find(s);
        return it == k.end() ? T_ID : it->second;
    }
};

// ================================================================ types and values
enum TyK { TY_INT, TY_REAL, TY_BOOL, TY_CHAR, TY_STR, TY_ARR, TY_REC, TY_SET };
struct Type;
using TypeP = std::shared_ptr<Type>;
struct Type {
    int k = TY_INT;
    long long lo = 0, hi = 0;   // arrays: index bounds; ordinals: range (subranges, enums)
    int idxK = TY_INT;          // arrays: the index's kind (char / boolean / integer)
    TypeP elem;
    std::vector<std::string> fnames;
    std::vector<TypeP> ftypes;
    int strMax = 255;
    std::vector<std::string> enumNames;   // an enumeration (k = TY_INT)
};
TypeP mk(int k) {
    auto t = std::make_shared<Type>();
    t->k = k;
    return t;
}

enum VT { V_NONE, V_INT, V_REAL, V_BOOL, V_CHAR, V_STR, V_ARR, V_REC, V_REF };
struct Val {
    int t = V_NONE;
    long long i = 0;
    double r = 0;
    std::string s;
    std::shared_ptr<std::vector<Val>> a;
    long long lo = 0;
    Val* ref = nullptr;
    static Val I(long long v) { Val x; x.t = V_INT; x.i = v; return x; }
    static Val R(double v) { Val x; x.t = V_REAL; x.r = v; return x; }
    static Val B(bool v) { Val x; x.t = V_BOOL; x.i = v; return x; }
    static Val C(int v) { Val x; x.t = V_CHAR; x.i = (unsigned char)v; return x; }
    static Val S(const std::string& v) { Val x; x.t = V_STR; x.s = v; return x; }
};
Val deep(const Val& v) {
    Val x = v;
    if ((v.t == V_ARR || v.t == V_REC) && v.a) {
        x.a = std::make_shared<std::vector<Val>>();
        x.a->reserve(v.a->size());
        for (auto& e : *v.a) x.a->push_back(deep(e));
    }
    return x;
}
Val makeVal(const TypeP& t) {
    switch (t->k) {
        case TY_REAL: return Val::R(0);
        case TY_BOOL: return Val::B(false);
        case TY_CHAR: return Val::C(0);
        case TY_STR: return Val::S("");
        case TY_ARR: {
            Val v;
            v.t = V_ARR;
            v.lo = t->lo;
            v.a = std::make_shared<std::vector<Val>>();
            long long n = t->hi - t->lo + 1;
            v.a->reserve((size_t)std::max(0LL, n));
            for (long long i = 0; i < n; ++i) v.a->push_back(makeVal(t->elem));
            return v;
        }
        case TY_REC: {
            Val v;
            v.t = V_REC;
            v.a = std::make_shared<std::vector<Val>>();
            for (auto& ft : t->ftypes) v.a->push_back(makeVal(ft));
            return v;
        }
        default: return Val::I(0);
    }
}

// ================================================================ the tree
enum NK {
    // expressions
    E_CONST, E_VAR, E_INDEX, E_FIELD, E_CALL, E_STD, E_UN, E_BIN, E_SET, E_RANGE, E_RESULT,
    // statements
    S_BLOCK, S_ASSIGN, S_CALL, S_STD, S_IF, S_WHILE, S_REPEAT, S_FOR, S_CASE, S_ARM, S_EXIT, S_BREAK, S_CONTINUE,
    S_EMPTY, W_ARG
};
struct Routine;
struct Node;
using NodeP = std::shared_ptr<Node>;
struct Node {
    int k = 0;
    int line = 0, col = 0;
    int op = 0;            // operator token / standard routine id
    int level = 0, slot = 0;
    long long i = 0;       // field index, downto flag ...
    Val cval;              // E_CONST
    Routine* r = nullptr;
    TypeP type;            // the static type when known (lvalues)
    NodeP a, b, c;
    std::vector<NodeP> kids;
};
NodeP node(int k, const Token& t) {
    auto n = std::make_shared<Node>();
    n->k = k;
    n->line = t.line;
    n->col = t.col;
    return n;
}

enum SK { SY_VAR, SY_CONST, SY_TYPE, SY_ROUTINE, SY_STD };
struct Sym {
    int k = SY_VAR;
    int level = 0, slot = 0;
    TypeP type;
    Val cval;
    Routine* r = nullptr;
    int std = 0;
    std::string name;
};
struct Scope {
    std::map<std::string, Sym> syms;
    Scope* parent = nullptr;
    int level = 0;
    Routine* owner = nullptr;
    // WITH: record variables whose fields are visible
    std::vector<NodeP> withs;
};
struct Param {
    std::string name;
    TypeP type;
    bool byRef = false;
};
struct Routine {
    std::string name;
    bool isFunc = false;
    std::vector<Param> params;
    TypeP result;
    int level = 1;                 // its frame's level
    std::vector<TypeP> slots;      // params, then the result, then locals
    int resultSlot = -1;
    NodeP body;
    Scope* scope = nullptr;
    bool defined = false;
};

// standard procedures and functions
enum StdId {
    P_WRITE = 1, P_WRITELN, P_READ, P_READLN, P_INC, P_DEC, P_HALT, P_RANDOMIZE, P_CLRSCR, P_GOTOXY, P_TEXTCOLOR,
    P_TEXTBACKGROUND, P_DELAY, P_STR, P_VAL, P_DELETE, P_INSERT, P_SOUND, P_NOSOUND, P_CLREOL, P_EXIT, P_BREAK,
    P_CONTINUE, P_HIGHVIDEO, P_LOWVIDEO, P_NORMVIDEO,
    F_ABS = 100, F_SQR, F_SQRT, F_SIN, F_COS, F_ARCTAN, F_EXP, F_LN, F_TRUNC, F_ROUND, F_INT, F_FRAC, F_ORD, F_CHR,
    F_SUCC, F_PRED, F_ODD, F_LENGTH, F_COPY, F_POS, F_CONCAT, F_UPCASE, F_RANDOM, F_KEYPRESSED, F_READKEY,
    F_WHEREX, F_WHEREY, F_PI, F_HIGH, F_LOW, F_SIZEOF
};
struct StdInfo {
    const char* name;
    int id;
};
const StdInfo stdTable[] = {
    {"WRITE", P_WRITE}, {"WRITELN", P_WRITELN}, {"READ", P_READ}, {"READLN", P_READLN}, {"INC", P_INC},
    {"DEC", P_DEC}, {"HALT", P_HALT}, {"RANDOMIZE", P_RANDOMIZE}, {"CLRSCR", P_CLRSCR}, {"GOTOXY", P_GOTOXY},
    {"TEXTCOLOR", P_TEXTCOLOR}, {"TEXTBACKGROUND", P_TEXTBACKGROUND}, {"DELAY", P_DELAY}, {"STR", P_STR},
    {"VAL", P_VAL}, {"DELETE", P_DELETE}, {"INSERT", P_INSERT}, {"SOUND", P_SOUND}, {"NOSOUND", P_NOSOUND},
    {"CLREOL", P_CLREOL}, {"EXIT", P_EXIT}, {"BREAK", P_BREAK}, {"CONTINUE", P_CONTINUE},
    {"HIGHVIDEO", P_HIGHVIDEO}, {"LOWVIDEO", P_LOWVIDEO}, {"NORMVIDEO", P_NORMVIDEO},
    {"ABS", F_ABS}, {"SQR", F_SQR}, {"SQRT", F_SQRT}, {"SIN", F_SIN}, {"COS", F_COS}, {"ARCTAN", F_ARCTAN},
    {"EXP", F_EXP}, {"LN", F_LN}, {"TRUNC", F_TRUNC}, {"ROUND", F_ROUND}, {"INT", F_INT}, {"FRAC", F_FRAC},
    {"ORD", F_ORD}, {"CHR", F_CHR}, {"SUCC", F_SUCC}, {"PRED", F_PRED}, {"ODD", F_ODD}, {"LENGTH", F_LENGTH},
    {"COPY", F_COPY}, {"POS", F_POS}, {"CONCAT", F_CONCAT}, {"UPCASE", F_UPCASE}, {"RANDOM", F_RANDOM},
    {"KEYPRESSED", F_KEYPRESSED}, {"READKEY", F_READKEY}, {"WHEREX", F_WHEREX}, {"WHEREY", F_WHEREY},
    {"PI", F_PI}, {"HIGH", F_HIGH}, {"LOW", F_LOW}, {"SIZEOF", F_SIZEOF},
};

}  // namespace

// ================================================================ the program
struct Impl {
    std::vector<std::unique_ptr<Routine>> routines;
    std::vector<std::unique_ptr<Scope>> scopes;
    Routine* main = nullptr;
    std::string name = "NONAME";
    int nLines = 0;

    // ---------------------------------------------------------------- parsing
    Lexer* lx = nullptr;
    Token tok, peekTok;
    bool havePeek = false;
    Scope* sc = nullptr;
    Routine* curR = nullptr;
    int loopDepth = 0;

    void next() {
        if (havePeek) {
            tok = peekTok;
            havePeek = false;
        } else tok = lx->next();
    }
    const Token& peek() {
        if (!havePeek) {
            peekTok = lx->next();
            havePeek = true;
        }
        return peekTok;
    }
    [[noreturn]] void fail(int code) { throw CErr{code, tok.line, tok.col, ""}; }
    [[noreturn]] void failAt(int code, const Token& t) { throw CErr{code, t.line, t.col, ""}; }
    void expect(int t, int code) {
        if (tok.t != t) fail(tok.t == T_EOF ? 10 : code);
        next();
    }
    std::string ident() {
        if (tok.t != T_ID) fail(tok.t == T_EOF ? 10 : 2);
        std::string s = tok.s;
        next();
        return s;
    }
    Sym* lookup(const std::string& n) {
        for (Scope* s = sc; s; s = s->parent) {
            auto it = s->syms.find(n);
            if (it != s->syms.end()) return &it->second;
        }
        return nullptr;
    }
    void declare(const std::string& n, const Sym& s, const Token& at) {
        if (sc->syms.count(n)) failAt(4, at);
        Sym x = s;
        x.name = n;
        sc->syms[n] = x;
    }
    Scope* newScope(Routine* owner, int level) {
        scopes.push_back(std::make_unique<Scope>());
        Scope* s = scopes.back().get();
        s->parent = sc;
        s->owner = owner;
        s->level = level;
        return s;
    }

    void initBuiltins() {
        Scope* g = sc;
        auto t = [&](const char* n, int k) {
            Sym s;
            s.k = SY_TYPE;
            s.type = mk(k);
            s.name = n;
            g->syms[n] = s;
        };
        for (const char* n : {"INTEGER", "LONGINT", "SHORTINT", "WORD", "BYTE", "COMP"}) t(n, TY_INT);
        for (const char* n : {"REAL", "SINGLE", "DOUBLE", "EXTENDED"}) t(n, TY_REAL);
        t("BOOLEAN", TY_BOOL);
        t("CHAR", TY_CHAR);
        g->syms["BOOLEAN"].type->lo = 0;
        g->syms["BOOLEAN"].type->hi = 1;
        g->syms["CHAR"].type->lo = 0;
        g->syms["CHAR"].type->hi = 255;
        g->syms["BYTE"].type->lo = 0;
        g->syms["BYTE"].type->hi = 255;
        auto c = [&](const char* n, const Val& v) {
            Sym s;
            s.k = SY_CONST;
            s.cval = v;
            s.name = n;
            g->syms[n] = s;
        };
        c("TRUE", Val::B(true));
        c("FALSE", Val::B(false));
        c("MAXINT", Val::I(32767));
        c("MAXLONGINT", Val::I(2147483647));
        static const char* colors[] = {"BLACK", "BLUE", "GREEN", "CYAN", "RED", "MAGENTA", "BROWN", "LIGHTGRAY",
                                       "DARKGRAY", "LIGHTBLUE", "LIGHTGREEN", "LIGHTCYAN", "LIGHTRED", "LIGHTMAGENTA",
                                       "YELLOW", "WHITE"};
        for (int i = 0; i < 16; ++i) c(colors[i], Val::I(i));
        c("BLINK", Val::I(128));
        for (auto& si : stdTable) {
            Sym s;
            s.k = SY_STD;
            s.std = si.id;
            s.name = si.name;
            g->syms[si.name] = s;
        }
    }

    // ---------------------------------------------------------------- constants
    Val constExpr() {
        NodeP e = expr();
        if (e->k != E_CONST) failAt(31, Token{0, "", "", 0, 0, e->line, e->col});
        return e->cval;
    }
    static long long ordOf(const Val& v) {
        switch (v.t) {
            case V_INT:
            case V_BOOL:
            case V_CHAR: return v.i;
            default: return 0;
        }
    }

    // ---------------------------------------------------------------- types
    TypeP parseType() {
        Token at = tok;
        if (tok.t == K_PACKED) next();
        if (tok.t == K_STRING) {
            next();
            auto t = mk(TY_STR);
            if (tok.t == T_LB) {
                next();
                Val v = constExpr();
                if (v.t != V_INT || v.i < 1 || v.i > 255) failAt(76, at);
                t->strMax = (int)v.i;
                expect(T_RB, 93);
            }
            return t;
        }
        if (tok.t == K_ARRAY) {
            next();
            expect(T_LB, 92);
            std::vector<TypeP> idx;
            for (;;) {
                idx.push_back(ordinalType());
                if (tok.t != T_COMMA) break;
                next();
            }
            expect(T_RB, 93);
            expect(K_OF, 54);
            TypeP elem = parseType();
            for (int i = (int)idx.size() - 1; i >= 0; --i) {
                auto t = mk(TY_ARR);
                t->lo = idx[i]->lo;
                t->hi = idx[i]->hi;
                t->idxK = idx[i]->k;
                t->elem = elem;
                if (t->hi < t->lo || t->hi - t->lo > 1000000) failAt(76, at);
                elem = t;
            }
            return elem;
        }
        if (tok.t == K_RECORD) {
            next();
            auto t = mk(TY_REC);
            while (tok.t != K_END) {
                std::vector<std::string> names;
                for (;;) {
                    Token nt = tok;
                    std::string n = ident();
                    if (std::find(t->fnames.begin(), t->fnames.end(), n) != t->fnames.end()) failAt(4, nt);
                    names.push_back(n);
                    if (tok.t != T_COMMA) break;
                    next();
                }
                expect(T_COLON, 86);
                TypeP ft = parseType();
                for (auto& n : names) {
                    t->fnames.push_back(n);
                    t->ftypes.push_back(ft);
                }
                if (tok.t == T_SEMI) next();
                else if (tok.t != K_END) fail(85);
            }
            next();
            return t;
        }
        if (tok.t == K_SET) {
            next();
            expect(K_OF, 54);
            TypeP base = ordinalType();
            auto t = mk(TY_SET);
            t->lo = base->lo;
            t->hi = base->hi;
            return t;
        }
        if (tok.t == T_LP) {
            // an enumeration: its names become constants 0, 1, 2 ...
            next();
            auto t = mk(TY_INT);
            int n = 0;
            for (;;) {
                Token nt = tok;
                std::string id = ident();
                Sym s;
                s.k = SY_CONST;
                s.cval = Val::I(n++);
                declare(id, s, nt);
                t->enumNames.push_back(id);
                if (tok.t != T_COMMA) break;
                next();
            }
            expect(T_RP, 89);
            t->lo = 0;
            t->hi = n - 1;
            return t;
        }
        if (tok.t == T_ID) {
            Sym* s = lookup(tok.s);
            if (s && s->k == SY_TYPE) {
                next();
                return s->type;
            }
            if (!s) fail(3);
        }
        return ordinalType();
    }
    // an index type: a subrange (1..10, 'A'..'Z'), an enumeration or an ordinal type name
    TypeP ordinalType() {
        if (tok.t == T_ID) {
            Sym* s = lookup(tok.s);
            if (s && s->k == SY_TYPE) {
                if (s->type->k == TY_CHAR || s->type->k == TY_BOOL || (s->type->k == TY_INT && (s->type->hi > s->type->lo))) {
                    next();
                    return s->type;
                }
                fail(29);
            }
        }
        if (tok.t == T_LP) return parseType();
        Token at = tok;
        Val lo = constExpr();
        expect(T_DOTDOT, 95);
        Val hi = constExpr();
        if (lo.t != hi.t && !(lo.t == V_INT && hi.t == V_INT)) failAt(26, at);
        if (lo.t == V_REAL || (lo.t == V_STR && lo.s.size() != 1)) failAt(29, at);
        auto t = mk(lo.t == V_CHAR || (lo.t == V_STR) ? TY_CHAR : lo.t == V_BOOL ? TY_BOOL : TY_INT);
        t->lo = lo.t == V_STR ? (unsigned char)lo.s[0] : ordOf(lo);
        t->hi = hi.t == V_STR ? (unsigned char)hi.s[0] : ordOf(hi);
        if (t->hi < t->lo) failAt(76, at);
        return t;
    }

    // ---------------------------------------------------------------- declarations
    void block(Routine* r) {
        for (;;) {
            if (tok.t == K_CONST) {
                next();
                while (tok.t == T_ID) {
                    Token nt = tok;
                    std::string n = ident();
                    if (tok.t == T_COLON) {
                        // a typed constant: an initialised variable
                        next();
                        TypeP t = parseType();
                        expect(T_EQ, 90);
                        Val v = constExpr();
                        Sym s;
                        s.k = SY_VAR;
                        s.level = sc->level;
                        s.slot = (int)r->slots.size();
                        s.type = t;
                        r->slots.push_back(t);
                        declare(n, s, nt);
                        initVals.push_back({r, s.slot, v});
                    } else {
                        expect(T_EQ, 90);
                        Sym s;
                        s.k = SY_CONST;
                        s.cval = constExpr();
                        declare(n, s, nt);
                    }
                    expect(T_SEMI, 85);
                }
            } else if (tok.t == K_TYPE) {
                next();
                while (tok.t == T_ID) {
                    Token nt = tok;
                    std::string n = ident();
                    expect(T_EQ, 90);
                    Sym s;
                    s.k = SY_TYPE;
                    s.type = parseType();
                    declare(n, s, nt);
                    expect(T_SEMI, 85);
                }
            } else if (tok.t == K_VAR) {
                next();
                while (tok.t == T_ID) {
                    std::vector<std::pair<std::string, Token>> names;
                    for (;;) {
                        Token nt = tok;
                        names.push_back({ident(), nt});
                        if (tok.t != T_COMMA) break;
                        next();
                    }
                    expect(T_COLON, 86);
                    TypeP t = parseType();
                    for (auto& n : names) {
                        Sym s;
                        s.k = SY_VAR;
                        s.level = sc->level;
                        s.slot = (int)r->slots.size();
                        s.type = t;
                        r->slots.push_back(t);
                        declare(n.first, s, n.second);
                    }
                    expect(T_SEMI, 85);
                }
            } else if (tok.t == K_LABEL) {
                while (tok.t != T_SEMI && tok.t != T_EOF) next();
                expect(T_SEMI, 85);
            } else if (tok.t == K_PROCEDURE || tok.t == K_FUNCTION) {
                routineDecl();
            } else break;
        }
        if (tok.t != K_BEGIN) fail(tok.t == T_EOF ? 10 : 36);
        r->body = compound();
    }
    struct InitVal {
        Routine* r;
        int slot;
        Val v;
    };
    std::vector<InitVal> initVals;

    void routineDecl() {
        bool isFunc = tok.t == K_FUNCTION;
        next();
        Token nt = tok;
        std::string n = ident();
        Routine* r = nullptr;
        Sym* ex = sc->syms.count(n) ? &sc->syms[n] : nullptr;
        bool fromForward = ex && ex->k == SY_ROUTINE && !ex->r->defined;
        if (ex && !fromForward) failAt(4, nt);
        if (fromForward) r = ex->r;
        else {
            routines.push_back(std::make_unique<Routine>());
            r = routines.back().get();
            r->name = n;
            r->isFunc = isFunc;
            r->level = sc->level + 1;
        }
        Scope* outer = sc;
        Scope* inner = fromForward ? r->scope : newScope(r, r->level);
        r->scope = inner;
        sc = inner;
        if (!fromForward || tok.t == T_LP) {
            if (fromForward) {
                // the parameters were given with FORWARD: skip a repeated list
                int depth = 0;
                do {
                    if (tok.t == T_LP) ++depth;
                    if (tok.t == T_RP) --depth;
                    next();
                } while (depth > 0 && tok.t != T_EOF);
            } else if (tok.t == T_LP) {
                next();
                for (;;) {
                    bool byRef = false;
                    if (tok.t == K_VAR || (tok.t == K_CONST)) {
                        byRef = tok.t == K_VAR;
                        next();
                    }
                    std::vector<std::pair<std::string, Token>> names;
                    for (;;) {
                        Token pt = tok;
                        names.push_back({ident(), pt});
                        if (tok.t != T_COMMA) break;
                        next();
                    }
                    TypeP t;
                    if (tok.t == T_COLON) {
                        next();
                        if (tok.t == K_STRING) {
                            next();
                            t = mk(TY_STR);
                        } else {
                            Token tt = tok;
                            std::string tn = ident();
                            Sym* ts = lookup(tn);
                            if (!ts) failAt(3, tt);
                            if (ts->k != SY_TYPE) failAt(12, tt);
                            t = ts->type;
                        }
                    } else if (byRef) t = nullptr;   // untyped VAR
                    else fail(86);
                    for (auto& pn : names) {
                        Sym s;
                        s.k = SY_VAR;
                        s.level = r->level;
                        s.slot = (int)r->slots.size();
                        s.type = t ? t : mk(TY_INT);
                        r->slots.push_back(s.type);
                        r->params.push_back({pn.first, s.type, byRef});
                        declare(pn.first, s, pn.second);
                    }
                    if (tok.t == T_SEMI) {
                        next();
                        continue;
                    }
                    break;
                }
                expect(T_RP, 89);
            }
        }
        if (isFunc && !fromForward) {
            expect(T_COLON, 86);
            if (tok.t == K_STRING) {
                next();
                r->result = mk(TY_STR);
            } else {
                Token tt = tok;
                std::string tn = ident();
                Sym* ts = lookup(tn);
                if (!ts) failAt(3, tt);
                if (ts->k != SY_TYPE) failAt(12, tt);
                r->result = ts->type;
            }
            r->resultSlot = (int)r->slots.size();
            r->slots.push_back(r->result);
        } else if (isFunc && tok.t == T_COLON) {
            next();
            if (tok.t == K_STRING) next();
            else ident();
        }
        // the routine is visible in its own body (recursion) and outside
        if (!fromForward) {
            Sym s;
            s.k = SY_ROUTINE;
            s.r = r;
            sc = outer;
            declare(n, s, nt);
            sc = inner;
        }
        expect(T_SEMI, 85);
        if (tok.t == K_FORWARD) {
            next();
            expect(T_SEMI, 85);
            sc = outer;
            return;
        }
        Routine* saveR = curR;
        curR = r;
        block(r);
        r->defined = true;
        curR = saveR;
        sc = outer;
        expect(T_SEMI, 85);
    }

    // ---------------------------------------------------------------- statements
    NodeP compound() {
        NodeP b = node(S_BLOCK, tok);
        expect(K_BEGIN, 36);
        for (;;) {
            b->kids.push_back(statement());
            if (tok.t == T_SEMI) {
                next();
                continue;
            }
            if (tok.t == K_END) break;
            fail(tok.t == T_EOF ? 10 : 85);
        }
        next();
        return b;
    }
    NodeP statement() {
        Token at = tok;
        switch (tok.t) {
            case K_BEGIN: return compound();
            case K_IF: {
                next();
                NodeP n = node(S_IF, at);
                n->a = expr();
                expect(K_THEN, 57);
                n->b = statement();
                if (tok.t == K_ELSE) {
                    next();
                    n->c = statement();
                }
                return n;
            }
            case K_WHILE: {
                next();
                NodeP n = node(S_WHILE, at);
                n->a = expr();
                expect(K_DO, 50);
                ++loopDepth;
                n->b = statement();
                --loopDepth;
                return n;
            }
            case K_REPEAT: {
                next();
                NodeP n = node(S_REPEAT, at);
                ++loopDepth;
                for (;;) {
                    n->kids.push_back(statement());
                    if (tok.t == T_SEMI) {
                        next();
                        continue;
                    }
                    break;
                }
                --loopDepth;
                if (tok.t != K_UNTIL) fail(tok.t == T_EOF ? 10 : 85);
                next();
                n->a = expr();
                return n;
            }
            case K_FOR: {
                next();
                NodeP n = node(S_FOR, at);
                Token vt = tok;
                n->a = variable();
                if (n->a->k != E_VAR) failAt(20, vt);
                expect(T_ASSIGN, 91);
                n->b = expr();
                if (tok.t == K_DOWNTO) n->i = 1;
                else if (tok.t != K_TO) fail(58);
                next();
                n->c = expr();
                expect(K_DO, 50);
                ++loopDepth;
                n->kids.push_back(statement());
                --loopDepth;
                return n;
            }
            case K_CASE: {
                next();
                NodeP n = node(S_CASE, at);
                n->a = expr();
                expect(K_OF, 54);
                while (tok.t != K_END && tok.t != K_ELSE && tok.t != K_OTHERWISE) {
                    NodeP arm = node(S_ARM, tok);
                    for (;;) {
                        NodeP l = expr();
                        if (tok.t == T_DOTDOT) {
                            next();
                            NodeP rg = node(E_RANGE, tok);
                            rg->a = l;
                            rg->b = expr();
                            l = rg;
                        }
                        arm->kids.push_back(l);
                        if (tok.t != T_COMMA) break;
                        next();
                    }
                    expect(T_COLON, 86);
                    arm->a = statement();
                    n->kids.push_back(arm);
                    if (tok.t == T_SEMI) next();
                    else if (tok.t != K_END && tok.t != K_ELSE && tok.t != K_OTHERWISE) fail(85);
                }
                if (tok.t == K_ELSE || tok.t == K_OTHERWISE) {
                    next();
                    NodeP els = node(S_BLOCK, tok);
                    while (tok.t != K_END) {
                        els->kids.push_back(statement());
                        if (tok.t == T_SEMI) next();
                        else if (tok.t != K_END) fail(85);
                    }
                    n->c = els;
                }
                expect(K_END, 37);
                return n;
            }
            case K_WITH: {
                next();
                std::vector<NodeP> recs;
                for (;;) {
                    Token rt = tok;
                    NodeP v = variable();
                    if (!v->type || v->type->k != TY_REC) failAt(26, rt);
                    recs.push_back(v);
                    if (tok.t != T_COMMA) break;
                    next();
                }
                expect(K_DO, 50);
                for (auto& r : recs) sc->withs.push_back(r);
                NodeP body = statement();
                for (size_t i = 0; i < recs.size(); ++i) sc->withs.pop_back();
                return body;
            }
            case K_GOTO: fail(113);
            case T_ID: {
                Sym* s = lookup(tok.s);
                NodeP wf = withField(tok.s);
                if (!s && !wf) fail(3);
                if (!wf && s->k == SY_STD) return stdCall(true);
                if (!wf && s->k == SY_ROUTINE && !(s->r->isFunc && peek().t == T_ASSIGN)) {
                    next();
                    NodeP n = node(S_CALL, at);
                    n->r = s->r;
                    callArgs(n, s->r, at);
                    return n;
                }
                NodeP n = node(S_ASSIGN, at);
                n->a = variable();
                if (tok.t != T_ASSIGN) fail(tok.t == T_EOF ? 10 : 91);
                next();
                n->b = expr();
                checkAssign(n->a, n->b, at);
                return n;
            }
            case T_SEMI:
            case K_END:
            case K_UNTIL:
            case K_ELSE: return node(S_EMPTY, at);
            case T_EOF: fail(10);
            default: fail(113);
        }
    }
    static int staticVT(const NodeP& e) {
        if (e->k == E_CONST) return e->cval.t;
        if (e->type) {
            switch (e->type->k) {
                case TY_INT: return V_INT;
                case TY_REAL: return V_REAL;
                case TY_BOOL: return V_BOOL;
                case TY_CHAR: return V_CHAR;
                case TY_STR: return V_STR;
                case TY_ARR: return V_ARR;
                case TY_REC: return V_REC;
            }
        }
        return V_NONE;
    }
    void checkAssign(const NodeP& lhs, const NodeP& rhs, const Token& at) {
        int l = staticVT(lhs), r = staticVT(rhs);
        if (l == V_NONE || r == V_NONE) return;
        bool ok = l == r || (l == V_REAL && r == V_INT) || (l == V_STR && r == V_CHAR) ||
                  (l == V_CHAR && r == V_STR && rhs->k == E_CONST && rhs->cval.s.size() == 1);
        if (!ok) throw CErr{26, rhs->line, rhs->col, ""};
        (void)at;
    }
    // a field of a WITH record
    NodeP withField(const std::string& name) {
        for (Scope* s = sc; s; s = s->parent)
            for (int i = (int)s->withs.size() - 1; i >= 0; --i) {
                const TypeP& t = s->withs[i]->type;
                for (size_t f = 0; f < t->fnames.size(); ++f)
                    if (t->fnames[f] == name) {
                        auto n = std::make_shared<Node>();
                        n->k = E_FIELD;
                        n->a = s->withs[i];
                        n->i = (long long)f;
                        n->type = t->ftypes[f];
                        n->line = tok.line;
                        n->col = tok.col;
                        return n;
                    }
            }
        return nullptr;
    }
    // a variable reference: name, then [index], .field
    NodeP variable() {
        Token at = tok;
        NodeP v = withField(tok.s);
        if (v) next();
        else {
            std::string n = ident();
            Sym* s = lookup(n);
            if (!s) failAt(3, at);
            if (s->k == SY_ROUTINE && s->r->isFunc) {
                // assigning the result inside the function (or an enclosing one)
                v = node(E_RESULT, at);
                v->level = s->r->level;
                v->slot = s->r->resultSlot;
                v->type = s->r->result;
                bool inside = false;
                for (Scope* x = sc; x; x = x->parent)
                    if (x->owner == s->r) inside = true;
                if (!inside) failAt(43, at);
                return v;
            }
            if (s->k != SY_VAR) failAt(20, at);
            v = node(E_VAR, at);
            v->level = s->level;
            v->slot = s->slot;
            v->type = s->type;
        }
        for (;;) {
            if (tok.t == T_LB) {
                next();
                for (;;) {
                    Token it = tok;
                    NodeP ix = node(E_INDEX, it);
                    ix->a = v;
                    ix->b = expr();
                    if (v->type && v->type->k == TY_ARR) ix->type = v->type->elem;
                    else if (v->type && v->type->k == TY_STR) ix->type = mk(TY_CHAR);
                    else if (v->type) failAt(26, it);
                    v = ix;
                    if (tok.t != T_COMMA) break;
                    next();
                }
                expect(T_RB, 93);
            } else if (tok.t == T_DOT) {
                next();
                Token ft = tok;
                std::string f = ident();
                if (!v->type || v->type->k != TY_REC) failAt(44, ft);
                int fi = -1;
                for (size_t k = 0; k < v->type->fnames.size(); ++k)
                    if (v->type->fnames[k] == f) fi = (int)k;
                if (fi < 0) failAt(44, ft);
                NodeP fn = node(E_FIELD, ft);
                fn->a = v;
                fn->i = fi;
                fn->type = v->type->ftypes[fi];
                v = fn;
            } else break;
        }
        return v;
    }
    void callArgs(NodeP n, Routine* r, const Token& at) {
        if (tok.t == T_LP) {
            next();
            if (tok.t != T_RP)
                for (;;) {
                    size_t i = n->kids.size();
                    if (i < r->params.size() && r->params[i].byRef) {
                        Token vt = tok;
                        if (tok.t != T_ID) fail(20);
                        NodeP v = variable();
                        if (v->k == E_INDEX && v->a->type && v->a->type->k == TY_STR) failAt(122, vt);
                        n->kids.push_back(v);
                    } else n->kids.push_back(expr());
                    if (tok.t != T_COMMA) break;
                    next();
                }
            expect(T_RP, 89);
        }
        if (n->kids.size() != r->params.size()) failAt(n->kids.size() < r->params.size() ? 87 : 89, tok.t == T_EOF ? at : tok);
    }
    // a standard procedure (stmt) or function call
    NodeP stdCall(bool stmt) {
        Token at = tok;
        Sym* s = lookup(tok.s);
        int id = s->std;
        next();
        NodeP n = node(stmt ? S_STD : E_STD, at);
        n->op = id;
        bool isProc = id < 100;
        if (stmt && !isProc) {
            // a function used as a statement (ReadKey;) is allowed for some
            if (id != F_READKEY) failAt(113, at);
        }
        if (!stmt && isProc) failAt(123, at);
        if (id == P_EXIT) {
            n->k = S_EXIT;
            return n;
        }
        if (id == P_BREAK || id == P_CONTINUE) {
            if (!loopDepth) failAt(127, at);
            n->k = id == P_BREAK ? S_BREAK : S_CONTINUE;
            return n;
        }
        if (tok.t == T_LP) {
            next();
            if (tok.t != T_RP)
                for (;;) {
                    bool varArg = (id == P_READ || id == P_READLN) || ((id == P_INC || id == P_DEC || id == P_DELETE) && n->kids.empty()) ||
                                  (id == P_STR && n->kids.size() == 1) || (id == P_VAL && n->kids.size() >= 1) ||
                                  (id == P_INSERT && n->kids.size() == 1);
                    if (id == P_WRITE || id == P_WRITELN || id == P_STR) {
                        NodeP w = node(W_ARG, tok);
                        w->a = expr();
                        if (tok.t == T_COLON) {
                            next();
                            w->b = expr();
                            if (tok.t == T_COLON) {
                                next();
                                w->c = expr();
                            }
                        }
                        if (id == P_STR && n->kids.size() == 1) {
                            if (w->a->k != E_VAR && w->a->k != E_INDEX && w->a->k != E_FIELD) failAt(20, at);
                            n->kids.push_back(w->a);
                        } else n->kids.push_back(w);
                    } else if (varArg) {
                        if (tok.t != T_ID) fail(20);
                        n->kids.push_back(variable());
                    } else if ((id == F_HIGH || id == F_LOW || id == F_SIZEOF) && tok.t == T_ID && lookup(tok.s) &&
                               lookup(tok.s)->k == SY_TYPE) {
                        // High(TypeName)
                        Sym* ts = lookup(tok.s);
                        next();
                        NodeP c = node(E_CONST, at);
                        TypeP t = ts->type;
                        long long v = id == F_HIGH ? (t->k == TY_ARR ? t->hi : t->hi) : id == F_LOW ? t->lo : 2;
                        if (t->k == TY_INT && t->hi == t->lo && id != F_SIZEOF) v = id == F_HIGH ? 32767 : -32768;
                        c->cval = t->k == TY_CHAR ? Val::C((int)v) : t->k == TY_BOOL ? Val::B(v != 0) : Val::I(v);
                        n->kids.push_back(c);
                        n->i = 1;   // a type argument: the constant is the answer
                    } else n->kids.push_back(expr());
                    if (tok.t != T_COMMA) break;
                    next();
                }
            expect(T_RP, 89);
        }
        // argument counts
        int na = (int)n->kids.size(), lo = 0, hi = 99;
        switch (id) {
            case P_INC: case P_DEC: lo = 1; hi = 2; break;
            case P_HALT: lo = 0; hi = 1; break;
            case P_GOTOXY: lo = hi = 2; break;
            case P_TEXTCOLOR: case P_TEXTBACKGROUND: case P_DELAY: case P_SOUND: lo = hi = 1; break;
            case P_STR: lo = hi = 2; break;
            case P_VAL: case P_DELETE: case P_INSERT: lo = hi = 3; break;
            case P_RANDOMIZE: case P_CLRSCR: case P_NOSOUND: case P_CLREOL: case P_HIGHVIDEO: case P_LOWVIDEO: case P_NORMVIDEO: lo = hi = 0; break;
            case F_COPY: lo = hi = 3; break;
            case F_POS: lo = hi = 2; break;
            case F_CONCAT: lo = 1; break;
            case F_RANDOM: lo = 0; hi = 1; break;
            case F_KEYPRESSED: case F_READKEY: case F_WHEREX: case F_WHEREY: case F_PI: lo = hi = 0; break;
            default:
                if (id >= 100) lo = hi = 1;
                break;
        }
        if (na < lo) failAt(na ? 87 : 88, tok);
        if (na > hi) failAt(89, at);
        if (id == F_HIGH || id == F_LOW) {
            NodeP a0 = n->kids[0];
            if (n->i == 1) return n->kids[0];   // the constant
            if (a0->type && a0->type->k == TY_ARR) {
                NodeP c = node(E_CONST, at);
                long long v = id == F_HIGH ? a0->type->hi : a0->type->lo;
                c->cval = a0->type->idxK == TY_CHAR ? Val::C((int)v) : Val::I(v);
                return c;
            }
            if (a0->type && a0->type->k == TY_STR) {
                NodeP c = node(E_CONST, at);
                c->cval = Val::I(id == F_HIGH ? a0->type->strMax : 0);
                return c;
            }
        }
        if (id == F_PI) {
            NodeP c = node(E_CONST, at);
            c->cval = Val::R(3.14159265358979323846);
            return c;
        }
        if (id == F_SIZEOF && n->i == 1) return n->kids[0];
        return n;
    }

    // ---------------------------------------------------------------- expressions
    NodeP expr() {
        NodeP l = simple();
        int t = tok.t;
        if (t == T_EQ || t == T_NE || t == T_LT || t == T_LE || t == T_GT || t == T_GE || t == K_IN) {
            Token at = tok;
            next();
            NodeP b = node(E_BIN, at);
            b->op = t;
            b->a = l;
            b->b = simple();
            return fold(b);
        }
        return l;
    }
    NodeP simple() {
        Token at = tok;
        NodeP l;
        if (tok.t == T_MINUS || tok.t == T_PLUS) {
            int op = tok.t;
            next();
            NodeP u = node(E_UN, at);
            u->op = op;
            u->a = term();
            l = fold(u);
        } else l = term();
        while (tok.t == T_PLUS || tok.t == T_MINUS || tok.t == K_OR || tok.t == K_XOR) {
            Token ot = tok;
            next();
            NodeP b = node(E_BIN, ot);
            b->op = ot.t;
            b->a = l;
            b->b = term();
            l = fold(b);
        }
        return l;
    }
    NodeP term() {
        NodeP l = factor();
        while (tok.t == T_STAR || tok.t == T_SLASH || tok.t == K_DIV || tok.t == K_MOD || tok.t == K_AND ||
               tok.t == K_SHL || tok.t == K_SHR) {
            Token ot = tok;
            next();
            NodeP b = node(E_BIN, ot);
            b->op = ot.t;
            b->a = l;
            b->b = factor();
            l = fold(b);
        }
        return l;
    }
    NodeP factor() {
        Token at = tok;
        switch (tok.t) {
            case T_INT: {
                NodeP n = node(E_CONST, at);
                n->cval = Val::I(tok.i);
                next();
                return n;
            }
            case T_REAL: {
                NodeP n = node(E_CONST, at);
                n->cval = Val::R(tok.r);
                next();
                return n;
            }
            case T_STR: {
                NodeP n = node(E_CONST, at);
                n->cval = tok.s.size() == 1 ? Val::C((unsigned char)tok.s[0]) : Val::S(tok.s);
                next();
                return n;
            }
            case T_LP: {
                next();
                NodeP e = expr();
                expect(T_RP, 89);
                return e;
            }
            case K_NOT: {
                next();
                NodeP u = node(E_UN, at);
                u->op = K_NOT;
                u->a = factor();
                return fold(u);
            }
            case T_LB: {
                // a set constructor [1, 3..5, 'a']
                next();
                NodeP s = node(E_SET, at);
                if (tok.t != T_RB)
                    for (;;) {
                        NodeP e = expr();
                        if (tok.t == T_DOTDOT) {
                            next();
                            NodeP r = node(E_RANGE, at);
                            r->a = e;
                            r->b = expr();
                            e = r;
                        }
                        s->kids.push_back(e);
                        if (tok.t != T_COMMA) break;
                        next();
                    }
                expect(T_RB, 93);
                return s;
            }
            case T_ID: {
                NodeP wf = withField(tok.s);
                if (wf) return variable();
                Sym* s = lookup(tok.s);
                if (!s) fail(3);
                if (s->k == SY_CONST) {
                    NodeP n = node(E_CONST, at);
                    n->cval = s->cval;
                    next();
                    return n;
                }
                if (s->k == SY_STD) return stdCall(false);
                if (s->k == SY_ROUTINE) {
                    if (!s->r->isFunc) fail(123);
                    next();
                    NodeP n = node(E_CALL, at);
                    n->r = s->r;
                    n->type = s->r->result;
                    callArgs(n, s->r, at);
                    return n;
                }
                if (s->k == SY_TYPE) {
                    // a type cast: Integer('A'), Char(65)
                    next();
                    expect(T_LP, 88);
                    NodeP e = expr();
                    expect(T_RP, 89);
                    NodeP n = node(E_STD, at);
                    n->op = s->type->k == TY_CHAR ? F_CHR : s->type->k == TY_INT ? F_ORD : 0;
                    if (!n->op) {
                        if (s->type->k == TY_BOOL) {
                            n->op = F_ODD;   // Boolean(n): n <> 0
                            NodeP ne = node(E_BIN, at);
                            ne->op = T_NE;
                            ne->a = e;
                            NodeP z = node(E_CONST, at);
                            z->cval = Val::I(0);
                            ne->b = z;
                            return fold(ne);
                        }
                        return e;
                    }
                    n->kids.push_back(e);
                    return n;
                }
                return variable();
            }
            case T_EOF: fail(10);
            default: fail(42);
        }
    }
    // constant folding (so constants, ranges and case labels work at compile time)
    NodeP fold(NodeP n) {
        bool all = n->a && n->a->k == E_CONST && (!n->b || n->b->k == E_CONST);
        if (!all || n->op == K_IN) return n;
        try {
            Val v = n->k == E_UN ? unop(n->op, n->a->cval) : binop(n->op, n->a->cval, n->b->cval);
            NodeP c = node(E_CONST, Token{0, "", "", 0, 0, n->line, n->col});
            c->cval = v;
            return c;
        } catch (CErr& e) {
            e.line = n->line;
            e.col = n->col;
            throw;
        } catch (int code) {
            throw CErr{code == 200 ? 62 : 26, n->line, n->col, ""};
        }
    }

    // ---------------------------------------------------------------- operators (also run time)
    static bool isNum(const Val& v) { return v.t == V_INT || v.t == V_REAL; }
    static double num(const Val& v) { return v.t == V_REAL ? v.r : (double)v.i; }
    static std::string str(const Val& v) { return v.t == V_CHAR ? std::string(1, (char)v.i) : v.s; }
    static bool isStr(const Val& v) { return v.t == V_STR || v.t == V_CHAR; }
    static Val unop(int op, const Val& a) {
        if (op == T_MINUS) {
            if (a.t == V_INT) return Val::I(-a.i);
            if (a.t == V_REAL) return Val::R(-a.r);
            throw 26;
        }
        if (op == T_PLUS) {
            if (isNum(a)) return a;
            throw 26;
        }
        if (op == K_NOT) {
            if (a.t == V_BOOL) return Val::B(!a.i);
            if (a.t == V_INT) return Val::I(~a.i);
            throw 26;
        }
        throw 26;
    }
    static int cmp(const Val& a, const Val& b) {
        if (isNum(a) && isNum(b)) {
            if (a.t == V_INT && b.t == V_INT) return a.i < b.i ? -1 : a.i > b.i;
            double x = num(a), y = num(b);
            return x < y ? -1 : x > y;
        }
        if (isStr(a) && isStr(b)) {
            int c = str(a).compare(str(b));
            return c < 0 ? -1 : c > 0;
        }
        if (a.t == V_BOOL && b.t == V_BOOL) return a.i < b.i ? -1 : a.i > b.i;
        throw 26;
    }
    static Val binop(int op, const Val& a, const Val& b) {
        switch (op) {
            case T_EQ: return Val::B(cmp(a, b) == 0);
            case T_NE: return Val::B(cmp(a, b) != 0);
            case T_LT: return Val::B(cmp(a, b) < 0);
            case T_LE: return Val::B(cmp(a, b) <= 0);
            case T_GT: return Val::B(cmp(a, b) > 0);
            case T_GE: return Val::B(cmp(a, b) >= 0);
            case T_PLUS:
                if (isStr(a) && isStr(b)) return Val::S(str(a) + str(b));
                if (a.t == V_INT && b.t == V_INT) return Val::I(a.i + b.i);
                if (isNum(a) && isNum(b)) return Val::R(num(a) + num(b));
                throw 26;
            case T_MINUS:
                if (a.t == V_INT && b.t == V_INT) return Val::I(a.i - b.i);
                if (isNum(a) && isNum(b)) return Val::R(num(a) - num(b));
                throw 26;
            case T_STAR:
                if (a.t == V_INT && b.t == V_INT) return Val::I(a.i * b.i);
                if (isNum(a) && isNum(b)) return Val::R(num(a) * num(b));
                throw 26;
            case T_SLASH:
                if (!isNum(a) || !isNum(b)) throw 26;
                if (num(b) == 0) throw 200;
                return Val::R(num(a) / num(b));
            case K_DIV:
            case K_MOD:
                if (a.t != V_INT || b.t != V_INT) throw 26;
                if (b.i == 0) throw 200;
                return Val::I(op == K_DIV ? a.i / b.i : a.i % b.i);
            case K_AND:
            case K_OR:
            case K_XOR:
                if (a.t == V_BOOL && b.t == V_BOOL)
                    return Val::B(op == K_AND ? (a.i && b.i) : op == K_OR ? (a.i || b.i) : (a.i != b.i));
                if (a.t == V_INT && b.t == V_INT) return Val::I(op == K_AND ? (a.i & b.i) : op == K_OR ? (a.i | b.i) : (a.i ^ b.i));
                throw 26;
            case K_SHL:
            case K_SHR:
                if (a.t != V_INT || b.t != V_INT) throw 26;
                return Val::I(op == K_SHL ? a.i << (b.i & 63) : (long long)((unsigned long long)a.i >> (b.i & 63)));
        }
        throw 26;
    }

    // ---------------------------------------------------------------- compile
    bool compile(const std::string& src, Error& err) {
        routines.clear();
        scopes.clear();
        initVals.clear();
        Lexer L(src);
        lx = &L;
        havePeek = false;
        sc = nullptr;
        sc = newScope(nullptr, 0);
        initBuiltins();   // the System and Crt units: the program's own names may hide theirs
        sc = newScope(nullptr, 0);
        routines.push_back(std::make_unique<Routine>());
        main = routines.back().get();
        main->name = "MAIN";
        main->level = 0;
        sc->owner = main;
        main->scope = sc;
        curR = main;
        loopDepth = 0;
        name = "NONAME";
        try {
            next();
            if (tok.t == K_PROGRAM) {
                next();
                name = tok.raw.empty() ? "NONAME" : up(tok.raw);
                ident();
                if (tok.t == T_LP) {
                    while (tok.t != T_RP && tok.t != T_EOF) next();
                    expect(T_RP, 89);
                }
                expect(T_SEMI, 85);
            }
            if (tok.t == K_USES) {
                next();
                for (;;) {
                    Token ut = tok;
                    std::string u = ident();
                    if (u != "CRT" && u != "DOS" && u != "PRINTER" && u != "SYSTEM" && u != "WINCRT")
                        throw CErr{15, ut.line, ut.col, " (" + u + ".TPU)"};
                    if (tok.t != T_COMMA) break;
                    next();
                }
                expect(T_SEMI, 85);
            }
            block(main);
            if (tok.t != T_DOT) fail(tok.t == T_EOF ? 10 : 94);
            // routines declared FORWARD and never written
            for (auto& r : routines)
                if (r.get() != main && !r->defined) throw CErr{3, tok.line, tok.col, " (" + r->name + ")"};
            main->defined = true;
            nLines = L.lines();
            return true;
        } catch (CErr& e) {
            err.code = e.code;
            err.line = e.line;
            err.col = e.col;
            err.msg = "Error " + std::to_string(e.code) + ": " + errorText(e.code) + e.extra + ".";
            nLines = L.lines();
            return false;
        }
    }

    // ================================================================ running
    struct Frame {
        std::vector<Val> slots;
        Routine* r = nullptr;
        int line = 0;
    };
    struct RunErr {
        int code;
        int line;
    };
    enum Flow { F_NORMAL, F_BREAK, F_CONTINUE, F_EXIT };
    struct HaltEx {
        int code;
    };
    std::vector<Frame*> display;
    std::vector<Frame*> stack;
    Host* host = nullptr;
    int curLine = 0;
    unsigned long long seed = 0;
    std::string inLine;      // what is left of the line Read took
    bool haveInLine = false;
    Routine* pausedIn = nullptr;

    [[noreturn]] void rt(int code) { throw RunErr{code, curLine}; }

    Val* slotRef(int level, int slot) {
        Val* v = &display[level]->slots[slot];
        while (v->t == V_REF) v = v->ref;
        return v;
    }
    struct LRef {
        Val* v = nullptr;
        long long strIdx = -1;   // a character of a string
    };
    long long ordinal(const Val& v) {
        if (v.t == V_INT || v.t == V_CHAR || v.t == V_BOOL) return v.i;
        if (v.t == V_STR && v.s.size() == 1) return (unsigned char)v.s[0];
        rt(201);
    }
    LRef lref(const Node* n) {
        switch (n->k) {
            case E_VAR:
            case E_RESULT: return {slotRef(n->level, n->slot)};
            case E_INDEX: {
                LRef base = lref(n->a.get());
                Val* b = base.v;
                if (base.strIdx >= 0) rt(201);
                long long ix = ordinal(eval(n->b.get()));
                if (b->t == V_STR) {
                    if (ix < 0 || ix > (long long)b->s.size()) {
                        if (ix < 0 || ix > 255) rt(201);
                    }
                    return {b, ix};
                }
                if (b->t != V_ARR) rt(201);
                long long k = ix - b->lo;
                if (k < 0 || k >= (long long)b->a->size()) {
                    curLine = n->line;
                    rt(201);
                }
                return {&(*b->a)[(size_t)k]};
            }
            case E_FIELD: {
                LRef base = lref(n->a.get());
                return {&(*base.v->a)[(size_t)n->i]};
            }
        }
        rt(204);
    }
    Val readRef(const LRef& r) {
        if (r.strIdx >= 0) {
            if (r.strIdx == 0) return Val::C((int)r.v->s.size());
            if (r.strIdx > (long long)r.v->s.size()) return Val::C(0);
            return Val::C((unsigned char)r.v->s[(size_t)r.strIdx - 1]);
        }
        return *r.v;
    }
    // store with the target's type: integer -> real, char -> string, strings cut to their length
    void store(const LRef& r, const Val& v, const TypeP& t) {
        if (r.strIdx >= 0) {
            if (v.t != V_CHAR && !(v.t == V_STR && v.s.size() == 1)) rt(201);
            char c = v.t == V_CHAR ? (char)v.i : v.s[0];
            std::string& s = r.v->s;
            if (r.strIdx == 0) {
                s.resize((unsigned char)c);
                return;
            }
            if (r.strIdx > (long long)s.size()) s.resize((size_t)r.strIdx, ' ');
            s[(size_t)r.strIdx - 1] = c;
            return;
        }
        Val x = convert(v, t);
        *r.v = (x.t == V_ARR || x.t == V_REC) ? deep(x) : x;
    }
    Val convert(const Val& v, const TypeP& t) {
        if (!t) return v;
        switch (t->k) {
            case TY_REAL:
                if (v.t == V_INT) return Val::R((double)v.i);
                if (v.t != V_REAL) rt(26);
                return v;
            case TY_INT:
                if (v.t != V_INT) rt(26);
                return v;
            case TY_STR: {
                if (v.t == V_CHAR) return Val::S(std::string(1, (char)v.i));
                if (v.t != V_STR) rt(26);
                if ((int)v.s.size() > t->strMax) return Val::S(v.s.substr(0, t->strMax));
                return v;
            }
            case TY_CHAR:
                if (v.t == V_STR && v.s.size() == 1) return Val::C((unsigned char)v.s[0]);
                if (v.t != V_CHAR) rt(26);
                return v;
            case TY_BOOL:
                if (v.t != V_BOOL) rt(26);
                return v;
            default: return v;
        }
    }

    Val eval(const Node* n) {
        switch (n->k) {
            case E_CONST: return n->cval;
            case E_VAR:
            case E_RESULT:
            case E_INDEX:
            case E_FIELD: return readRef(lref(n));
            case E_UN:
                try {
                    return unop(n->op, eval(n->a.get()));
                } catch (int c) {
                    curLine = n->line;
                    rt(c == 26 ? 26 : c);
                }
            case E_BIN: {
                if (n->op == K_IN) {
                    Val x = eval(n->a.get());
                    long long o = ordinal(x);
                    if (n->b->k != E_SET) rt(26);
                    for (auto& e : n->b->kids) {
                        if (e->k == E_RANGE) {
                            if (o >= ordinal(eval(e->a.get())) && o <= ordinal(eval(e->b.get()))) return Val::B(true);
                        } else if (o == ordinal(eval(e.get()))) return Val::B(true);
                    }
                    return Val::B(false);
                }
                // short-circuit AND / OR on booleans
                Val a = eval(n->a.get());
                if (a.t == V_BOOL && (n->op == K_AND || n->op == K_OR)) {
                    if (n->op == K_AND && !a.i) return Val::B(false);
                    if (n->op == K_OR && a.i) return Val::B(true);
                }
                Val b = eval(n->b.get());
                try {
                    Val r = binop(n->op, a, b);
                    if (r.t == V_REAL && !std::isfinite(r.r)) {
                        curLine = n->line;
                        rt(205);
                    }
                    return r;
                } catch (int c) {
                    curLine = n->line;
                    rt(c);
                }
            }
            case E_CALL: return call(n->r, n->kids, n->line);
            case E_STD: return stdFunc(n);
            case E_SET: rt(26);
        }
        rt(204);
    }

    Val call(Routine* r, const std::vector<NodeP>& args, int line) {
        if (stack.size() > 2000) {
            curLine = line;
            rt(202);
        }
        auto f = std::make_unique<Frame>();
        f->r = r;
        f->slots.reserve(r->slots.size());
        for (auto& t : r->slots) f->slots.push_back(makeVal(t));
        for (size_t i = 0; i < r->params.size(); ++i) {
            if (r->params[i].byRef) {
                LRef ref = lref(args[i].get());
                Val v;
                v.t = V_REF;
                v.ref = ref.v;
                f->slots[i] = v;
            } else {
                Val v = eval(args[i].get());
                Val x = convert(v, r->params[i].type);
                f->slots[i] = (x.t == V_ARR || x.t == V_REC) ? deep(x) : x;
            }
        }
        for (auto& iv : initVals)
            if (iv.r == r) f->slots[iv.slot] = convert(iv.v, r->slots[iv.slot]);
        if ((int)display.size() <= r->level) display.resize(r->level + 1, nullptr);
        Frame* saved = display[r->level];
        display[r->level] = f.get();
        stack.push_back(f.get());
        int saveLine = curLine;
        try {
            exec(r->body.get());
        } catch (...) {
            stack.pop_back();
            display[r->level] = saved;
            throw;
        }
        stack.pop_back();
        display[r->level] = saved;
        curLine = saveLine;
        return r->resultSlot >= 0 ? f->slots[r->resultSlot] : Val();
    }

    Flow exec(const Node* n) {
        switch (n->k) {
            case S_BLOCK:
                for (auto& k : n->kids) {
                    Flow f = exec(k.get());
                    if (f != F_NORMAL) return f;
                }
                return F_NORMAL;
            case S_EMPTY: return F_NORMAL;
            default: break;
        }
        curLine = n->line;
        if (!stack.empty()) stack.back()->line = n->line;
        if (host->stopRequested()) throw RunErr{0, curLine};
        pausedIn = stack.empty() ? main : stack.back()->r;
        host->step(n->line, (int)stack.size() - 1);
        if (host->stopRequested()) throw RunErr{0, curLine};
        switch (n->k) {
            case S_ASSIGN: {
                Val v = eval(n->b.get());
                curLine = n->line;
                store(lref(n->a.get()), v, n->a->type);
                return F_NORMAL;
            }
            case S_CALL: call(n->r, n->kids, n->line); return F_NORMAL;
            case S_STD: return stdProc(n);
            case S_IF: {
                Val c = eval(n->a.get());
                if (c.t != V_BOOL) rt(26);
                if (c.i) return exec(n->b.get());
                if (n->c) return exec(n->c.get());
                return F_NORMAL;
            }
            case S_WHILE:
                for (;;) {
                    Val c = eval(n->a.get());
                    if (c.t != V_BOOL) rt(26);
                    if (!c.i) break;
                    Flow f = exec(n->b.get());
                    if (f == F_BREAK) break;
                    if (f == F_EXIT) return f;
                    curLine = n->line;
                    host->step(n->line, (int)stack.size() - 1);
                    if (host->stopRequested()) throw RunErr{0, curLine};
                }
                return F_NORMAL;
            case S_REPEAT:
                for (;;) {
                    Flow fl = F_NORMAL;
                    for (auto& k : n->kids) {
                        fl = exec(k.get());
                        if (fl != F_NORMAL) break;
                    }
                    if (fl == F_BREAK) break;
                    if (fl == F_EXIT) return fl;
                    Val c = eval(n->a.get());
                    if (c.t != V_BOOL) rt(26);
                    if (c.i) break;
                }
                return F_NORMAL;
            case S_FOR: {
                Val from = eval(n->b.get()), to = eval(n->c.get());
                LRef v = lref(n->a.get());
                long long a = ordinal(from), b = ordinal(to);
                int kind = v.v->t;
                auto put = [&](long long x) {
                    if (kind == V_CHAR) *v.v = Val::C((int)x);
                    else if (kind == V_BOOL) *v.v = Val::B(x != 0);
                    else *v.v = Val::I(x);
                };
                if (n->i == 0) {
                    for (long long x = a; x <= b; ++x) {
                        put(x);
                        Flow f = exec(n->kids[0].get());
                        if (f == F_BREAK) break;
                        if (f == F_EXIT) return f;
                    }
                } else {
                    for (long long x = a; x >= b; --x) {
                        put(x);
                        Flow f = exec(n->kids[0].get());
                        if (f == F_BREAK) break;
                        if (f == F_EXIT) return f;
                    }
                }
                return F_NORMAL;
            }
            case S_CASE: {
                long long o = ordinal(eval(n->a.get()));
                for (auto& arm : n->kids)
                    for (auto& l : arm->kids) {
                        bool hit = l->k == E_RANGE ? (o >= ordinal(eval(l->a.get())) && o <= ordinal(eval(l->b.get())))
                                                   : o == ordinal(eval(l.get()));
                        if (hit) return exec(arm->a.get());
                    }
                if (n->c) return exec(n->c.get());
                return F_NORMAL;
            }
            case S_EXIT: return F_EXIT;
            case S_BREAK: return F_BREAK;
            case S_CONTINUE: return F_CONTINUE;
        }
        return F_NORMAL;
    }

    // ---------------------------------------------------------------- write / read
    static std::string realStr(double r, int width, int dec) {
        char b[64];
        if (dec >= 0) {
            std::snprintf(b, sizeof b, "%.*f", std::min(dec, 30), r);
        } else {
            // scientific, as Turbo Pascal writes it: " 3.1415926536E+0000" style shortened to E+00
            int digits = width > 0 ? std::max(1, std::min(10, width - 7)) : 10;
            std::snprintf(b, sizeof b, "%.*E", digits, r);
            std::string s = b;
            // the exponent with at least two digits (C gives two already)
            if (r >= 0 || std::signbit(r) == 0) s = " " + s;
            return s;
        }
        return b;
    }
    std::string formatArg(const Node* w) {
        Val v = eval(w->a.get());
        int width = w->b ? (int)ordinal(eval(w->b.get())) : -1;
        int dec = w->c ? (int)ordinal(eval(w->c.get())) : -1;
        std::string s;
        switch (v.t) {
            case V_INT: s = std::to_string(v.i); break;
            case V_REAL: s = realStr(v.r, width, dec); break;
            case V_BOOL: s = v.i ? "TRUE" : "FALSE"; break;
            case V_CHAR: s = std::string(1, (char)v.i); break;
            case V_STR: s = v.s; break;
            default: curLine = w->line; rt(64);
        }
        if (width > 0 && (int)s.size() < width) s = std::string(width - s.size(), ' ') + s;
        return s;
    }
    bool nextLine() {
        std::string l;
        if (!host->readLine(l)) throw RunErr{0, curLine};
        inLine = l;
        haveInLine = true;
        return true;
    }
    void readInto(const Node* target) {
        LRef r = lref(target);
        Val cur = readRef(r);
        if (!haveInLine) nextLine();
        if (cur.t == V_STR) {
            store(r, Val::S(inLine), target->type);
            inLine.clear();
            return;
        }
        if (cur.t == V_CHAR || r.strIdx >= 0) {
            if (inLine.empty()) store(r, Val::C(13), target->type);
            else {
                store(r, Val::C((unsigned char)inLine[0]), target->type);
                inLine.erase(0, 1);
            }
            return;
        }
        // numbers: skip blanks, take a word; an empty line waits for the next
        for (;;) {
            size_t a = inLine.find_first_not_of(" \t");
            if (a != std::string::npos) {
                inLine.erase(0, a);
                break;
            }
            nextLine();
        }
        size_t e = inLine.find_first_of(" \t,");
        std::string w = inLine.substr(0, e);
        inLine.erase(0, e == std::string::npos ? inLine.size() : e);
        char* end = nullptr;
        if (cur.t == V_INT) {
            long long x = std::strtoll(w.c_str(), &end, 10);
            if (!end || *end) rt(106);
            *r.v = Val::I(x);
        } else if (cur.t == V_REAL) {
            double x = std::strtod(w.c_str(), &end);
            if (!end || *end) rt(106);
            *r.v = Val::R(x);
        } else rt(64);
    }

    Flow stdProc(const Node* n) {
        const auto& k = n->kids;
        switch (n->op) {
            case P_WRITE:
            case P_WRITELN: {
                std::string out;
                for (auto& w : k) out += formatArg(w.get());
                if (n->op == P_WRITELN) out += "\n";
                host->write(out);
                return F_NORMAL;
            }
            case P_READ:
            case P_READLN:
                for (auto& t : k) readInto(t.get());
                if (n->op == P_READLN) {
                    if (!haveInLine) nextLine();
                    haveInLine = false;
                    inLine.clear();
                }
                return F_NORMAL;
            case P_INC:
            case P_DEC: {
                LRef r = lref(k[0].get());
                long long d = k.size() > 1 ? ordinal(eval(k[1].get())) : 1;
                if (n->op == P_DEC) d = -d;
                Val v = readRef(r);
                if (v.t == V_INT) store(r, Val::I(v.i + d), k[0]->type);
                else if (v.t == V_CHAR) store(r, Val::C((int)(v.i + d)), k[0]->type);
                else if (v.t == V_BOOL) store(r, Val::B((v.i + d) & 1), k[0]->type);
                else rt(26);
                return F_NORMAL;
            }
            case P_HALT: throw HaltEx{k.empty() ? 0 : (int)ordinal(eval(k[0].get()))};
            case P_RANDOMIZE: seed = (unsigned long long)std::time(nullptr) * 2654435761ULL; return F_NORMAL;
            case P_CLRSCR: host->clrScr(); return F_NORMAL;
            case P_GOTOXY: host->gotoXY((int)ordinal(eval(k[0].get())), (int)ordinal(eval(k[1].get()))); return F_NORMAL;
            case P_TEXTCOLOR: host->textColor((int)ordinal(eval(k[0].get()))); return F_NORMAL;
            case P_TEXTBACKGROUND: host->textBackground((int)ordinal(eval(k[0].get()))); return F_NORMAL;
            case P_HIGHVIDEO: host->textColor(15); return F_NORMAL;
            case P_LOWVIDEO: host->textColor(7); return F_NORMAL;
            case P_NORMVIDEO: host->textColor(7); host->textBackground(0); return F_NORMAL;
            case P_DELAY: host->delay((int)ordinal(eval(k[0].get()))); return F_NORMAL;
            case P_SOUND:
                eval(k[0].get());
                return F_NORMAL;
            case P_NOSOUND:
            case P_CLREOL: return F_NORMAL;
            case P_STR: {
                std::string s = formatArg(k[0].get());
                store(lref(k[1].get()), Val::S(s), k[1]->type);
                return F_NORMAL;
            }
            case P_VAL: {
                std::string s = str(eval(k[0].get()));
                LRef r = lref(k[1].get());
                Val cur = readRef(r);
                size_t a = s.find_first_not_of(' ');
                std::string t = a == std::string::npos ? "" : s.substr(a);
                char* end = nullptr;
                long long code = 0;
                if (cur.t == V_REAL) {
                    double x = std::strtod(t.c_str(), &end);
                    if (t.empty() || *end) code = (long long)(end - t.c_str()) + 1 + (long long)(a == std::string::npos ? 0 : a);
                    else *r.v = Val::R(x);
                } else {
                    long long x = std::strtoll(t.c_str(), &end, 10);
                    if (t.empty() || *end) code = (long long)(end - t.c_str()) + 1 + (long long)(a == std::string::npos ? 0 : a);
                    else *r.v = Val::I(x);
                }
                store(lref(k[2].get()), Val::I(code), k[2]->type);
                return F_NORMAL;
            }
            case P_DELETE: {
                LRef r = lref(k[0].get());
                long long i = ordinal(eval(k[1].get())), c = ordinal(eval(k[2].get()));
                std::string s = r.v->s;
                if (i >= 1 && i <= (long long)s.size() && c > 0) s.erase((size_t)i - 1, (size_t)std::min<long long>(c, (long long)s.size() - i + 1));
                store(r, Val::S(s), k[0]->type);
                return F_NORMAL;
            }
            case P_INSERT: {
                std::string src = str(eval(k[0].get()));
                LRef r = lref(k[1].get());
                long long i = ordinal(eval(k[2].get()));
                std::string s = r.v->s;
                if (i < 1) i = 1;
                if (i > (long long)s.size() + 1) i = (long long)s.size() + 1;
                s.insert((size_t)i - 1, src);
                store(r, Val::S(s), k[1]->type);
                return F_NORMAL;
            }
            case F_READKEY: {
                int c = host->readKey();
                if (c < 0) throw RunErr{0, curLine};
                return F_NORMAL;
            }
        }
        return F_NORMAL;
    }
    Val stdFunc(const Node* n) {
        const auto& k = n->kids;
        auto arg = [&](int i) { return eval(k[i].get()); };
        auto real = [&](int i) {
            Val v = arg(i);
            if (!isNum(v)) {
                curLine = n->line;
                rt(26);
            }
            return num(v);
        };
        auto chk = [&](double x) {
            if (!std::isfinite(x)) {
                curLine = n->line;
                rt(207);
            }
            return Val::R(x);
        };
        switch (n->op) {
            case F_ABS: {
                Val v = arg(0);
                if (v.t == V_INT) return Val::I(v.i < 0 ? -v.i : v.i);
                if (v.t == V_REAL) return Val::R(std::fabs(v.r));
                rt(26);
            }
            case F_SQR: {
                Val v = arg(0);
                if (v.t == V_INT) return Val::I(v.i * v.i);
                if (v.t == V_REAL) return Val::R(v.r * v.r);
                rt(26);
            }
            case F_SQRT: {
                double x = real(0);
                if (x < 0) rt(207);
                return Val::R(std::sqrt(x));
            }
            case F_SIN: return chk(std::sin(real(0)));
            case F_COS: return chk(std::cos(real(0)));
            case F_ARCTAN: return chk(std::atan(real(0)));
            case F_EXP: return chk(std::exp(real(0)));
            case F_LN: {
                double x = real(0);
                if (x <= 0) rt(207);
                return Val::R(std::log(x));
            }
            case F_TRUNC: return Val::I((long long)real(0));
            case F_ROUND: return Val::I((long long)std::llround(real(0)));
            case F_INT: return Val::R(std::trunc(real(0)));
            case F_FRAC: {
                double x = real(0);
                return Val::R(x - std::trunc(x));
            }
            case F_ORD: return Val::I(ordinal(arg(0)));
            case F_CHR: return Val::C((int)(ordinal(arg(0)) & 255));
            case F_SUCC:
            case F_PRED: {
                Val v = arg(0);
                long long d = n->op == F_SUCC ? 1 : -1;
                if (v.t == V_CHAR) return Val::C((int)(v.i + d));
                if (v.t == V_BOOL) return Val::B((v.i + d) != 0);
                if (v.t == V_INT) return Val::I(v.i + d);
                rt(26);
            }
            case F_ODD: return Val::B((ordinal(arg(0)) & 1) != 0);
            case F_LENGTH: {
                Val v = arg(0);
                if (!isStr(v)) rt(26);
                return Val::I((long long)str(v).size());
            }
            case F_COPY: {
                std::string s = str(arg(0));
                long long i = ordinal(arg(1)), c = ordinal(arg(2));
                if (i < 1) i = 1;
                if (i > (long long)s.size() || c <= 0) return Val::S("");
                return Val::S(s.substr((size_t)i - 1, (size_t)c));
            }
            case F_POS: {
                std::string sub = str(arg(0)), s = str(arg(1));
                size_t p = s.find(sub);
                return Val::I(sub.empty() || p == std::string::npos ? 0 : (long long)p + 1);
            }
            case F_CONCAT: {
                std::string s;
                for (size_t i = 0; i < k.size(); ++i) s += str(arg((int)i));
                return Val::S(s);
            }
            case F_UPCASE: {
                Val v = arg(0);
                if (v.t != V_CHAR) rt(26);
                return Val::C(std::toupper((int)v.i));
            }
            case F_RANDOM: {
                seed = seed * 134775813ULL + 1;   // Turbo Pascal's generator
                unsigned long long r32 = (seed & 0xFFFFFFFFULL);
                if (k.empty()) return Val::R((double)r32 / 4294967296.0);
                long long m = ordinal(arg(0));
                if (m <= 0) return Val::I(0);
                return Val::I((long long)((r32 * (unsigned long long)m) >> 32));
            }
            case F_KEYPRESSED: return Val::B(host->keyPressed());
            case F_READKEY: {
                int c = host->readKey();
                if (c < 0) throw RunErr{0, curLine};
                return Val::C(c);
            }
            case F_WHEREX: return Val::I(host->whereX());
            case F_WHEREY: return Val::I(host->whereY());
            case F_HIGH:
            case F_LOW: {
                Val v = arg(0);
                if (v.t == V_ARR) return Val::I(n->op == F_HIGH ? v.lo + (long long)v.a->size() - 1 : v.lo);
                if (v.t == V_STR) return Val::I(n->op == F_HIGH ? 255 : 0);
                rt(26);
            }
            case F_SIZEOF: {
                Val v = arg(0);
                switch (v.t) {
                    case V_INT: return Val::I(2);
                    case V_REAL: return Val::I(6);
                    case V_STR: return Val::I(256);
                    default: return Val::I(1);
                }
            }
        }
        rt(204);
    }

    bool run(Host& h, Error& err) {
        host = &h;
        display.assign(1, nullptr);
        stack.clear();
        haveInLine = false;
        inLine.clear();
        seed = 0;
        auto f = std::make_unique<Frame>();
        f->r = main;
        for (auto& t : main->slots) f->slots.push_back(makeVal(t));
        for (auto& iv : initVals)
            if (iv.r == main) f->slots[iv.slot] = convert(iv.v, main->slots[iv.slot]);
        display[0] = f.get();
        stack.push_back(f.get());
        bool ok = true;
        try {
            exec(main->body.get());
        } catch (RunErr& e) {
            ok = false;
            err.code = e.code;
            err.line = e.line;
            err.col = 1;
            err.msg = e.code == 0 ? "Program stopped" : "Runtime error " + std::to_string(e.code) + ": " + runtimeText(e.code) + ".";
        } catch (HaltEx& hx) {
            if (hx.code) {
                ok = false;
                err.code = -1;
                err.line = curLine;
                err.msg = "Halt(" + std::to_string(hx.code) + ")";
            }
        }
        stack.clear();
        display.clear();
        host = nullptr;
        return ok;
    }

    // ---------------------------------------------------------------- watches
    std::string evaluate(const std::string& text) {
        if (stack.empty() || !pausedIn) return "Unknown identifier";
        Lexer L(text);
        Lexer* saveLx = lx;
        Scope* saveSc = sc;
        lx = &L;
        havePeek = false;
        sc = pausedIn->scope;
        std::string out;
        try {
            next();
            NodeP e = expr();
            if (tok.t != T_EOF) fail(5);
            Val v = eval(e.get());
            out = show(v);
        } catch (CErr& e) {
            out = errorText(e.code);
        } catch (RunErr& e) {
            out = e.code ? runtimeText(e.code) : "Cannot evaluate";
        } catch (...) {
            out = "Cannot evaluate";
        }
        lx = saveLx;
        sc = saveSc;
        return out;
    }
    std::string show(const Val& v) {
        switch (v.t) {
            case V_INT: return std::to_string(v.i);
            case V_REAL: return realStr(v.r, -1, -1).substr(1);
            case V_BOOL: return v.i ? "TRUE" : "FALSE";
            case V_CHAR: return v.i >= 32 && v.i < 127 ? "'" + std::string(1, (char)v.i) + "'" : "#" + std::to_string(v.i);
            case V_STR: return "'" + v.s + "'";
            case V_ARR:
            case V_REC: {
                std::string s = "(";
                for (size_t i = 0; i < v.a->size() && s.size() < 200; ++i) s += (i ? "," : "") + show((*v.a)[i]);
                return s + ")";
            }
            default: return "?";
        }
    }
};

Program::Program() : p(std::make_unique<Impl>()) {}
Program::~Program() {}
bool Program::compile(const std::string& source, Error& err) { return p->compile(source, err); }
int Program::lines() const { return p->nLines; }
bool Program::run(Host& host, Error& err) { return p->run(host, err); }
std::string Program::evaluate(const std::string& expr) { return p->evaluate(expr); }
std::string Program::callStack() {
    std::string s;
    for (auto* f : p->stack) s += (s.empty() ? "" : " / ") + f->r->name;
    return s;
}
std::string Program::programName() const { return p->name; }

}  // namespace pas
