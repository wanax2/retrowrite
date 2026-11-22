// qbparse.cpp - QBasic source to the program the runner executes: a tokenizer, a recursive
// descent parser for statements and expressions, and the code generator that turns IF, FOR,
// WHILE, DO and SELECT CASE into jumps (so GOTO works the way it did). After parsing, every
// variable is given a slot in its procedure (or in the module, when SHARED) and every CONST is
// folded in.
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include "qbint.h"

namespace qb {

std::string upperS(std::string s) {
    for (char& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

std::string errorText(int code) {
    switch (code) {
        case 1: return "NEXT without FOR";
        case 2: return "Syntax error";
        case 3: return "RETURN without GOSUB";
        case 4: return "Out of DATA";
        case 5: return "Illegal function call";
        case 6: return "Overflow";
        case 7: return "Out of memory";
        case 8: return "Label not defined";
        case 9: return "Subscript out of range";
        case 10: return "Duplicate definition";
        case 11: return "Division by zero";
        case 13: return "Type mismatch";
        case 14: return "Out of string space";
        case 16: return "String formula too complex";
        case 19: return "No RESUME";
        case 20: return "RESUME without error";
        case 26: return "FOR without NEXT";
        case 29: return "WHILE without WEND";
        case 30: return "WEND without WHILE";
        case 33: return "Duplicate label";
        case 35: return "Subprogram not defined";
        case 37: return "Argument-count mismatch";
        case 38: return "Array not defined";
        case 40: return "Variable required";
        case 50: return "FIELD overflow";
        case 51: return "Internal error";
        case 52: return "Bad file name or number";
        case 53: return "File not found";
        case 54: return "Bad file mode";
        case 55: return "File already open";
        case 58: return "File already exists";
        case 61: return "Disk full";
        case 62: return "Input past end of file";
        case 64: return "Bad file name";
        case 67: return "Too many files";
        case 70: return "Permission denied";
        case 73: return "Advanced feature unavailable";
        case 75: return "Path/File access error";
        case 76: return "Path not found";
        case 80: return "Block IF without END IF";
        case 81: return "END IF without block IF";
        case 82: return "ELSE without IF";
        case 83: return "DO without LOOP";
        case 84: return "LOOP without DO";
        case 85: return "SELECT without END SELECT";
        case 86: return "END SELECT without SELECT";
        case 87: return "CASE without SELECT CASE";
        case 88: return "SUB or FUNCTION without END";
        case 89: return "Expected: expression";
    }
    return "Unprintable error";
}

static const BiInfo kBuiltins[] = {
    {"ABS", B_ABS, 1, 1, false},       {"ASC", B_ASC, 1, 1, false},       {"ATN", B_ATN, 1, 1, false},
    {"CDBL", B_CDBL, 1, 1, false},     {"CHR$", B_CHR, 1, 1, true},       {"CINT", B_CINT, 1, 1, false},
    {"CLNG", B_CLNG, 1, 1, false},     {"COS", B_COS, 1, 1, false},       {"CSNG", B_CSNG, 1, 1, false},
    {"CSRLIN", B_CSRLIN, 0, 0, false}, {"DATE$", B_DATE, 0, 0, true},     {"ENVIRON$", B_ENVIRON, 1, 1, true},
    {"EOF", B_EOF, 1, 1, false},       {"ERL", B_ERL, 0, 0, false},       {"ERR", B_ERR, 0, 0, false},
    {"EXP", B_EXP, 1, 1, false},       {"FIX", B_FIX, 1, 1, false},       {"FREEFILE", B_FREEFILE, 0, 0, false},
    {"HEX$", B_HEX, 1, 1, true},       {"INKEY$", B_INKEY, 0, 0, true},   {"INPUT$", B_INPUTS, 1, 2, true},
    {"INSTR", B_INSTR, 2, 3, false},   {"INT", B_INT, 1, 1, false},       {"LBOUND", B_LBOUND, 1, 2, false},
    {"LCASE$", B_LCASE, 1, 1, true},   {"LEFT$", B_LEFT, 2, 2, true},     {"LEN", B_LEN, 1, 1, false},
    {"LOC", B_LOC, 1, 1, false},       {"LOF", B_LOF, 1, 1, false},       {"LOG", B_LOG, 1, 1, false},
    {"LTRIM$", B_LTRIM, 1, 1, true},   {"MID$", B_MID, 2, 3, true},       {"OCT$", B_OCT, 1, 1, true},
    {"PEEK", B_PEEK, 1, 1, false},     {"POINT", B_POINT, 1, 2, false},   {"POS", B_POS, 1, 1, false},
    {"RIGHT$", B_RIGHT, 2, 2, true},   {"RND", B_RND, 0, 1, false},       {"RTRIM$", B_RTRIM, 1, 1, true},
    {"SCREEN", B_SCREENF, 2, 3, false},{"SGN", B_SGN, 1, 1, false},       {"SIN", B_SIN, 1, 1, false},
    {"SPACE$", B_SPACE, 1, 1, true},   {"SPC", B_SPC, 1, 1, true},        {"SQR", B_SQR, 1, 1, false},
    {"STR$", B_STR, 1, 1, true},       {"STRING$", B_STRING, 2, 2, true}, {"TAB", B_TAB, 1, 1, true},
    {"TAN", B_TAN, 1, 1, false},       {"TIME$", B_TIME, 0, 0, true},     {"TIMER", B_TIMER, 0, 0, false},
    {"UBOUND", B_UBOUND, 1, 2, false}, {"UCASE$", B_UCASE, 1, 1, true},   {"VAL", B_VAL, 1, 1, false},
    {"INP", B_INP, 1, 1, false},       {"FRE", B_FRE, 1, 1, false},       {"COMMAND$", B_COMMAND, 0, 0, true},
    {"MKI$", B_MKI, 1, 1, true},       {"CVI", B_CVI, 1, 1, false},       {"VARPTR", B_VARPTR, 1, 1, false},
    {"VARSEG", B_VARPTR, 1, 1, false},
};
const BiInfo* builtin(const std::string& n) {
    for (const BiInfo& b : kBuiltins)
        if (n == b.name) return &b;
    return nullptr;
}

namespace {

// ---------------------------------------------------------------- tokens
enum TT : uint8_t { T_EOL, T_NUM, T_STR, T_ID, T_OP };
struct Tok {
    TT t = T_EOL;
    std::string s;   // T_ID: upper case; T_OP: the operator; T_STR: the text
    double n = 0;
    Vt nt = VT_SINGLE;
    bool spaceBefore = false;
};

const char* const kKeywords[] = {
    "ABS", "ACCESS", "AND", "ANY", "APPEND", "AS", "BASE", "BEEP", "BINARY", "CALL", "CASE", "CHAIN", "CHDIR", "CIRCLE", "CLEAR",
    "CLOSE", "CLS", "COLOR", "COM", "COMMON", "CONST", "DATA", "DECLARE", "DEF", "DEFDBL", "DEFINT", "DEFLNG", "DEFSNG",
    "DEFSTR", "DIM", "DO", "DOUBLE", "DRAW", "ELSE", "ELSEIF", "END", "EQV", "ERASE", "ERROR", "EXIT", "FIELD", "FILES",
    "FOR", "FUNCTION", "GET", "GOSUB", "GOTO", "IF", "IMP", "INPUT", "INTEGER", "IS", "KEY", "KILL", "LET", "LINE",
    "LOCATE", "LONG", "LOOP", "LPRINT", "LSET", "MKDIR", "MOD", "NAME", "NEXT", "NOT", "ON", "OPEN", "OR", "OUT",
    "OUTPUT", "PAINT", "PALETTE", "PCOPY", "PLAY", "POKE", "PRESET", "PRINT", "PSET", "PUT", "RANDOM", "RANDOMIZE",
    "READ", "REDIM", "REM", "RESET", "RESTORE", "RESUME", "RETURN", "RMDIR", "RSET", "RUN", "SCREEN", "SEEK", "SELECT",
    "SHARED", "SHELL", "SINGLE", "SLEEP", "SOUND", "STATIC", "STEP", "STOP", "STRING", "SUB", "SWAP", "SYSTEM", "THEN",
    "TO", "TROFF", "TRON", "TYPE", "UNTIL", "USING", "VIEW", "WAIT", "WEND", "WHILE", "WIDTH", "WINDOW", "WRITE", "XOR",
};
bool isKeyword(const std::string& s) {
    for (const char* k : kKeywords)
        if (s == k) return true;
    return false;
}

bool lexLine(const std::string& l, std::vector<Tok>& out, std::string& bad) {
    out.clear();
    size_t i = 0, n = l.size();
    while (i < n) {
        char c = l[i];
        bool sp = false;
        while (i < n && (l[i] == ' ' || l[i] == '\t')) {
            ++i;
            sp = true;
        }
        if (i >= n) break;
        c = l[i];
        Tok t;
        t.spaceBefore = sp;
        if (c == '\'') {  // a comment: the rest of the line
            t.t = T_OP;
            t.s = "'";
            out.push_back(t);
            break;
        }
        if (c == '"') {
            size_t e = l.find('"', i + 1);
            t.t = T_STR;
            t.s = l.substr(i + 1, e == std::string::npos ? std::string::npos : e - i - 1);
            out.push_back(t);
            i = e == std::string::npos ? n : e + 1;
            continue;
        }
        if (isdigit((unsigned char)c) || (c == '.' && i + 1 < n && isdigit((unsigned char)l[i + 1]))) {
            size_t s = i;
            while (i < n && isdigit((unsigned char)l[i])) ++i;
            if (i < n && l[i] == '.') {
                ++i;
                while (i < n && isdigit((unsigned char)l[i])) ++i;
            }
            bool dbl = false;
            if (i < n && (l[i] == 'E' || l[i] == 'e' || l[i] == 'D' || l[i] == 'd')) {
                size_t j = i + 1;
                if (j < n && (l[j] == '+' || l[j] == '-')) ++j;
                if (j < n && isdigit((unsigned char)l[j])) {
                    dbl = l[i] == 'D' || l[i] == 'd';
                    i = j;
                    while (i < n && isdigit((unsigned char)l[i])) ++i;
                }
            }
            std::string num = l.substr(s, i - s);
            for (char& ch : num)
                if (ch == 'D' || ch == 'd') ch = 'E';
            t.t = T_NUM;
            t.n = atof(num.c_str());
            t.nt = dbl ? VT_DOUBLE : (num.find_first_of(".Ee") == std::string::npos && fabs(t.n) <= 32767) ? VT_INT
                       : (num.find_first_of(".Ee") == std::string::npos && fabs(t.n) <= 2147483647.0) ? VT_LONG : VT_SINGLE;
            if (num.size() > 7 && num.find_first_of("Ee") == std::string::npos && t.nt == VT_SINGLE) t.nt = VT_DOUBLE;
            if (i < n && std::string("%&!#").find(l[i]) != std::string::npos) t.nt = suffixType(l[i++]);
            out.push_back(t);
            continue;
        }
        if (c == '&' && i + 1 < n && (toupper((unsigned char)l[i + 1]) == 'H' || toupper((unsigned char)l[i + 1]) == 'O' || isdigit((unsigned char)l[i + 1]))) {
            int base = toupper((unsigned char)l[i + 1]) == 'H' ? 16 : 8;
            i += isdigit((unsigned char)l[i + 1]) ? 1 : 2;
            long long v = 0;
            while (i < n && isxdigit((unsigned char)l[i]) && (base == 16 || (l[i] >= '0' && l[i] <= '7'))) {
                v = v * base + (isdigit((unsigned char)l[i]) ? l[i] - '0' : toupper((unsigned char)l[i]) - 'A' + 10);
                ++i;
            }
            bool lng = false;
            if (i < n && l[i] == '&') {
                lng = true;
                ++i;
            } else if (i < n && l[i] == '%') ++i;
            if (!lng && v <= 0xFFFF && v > 0x7FFF) v -= 0x10000;  // &HFFFF is -1
            t.t = T_NUM;
            t.n = (double)v;
            t.nt = lng || v > 0xFFFF ? VT_LONG : VT_INT;
            out.push_back(t);
            continue;
        }
        if (isalpha((unsigned char)c)) {
            size_t s = i;
            while (i < n && (isalnum((unsigned char)l[i]) || l[i] == '.' || l[i] == '_')) ++i;
            std::string id = upperS(l.substr(s, i - s));
            while (!id.empty() && id.back() == '.') {  // "X." is not a name
                id.pop_back();
                --i;
            }
            if (!isKeyword(id) && i < n && std::string("%&!#$").find(l[i]) != std::string::npos) id += l[i++];
            else if (i < n && l[i] == '$' && (id == "MID" || id == "LEFT" || id == "RIGHT" || id == "STRING" || id == "INPUT" ||
                                             id == "ENVIRON" || id == "COMMAND" || id == "DATE" || id == "TIME" ||
                                             builtin(id + "$")))
                id += l[i++];
            t.t = T_ID;
            t.s = id;
            out.push_back(t);
            if (id == "REM") break;  // the rest is a comment
            continue;
        }
        t.t = T_OP;
        if (i + 1 < n) {
            std::string two = l.substr(i, 2);
            if (two == "<=" || two == ">=" || two == "<>" || two == "=<" || two == "=>" || two == "><") {
                t.s = two == "=<" ? "<=" : two == "=>" ? ">=" : two == "><" ? "<>" : two;
                out.push_back(t);
                i += 2;
                continue;
            }
        }
        if (std::string("+-*/\\^=<>(),;:#.?").find(c) == std::string::npos) {
            bad = std::string(1, c);
            return false;
        }
        t.s = std::string(1, c);
        if (c == '?') {  // ? is PRINT
            t.t = T_ID;
            t.s = "PRINT";
        }
        out.push_back(t);
        ++i;
    }
    return true;
}

// ---------------------------------------------------------------- the parser
struct Decl {
    Vt vt = VT_SINGLE;
    int recType = -1, fixedLen = 0;
};

struct Blk {
    enum Kind { B_IF, B_FOR, B_WHILE, B_DO, B_SELECT } kind;
    int jf = -1;                 // IF: the pending JMPF; FOR: FOR_INIT; SELECT: the pending CASE_TEST
    std::vector<int> ends;       // jumps to the end (ELSEIF / ELSE / CASE bodies / EXIT)
    int top = 0;                 // WHILE / DO: the loop's first instruction; FOR: the body
    int slot = -1;
    bool sawElse = false, sawCase = false;
    int line = 0;
};

class Parser {
public:
    Parser(Program& p, Error& e) : P(p), err(e) {}
    bool run(const std::string& src);

private:
    Program& P;
    Error& err;
    std::vector<Tok> t;
    size_t i = 0;
    int line = 0;
    Proc* cur = nullptr;
    std::vector<Blk> blocks;
    char defType[26];
    char modDefType[26];
    std::map<std::string, Decl> modScalars, modArrays, procScalars, procArrays;
    std::map<std::string, Value> procConsts;
    std::vector<std::pair<Proc*, std::map<std::string, Value>>> procConstSets;
    struct ProcDecls {
        Proc* p;
        std::map<std::string, Decl> scalars, arrays;
    };
    std::vector<ProcDecls> decls;
    bool inType = false;
    TypeDef curType;

    // ---- tokens
    const Tok& peek(size_t k = 0) const {
        static Tok eol;
        return i + k < t.size() ? t[i + k] : eol;
    }
    bool atEnd() const { return i >= t.size() || (t[i].t == T_OP && (t[i].s == ":" || t[i].s == "'")) || (t[i].t == T_ID && t[i].s == "ELSE"); }
    bool isOp(const char* s, size_t k = 0) const { return peek(k).t == T_OP && peek(k).s == s; }
    bool isId(const char* s, size_t k = 0) const { return peek(k).t == T_ID && peek(k).s == s; }
    bool takeOp(const char* s) {
        if (isOp(s)) {
            ++i;
            return true;
        }
        return false;
    }
    bool takeId(const char* s) {
        if (isId(s)) {
            ++i;
            return true;
        }
        return false;
    }
    [[noreturn]] void syntax(const std::string& m = "") { fail(2, m); }
    void needOp(const char* s) {
        if (!takeOp(s)) syntax(std::string("Expected: ") + s);
    }
    void needId(const char* s) {
        if (!takeId(s)) syntax(std::string("Expected: ") + s);
    }
    std::string ident() {
        if (peek().t != T_ID) syntax("Expected: identifier");
        return t[i++].s;
    }

    // ---- names and types
    Vt defaultType(const std::string& name) const {
        char c = name.empty() ? 'A' : name[0];
        if (c < 'A' || c > 'Z') return VT_SINGLE;
        return (Vt)defType[c - 'A'];
    }
    const Decl* findDecl(const std::string& name, bool array) const {
        const auto& pm = array ? procArrays : procScalars;
        auto it = pm.find(name);
        if (it != pm.end()) return &it->second;
        const auto& mm = array ? modArrays : modScalars;
        it = mm.find(name);
        if (it != mm.end()) {
            if (cur == &P.main) return &it->second;
            // inside a procedure, module declarations count when shared
            for (const auto& s : cur->shared)
                if (s == name) return &it->second;
            for (const auto& s : P.sharedModule)
                if (s == name) return &it->second;
        }
        return nullptr;
    }
    // the variable's key: the name with its type (X -> X! by default, X$ ...; records X@)
    std::string key(const std::string& name, bool array, Decl* out = nullptr) {
        Decl d;
        std::string k = name;
        if (hasSuffix(name)) d.vt = suffixType(name.back());
        else if (const Decl* dd = findDecl(name, array)) {
            d = *dd;
            k += typeSuffix(d.vt);
        } else {
            d.vt = defaultType(name);
            k += typeSuffix(d.vt);
        }
        if (hasSuffix(name)) {
            std::string base = name.substr(0, name.size() - 1);
            if (const Decl* dd = findDecl(base, array))
                if (dd->vt == d.vt) d = *dd;   // DIM S AS STRING * 8: S$ is the same variable
        }
        if (out) *out = d;
        return k;
    }
    Decl parseAsType() {  // after AS
        Decl d;
        std::string tn = ident();
        if (tn == "INTEGER") d.vt = VT_INT;
        else if (tn == "LONG") d.vt = VT_LONG;
        else if (tn == "SINGLE") d.vt = VT_SINGLE;
        else if (tn == "DOUBLE") d.vt = VT_DOUBLE;
        else if (tn == "STRING") {
            d.vt = VT_STRING;
            if (takeOp("*")) {
                if (peek().t != T_NUM) syntax();
                d.fixedLen = (int)t[i++].n;
            }
        } else if (tn == "ANY") d.vt = VT_SINGLE;
        else {
            d.vt = VT_RECORD;
            for (size_t k = 0; k < P.types.size(); ++k)
                if (P.types[k].name == tn) d.recType = (int)k;
            if (d.recType < 0) fail(2, "Type not defined: " + tn);
        }
        return d;
    }

    // ---- code
    int here() const { return (int)cur->code.size(); }
    int emit(Instr::Op op, NodeP n = nullptr, int target = -1, int slot = -1) {
        Instr in;
        in.op = op;
        in.node = n;
        in.target = target;
        in.slot = slot;
        in.line = line;
        cur->code.push_back(in);
        return here() - 1;
    }
    void patch(int at, int to) {
        if (at >= 0) cur->code[at].target = to;
    }
    std::map<int, std::string> pendingLabels;   // instruction -> label it jumps to (resolved per procedure)

    // ---- expressions
    NodeP expr() { return impExpr(); }
    NodeP bin(int op, NodeP a, NodeP b) {
        NodeP n = mk(N_BINOP, line);
        n->op = op;
        n->a = {a, b};
        return n;
    }
    NodeP impExpr() {
        NodeP l = eqvExpr();
        while (takeId("IMP")) l = bin(O_IMP, l, eqvExpr());
        return l;
    }
    NodeP eqvExpr() {
        NodeP l = xorExpr();
        while (takeId("EQV")) l = bin(O_EQV, l, xorExpr());
        return l;
    }
    NodeP xorExpr() {
        NodeP l = orExpr();
        while (takeId("XOR")) l = bin(O_XOR, l, orExpr());
        return l;
    }
    NodeP orExpr() {
        NodeP l = andExpr();
        while (takeId("OR")) l = bin(O_OR, l, andExpr());
        return l;
    }
    NodeP andExpr() {
        NodeP l = notExpr();
        while (takeId("AND")) l = bin(O_AND, l, notExpr());
        return l;
    }
    NodeP notExpr() {
        if (takeId("NOT")) {
            NodeP n = mk(N_UNOP, line);
            n->op = O_NOT;
            n->a = {notExpr()};
            return n;
        }
        return relExpr();
    }
    NodeP relExpr() {
        NodeP l = addExpr();
        for (;;) {
            int op = -1;
            if (isOp("=")) op = O_EQ;
            else if (isOp("<>")) op = O_NE;
            else if (isOp("<")) op = O_LT;
            else if (isOp(">")) op = O_GT;
            else if (isOp("<=")) op = O_LE;
            else if (isOp(">=")) op = O_GE;
            if (op < 0) return l;
            ++i;
            l = bin(op, l, addExpr());
        }
    }
    NodeP addExpr() {
        NodeP l = modExpr();
        for (;;) {
            if (takeOp("+")) l = bin(O_ADD, l, modExpr());
            else if (takeOp("-")) l = bin(O_SUB, l, modExpr());
            else return l;
        }
    }
    NodeP modExpr() {
        NodeP l = idivExpr();
        while (takeId("MOD")) l = bin(O_MOD, l, idivExpr());
        return l;
    }
    NodeP idivExpr() {
        NodeP l = mulExpr();
        while (takeOp("\\")) l = bin(O_IDIV, l, mulExpr());
        return l;
    }
    NodeP mulExpr() {
        NodeP l = negExpr();
        for (;;) {
            if (takeOp("*")) l = bin(O_MUL, l, negExpr());
            else if (takeOp("/")) l = bin(O_DIV, l, negExpr());
            else return l;
        }
    }
    NodeP negExpr() {
        if (takeOp("-")) {
            NodeP n = mk(N_UNOP, line);
            n->op = O_NEG;
            n->a = {negExpr()};
            return n;
        }
        if (takeOp("+")) return negExpr();
        return powExpr();
    }
    NodeP powExpr() {
        NodeP l = primary();
        while (takeOp("^")) {
            NodeP r;
            if (takeOp("-")) {  // 2 ^ -1
                r = mk(N_UNOP, line);
                r->op = O_NEG;
                r->a = {primary()};
            } else r = primary();
            l = bin(O_POW, l, r);
        }
        return l;
    }
    std::vector<NodeP> args() {  // after "("
        std::vector<NodeP> v;
        if (takeOp(")")) return v;
        for (;;) {
            v.push_back(expr());
            if (takeOp(")")) return v;
            needOp(",");
        }
    }
    NodeP primary() {
        const Tok& tk = peek();
        if (tk.t == T_NUM) {
            ++i;
            NodeP n = mk(N_NUM, line);
            n->num = tk.n;
            n->vt = tk.nt;
            return n;
        }
        if (tk.t == T_STR) {
            ++i;
            NodeP n = mk(N_STR, line);
            n->str = tk.s;
            n->vt = VT_STRING;
            return n;
        }
        if (takeOp("(")) {
            NodeP n = expr();
            needOp(")");
            n->flags |= 4;  // in parentheses: an argument passed by value
            return n;
        }
        if (tk.t == T_ID) {
            std::string name = tk.s;
            if (isKeyword(name) && !builtin(name) && name != "SCREEN" && name != "STRING") syntax("Expected: expression");
            ++i;
            if (const BiInfo* b = builtin(name)) {
                NodeP n = mk(N_BUILTIN, line);
                n->op = b->id;
                n->vt = b->str ? VT_STRING : VT_DOUBLE;
                if (takeOp("(")) {
                    if (b->id == B_LBOUND || b->id == B_UBOUND) {  // LBOUND(a [, dim]): the array by name
                        std::string an = ident();
                        NodeP arr = mk(N_INDEX, line);
                        arr->raw = an;
                        arr->str = key(an, true);
                        arr->flags = 1;  // the whole array
                        n->a.push_back(arr);
                        if (takeOp(",")) n->a.push_back(expr());
                        needOp(")");
                    } else if (b->id == B_EOF || b->id == B_LOF || b->id == B_LOC) {
                        takeOp("#");
                        n->a.push_back(expr());
                        needOp(")");
                    } else if (b->id == B_INPUTS) {   // INPUT$(n [, #f])
                        n->a.push_back(expr());
                        if (takeOp(",")) {
                            takeOp("#");
                            n->a.push_back(expr());
                        }
                        needOp(")");
                    } else n->a = args();
                } else if (b->minArgs > 0) syntax("Expected: (");
                if ((int)n->a.size() < b->minArgs || (int)n->a.size() > b->maxArgs) fail(37);
                return n;
            }
            if (name == "STRING") syntax();
            // FN functions of DEF FN, functions, arrays, variables
            if (takeOp("(")) {
                NodeP n = mk(N_INDEX, line);
                n->raw = name;
                n->a = args();
                if (n->a.empty()) {  // A() is the whole array (an argument)
                    n->flags = 1;
                }
                n->str = key(name, true);
                return fieldsAfter(n);
            }
            return varRef(name);
        }
        if (tk.t == T_OP && tk.s == "'") syntax("Expected: expression");
        syntax("Expected: expression");
    }
    // .FIELD after an array element
    NodeP fieldsAfter(NodeP base) {
        while (isOp(".") && peek(1).t == T_ID) {
            ++i;
            NodeP f = mk(N_FIELD, line);
            f->str = ident();
            f->a = {base};
            base = f;
        }
        return base;
    }
    // a name: a variable, or a record's fields (P.X.Y)
    NodeP varRef(const std::string& name) {
        size_t dot = name.find('.');
        if (dot != std::string::npos) {
            std::string base = name.substr(0, dot);
            const Decl* d = findDecl(base, false);
            if (d && d->vt == VT_RECORD) {
                NodeP n = mk(N_VAR, line);
                n->raw = base;
                n->str = base + "@";
                std::string rest = name.substr(dot + 1);
                size_t s = 0;
                while (s <= rest.size()) {
                    size_t e = rest.find('.', s);
                    NodeP f = mk(N_FIELD, line);
                    f->str = rest.substr(s, e == std::string::npos ? std::string::npos : e - s);
                    f->a = {n};
                    n = f;
                    if (e == std::string::npos) break;
                    s = e + 1;
                }
                return n;
            }
        }
        NodeP n = mk(N_VAR, line);
        n->raw = name;
        Decl d;
        n->str = key(name, false, &d);
        if (d.vt == VT_RECORD) n->str = name + "@";
        return n;
    }
    // an lvalue: a variable, an array element, a field
    NodeP target() {
        std::string name = ident();
        if (takeOp("(")) {
            NodeP n = mk(N_INDEX, line);
            n->raw = name;
            n->a = args();
            n->str = key(name, true);
            return fieldsAfter(n);
        }
        return varRef(name);
    }

    // ---- statements
    void statement();
    void printStmt(NodeP n);
    void dimStmt(bool redim, bool shared);
    void ifStmt();
    NodeP coords(bool& step);
    void endBlock(const std::string& what);
    void defType_(Vt v);
    NodeP gotoTarget();
    void subStmt(bool fn);
    void endProc();
    void openStmt();
    void lineStmt();
    void caseStmt();
    void finishProc(Proc* p, std::map<std::string, Decl>& sc, std::map<std::string, Decl>& ar, bool isMain);
    void resolveNode(NodeP& n, Proc* p, std::map<std::string, int>& vs, std::map<std::string, int>& as,
                     const std::map<std::string, Value>& consts);
    bool isShared(Proc* p, const std::string& baseName);
    Blk& block(Blk::Kind k, int code, const char* what) {
        for (size_t b = blocks.size(); b-- > 0;)
            if (blocks[b].kind == k) {
                if (b != blocks.size() - 1) fail(code, what);
                return blocks[b];
            }
        fail(code, what);
    }
    std::string labelName(const Tok& tk) {
        if (tk.t == T_NUM) {
            char b[32];
            snprintf(b, sizeof b, "%.0f", tk.n);
            return b;
        }
        return tk.s;
    }
    void defineLabel(const std::string& name) {
        if (cur->labels.count(name)) fail(33);
        cur->labels[name] = here();
        P.dataLabels[name] = P.data.size();
    }
};

void Parser::defType_(Vt v) {
    for (;;) {
        std::string a = ident();
        char from = a[0], to = from;
        if (takeOp("-")) to = ident()[0];
        for (char c = from; c <= to && c <= 'Z'; ++c) defType[c - 'A'] = (char)v;
        if (!takeOp(",")) break;
    }
}

NodeP Parser::gotoTarget() {
    const Tok& tk = peek();
    if (tk.t != T_NUM && tk.t != T_ID) syntax("Expected: label or line number");
    ++i;
    NodeP n = mk(N_STR, line);
    n->str = labelName(tk);
    return n;
}

NodeP Parser::coords(bool& step) {  // [STEP] (x, y)
    step = takeId("STEP");
    needOp("(");
    NodeP n = mk(N_SEP, line);
    n->a.push_back(expr());
    needOp(",");
    n->a.push_back(expr());
    needOp(")");
    return n;
}

void Parser::printStmt(NodeP n) {
    // PRINT [#f,] [USING fmt;] items: separators are N_SEP nodes (op ';' or ',')
    if (takeOp("#")) {
        n->a.push_back(expr());
        n->flags |= 1;  // to a file: a[0] is the file number
        needOp(",");
    }
    if (takeId("USING")) {
        n->flags |= 2;
        NodeP f = expr();
        n->a.push_back(f);
        if (!takeOp(";")) needOp(",");
    }
    while (!atEnd()) {
        if (isOp(";") || isOp(",")) {
            NodeP s = mk(N_SEP, line);
            s->op = t[i].s[0];
            ++i;
            n->a.push_back(s);
            continue;
        }
        n->a.push_back(expr());
    }
}

void Parser::dimStmt(bool redim, bool shared) {
    // DIM [SHARED] name[(bounds)] [AS type], ...   bounds: [lo TO] hi, ...
    if (takeId("SHARED")) shared = true;
    takeId("PRESERVE");
    for (;;) {
        std::string name = ident();
        NodeP n = mk(S_DIM, line);
        n->raw = name;
        n->flags = redim ? 1 : 0;
        bool arr = false;
        if (takeOp("(")) {
            arr = true;
            if (!takeOp(")")) {
                for (;;) {
                    NodeP lo = expr(), hi;
                    if (takeId("TO")) hi = expr();
                    else {
                        hi = lo;
                        lo = nullptr;
                    }
                    NodeP pair = mk(N_SEP, line);
                    pair->a = {lo, hi};
                    n->a.push_back(pair);
                    if (takeOp(")")) break;
                    needOp(",");
                }
            } else n->flags |= 4;  // DIM A(): a dynamic array, sized by REDIM later
        }
        Decl d;
        bool typed = false;
        if (takeId("AS")) {
            d = parseAsType();
            typed = true;
        } else d.vt = hasSuffix(name) ? suffixType(name.back()) : defaultType(name);
        std::string base = hasSuffix(name) ? name.substr(0, name.size() - 1) : name;
        if (typed || !findDecl(base, arr)) {
            auto& m = cur == &P.main ? (arr ? modArrays : modScalars) : (arr ? procArrays : procScalars);
            m[base] = d;
            if (hasSuffix(name)) m[name] = d;
        }
        if (shared && cur == &P.main) {
            P.sharedModule.push_back(base);
            P.sharedModule.push_back(name);
        }
        n->vt = d.vt;
        n->recType = d.recType;
        n->fixedLen = d.fixedLen;
        n->str = arr ? key(name, true) : (d.vt == VT_RECORD ? base + "@" : key(name, false));
        n->op = arr ? 1 : 0;
        emit(Instr::STMT, n);
        if (!takeOp(",")) break;
    }
}

void Parser::ifStmt() {
    NodeP cond = expr();
    if (takeId("GOTO")) {  // IF c GOTO label
        NodeP l = gotoTarget();
        int j = emit(Instr::JMPT, cond);
        pendingLabels[j] = l->str;
        if (takeId("ELSE")) {
            statement();
            while (takeOp(":")) statement();
        }
        return;
    }
    needId("THEN");
    if (atEnd() && !isId("ELSE")) {  // a block IF
        if (peek().t == T_OP && peek().s == "'") i = t.size();
        Blk b;
        b.kind = Blk::B_IF;
        b.line = line;
        b.jf = emit(Instr::JMPF, cond);
        blocks.push_back(b);
        return;
    }
    // a single-line IF: IF c THEN stmts [ELSE stmts]   (a number after THEN / ELSE is GOTO)
    int jf = emit(Instr::JMPF, cond);
    auto part = [&] {
        if (peek().t == T_NUM) {
            NodeP l = gotoTarget();
            int j = emit(Instr::JMP);
            pendingLabels[j] = l->str;
            return;
        }
        statement();
        while (takeOp(":") && !isId("ELSE")) statement();
    };
    part();
    if (takeId("ELSE")) {
        int je = emit(Instr::JMP);
        patch(jf, here());
        part();
        patch(je, here());
    } else patch(jf, here());
}

void Parser::caseStmt() {
    Blk& b = block(Blk::B_SELECT, 87, "CASE without SELECT CASE");
    if (b.sawCase) b.ends.push_back(emit(Instr::JMP));
    patch(b.jf, here());
    b.jf = -1;
    b.sawCase = true;
    if (takeId("ELSE")) return;
    // the tests: values, ranges (a TO b), IS op value
    NodeP list = mk(N_SEP, line);
    for (;;) {
        NodeP c = mk(N_SEP, line);
        if (takeId("IS")) {
            int op = -1;
            if (takeOp("=")) op = O_EQ;
            else if (takeOp("<>")) op = O_NE;
            else if (takeOp("<=")) op = O_LE;
            else if (takeOp(">=")) op = O_GE;
            else if (takeOp("<")) op = O_LT;
            else if (takeOp(">")) op = O_GT;
            else syntax();
            c->op = 1;
            c->flags = op;
            c->a = {expr()};
        } else {
            NodeP a = expr();
            if (takeId("TO")) {
                c->op = 2;
                c->a = {a, expr()};
            } else {
                c->op = 0;
                c->a = {a};
            }
        }
        list->a.push_back(c);
        if (!takeOp(",")) break;
    }
    b.jf = emit(Instr::CASE_TEST, list, -1, b.slot);
}

void Parser::openStmt() {
    // OPEN file FOR mode AS [#]n [LEN = l]     or OPEN mode$, [#]n, file$
    NodeP n = mk(S_OPEN, line);
    NodeP f = expr();
    if (takeOp(",")) {  // the old form
        takeOp("#");
        NodeP num = expr();
        needOp(",");
        NodeP file = expr();
        n->a = {file, num, f};
        n->op = 9;
        emit(Instr::STMT, n);
        return;
    }
    int mode = 1;  // 1 input, 2 output, 3 append, 4 binary, 5 random
    if (takeId("FOR")) {
        std::string m = ident();
        mode = m == "INPUT" ? 1 : m == "OUTPUT" ? 2 : m == "APPEND" ? 3 : m == "BINARY" ? 4 : m == "RANDOM" ? 5 : 0;
        if (!mode) syntax();
    } else mode = 5;
    if (takeId("ACCESS")) {
        while (!isId("AS") && !atEnd()) ++i;
    }
    takeId("SHARED");
    takeId("LOCK");
    needId("AS");
    takeOp("#");
    NodeP num = expr();
    if (takeId("LEN")) {
        needOp("=");
        expr();
    }
    n->op = mode;
    n->a = {f, num};
    emit(Instr::STMT, n);
}

void Parser::lineStmt() {
    // LINE [[STEP](x1,y1)]-[STEP](x2,y2) [,[color] [,[B|BF] [,style]]]
    NodeP n = mk(S_LINE, line);
    bool s1 = false, s2 = false;
    NodeP p1, p2;
    if (!isOp("-")) p1 = coords(s1);
    needOp("-");
    p2 = coords(s2);
    NodeP color, style;
    int box = 0;
    if (takeOp(",")) {
        if (!isOp(",") && !atEnd()) color = expr();
        if (takeOp(",")) {
            if (isId("B")) {
                ++i;
                box = 1;
            } else if (isId("BF")) {
                ++i;
                box = 2;
            }
            if (takeOp(",")) style = expr();
        }
    }
    n->a = {p1, p2, color, style};
    n->op = box;
    n->flags = (s1 ? 1 : 0) | (s2 ? 2 : 0);
    emit(Instr::STMT, n);
}

void Parser::subStmt(bool fn) {
    if (cur != &P.main) fail(2, "SUB or FUNCTION inside another");
    if (!blocks.empty()) fail(80);
    std::string name = ident();
    auto pr = std::make_shared<Proc>();
    pr->name = name;
    pr->isFunction = fn;
    pr->line = line;
    if (fn) pr->retType = hasSuffix(name) ? suffixType(name.back()) : defaultType(name);
    P.procs[hasSuffix(name) && fn ? name.substr(0, name.size() - 1) : name] = pr;
    if (fn && hasSuffix(name)) P.procs[name] = pr;
    cur = pr.get();
    procScalars.clear();
    procArrays.clear();
    procConsts.clear();
    pendingLabels.clear();
    if (takeOp("(")) {
        if (!takeOp(")")) {
            for (;;) {
                takeId("BYVAL");
                Proc::Param pa;
                pa.name = ident();
                if (takeOp("(")) {
                    needOp(")");
                    pa.array = true;
                }
                Decl d;
                if (takeId("AS")) d = parseAsType();
                else d.vt = hasSuffix(pa.name) ? suffixType(pa.name.back()) : defaultType(pa.name);
                pa.vt = d.vt;
                pa.recType = d.recType;
                std::string base = hasSuffix(pa.name) ? pa.name.substr(0, pa.name.size() - 1) : pa.name;
                (pa.array ? procArrays : procScalars)[base] = d;
                pr->params.push_back(pa);
                if (takeOp(")")) break;
                needOp(",");
            }
        }
    }
    if (takeId("STATIC")) pr->isStatic = true;
    if (fn) pr->retKey = hasSuffix(name) ? name : name + typeSuffix(pr->retType);
}

void Parser::endProc() {
    if (cur == &P.main) fail(2, "END SUB without SUB");
    if (!blocks.empty()) {
        Blk& b = blocks.back();
        fail(b.kind == Blk::B_IF ? 80 : b.kind == Blk::B_FOR ? 26 : b.kind == Blk::B_WHILE ? 29 : b.kind == Blk::B_DO ? 83 : 85);
    }
    emit(Instr::EXIT_PROC);
    // labels in this procedure
    for (auto& pl : pendingLabels) {
        auto it = cur->labels.find(pl.second);
        if (it == cur->labels.end()) {
            line = cur->code[pl.first].line;
            fail(8, pl.second);
        }
        cur->code[pl.first].target = it->second;
    }
    pendingLabels.clear();
    decls.push_back({cur, procScalars, procArrays});
    procConstSets.push_back({cur, procConsts});
    cur = &P.main;
    memcpy(defType, modDefType, sizeof defType);
}

void Parser::endBlock(const std::string& what) {
    if (what == "IF") {
        Blk& b = block(Blk::B_IF, 81, "END IF without block IF");
        patch(b.jf, here());
        for (int e : b.ends) patch(e, here());
        blocks.pop_back();
    } else if (what == "SELECT") {
        Blk& b = block(Blk::B_SELECT, 86, "END SELECT without SELECT");
        patch(b.jf, here());
        for (int e : b.ends) patch(e, here());
        blocks.pop_back();
    } else if (what == "SUB" || what == "FUNCTION") endProc();
    else if (what == "TYPE") {
        if (!inType) syntax();
        inType = false;
        P.types.push_back(curType);
    } else if (what == "DEF") {
        emit(Instr::EXIT_PROC);
    } else syntax();
}

void Parser::statement() {
    if (isId("ELSE") && !blocks.empty() && blocks.back().kind == Blk::B_IF) {  // a block IF's ELSE
        ++i;
        Blk& b = blocks.back();
        b.ends.push_back(emit(Instr::JMP));
        patch(b.jf, here());
        b.jf = -1;
        b.sawElse = true;
        return;
    }
    if (atEnd()) {
        if (isId("ELSE")) fail(82);
        return;
    }
    const Tok tk = peek();
    if (tk.t == T_OP && tk.s == "'") {
        i = t.size();
        return;
    }
    if (inType) {  // TYPE ... END TYPE: field AS type
        if (takeId("END")) {
            needId("TYPE");
            endBlock("TYPE");
            return;
        }
        TypeDef::Field f;
        f.name = ident();
        needId("AS");
        Decl d = parseAsType();
        f.vt = d.vt;
        f.recType = d.recType;
        f.fixedLen = d.fixedLen;
        curType.fields.push_back(f);
        return;
    }
    if (tk.t != T_ID) syntax();
    std::string kw = tk.s;
    ++i;
    NodeP n;
    auto simple = [&](NK k) {
        n = mk(k, line);
        while (!atEnd()) {
            if (takeOp(",")) {
                n->a.push_back(nullptr);
                continue;
            }
            n->a.push_back(expr());
            if (!takeOp(",")) break;
            if (atEnd()) n->a.push_back(nullptr);
        }
        emit(Instr::STMT, n);
    };
    if (kw == "REM") {
        i = t.size();
        return;
    }
    if (kw == "PRINT" || kw == "LPRINT") {
        n = mk(S_PRINT, line);
        if (kw == "LPRINT") n->flags |= 8;
        printStmt(n);
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "WRITE") {
        n = mk(S_WRITE, line);
        if (takeOp("#")) {
            n->flags |= 1;
            n->a.push_back(expr());
            if (!atEnd()) needOp(",");
        }
        while (!atEnd()) {
            n->a.push_back(expr());
            if (!takeOp(",")) break;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "INPUT" || (kw == "LINE" && isId("INPUT"))) {
        bool lineIn = kw == "LINE";
        if (lineIn) ++i;
        n = mk(lineIn ? S_LINEINPUT : S_INPUT, line);
        if (takeOp("#")) {  // from a file
            n->flags |= 1;
            n->a.push_back(expr());
            needOp(",");
        } else {
            if (takeOp(";")) n->flags |= 2;  // no new line after the input
            if (peek().t == T_STR && (peek(1).s == ";" || peek(1).s == ",")) {
                n->str = t[i].s;
                n->flags |= 4;  // a prompt
                if (t[i + 1].s == ";") n->flags |= 8;  // "; " adds "? "
                i += 2;
            } else n->flags |= 8;
        }
        while (!atEnd()) {
            n->a.push_back(target());
            if (!takeOp(",")) break;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "LET") {
        kw = ident();
        --i;
        statement();
        return;
    }
    if (kw == "IF") {
        ifStmt();
        return;
    }
    if (kw == "ELSEIF") {
        Blk& b = block(Blk::B_IF, 82, "ELSEIF without IF");
        if (b.sawElse) syntax();
        b.ends.push_back(emit(Instr::JMP));
        patch(b.jf, here());
        NodeP c = expr();
        needId("THEN");
        b.jf = emit(Instr::JMPF, c);
        return;
    }
    if (kw == "ELSE") {
        Blk& b = block(Blk::B_IF, 82, "ELSE without IF");
        b.ends.push_back(emit(Instr::JMP));
        patch(b.jf, here());
        b.jf = -1;
        b.sawElse = true;
        return;
    }
    if (kw == "END") {
        if (atEnd()) {
            emit(Instr::END);
            return;
        }
        std::string w = ident();
        endBlock(w);
        return;
    }
    if (kw == "FOR") {
        NodeP fn = mk(N_SEP, line);
        NodeP v = target();
        needOp("=");
        NodeP from = expr();
        needId("TO");
        NodeP to = expr();
        NodeP step;
        if (takeId("STEP")) step = expr();
        fn->a = {v, from, to, step};
        Blk b;
        b.kind = Blk::B_FOR;
        b.line = line;
        b.slot = cur->stateSlots++;
        b.jf = emit(Instr::FOR_INIT, fn, -1, b.slot);
        b.top = here();
        blocks.push_back(b);
        return;
    }
    if (kw == "NEXT") {
        // NEXT [v [, w]]: one or more loops end
        int count = 1;
        if (!atEnd()) {
            count = 0;
            for (;;) {
                target();
                ++count;
                if (!takeOp(",")) break;
            }
        }
        for (int c = 0; c < count; ++c) {
            if (blocks.empty() || blocks.back().kind != Blk::B_FOR) fail(1);
            Blk b = blocks.back();
            blocks.pop_back();
            emit(Instr::FOR_NEXT, cur->code[b.jf].node, b.top, b.slot);
            patch(b.jf, here());
            for (int e : b.ends) patch(e, here());
        }
        return;
    }
    if (kw == "WHILE") {
        Blk b;
        b.kind = Blk::B_WHILE;
        b.line = line;
        b.top = here();
        b.jf = emit(Instr::JMPF, expr());
        blocks.push_back(b);
        return;
    }
    if (kw == "WEND") {
        if (blocks.empty() || blocks.back().kind != Blk::B_WHILE) fail(30);
        Blk b = blocks.back();
        blocks.pop_back();
        emit(Instr::JMP, nullptr, b.top);
        patch(b.jf, here());
        return;
    }
    if (kw == "DO") {
        Blk b;
        b.kind = Blk::B_DO;
        b.line = line;
        b.top = here();
        if (takeId("WHILE")) b.ends.push_back(emit(Instr::JMPF, expr()));
        else if (takeId("UNTIL")) b.ends.push_back(emit(Instr::JMPT, expr()));
        blocks.push_back(b);
        return;
    }
    if (kw == "LOOP") {
        if (blocks.empty() || blocks.back().kind != Blk::B_DO) fail(84);
        Blk b = blocks.back();
        blocks.pop_back();
        if (takeId("WHILE")) emit(Instr::JMPT, expr(), b.top);
        else if (takeId("UNTIL")) emit(Instr::JMPF, expr(), b.top);
        else emit(Instr::JMP, nullptr, b.top);
        for (int e : b.ends) patch(e, here());
        return;
    }
    if (kw == "EXIT") {
        std::string w = ident();
        if (w == "SUB" || w == "FUNCTION" || w == "DEF") {
            emit(Instr::EXIT_PROC);
            return;
        }
        Blk::Kind k = w == "FOR" ? Blk::B_FOR : w == "DO" ? Blk::B_DO : Blk::B_IF;
        if (k == Blk::B_IF) syntax();
        for (size_t b = blocks.size(); b-- > 0;)
            if (blocks[b].kind == k) {
                blocks[b].ends.push_back(emit(Instr::JMP));
                return;
            }
        fail(2, "EXIT " + w + " not within " + w);
    }
    if (kw == "SELECT") {
        needId("CASE");
        Blk b;
        b.kind = Blk::B_SELECT;
        b.line = line;
        b.slot = cur->stateSlots++;
        emit(Instr::SELECT_SET, expr(), -1, b.slot);
        blocks.push_back(b);
        return;
    }
    if (kw == "CASE") {
        caseStmt();
        return;
    }
    if (kw == "GOTO" || kw == "GOSUB") {
        NodeP l = gotoTarget();
        int j = emit(kw == "GOTO" ? Instr::JMP : Instr::GOSUB);
        pendingLabels[j] = l->str;
        return;
    }
    if (kw == "RETURN") {
        n = mk(N_STR, line);
        if (!atEnd()) n->str = gotoTarget()->str;
        emit(Instr::RETURN, n);
        return;
    }
    if (kw == "ON") {
        if (takeId("ERROR")) {
            needId("GOTO");
            n = mk(S_ONERROR, line);
            n->str = gotoTarget()->str;
            emit(Instr::STMT, n);
            return;
        }
        if (takeId("KEY") || takeId("TIMER") || takeId("PLAY") || takeId("COM") || takeId("PEN") || takeId("STRIG")) {
            i = t.size();  // event trapping: not here
            return;
        }
        n = mk(S_ONGOTO, line);
        NodeP e = expr();
        if (takeId("GOSUB")) n->op = 1;
        else needId("GOTO");
        n->a.push_back(e);
        for (;;) {
            n->a.push_back(gotoTarget());
            if (!takeOp(",")) break;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "RESUME") {
        n = mk(S_RESUME, line);
        if (takeId("NEXT")) n->op = 1;
        else if (!atEnd()) {
            n->op = 2;
            n->str = gotoTarget()->str;
            if (n->str == "0") n->op = 0;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "ERROR") {
        n = mk(S_ERROR, line);
        n->a = {expr()};
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "STOP") {
        emit(Instr::STOP);
        return;
    }
    if (kw == "SYSTEM") {
        emit(Instr::END);
        return;
    }
    if (kw == "DIM" || kw == "REDIM") {
        dimStmt(kw == "REDIM", false);
        return;
    }
    if (kw == "COMMON") {
        bool shared = takeId("SHARED");
        dimStmt(false, shared);
        return;
    }
    if (kw == "STATIC" || kw == "SHARED") {
        // inside a procedure: STATIC x (kept between calls) / SHARED x (the module's)
        for (;;) {
            std::string name = ident();
            bool arr = false;
            if (takeOp("(")) {
                needOp(")");
                arr = true;
            }
            Decl d;
            if (takeId("AS")) d = parseAsType();
            else d.vt = hasSuffix(name) ? suffixType(name.back()) : defaultType(name);
            std::string base = hasSuffix(name) ? name.substr(0, name.size() - 1) : name;
            if (kw == "SHARED") {
                cur->shared.push_back(base);
                cur->shared.push_back(name);
            } else {
                (arr ? procArrays : procScalars)[base] = d;
                cur->isStatic = true;  // simplest: the whole procedure keeps its variables
            }
            if (!takeOp(",")) break;
        }
        return;
    }
    if (kw == "CONST") {
        for (;;) {
            std::string name = ident();
            needOp("=");
            NodeP e = expr();
            // a constant expression: numbers, strings and other constants
            std::function<Value(NodeP)> ev = [&](NodeP x) -> Value {
                switch (x->k) {
                    case N_NUM: return Value::num(x->num, x->vt);
                    case N_STR: return Value::str(x->str);
                    case N_VAR: {
                        std::string b = hasSuffix(x->raw) ? x->raw.substr(0, x->raw.size() - 1) : x->raw;
                        auto it = procConsts.find(b);
                        if (it != procConsts.end()) return it->second;
                        it = P.consts.find(b);
                        if (it != P.consts.end()) return it->second;
                        syntax("Invalid constant");
                    }
                    case N_UNOP: {
                        Value v = ev(x->a[0]);
                        if (v.isStr()) fail(13);
                        return Value::num(x->op == O_NEG ? -v.n : (double)~(long long)v.n);
                    }
                    case N_BINOP: {
                        Value a = ev(x->a[0]), b = ev(x->a[1]);
                        if (a.isStr() && b.isStr() && x->op == O_ADD) return Value::str(a.s + b.s);
                        if (a.isStr() || b.isStr()) fail(13);
                        double l = a.n, r = b.n;
                        switch (x->op) {
                            case O_ADD: return Value::num(l + r);
                            case O_SUB: return Value::num(l - r);
                            case O_MUL: return Value::num(l * r);
                            case O_DIV:
                                if (r == 0) fail(11);
                                return Value::num(l / r);
                            case O_IDIV: return Value::num((double)((long long)std::llround(l) / (long long)std::llround(r)));
                            case O_POW: return Value::num(pow(l, r));
                            case O_AND: return Value::num((double)((long long)l & (long long)r));
                            case O_OR: return Value::num((double)((long long)l | (long long)r));
                            default: syntax("Invalid constant");
                        }
                    }
                    case N_BUILTIN:
                        if (x->op == B_CHR && x->a.size() == 1) {
                            Value v = ev(x->a[0]);
                            return Value::str(std::string(1, (char)(int)v.n));
                        }
                        syntax("Invalid constant");
                    default: syntax("Invalid constant");
                }
            };
            Value v = ev(e);
            std::string base = hasSuffix(name) ? name.substr(0, name.size() - 1) : name;
            if (cur == &P.main) P.consts[base] = v;
            else procConsts[base] = v;
            if (!takeOp(",")) break;
        }
        return;
    }
    if (kw == "DEFINT") return defType_(VT_INT);
    if (kw == "DEFLNG") return defType_(VT_LONG);
    if (kw == "DEFSNG") return defType_(VT_SINGLE);
    if (kw == "DEFDBL") return defType_(VT_DOUBLE);
    if (kw == "DEFSTR") return defType_(VT_STRING);
    if (kw == "TYPE") {
        if (cur != &P.main) syntax();
        inType = true;
        curType = TypeDef();
        curType.name = ident();
        return;
    }
    if (kw == "DECLARE") {
        i = t.size();
        return;
    }
    if (kw == "SUB" || kw == "FUNCTION") {
        subStmt(kw == "FUNCTION");
        return;
    }
    if (kw == "DEF") {
        if (takeId("SEG")) {
            if (takeOp("=")) expr();
            return;
        }
        // DEF FNname[(params)] = expr   (single line) or a block ending END DEF
        std::string name = ident();
        if (name.rfind("FN", 0) != 0) syntax();
        Proc* saved = cur;
        auto pr = std::make_shared<Proc>();
        pr->name = name;
        pr->isFunction = true;
        pr->line = line;
        pr->retType = hasSuffix(name) ? suffixType(name.back()) : defaultType(name);
        pr->retKey = hasSuffix(name) ? name : name + typeSuffix(pr->retType);
        P.procs[hasSuffix(name) ? name.substr(0, name.size() - 1) : name] = pr;
        if (hasSuffix(name)) P.procs[name] = pr;
        if (takeOp("(")) {
            if (!takeOp(")"))
                for (;;) {
                    Proc::Param pa;
                    pa.name = ident();
                    pa.vt = hasSuffix(pa.name) ? suffixType(pa.name.back()) : defaultType(pa.name);
                    pr->params.push_back(pa);
                    if (takeOp(")")) break;
                    needOp(",");
                }
        }
        auto ps = procScalars, pa = procArrays;
        procScalars.clear();
        procArrays.clear();
        cur = pr.get();
        if (takeOp("=")) {
            NodeP l = mk(S_LET, line);
            NodeP v = mk(N_VAR, line);
            v->raw = name;
            v->str = pr->retKey;
            l->a = {v, expr()};
            emit(Instr::STMT, l);
            emit(Instr::EXIT_PROC);
            decls.push_back({cur, procScalars, procArrays});
            procConstSets.push_back({cur, {}});
            cur = saved;
            procScalars = ps;
            procArrays = pa;
            return;
        }
        // a multi-line DEF FN: kept simple - until END DEF everything goes into it
        fail(73, "DEF FN blocks");
    }
    if (kw == "CALL") {
        std::string name = ident();
        n = mk(S_CALL, line);
        n->raw = name;
        if (takeOp("(")) n->a = args();
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "CLS") return simple(S_CLS);
    if (kw == "COLOR") return simple(S_COLOR);
    if (kw == "LOCATE") return simple(S_LOCATE);
    if (kw == "BEEP") return simple(S_BEEP);
    if (kw == "SOUND") return simple(S_SOUND);
    if (kw == "PLAY") return simple(S_PLAY);
    if (kw == "SLEEP") return simple(S_SLEEP);
    if (kw == "DRAW") return simple(S_DRAW);
    if (kw == "PALETTE") {
        if (takeId("USING")) {
            i = t.size();
            return;
        }
        return simple(S_PALETTE);
    }
    if (kw == "RANDOMIZE") return simple(S_RANDOMIZE);
    if (kw == "KILL") return simple(S_KILL);
    if (kw == "CLEAR" || kw == "WIDTH" || kw == "KEY" || kw == "POKE" || kw == "OUT" || kw == "WAIT" || kw == "SHELL" ||
        kw == "TRON" || kw == "TROFF" || kw == "PCOPY" || kw == "CHDIR" || kw == "MKDIR" || kw == "RMDIR" || kw == "FILES" ||
        kw == "RESET" || kw == "ON" || kw == "CHAIN" || kw == "RUN" || kw == "FIELD" || kw == "SEEK" || kw == "LOCK" ||
        kw == "UNLOCK" || kw == "TIMER" || kw == "IOCTL" || kw == "ENVIRON" || kw == "OPTION") {
        if (kw == "OPTION" && takeId("BASE")) {
            n = mk(S_NOP, line);
            n->op = 1;
            n->a = {expr()};
            emit(Instr::STMT, n);
            return;
        }
        if (kw == "CLEAR") {
            n = mk(S_CLEAR, line);
            emit(Instr::STMT, n);
        }
        while (!atEnd()) ++i;
        return;
    }
    if (kw == "ERASE") {
        n = mk(S_ERASE, line);
        for (;;) {
            std::string name = ident();
            NodeP a = mk(N_INDEX, line);
            a->raw = name;
            a->flags = 1;
            a->str = key(name, true);
            n->a.push_back(a);
            if (!takeOp(",")) break;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "READ") {
        n = mk(S_READ, line);
        for (;;) {
            n->a.push_back(target());
            if (!takeOp(",")) break;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "DATA") {  // collected at parse time
        // the raw items: numbers or strings, quoted or not
        while (!atEnd()) {
            Value v;
            bool neg = takeOp("-");
            if (peek().t == T_NUM) {
                v = Value::num(neg ? -t[i].n : t[i].n);
                ++i;
            } else if (peek().t == T_STR) {
                v = Value::str(t[i].s);
                ++i;
            } else {
                std::string s = neg ? "-" : "";
                while (!atEnd() && !isOp(",")) {
                    if (!s.empty() && t[i].spaceBefore) s += ' ';
                    s += t[i].t == T_NUM ? labelName(t[i]) : t[i].s;
                    ++i;
                }
                v = Value::str(s);
                v.fixedLen = -1;  // unquoted: READ into a number converts it
            }
            P.data.push_back({line, v});
            if (!takeOp(",")) break;
        }
        while (!atEnd()) ++i;
        return;
    }
    if (kw == "RESTORE") {
        n = mk(S_RESTORE, line);
        if (!atEnd()) n->str = gotoTarget()->str;
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "SWAP") {
        n = mk(S_SWAP, line);
        n->a.push_back(target());
        needOp(",");
        n->a.push_back(target());
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "OPEN") {
        openStmt();
        return;
    }
    if (kw == "CLOSE") {
        n = mk(S_CLOSE, line);
        while (!atEnd()) {
            takeOp("#");
            n->a.push_back(expr());
            if (!takeOp(",")) break;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "NAME") {
        n = mk(S_NAME, line);
        n->a.push_back(expr());
        needId("AS");
        n->a.push_back(expr());
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "MID$" && isOp("(")) {  // MID$(s$, start [, len]) = x$
        ++i;
        n = mk(S_MIDSTMT, line);
        n->a.push_back(target());
        needOp(",");
        n->a.push_back(expr());
        NodeP len;
        if (takeOp(",")) len = expr();
        needOp(")");
        needOp("=");
        n->a.push_back(len);
        n->a.push_back(expr());
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "LSET" || kw == "RSET") {
        n = mk(kw == "LSET" ? S_LSET : S_RSET, line);
        n->a.push_back(target());
        needOp("=");
        n->a.push_back(expr());
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "SCREEN") return simple(S_SCREEN);
    if (kw == "PSET" || kw == "PRESET") {
        n = mk(S_PSET, line);
        bool st = false;
        NodeP p = coords(st);
        NodeP c;
        if (takeOp(",")) c = expr();
        n->a = {p, c};
        n->flags = st ? 1 : 0;
        n->op = kw == "PRESET" ? 1 : 0;
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "LINE") {
        lineStmt();
        return;
    }
    if (kw == "CIRCLE") {
        n = mk(S_CIRCLE, line);
        bool st = false;
        NodeP p = coords(st);
        needOp(",");
        n->a.push_back(p);
        n->flags = st ? 1 : 0;
        n->a.push_back(expr());  // radius
        for (int k = 0; k < 4 && takeOp(","); ++k) n->a.push_back(isOp(",") || atEnd() ? nullptr : expr());
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "PAINT") {
        n = mk(S_PAINT, line);
        bool st = false;
        n->a.push_back(coords(st));
        n->flags = st ? 1 : 0;
        for (int k = 0; k < 3 && takeOp(","); ++k) n->a.push_back(isOp(",") || atEnd() ? nullptr : expr());
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "GET" || kw == "PUT") {
        if (takeOp("#")) {  // file records: not here
            fail(73, kw + " #");
        }
        n = mk(kw == "GET" ? S_GET : S_PUT, line);
        bool s1 = false, s2 = false;
        n->a.push_back(coords(s1));
        if (kw == "GET") {
            needOp("-");
            n->a.push_back(coords(s2));
        } else n->a.push_back(nullptr);
        needOp(",");
        std::string an = ident();
        NodeP arr = mk(N_INDEX, line);
        arr->raw = an;
        arr->str = key(an, true);
        if (takeOp("(")) arr->a = args();
        if (arr->a.empty()) arr->flags = 1;
        n->a.push_back(arr);
        n->flags = (s1 ? 1 : 0) | (s2 ? 2 : 0);
        n->op = 4;  // PUT's default action: XOR
        if (kw == "PUT" && takeOp(",")) {
            std::string act = ident();
            n->op = act == "PSET" ? 0 : act == "PRESET" ? 1 : act == "AND" ? 2 : act == "OR" ? 3 : 4;
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "VIEW") {
        if (takeId("PRINT")) {
            n = mk(S_VIEWPRINT, line);
            if (!atEnd()) {
                n->a.push_back(expr());
                needId("TO");
                n->a.push_back(expr());
            }
            emit(Instr::STMT, n);
            return;
        }
        n = mk(S_VIEW, line);
        if (takeId("SCREEN")) n->op = 1;
        if (!atEnd()) {
            bool s = false;
            n->a.push_back(coords(s));
            needOp("-");
            n->a.push_back(coords(s));
            for (int k = 0; k < 2 && takeOp(","); ++k) n->a.push_back(isOp(",") || atEnd() ? nullptr : expr());
        }
        emit(Instr::STMT, n);
        return;
    }
    if (kw == "WINDOW") {
        n = mk(S_WINDOW, line);
        if (takeId("SCREEN")) n->op = 1;
        if (!atEnd()) {
            bool s = false;
            n->a.push_back(coords(s));
            needOp("-");
            n->a.push_back(coords(s));
        }
        emit(Instr::STMT, n);
        return;
    }
    // an assignment: target = expr (LET is optional); MID$ handled above
    --i;
    if (peek().t == T_ID && !isKeyword(peek().s)) {
        // a SUB called without CALL: Name args
        std::string name = peek().s;
        bool isSub = false;
        // known only after parsing: assume a call when no "=" follows the name (and its index)
        size_t save = i;
        ++i;
        if (isOp("(")) {
            int depth = 0;
            while (i < t.size()) {
                if (isOp("(")) ++depth;
                else if (isOp(")") && --depth == 0) {
                    ++i;
                    break;
                }
                ++i;
            }
            while (isOp(".") && peek(1).t == T_ID) i += 2;
        }
        isSub = !isOp("=");
        if (peek(0).t == T_ID && peek(0).s.find('.') == 0) isSub = false;
        i = save;
        if (isSub) {
            ++i;
            n = mk(S_CALL, line);
            n->raw = name;
            while (!atEnd()) {
                n->a.push_back(expr());
                if (!takeOp(",")) break;
            }
            emit(Instr::STMT, n);
            return;
        }
        n = mk(S_LET, line);
        NodeP tg = target();
        needOp("=");
        n->a = {tg, expr()};
        emit(Instr::STMT, n);
        return;
    }
    syntax();
}

bool Parser::isShared(Proc* p, const std::string& name) {
    std::string base = hasSuffix(name) || (!name.empty() && name.back() == '@') ? name.substr(0, name.size() - 1) : name;
    for (const auto& s : p->shared)
        if (s == base || s == name) return true;
    for (const auto& s : P.sharedModule)
        if (s == base || s == name) return true;
    return false;
}

// give every variable a slot; fold constants; find functions and SUBs
void Parser::resolveNode(NodeP& n, Proc* p, std::map<std::string, int>& vs, std::map<std::string, int>& as,
                         const std::map<std::string, Value>& consts) {
    if (!n) return;
    for (auto& c : n->a) resolveNode(c, p, vs, as, consts);
    auto findProc = [&](const std::string& raw) -> std::shared_ptr<Proc> {
        auto it = P.procs.find(raw);
        if (it != P.procs.end()) return it->second;
        if (hasSuffix(raw)) {
            it = P.procs.find(raw.substr(0, raw.size() - 1));
            if (it != P.procs.end() && it->second->isFunction) return it->second;
        }
        return nullptr;
    };
    auto declOf = [&](const std::string& key, bool arr, Proc::SlotDecl& sd) {
        sd.name = key;
        char c = key.empty() ? 'X' : key.back();
        sd.vt = c == '@' ? VT_RECORD : suffixType(c);
        // the declaration (DIM ... AS) by base name
        std::string base = key.substr(0, key.size() - 1);
        const std::map<std::string, Decl>* maps[2] = {nullptr, nullptr};
        for (auto& d : decls)
            if (d.p == p) maps[0] = arr ? &d.arrays : &d.scalars;
        const std::map<std::string, Decl>& mod = arr ? modArrays : modScalars;
        maps[1] = &mod;
        for (auto* m : maps) {
            if (!m) continue;
            auto it = m->find(base);
            if (it != m->end() && (it->second.vt == sd.vt)) {
                sd.recType = it->second.recType;
                sd.fixedLen = it->second.fixedLen;
                return;
            }
            it = m->find(key);
            if (it != m->end() && it->second.vt == sd.vt) {
                sd.recType = it->second.recType;
                sd.fixedLen = it->second.fixedLen;
                return;
            }
        }
    };
    auto slotFor = [&](const std::string& key, bool arr, bool& global) -> int {
        bool glob = p == &P.main || isShared(p, key);
        Proc* owner = glob ? &P.main : p;
        global = glob && p != &P.main ? true : (p == &P.main);
        auto& table = arr ? owner->arrays : owner->vars;
        for (size_t k = 0; k < table.size(); ++k)
            if (table[k].name == key) return (int)k;
        Proc::SlotDecl sd;
        Proc* save = p;
        declOf(key, arr, sd);
        (void)save;
        table.push_back(sd);
        return (int)table.size() - 1;
    };
    (void)vs;
    (void)as;
    switch (n->k) {
        case N_VAR: {
            std::string base = hasSuffix(n->raw) ? n->raw.substr(0, n->raw.size() - 1) : n->raw;
            if (n->str.empty() || n->str.back() != '@') {
                auto it = consts.find(base);
                if (it == consts.end()) {
                    it = P.consts.find(base);
                    if (it == P.consts.end()) it = consts.end();
                }
                if (it != consts.end() && (consts.count(base) || P.consts.count(base))) {
                    const Value& v = consts.count(base) ? consts.at(base) : P.consts.at(base);
                    NodeP c = mk(v.isStr() ? N_STR : N_NUM, n->line);
                    c->num = v.n;
                    c->str = v.s;
                    c->vt = v.vt;
                    n = c;
                    return;
                }
            }
            if (p->isFunction && (n->str == p->retKey || n->raw == p->name)) {
                n->flags |= 2;  // the function's value
                n->vt = p->retType;
                return;
            }
            if (auto pr = findProc(n->raw)) {
                if (pr->isFunction && pr.get() != p) {
                    NodeP c = mk(N_FNCALL, n->line);
                    c->proc = pr;
                    c->raw = n->raw;
                    c->vt = pr->retType;
                    n = c;
                    return;
                }
            }
            n->slot = slotFor(n->str, false, n->global);
            const auto& sd = (n->global ? P.main.vars : p->vars)[n->slot];
            n->vt = sd.vt;
            n->recType = sd.recType;
            n->fixedLen = sd.fixedLen;
            break;
        }
        case N_INDEX: {
            if (!(n->flags & 1)) {
                if (auto pr = findProc(n->raw)) {
                    if (pr->isFunction) {
                        if (pr.get() == p && false) {}
                        NodeP c = mk(N_FNCALL, n->line);
                        c->proc = pr;
                        c->raw = n->raw;
                        c->a = n->a;
                        c->vt = pr->retType;
                        n = c;
                        return;
                    }
                }
            }
            n->slot = slotFor(n->str, true, n->global);
            const auto& sd = (n->global ? P.main.arrays : p->arrays)[n->slot];
            n->vt = sd.vt;
            n->recType = sd.recType;
            n->fixedLen = sd.fixedLen;
            break;
        }
        case S_DIM: {
            bool arr = n->op == 1;
            n->slot = slotFor(n->str, arr, n->global);
            auto& sd = (n->global ? P.main : *p).*(arr ? &Proc::arrays : &Proc::vars);
            sd[n->slot].vt = n->vt;
            sd[n->slot].recType = n->recType;
            sd[n->slot].fixedLen = n->fixedLen;
            break;
        }
        case S_CALL: {
            auto pr = findProc(n->raw);
            if (!pr) {
                line = n->line;
                fail(35, n->raw);
            }
            n->proc = pr;
            break;
        }
        default: break;
    }
}

void Parser::finishProc(Proc* p, std::map<std::string, Decl>& sc, std::map<std::string, Decl>& ar, bool isMain) {
    (void)sc;
    (void)ar;
    (void)isMain;
    std::map<std::string, int> vs, as;
    std::map<std::string, Value> consts;
    for (auto& pc : procConstSets)
        if (pc.first == p) consts = pc.second;
    // the parameters take the first slots
    for (const auto& pa : p->params) {
        Proc::SlotDecl sd;
        std::string k;
        if (pa.vt == VT_RECORD) k = (hasSuffix(pa.name) ? pa.name.substr(0, pa.name.size() - 1) : pa.name) + "@";
        else k = hasSuffix(pa.name) ? pa.name : pa.name + typeSuffix(pa.vt);
        sd.name = k;
        sd.vt = pa.vt;
        sd.recType = pa.recType;
        (pa.array ? p->arrays : p->vars).push_back(sd);
    }
    for (auto& in : p->code) {
        line = in.line;
        if (in.node) resolveNode(in.node, p, vs, as, consts);
    }
}

bool Parser::run(const std::string& src) {
    for (int k = 0; k < 26; ++k) defType[k] = modDefType[k] = (char)VT_SINGLE;
    cur = &P.main;
    P.main.name = "";
    // the lines
    std::vector<std::string> lines;
    size_t s = 0;
    while (s <= src.size()) {
        size_t e = src.find('\n', s);
        if (e == std::string::npos) e = src.size();
        std::string l = src.substr(s, e - s);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        lines.push_back(l);
        if (e >= src.size()) break;
        s = e + 1;
    }
    P.sourceLines = lines;
    try {
        for (size_t ln = 0; ln < lines.size(); ++ln) {
            line = (int)ln + 1;
            std::string bad;
            if (!lexLine(lines[ln], t, bad)) fail(2, "Unexpected '" + bad + "'");
            i = 0;
            // a line number or a label first
            if (peek().t == T_NUM && !inType) {
                defineLabel(labelName(t[0]));
                ++i;
            } else if (peek().t == T_ID && isOp(":", 1) && !isKeyword(peek().s) && !inType) {
                defineLabel(peek().s);
                i += 2;
            }
            if (cur == &P.main) memcpy(modDefType, defType, sizeof defType);
            statement();
            while (i < t.size()) {
                if (takeOp(":")) {
                    statement();
                    continue;
                }
                if (peek().t == T_OP && peek().s == "'") break;
                if (isId("ELSE")) {  // a block IF's ELSE after a ":" statement
                    statement();
                    continue;
                }
                syntax();
            }
            if (cur == &P.main) memcpy(modDefType, defType, sizeof defType);
        }
        line = (int)lines.size();
        if (inType) fail(2, "TYPE without END TYPE");
        if (cur != &P.main) {
            line = cur->line;
            fail(88);
        }
        if (!blocks.empty()) {
            Blk& b = blocks.back();
            line = b.line;
            fail(b.kind == Blk::B_IF ? 80 : b.kind == Blk::B_FOR ? 26 : b.kind == Blk::B_WHILE ? 29 : b.kind == Blk::B_DO ? 83 : 85);
        }
        emit(Instr::END);
        for (auto& pl : pendingLabels) {
            auto it = P.main.labels.find(pl.second);
            if (it == P.main.labels.end()) {
                line = P.main.code[pl.first].line;
                fail(8, pl.second);
            }
            P.main.code[pl.first].target = it->second;
        }
        decls.push_back({&P.main, modScalars, modArrays});
        procConstSets.push_back({&P.main, P.consts});
        // slots: the module first (procedures may add shared variables to it)
        std::map<std::string, Decl> dummy;
        finishProc(&P.main, dummy, dummy, true);
        std::vector<Proc*> done;
        for (auto& pp : P.procs) {
            if (std::find(done.begin(), done.end(), pp.second.get()) != done.end()) continue;
            done.push_back(pp.second.get());
            finishProc(pp.second.get(), dummy, dummy, false);
        }
    } catch (QbError& e) {
        err.code = e.code;
        err.line = line;
        err.msg = e.msg.empty() ? errorText(e.code) : errorText(e.code) + (e.code == 2 ? "" : "") + (e.msg.empty() ? "" : ": " + e.msg);
        if (e.code == 2 && !e.msg.empty()) err.msg = e.msg.rfind("Expected", 0) == 0 ? e.msg : "Syntax error: " + e.msg;
        return false;
    }
    return true;
}

}  // namespace

bool parse(const std::string& src, Program& p, Error& err) {
    p = Program();
    Parser ps(p, err);
    return ps.run(src);
}

}  // namespace qb
