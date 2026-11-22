// qbint.h - inside the QBasic interpreter (qbparse.cpp, qbrun.cpp, qbscreen.cpp): the tree the
// parser builds and the runner walks.
#pragma once
#include <cmath>
#include <stdexcept>
#include "qb.h"

namespace qb {

// node kinds: expressions, then statements
enum NK : uint8_t {
    N_NUM, N_STR, N_VAR, N_INDEX, N_FIELD, N_UNOP, N_BINOP, N_BUILTIN, N_FNCALL, N_SEP,
    S_PRINT, S_INPUT, S_LINEINPUT, S_LET, S_CLS, S_COLOR, S_LOCATE, S_BEEP, S_SOUND, S_PLAY, S_SLEEP, S_RANDOMIZE,
    S_DIM, S_ERASE, S_READ, S_RESTORE, S_SWAP, S_CALL, S_ONGOTO, S_OPEN, S_CLOSE, S_WRITE,
    S_KILL, S_NAME, S_MIDSTMT, S_SCREEN, S_PSET, S_LINE, S_CIRCLE, S_PAINT, S_DRAW, S_PALETTE, S_GET, S_PUT,
    S_VIEWPRINT, S_VIEW, S_WINDOW, S_ONERROR, S_RESUME, S_ERROR, S_NOP, S_CLEAR, S_SYSTEM, S_LSET, S_RSET,
};

// binary operators (Node::op for N_BINOP)
enum Op : uint8_t {
    O_ADD, O_SUB, O_MUL, O_DIV, O_IDIV, O_MOD, O_POW, O_EQ, O_NE, O_LT, O_GT, O_LE, O_GE, O_AND, O_OR, O_XOR, O_EQV, O_IMP,
    O_NEG, O_NOT,
};

struct Node {
    NK k = N_NUM;
    int op = 0;            // operator, builtin id, statement flags
    double num = 0;
    std::string str;       // name (upper case, with suffix), string literal, label
    std::string raw;       // a name as written (upper case): N_INDEX / N_VAR, to find a FUNCTION
    std::vector<NodeP> a;  // children
    int line = 0;
    // resolved after parsing
    int slot = -1;         // variable / array slot
    bool global = false;   // a module variable
    Vt vt = VT_SINGLE;     // a variable's type
    int recType = -1;      // VT_RECORD: its TypeDef
    int fixedLen = 0;
    int field = -1;        // N_FIELD: the field index (for recType)
    std::shared_ptr<Proc> proc;  // N_FNCALL / S_CALL
    int flags = 0;
};

inline NodeP mk(NK k, int line) {
    auto n = std::make_shared<Node>();
    n->k = k;
    n->line = line;
    return n;
}

struct QbError {
    int code;
    std::string msg;
};
[[noreturn]] inline void fail(int code, const std::string& msg = "") { throw QbError{code, msg}; }

// the type a suffix gives a name
inline Vt suffixType(char c) {
    switch (c) {
        case '%': return VT_INT;
        case '&': return VT_LONG;
        case '!': return VT_SINGLE;
        case '#': return VT_DOUBLE;
        case '$': return VT_STRING;
    }
    return VT_SINGLE;
}
inline char typeSuffix(Vt t) {
    switch (t) {
        case VT_INT: return '%';
        case VT_LONG: return '&';
        case VT_SINGLE: return '!';
        case VT_DOUBLE: return '#';
        case VT_STRING: return '$';
        default: return '@';
    }
}
inline bool hasSuffix(const std::string& n) { return !n.empty() && std::string("%&!#$").find(n.back()) != std::string::npos; }

// built-in functions (Node::op for N_BUILTIN)
enum Bi : uint8_t {
    B_ABS, B_ASC, B_ATN, B_CDBL, B_CHR, B_CINT, B_CLNG, B_COS, B_CSNG, B_CSRLIN, B_DATE, B_ENVIRON, B_EOF, B_ERL, B_ERR, B_EXP,
    B_FIX, B_FREEFILE, B_HEX, B_INKEY, B_INPUTS, B_INSTR, B_INT, B_LBOUND, B_LCASE, B_LEFT, B_LEN, B_LOC, B_LOF, B_LOG,
    B_LTRIM, B_MID, B_OCT, B_PEEK, B_POINT, B_POS, B_RIGHT, B_RND, B_RTRIM, B_SCREENF, B_SGN, B_SIN, B_SPACE, B_SPC,
    B_SQR, B_STR, B_STRING, B_TAB, B_TAN, B_TIME, B_TIMER, B_UBOUND, B_UCASE, B_VAL, B_INP, B_FRE, B_COMMAND, B_MKI,
    B_CVI, B_VARPTR, B_COUNT
};
struct BiInfo {
    const char* name;
    Bi id;
    int minArgs, maxArgs;
    bool str;  // returns a string
};
const BiInfo* builtin(const std::string& upperName);

std::string upperS(std::string s);
std::string numText(double v, Vt t);   // PRINT's form (no leading / trailing spaces)
double toNum(const Value& v);          // type mismatch for strings
Value coerce(const Value& v, Vt t, int fixedLen = 0);

}  // namespace qb
