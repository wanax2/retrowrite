// qbrun.cpp - running a QBasic program: the machine's coroutine, the runner that executes the
// instructions qbparse.cpp made (frames, GOSUB, FOR, SELECT, ON ERROR), expressions with
// QBasic's types (INTEGER, LONG, SINGLE, DOUBLE, STRING, records), the built-in functions, PRINT
// and PRINT USING, INPUT, DATA, files, and the screen: text mode and the graphics modes.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include "qbint.h"
#include "vgafont.h"

namespace qb {

// ---------------------------------------------------------------- the host's defaults
double Host::timer() {
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    auto now = std::chrono::system_clock::now().time_since_epoch();
    double frac = (double)(std::chrono::duration_cast<std::chrono::milliseconds>(now).count() % 1000) / 1000.0;
    return lt ? lt->tm_hour * 3600 + lt->tm_min * 60 + lt->tm_sec + frac : 0;
}
std::string Host::date() {
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    char b[40];
    snprintf(b, sizeof b, "%02d-%02d-%04d", lt ? lt->tm_mon + 1 : 1, lt ? lt->tm_mday : 1, lt ? lt->tm_year + 1900 : 1990);
    return b;
}
std::string Host::time() {
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    char b[40];
    snprintf(b, sizeof b, "%02d:%02d:%02d", lt ? lt->tm_hour : 0, lt ? lt->tm_min : 0, lt ? lt->tm_sec : 0);
    return b;
}
bool Host::readFile(const std::string& path, std::string& data) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream s;
    s << f.rdbuf();
    data = s.str();
    return true;
}
bool Host::writeFile(const std::string& path, const std::string& data, bool append) {
    std::ofstream f(path, append ? std::ios::binary | std::ios::app : std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << data;
    return (bool)f;
}
bool Host::exists(const std::string& path) {
    std::ifstream f(path);
    return (bool)f;
}
bool Host::removeFile(const std::string& path) { return std::remove(path.c_str()) == 0; }
bool Host::renameFile(const std::string& a, const std::string& b) { return std::rename(a.c_str(), b.c_str()) == 0; }

namespace {
long long steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Stop {};
}  // namespace

// ---------------------------------------------------------------- values
static int rankOf(Vt t) { return t == VT_INT ? 0 : t == VT_LONG ? 1 : t == VT_SINGLE ? 2 : 3; }
static Vt wider(Vt a, Vt b) { return rankOf(a) >= rankOf(b) ? a : b; }

double toNum(const Value& v) {
    if (v.vt == VT_STRING || v.vt == VT_RECORD) fail(13);
    return v.n;
}
static double roundEven(double v) { return std::nearbyint(v); }  // the default rounding mode: half to even

Value coerce(const Value& v, Vt t, int fixedLen) {
    if (t == VT_STRING) {
        if (!v.isStr()) fail(13);
        Value r = v;
        r.vt = VT_STRING;
        r.fixedLen = fixedLen > 0 ? fixedLen : 0;
        if (fixedLen > 0) {
            if ((int)r.s.size() > fixedLen) r.s.resize(fixedLen);
            else r.s.append(fixedLen - r.s.size(), ' ');
        }
        return r;
    }
    if (t == VT_RECORD) {
        if (v.vt != VT_RECORD) fail(13);
        return v;
    }
    double n = toNum(v);
    Value r;
    r.vt = t;
    switch (t) {
        case VT_INT:
            n = roundEven(n);
            if (n < -32768 || n > 32767) fail(6);
            break;
        case VT_LONG:
            n = roundEven(n);
            if (n < -2147483648.0 || n > 2147483647.0) fail(6);
            break;
        case VT_SINGLE:
            if (std::fabs(n) > 3.402823e38) fail(6);
            n = (double)(float)n;
            break;
        default: break;
    }
    r.n = n;
    return r;
}

std::string numText(double v, Vt t) {
    char b[64];
    if (t == VT_INT || t == VT_LONG) {
        snprintf(b, sizeof b, "%.0f", v);
        return b;
    }
    if (v == 0) return "0";
    int digits = t == VT_DOUBLE ? 16 : 7;
    snprintf(b, sizeof b, "%.*G", digits, v);
    std::string s = b;
    // 0.5 -> .5, -0.5 -> -.5; exponents as QBasic wrote them (1E+07, 1.5D-12)
    size_t e = s.find('E');
    std::string mant = e == std::string::npos ? s : s.substr(0, e), ex = e == std::string::npos ? "" : s.substr(e + 1);
    if (mant.find('.') != std::string::npos) {
        while (!mant.empty() && mant.back() == '0') mant.pop_back();
        if (!mant.empty() && mant.back() == '.') mant.pop_back();
    }
    if (mant.rfind("0.", 0) == 0) mant = mant.substr(1);
    else if (mant.rfind("-0.", 0) == 0) mant = "-" + mant.substr(2);
    if (!ex.empty()) {
        int x = atoi(ex.c_str());
        char eb[16];
        snprintf(eb, sizeof eb, "%c%c%02d", t == VT_DOUBLE ? 'D' : 'E', x < 0 ? '-' : '+', std::abs(x));
        mant += eb;
    }
    return mant;
}

// ---------------------------------------------------------------- the runner
struct Var {
    Value v;
    Value* ref = nullptr;
    Value& get() { return ref ? *ref : v; }
};
struct Frame {
    Proc* proc = nullptr;
    std::vector<Var> vars;
    std::vector<std::shared_ptr<Array>> arrs;
    struct ForSt {
        double end = 0, step = 1;
    };
    std::vector<ForSt> fors;
    std::vector<Value> sel;
    std::vector<int> gosubs;
    Value ret;
    int pc = 0;
};

struct QFile {
    int mode = 0;  // 1 input, 2 output, 3 append
    std::string path, data;
    size_t pos = 0;
};

struct Sprite {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};

class Runner {
public:
    Runner(Machine& m, Host& h, Program& p) : M(m), H(h), P(p) {
        rnd = 327680;
        setMode(0);
    }
    Machine& M;
    Host& H;
    Program& P;
    Frame mod;              // the module's variables
    bool modInit = false;
    size_t dataPtr = 0;
    std::map<int, QFile> files;
    unsigned rnd;
    int optionBase = 0;
    int ops = 0;
    // ON ERROR
    std::string errLabel;
    bool inHandler = false;
    int errCode = 0, errLine = 0, resumePc = -1;
    // the screen
    int fg = 7, bg = 0;
    int charH = 16;
    int viewTop = 0, viewBottom = 24;   // VIEW PRINT (rows, 0-based)
    double gx = 0, gy = 0;              // the graphics cursor (logical)
    // VIEW / WINDOW
    int vx1 = 0, vy1 = 0, vx2 = 0, vy2 = 0;
    bool viewRel = false;
    bool window = false, windowScreen = false;
    double wx1 = 0, wy1 = 0, wx2 = 1, wy2 = 1;
    std::map<std::pair<const Array*, size_t>, Sprite> sprites;
    int drawAngle = 0, drawScale = 4;
    double drawTurn = 0;
    int stopPc = -1;
    bool lastCR = false;

    // ---- control
    void budget() {
        if (++ops >= 512) {
            ops = 0;
            if (steadyMs() >= budgetUntil()) {
                if (!M.yieldNow()) throw Stop{};
            }
        }
    }
    long long budgetUntil();
    void waitTurn(int state) {
        M.setState(state);
        if (!M.yieldNow()) throw Stop{};
        M.setState(1);  // RUNNING
    }

    // ---- frames and variables
    Value fresh(Vt vt, int recType, int fixedLen) {
        Value v;
        v.vt = vt;
        if (vt == VT_STRING && fixedLen > 0) {
            v.s.assign(fixedLen, ' ');
            v.fixedLen = fixedLen;
        }
        if (vt == VT_RECORD && recType >= 0 && recType < (int)P.types.size()) {
            v.recType = recType;
            v.rec = std::make_shared<Rec>();
            for (const auto& f : P.types[recType].fields) v.rec->push_back(fresh(f.vt, f.recType, f.fixedLen));
        }
        return v;
    }
    Value deepCopy(const Value& v) {
        Value r = v;
        if (v.vt == VT_RECORD && v.rec) {
            r.rec = std::make_shared<Rec>();
            for (const Value& f : *v.rec) r.rec->push_back(deepCopy(f));
        }
        return r;
    }
    void initFrame(Frame& f, Proc* p) {
        f.proc = p;
        f.vars.clear();
        for (const auto& sd : p->vars) {
            Var v;
            v.v = fresh(sd.vt, sd.recType, sd.fixedLen);
            f.vars.push_back(v);
        }
        f.arrs.assign(p->arrays.size(), nullptr);
        f.fors.assign(p->stateSlots, {});
        f.sel.assign(p->stateSlots, Value());
        f.gosubs.clear();
    }
    void ensureMod() {
        // the module may have gained shared variables from procedures: grow its frame
        while (mod.vars.size() < P.main.vars.size()) {
            const auto& sd = P.main.vars[mod.vars.size()];
            Var v;
            v.v = fresh(sd.vt, sd.recType, sd.fixedLen);
            mod.vars.push_back(v);
        }
        if (mod.arrs.size() < P.main.arrays.size()) mod.arrs.resize(P.main.arrays.size());
    }
    Value& var(const Node* n, Frame& f) {
        if (n->global) {
            if (n->slot >= (int)mod.vars.size()) ensureMod();
            return mod.vars[n->slot].get();
        }
        return f.vars[n->slot].get();
    }
    std::shared_ptr<Array>& arr(const Node* n, Frame& f) {
        if (n->global) {
            if (n->slot >= (int)mod.arrs.size()) ensureMod();
            return mod.arrs[n->slot];
        }
        return f.arrs[n->slot];
    }
    std::shared_ptr<Array> dimArray(const Node* n, const std::vector<int>& lo, const std::vector<int>& hi) {
        auto a = std::make_shared<Array>();
        a->lo = lo;
        a->hi = hi;
        a->vt = n->vt;
        a->recType = n->recType;
        a->fixedLen = n->fixedLen;
        size_t count = 1;
        for (size_t d = 0; d < lo.size(); ++d) {
            if (hi[d] < lo[d]) fail(9);
            count *= (size_t)(hi[d] - lo[d] + 1);
            if (count > 16000000) fail(7);
        }
        Value init = fresh(n->vt, n->recType, n->fixedLen);
        a->data.reserve(count);
        for (size_t k = 0; k < count; ++k) a->data.push_back(n->vt == VT_RECORD ? deepCopy(init) : init);
        return a;
    }
    Value& element(const Node* n, Frame& f, size_t* linearOut = nullptr) {
        std::shared_ptr<Array>& a = arr(n, f);
        if (!a) {  // used before DIM: 0 (OPTION BASE) to 10 in each dimension
            std::vector<int> lo(n->a.size(), optionBase), hi(n->a.size(), 10);
            a = dimArray(n, lo, hi);
        }
        if (n->a.size() != a->lo.size()) fail(9);
        size_t idx = 0;
        for (size_t d = 0; d < n->a.size(); ++d) {
            long long i = std::llround(num(n->a[d].get(), f));
            if (i < a->lo[d] || i > a->hi[d]) fail(9);
            idx = idx * (size_t)(a->hi[d] - a->lo[d] + 1) + (size_t)(i - a->lo[d]);
        }
        if (linearOut) *linearOut = idx;
        return a->data[idx];
    }
    int fieldIndex(const Value& rec, const std::string& name) {
        if (rec.vt != VT_RECORD || rec.recType < 0) fail(13);
        const auto& fs = P.types[rec.recType].fields;
        for (size_t k = 0; k < fs.size(); ++k)
            if (fs[k].name == name) return (int)k;
        fail(2, "Element not defined: " + name);
    }
    Value& lvalue(const Node* n, Frame& f) {
        switch (n->k) {
            case N_VAR:
                if (n->flags & 2) return f.ret;
                return var(n, f);
            case N_INDEX: return element(n, f);
            case N_FIELD: {
                Value& base = lvalue(n->a[0].get(), f);
                int k = fieldIndex(base, n->str);
                return (*base.rec)[k];
            }
            default: fail(40);
        }
    }
    void assign(Value& dst, const Value& src) {
        if (dst.vt == VT_RECORD) {
            if (src.vt != VT_RECORD || src.recType != dst.recType) fail(13);
            dst = deepCopy(src);
            return;
        }
        int fl = dst.fixedLen;
        dst = coerce(src, dst.vt, fl);
    }

    // ---- expressions
    double num(const Node* n, Frame& f) { return toNum(eval(n, f)); }
    std::string str(const Node* n, Frame& f) {
        Value v = eval(n, f);
        if (!v.isStr()) fail(13);
        return v.s;
    }
    static long long ival(double d) {
        d = roundEven(d);
        if (d < -2147483648.0 || d > 2147483647.0) fail(6);
        return (long long)d;
    }
    Value arith(int op, const Value& a, const Value& b) {
        if (op == O_ADD && a.isStr() && b.isStr()) return Value::str(a.s + b.s);
        if (a.isStr() || b.isStr()) {
            if (a.isStr() && b.isStr()) {
                int c = a.s.compare(b.s);
                bool r = false;
                switch (op) {
                    case O_EQ: r = c == 0; break;
                    case O_NE: r = c != 0; break;
                    case O_LT: r = c < 0; break;
                    case O_GT: r = c > 0; break;
                    case O_LE: r = c <= 0; break;
                    case O_GE: r = c >= 0; break;
                    default: fail(13);
                }
                return Value::num(r ? -1 : 0, VT_INT);
            }
            fail(13);
        }
        double l = a.n, r = b.n;
        Vt t = wider(a.vt, b.vt);
        auto fix = [](double v, Vt tt) {
            // integer results that overflow their type become the next wider one (QBasic would stop
            // with Overflow; a calculator should not)
            if (tt == VT_INT && (v < -32768 || v > 32767)) tt = VT_LONG;
            if (tt == VT_LONG && (v < -2147483648.0 || v > 2147483647.0)) tt = VT_DOUBLE;
            if (tt == VT_SINGLE) v = (double)(float)v;
            return Value::num(v, tt);
        };
        switch (op) {
            case O_ADD: return fix(l + r, t);
            case O_SUB: return fix(l - r, t);
            case O_MUL: return fix(l * r, t);
            case O_DIV:
                if (r == 0) fail(11);
                return fix(l / r, t == VT_DOUBLE ? VT_DOUBLE : VT_SINGLE);
            case O_IDIV: {
                long long x = ival(l), y = ival(r);
                if (y == 0) fail(11);
                return fix((double)(x / y), rankOf(t) <= 0 ? VT_INT : VT_LONG);
            }
            case O_MOD: {
                long long x = ival(l), y = ival(r);
                if (y == 0) fail(11);
                return fix((double)(x % y), rankOf(t) <= 0 ? VT_INT : VT_LONG);
            }
            case O_POW: {
                if (l < 0 && r != std::floor(r)) fail(5);
                if (l == 0 && r < 0) fail(11);
                return fix(std::pow(l, r), t == VT_DOUBLE ? VT_DOUBLE : VT_SINGLE);
            }
            case O_EQ: return Value::num(l == r ? -1 : 0, VT_INT);
            case O_NE: return Value::num(l != r ? -1 : 0, VT_INT);
            case O_LT: return Value::num(l < r ? -1 : 0, VT_INT);
            case O_GT: return Value::num(l > r ? -1 : 0, VT_INT);
            case O_LE: return Value::num(l <= r ? -1 : 0, VT_INT);
            case O_GE: return Value::num(l >= r ? -1 : 0, VT_INT);
            case O_AND: return fix((double)(ival(l) & ival(r)), rankOf(t) == 0 ? VT_INT : VT_LONG);
            case O_OR: return fix((double)(ival(l) | ival(r)), rankOf(t) == 0 ? VT_INT : VT_LONG);
            case O_XOR: return fix((double)(ival(l) ^ ival(r)), rankOf(t) == 0 ? VT_INT : VT_LONG);
            case O_EQV: return fix((double)~(ival(l) ^ ival(r)), rankOf(t) == 0 ? VT_INT : VT_LONG);
            case O_IMP: return fix((double)(~ival(l) | ival(r)), rankOf(t) == 0 ? VT_INT : VT_LONG);
        }
        fail(5);
    }
    bool truth(const Node* n, Frame& f) {
        Value v = eval(n, f);
        if (v.isStr()) fail(13);
        return v.n != 0;
    }
    Value eval(const Node* n, Frame& f) {
        switch (n->k) {
            case N_NUM: return Value::num(n->num, n->vt);
            case N_STR: return Value::str(n->str);
            case N_VAR: {
                if (n->flags & 2) return f.ret;
                Value v = var(n, f);
                return v;
            }
            case N_INDEX: {
                if (n->flags & 1) fail(13);   // a whole array is not a value
                return element(n, f);
            }
            case N_FIELD: return lvalue(n, f);
            case N_UNOP: {
                Value v = eval(n->a[0].get(), f);
                if (v.isStr()) fail(13);
                if (n->op == O_NEG) {
                    Value r = v;
                    r.n = -v.n;
                    if (r.vt == VT_INT && r.n > 32767) r.vt = VT_LONG;
                    return r;
                }
                long long x = ival(v.n);
                return Value::num((double)~x, v.vt == VT_INT ? VT_INT : VT_LONG);
            }
            case N_BINOP: {
                Value a = eval(n->a[0].get(), f);
                Value b = eval(n->a[1].get(), f);
                return arith(n->op, a, b);
            }
            case N_BUILTIN: return builtinCall(n, f);
            case N_FNCALL: return callProc(n->proc.get(), n->a, f, n->line);
            default: fail(2);
        }
    }

    // ---- procedures
    Value callProc(Proc* p, const std::vector<NodeP>& args, Frame& caller, int line) {
        (void)line;
        if (args.size() != p->params.size()) fail(37);
        Frame fr;
        Frame* use = &fr;
        bool newFrame = true;
        if (p->isStatic) {
            auto it = staticFrames.find(p);
            if (it != staticFrames.end()) {
                use = &it->second;
                newFrame = false;
            } else {
                use = &staticFrames[p];
            }
        }
        if (newFrame) initFrame(*use, p);
        else {
            use->fors.assign(p->stateSlots, {});
            use->sel.assign(p->stateSlots, Value());
            use->gosubs.clear();
        }
        // the arguments: variables by reference, anything else by value
        std::vector<Value> temps(args.size());
        size_t si = 0, ai = 0;
        for (size_t k = 0; k < args.size(); ++k) {
            const auto& pa = p->params[k];
            const Node* a = args[k].get();
            if (pa.array) {
                if (a->k != N_INDEX) fail(13);
                std::shared_ptr<Array>& src = arr(a, caller);
                if (!src) {
                    std::vector<int> lo(1, optionBase), hi(1, 10);
                    src = dimArray(a, lo, hi);
                }
                use->arrs[ai++] = src;
                continue;
            }
            Var& v = use->vars[si++];
            bool byRef = (a->k == N_VAR || (a->k == N_INDEX && !(a->flags & 1)) || a->k == N_FIELD) && !(a->flags & 4);
            if (byRef && a->k == N_VAR && (a->flags & 2)) byRef = false;
            if (byRef) {
                Value& r = lvalue(a, caller);
                bool sameType = r.vt == pa.vt || (pa.vt == VT_RECORD && r.vt == VT_RECORD);
                if (sameType) {
                    v.ref = &r;
                    continue;
                }
            }
            v.ref = nullptr;
            v.v = fresh(pa.vt, pa.recType, 0);
            assign(v.v, eval(a, caller));
        }
        if (p->isFunction) use->ret = fresh(p->retType, -1, 0);
        int savedPc = use->pc;
        use->pc = 0;
        runCode(*use);
        use->pc = savedPc;
        Value r = use->ret;
        if (p->isStatic)
            for (auto& v : use->vars) v.ref = nullptr;
        return r;
    }
    std::map<Proc*, Frame> staticFrames;

    // ---- the instruction loop
    void runCode(Frame& f) {
        Proc* p = f.proc;
        auto& code = p->code;
        for (;;) {
            if (f.pc < 0 || f.pc >= (int)code.size()) return;
            const Instr& in = code[f.pc];
            budget();
            curLine = in.line;
            try {
                switch (in.op) {
                    case Instr::STMT: {
                        int next = exec(in.node.get(), f);
                        if (next == -2) return;   // RESUME handled / END
                        if (next >= 0) {
                            f.pc = next;
                            continue;
                        }
                        break;
                    }
                    case Instr::JMP: f.pc = in.target; continue;
                    case Instr::JMPF:
                        if (!truth(in.node.get(), f)) {
                            f.pc = in.target;
                            continue;
                        }
                        break;
                    case Instr::JMPT:
                        if (truth(in.node.get(), f)) {
                            f.pc = in.target;
                            continue;
                        }
                        break;
                    case Instr::FOR_INIT: {
                        const Node* fn = in.node.get();
                        Value& v = lvalue(fn->a[0].get(), f);
                        assign(v, eval(fn->a[1].get(), f));
                        double end = num(fn->a[2].get(), f);
                        double step = fn->a[3] ? num(fn->a[3].get(), f) : 1;
                        f.fors[in.slot] = {end, step};
                        double x = v.n;
                        if (step >= 0 ? x > end : x < end) {
                            f.pc = in.target;
                            continue;
                        }
                        break;
                    }
                    case Instr::FOR_NEXT: {
                        const Node* fn = in.node.get();
                        Value& v = lvalue(fn->a[0].get(), f);
                        const auto& st = f.fors[in.slot];
                        Value nv = Value::num(v.n + st.step, v.vt == VT_INT || v.vt == VT_LONG ? v.vt : VT_DOUBLE);
                        if (v.vt == VT_INT && (nv.n > 32767 || nv.n < -32768)) break;  // would overflow: the loop is over
                        assign(v, nv);
                        if (st.step >= 0 ? v.n <= st.end : v.n >= st.end) {
                            f.pc = in.target;
                            continue;
                        }
                        break;
                    }
                    case Instr::GOSUB:
                        f.gosubs.push_back(f.pc + 1);
                        if (f.gosubs.size() > 10000) fail(7);
                        f.pc = in.target;
                        continue;
                    case Instr::RETURN: {
                        if (f.gosubs.empty()) fail(3);
                        int back = f.gosubs.back();
                        f.gosubs.pop_back();
                        if (in.node && !in.node->str.empty()) {
                            auto it = p->labels.find(in.node->str);
                            if (it == p->labels.end()) fail(8);
                            back = it->second;
                        }
                        f.pc = back;
                        continue;
                    }
                    case Instr::END: throw EndProgram{};
                    case Instr::STOP:
                        stopPc = f.pc + 1;
                        M.stopLine = in.line;
                        throw StopProgram{};
                    case Instr::EXIT_PROC: return;
                    case Instr::SELECT_SET: f.sel[in.slot] = eval(in.node.get(), f); break;
                    case Instr::CASE_TEST:
                        if (!caseMatch(in.node.get(), f.sel[in.slot], f)) {
                            f.pc = in.target;
                            continue;
                        }
                        break;
                    case Instr::NOP: break;
                }
                ++f.pc;
            } catch (QbError& e) {
                if (&f != &mod || errLabel.empty() || inHandler) throw;
                // ON ERROR GOTO: the handler (module level)
                auto it = P.main.labels.find(errLabel);
                if (it == P.main.labels.end()) throw;
                errCode = e.code;
                errLine = lineLabelBefore(in.line);
                resumePc = f.pc;
                inHandler = true;
                f.pc = it->second;
            }
        }
    }
    struct EndProgram {};
    struct StopProgram {};
    int curLine = 0;
    int lineLabelBefore(int line) {
        // ERL: the last line number at or before the error's line
        int best = 0;
        for (const auto& l : P.main.labels) {
            if (l.first.empty() || !isdigit((unsigned char)l.first[0])) continue;
            int at = l.second;
            if (at < (int)P.main.code.size() && P.main.code[at].line <= line) best = std::max(best, atoi(l.first.c_str()));
        }
        return best;
    }
    bool caseMatch(const Node* list, const Value& v, Frame& f) {
        for (const auto& c : list->a) {
            if (c->op == 0) {
                Value x = eval(c->a[0].get(), f);
                if (arith(O_EQ, v, x).n != 0) return true;
            } else if (c->op == 2) {
                Value lo = eval(c->a[0].get(), f), hi = eval(c->a[1].get(), f);
                if (arith(O_GE, v, lo).n != 0 && arith(O_LE, v, hi).n != 0) return true;
            } else {
                Value x = eval(c->a[0].get(), f);
                if (arith(c->flags, v, x).n != 0) return true;
            }
        }
        return false;
    }

    // ---- statements (returns the next pc, -1 = the next instruction)
    int exec(const Node* n, Frame& f);
    void printItems(const Node* n, Frame& f, std::string* toFile);
    std::string usingFormat(const std::string& fmt, const std::vector<Value>& vals);
    void inputStmt(const Node* n, Frame& f, bool line);
    std::string readLine(bool echo);
    void readData(Value& dst);
    Value builtinCall(const Node* n, Frame& f);
    void openFile(const Node* n, Frame& f);
    QFile& fileOf(double num);
    std::string fileField(QFile& qf);
    void play(const std::string& s);

    // ---- the screen
    void setMode(int m);
    void clearScreen(int what);
    void out(const std::string& s);
    void outChar(uint8_t c);
    void newline();
    void scrollUp();
    void gtextChar(int col, int row, uint8_t c);
    uint8_t textAttr() const {
        int f0 = fg & 15, b0 = bg & 7;
        return (uint8_t)((b0 << 4) | f0 | (fg & 16 ? 0x80 : 0));
    }
    // graphics
    void pset(int x, int y, int c);
    int pget(int x, int y);
    void physical(double lx, double ly, int& px, int& py);
    void lineTo(int x1, int y1, int x2, int y2, int c, unsigned style = 0xFFFF);
    void box(int x1, int y1, int x2, int y2, int c, bool fill);
    void circle(double cx, double cy, double r, int c, double a1, double a2, double aspect, bool hasArc, bool r1, bool r2);
    void paint(int x, int y, int c, int border);
    void draw(const std::string& cmds, Frame& f);
    int defaultColor() const { return M.mode == 1 ? 3 : M.mode == 2 || M.mode == 11 ? 1 : 15; }
    void resetPalette();
    uint32_t egaColor(int c) const {
        // an EGA colour number 0-63: rgbRGB, the low bits 2/3, the high 1/3
        int r = ((c >> 2) & 1) * 0xAA + ((c >> 5) & 1) * 0x55;
        int g = ((c >> 1) & 1) * 0xAA + ((c >> 4) & 1) * 0x55;
        int b = (c & 1) * 0xAA + ((c >> 3) & 1) * 0x55;
        return (uint32_t)((r << 16) | (g << 8) | b);
    }
};

// ---------------------------------------------------------------- the machine
Machine::Machine(Host& h) : H(h) {
    run = std::make_unique<Runner>(*this, H, prog);
}
Machine::~Machine() { stop(); }

void Machine::resume() {
    std::unique_lock<std::mutex> l(mu);
    myTurn = true;
    cv.notify_all();
    cv.wait(l, [this] { return !myTurn; });
}
bool Machine::yieldNow() {
    std::unique_lock<std::mutex> l(mu);
    if (stopping) return false;
    myTurn = false;
    cv.notify_all();
    cv.wait(l, [this] { return myTurn; });
    return !stopping;
}
void Machine::join() {
    if (th.joinable()) th.join();
}
long long Runner::budgetUntil() { return M.budgetUntil; }

bool Machine::load(const std::string& src, Error& err) {
    stop();
    Program p;
    if (!parse(src, p, err)) return false;
    prog = std::move(p);
    run = std::make_unique<Runner>(*this, H, prog);
    loaded = true;
    state = IDLE;
    return true;
}

void Machine::stop() {
    if (th.joinable()) {
        if (!finished) {
            stopping = true;
            resume();
        }
        th.join();
    }
    stopping = false;
    if (running()) state = STOPPED;
}

void Machine::startJob(std::function<void()> job) {
    finished = false;
    th = std::thread([this, job] {
        {
            std::unique_lock<std::mutex> l(mu);
            cv.wait(l, [this] { return myTurn; });
        }
        job();
        std::unique_lock<std::mutex> l(mu);
        finished = true;
        myTurn = false;
        cv.notify_all();
    });
}

void Machine::start() {
    stop();
    run = std::make_unique<Runner>(*this, H, prog);
    keys.clear();
    error = Error();
    stopLine = 0;
    state = RUNNING;
    transcript.clear();
    Runner* r = run.get();
    startJob([this, r] {
        try {
            r->initFrame(r->mod, &prog.main);
            r->modInit = true;
            r->mod.pc = 0;
            r->runCode(r->mod);
            state = ENDED;
        } catch (Runner::EndProgram&) {
            state = ENDED;
        } catch (Runner::StopProgram&) {
            state = STOPPED;
        } catch (Stop&) {
            state = STOPPED;
            stopLine = r->curLine;
            r->stopPc = r->mod.pc;
        } catch (QbError& e) {
            error.code = e.code;
            error.line = r->curLine;
            error.msg = errorText(e.code) + (e.msg.empty() || e.code == 5 ? "" : ": " + e.msg);
            state = FAILED;
        }
    });
    budgetUntil = steadyMs() + 20;
    resume();
    if (finished) join();
}

void Machine::cont() {
    if (state != STOPPED || !run || !run->modInit) return;
    stop();
    Runner* r = run.get();
    if (r->stopPc < 0) return;
    state = RUNNING;
    startJob([this, r] {
        try {
            r->mod.pc = r->stopPc;
            r->runCode(r->mod);
            state = ENDED;
        } catch (Runner::EndProgram&) {
            state = ENDED;
        } catch (Runner::StopProgram&) {
            state = STOPPED;
        } catch (Stop&) {
            state = STOPPED;
            r->stopPc = r->mod.pc;
        } catch (QbError& e) {
            error.code = e.code;
            error.line = r->curLine;
            error.msg = errorText(e.code);
            state = FAILED;
        }
    });
    budgetUntil = steadyMs() + 20;
    resume();
    if (finished) join();
}

void Machine::tick(int ms) {
    clockMs += ms;
    if (!th.joinable()) return;
    if (finished) {
        join();
        return;
    }
    budgetUntil = steadyMs() + std::min(std::max(ms, 5), 40);
    resume();
    if (finished) join();
}

void Machine::key(int code) {
    keys.push_back(code);
    if (keys.size() > 64) keys.pop_front();
}

bool Machine::immediate(const std::string& line, Error& err) {
    // the Immediate window: the line as a little program, with the module's variables (by name)
    if (running()) return false;
    stop();
    Program mini;
    // DIM ... AS / TYPE declarations are the loaded program's: parse with its types first
    if (!parse(line, mini, err)) return false;
    Runner* r = run.get();
    if (!r->modInit) {
        r->initFrame(r->mod, &prog.main);
        r->modInit = true;
    }
    auto prog2 = std::make_shared<Program>(std::move(mini));
    state = RUNNING;
    startJob([this, r, prog2] {
        Runner sub(*this, H, *prog2);
        // share the screen state
        sub.fg = r->fg;
        sub.bg = r->bg;
        sub.charH = r->charH;
        sub.viewTop = r->viewTop;
        sub.viewBottom = r->viewBottom;
        Frame f;
        sub.initFrame(f, &prog2->main);
        for (size_t k = 0; k < prog2->main.vars.size(); ++k)
            for (size_t j = 0; j < prog.main.vars.size() && j < r->mod.vars.size(); ++j)
                if (prog.main.vars[j].name == prog2->main.vars[k].name) f.vars[k].ref = &r->mod.vars[j].get();
        for (size_t k = 0; k < prog2->main.arrays.size(); ++k)
            for (size_t j = 0; j < prog.main.arrays.size() && j < r->mod.arrs.size(); ++j)
                if (prog.main.arrays[j].name == prog2->main.arrays[k].name) f.arrs[k] = r->mod.arrs[j];
        sub.mod = f;
        sub.modInit = true;
        try {
            sub.runCode(sub.mod);
        } catch (Runner::EndProgram&) {
        } catch (Runner::StopProgram&) {
        } catch (Stop&) {
        } catch (QbError& e) {
            error.code = e.code;
            error.line = 0;
            error.msg = errorText(e.code);
        }
        r->fg = sub.fg;
        r->bg = sub.bg;
        state = ENDED;
    });
    budgetUntil = steadyMs() + 50;
    resume();
    if (finished) join();
    return true;
}

// ---------------------------------------------------------------- the screen
static const uint32_t kEga[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                                  0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};

void Runner::resetPalette() {
    for (int i = 0; i < 256; ++i) M.palette[i] = 0;
    for (int i = 0; i < 16; ++i) M.palette[i] = kEga[i];
    if (M.mode == 1) {  // CGA palette 1
        M.palette[0] = 0x000000;
        M.palette[1] = 0x55FFFF;
        M.palette[2] = 0xFF55FF;
        M.palette[3] = 0xFFFFFF;
    } else if (M.mode == 2 || M.mode == 11) {
        M.palette[0] = 0;
        M.palette[1] = 0xFFFFFF;
    } else if (M.mode == 13) {
        // the VGA's default 256: the EGA 16, 16 greys, then a colour wheel at three brightnesses and saturations
        for (int i = 0; i < 16; ++i) {
            int g = i * 255 / 15;
            M.palette[16 + i] = (uint32_t)((g << 16) | (g << 8) | g);
        }
        int k = 32;
        const double vals[3][2] = {{1.0, 1.0}, {1.0, 0.55}, {1.0, 0.3}};
        for (int bright = 0; bright < 3; ++bright)
            for (int sat = 0; sat < 3; ++sat)
                for (int h = 0; h < 24 && k < 248; ++h) {
                    double hue = h / 24.0 * 6, v = bright == 0 ? 1.0 : bright == 1 ? 0.44 : 0.25;
                    double s = vals[sat][1];
                    int hi = (int)hue % 6;
                    double fr = hue - std::floor(hue);
                    double p = v * (1 - s), q = v * (1 - s * fr), t = v * (1 - s * (1 - fr));
                    double r = 0, g = 0, b = 0;
                    switch (hi) {
                        case 0: r = v, g = t, b = p; break;
                        case 1: r = q, g = v, b = p; break;
                        case 2: r = p, g = v, b = t; break;
                        case 3: r = p, g = q, b = v; break;
                        case 4: r = t, g = p, b = v; break;
                        default: r = v, g = p, b = q; break;
                    }
                    M.palette[k++] = (uint32_t)(((int)(r * 255) << 16) | ((int)(g * 255) << 8) | (int)(b * 255));
                }
        while (k < 256) M.palette[k++] = 0;
    }
}

void Runner::setMode(int m) {
    int pw = 0, ph = 0, cols = 80, rows = 25, ch = 16;
    switch (m) {
        case 0: break;
        case 1: pw = 320, ph = 200, cols = 40, ch = 8; break;
        case 2: pw = 640, ph = 200, ch = 8; break;
        case 7: pw = 320, ph = 200, cols = 40, ch = 8; break;
        case 8: pw = 640, ph = 200, ch = 8; break;
        case 9: pw = 640, ph = 350, ch = 14; break;
        case 10: pw = 640, ph = 350, ch = 14; break;
        case 11: pw = 640, ph = 480, rows = 30; break;
        case 12: pw = 640, ph = 480, rows = 30; break;
        case 13: pw = 320, ph = 200, cols = 40, ch = 8; break;
        default: fail(5);
    }
    M.mode = m;
    M.pw = pw;
    M.ph = ph;
    M.cols = cols;
    M.rows = rows;
    charH = ch;
    M.cells.assign((size_t)cols * rows, Cell());
    M.pix.assign((size_t)pw * ph, 0);
    M.curX = M.curY = 0;
    viewTop = 0;
    viewBottom = rows - 1;
    fg = m == 0 ? 7 : defaultColor();
    bg = 0;
    vx1 = vy1 = 0;
    vx2 = pw - 1;
    vy2 = ph - 1;
    viewRel = false;
    window = false;
    gx = pw / 2;
    gy = ph / 2;
    resetPalette();
    M.stampScreen();
}

void Runner::clearScreen(int what) {
    (void)what;
    if (M.mode == 0) {
        for (int y = viewTop; y <= viewBottom; ++y)
            for (int x = 0; x < M.cols; ++x) M.cells[(size_t)y * M.cols + x] = Cell{' ', textAttr()};
        M.curY = viewTop;
    } else {
        int b = M.mode == 1 || M.mode == 13 || M.mode == 12 ? 0 : bg;
        if (M.mode == 1) b = 0;
        for (int y = vy1; y <= vy2 && y < M.ph; ++y)
            for (int x = vx1; x <= vx2 && x < M.pw; ++x) M.pix[(size_t)y * M.pw + x] = (uint8_t)b;
        M.curY = viewTop;
        gx = (vx2 - vx1) / 2.0;
        gy = (vy2 - vy1) / 2.0;
    }
    M.curX = 0;
    M.stampScreen();
}

void Runner::scrollUp() {
    if (M.mode == 0) {
        for (int y = viewTop; y < viewBottom; ++y)
            for (int x = 0; x < M.cols; ++x) M.cells[(size_t)y * M.cols + x] = M.cells[(size_t)(y + 1) * M.cols + x];
        for (int x = 0; x < M.cols; ++x) M.cells[(size_t)viewBottom * M.cols + x] = Cell{' ', textAttr()};
    } else {
        int top = viewTop * charH, bottom = (viewBottom + 1) * charH;
        bottom = std::min(bottom, M.ph);
        for (int y = top; y + charH < bottom; ++y) memcpy(&M.pix[(size_t)y * M.pw], &M.pix[(size_t)(y + charH) * M.pw], M.pw);
        for (int y = std::max(top, bottom - charH); y < bottom; ++y) memset(&M.pix[(size_t)y * M.pw], 0, M.pw);
    }
}

void Runner::newline() {
    M.curX = 0;
    if (M.curY >= viewBottom) scrollUp();
    else ++M.curY;
}

static int glyphIndex(char32_t cp) {
    int lo = 0, hi = VGA_GLYPHS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (vga_cp[mid] == cp) return mid;
        if (vga_cp[mid] < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

void Runner::gtextChar(int col, int row, uint8_t c) {
    const uint8_t* g = vga_bits[glyphIndex(cp437_to_uni[c])];
    int x0 = col * 8, y0 = row * charH;
    int fgc = fg & 0xFF;
    int bgc = M.mode == 1 || M.mode == 13 || M.mode == 12 || M.mode == 2 || M.mode == 11 ? 0 : (bg & 15);
    for (int r = 0; r < charH; ++r) {
        uint8_t bits;
        if (charH == 16) bits = g[r];
        else if (charH == 14) bits = g[std::min(15, r + 1)];
        else bits = (uint8_t)(g[r * 2] | g[r * 2 + 1]);
        int y = y0 + r;
        if (y >= M.ph) break;
        for (int b = 0; b < 8; ++b) {
            int x = x0 + b;
            if (x >= M.pw) break;
            M.pix[(size_t)y * M.pw + x] = (uint8_t)((bits & (0x80 >> b)) ? fgc : bgc);
        }
    }
}

void Runner::outChar(uint8_t c) {
    M.transcript += (char)c;
    bool afterCR = lastCR;
    lastCR = c == 13;
    if (c == 13) {
        newline();
        return;
    }
    if (c == 10) {
        if (!afterCR) newline();  // CR LF is one new line
        return;
    }
    if (c == 7) {
        H.sound(800, 250);
        return;
    }
    if (M.curX >= M.cols) newline();
    if (M.mode == 0) M.cells[(size_t)M.curY * M.cols + M.curX] = Cell{c, textAttr()};
    else gtextChar(M.curX, M.curY, c);
    ++M.curX;
    M.stampScreen();
}

void Runner::out(const std::string& s) {
    for (unsigned char c : s) outChar(c);
}

void Runner::physical(double lx, double ly, int& px, int& py) {
    if (window) {
        double x = (lx - wx1) / (wx2 - wx1) * (vx2 - vx1);
        double y = windowScreen ? (ly - wy1) / (wy2 - wy1) * (vy2 - vy1) : (wy2 - ly) / (wy2 - wy1) * (vy2 - vy1);
        px = (int)std::lround(x) + (viewRel ? vx1 : 0);
        py = (int)std::lround(y) + (viewRel ? vy1 : 0);
        if (!viewRel) {
            px += vx1;
            py += vy1;
        }
        return;
    }
    px = (int)std::lround(lx) + (viewRel ? vx1 : 0);
    py = (int)std::lround(ly) + (viewRel ? vy1 : 0);
}

void Runner::pset(int x, int y, int c) {
    if (x < vx1 || x > vx2 || y < vy1 || y > vy2 || x < 0 || y < 0 || x >= M.pw || y >= M.ph) return;
    M.pix[(size_t)y * M.pw + x] = (uint8_t)c;
}
int Runner::pget(int x, int y) {
    if (x < 0 || y < 0 || x >= M.pw || y >= M.ph) return -1;
    return M.pix[(size_t)y * M.pw + x];
}

void Runner::lineTo(int x1, int y1, int x2, int y2, int c, unsigned style) {
    int dx = std::abs(x2 - x1), dy = -std::abs(y2 - y1), sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1, e = dx + dy;
    int bit = 0;
    for (;;) {
        if (style & (0x8000u >> (bit & 15))) pset(x1, y1, c);
        ++bit;
        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * e;
        if (e2 >= dy) {
            e += dy;
            x1 += sx;
        }
        if (e2 <= dx) {
            e += dx;
            y1 += sy;
        }
    }
    M.stampScreen();
}

void Runner::box(int x1, int y1, int x2, int y2, int c, bool fill) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    if (fill) {
        for (int y = y1; y <= y2; ++y)
            for (int x = x1; x <= x2; ++x) pset(x, y, c);
    } else {
        lineTo(x1, y1, x2, y1, c);
        lineTo(x1, y2, x2, y2, c);
        lineTo(x1, y1, x1, y2, c);
        lineTo(x2, y1, x2, y2, c);
    }
    M.stampScreen();
}

void Runner::circle(double cx, double cy, double r, int c, double a1, double a2, double aspect, bool hasArc, bool r1, bool r2) {
    int pcx, pcy;
    physical(cx, cy, pcx, pcy);
    double pr = r;
    if (window) pr = r * (vx2 - vx1) / std::fabs(wx2 - wx1);
    double rx = pr, ry = pr * aspect;
    if (aspect > 1) {
        ry = pr;
        rx = pr / aspect;
    }
    const double TAU = 6.283185307179586;
    if (!hasArc) {
        a1 = 0;
        a2 = TAU;
    }
    if (a2 < a1) a2 += TAU;
    int steps = std::max(32, (int)(std::max(rx, ry) * 8));
    int lx = INT32_MIN, ly = 0;
    for (int k = 0; k <= steps; ++k) {
        double a = a1 + (a2 - a1) * k / steps;
        int x = pcx + (int)std::lround(rx * std::cos(a)), y = pcy - (int)std::lround(ry * std::sin(a));
        if (lx != INT32_MIN) lineTo(lx, ly, x, y, c);
        else pset(x, y, c);
        lx = x;
        ly = y;
    }
    if (r1) lineTo(pcx, pcy, pcx + (int)std::lround(rx * std::cos(a1)), pcy - (int)std::lround(ry * std::sin(a1)), c);
    if (r2) lineTo(pcx, pcy, pcx + (int)std::lround(rx * std::cos(a2)), pcy - (int)std::lround(ry * std::sin(a2)), c);
    M.stampScreen();
}

void Runner::paint(int x, int y, int c, int border) {
    if (x < vx1 || x > vx2 || y < vy1 || y > vy2 || x >= M.pw || y >= M.ph || x < 0 || y < 0) return;
    if (pget(x, y) == border) return;
    std::vector<uint8_t> seen((size_t)M.pw * M.ph, 0);
    std::vector<std::pair<int, int>> st;
    st.push_back({x, y});
    while (!st.empty()) {
        auto [sx, sy] = st.back();
        st.pop_back();
        if (sy < vy1 || sy > vy2) continue;
        int l = sx;
        while (l > vx1 && pget(l - 1, sy) != border && !seen[(size_t)sy * M.pw + l - 1]) --l;
        int r = sx;
        while (r < vx2 && pget(r + 1, sy) != border && !seen[(size_t)sy * M.pw + r + 1]) ++r;
        for (int i = l; i <= r; ++i) {
            if (pget(i, sy) == border || seen[(size_t)sy * M.pw + i]) continue;
            seen[(size_t)sy * M.pw + i] = 1;
            M.pix[(size_t)sy * M.pw + i] = (uint8_t)c;
            if (sy > vy1 && pget(i, sy - 1) != border && !seen[(size_t)(sy - 1) * M.pw + i]) st.push_back({i, sy - 1});
            if (sy < vy2 && pget(i, sy + 1) != border && !seen[(size_t)(sy + 1) * M.pw + i]) st.push_back({i, sy + 1});
        }
    }
    M.stampScreen();
}

void Runner::draw(const std::string& s0, Frame& f) {
    (void)f;
    std::string s = upperS(s0);
    size_t i = 0;
    int color = fg;
    auto number = [&](double def) -> double {
        while (i < s.size() && s[i] == ' ') ++i;
        if (i < s.size() && s[i] == '=') fail(73, "DRAW =VARPTR$");
        size_t b = i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.')) ++i;
        if (b == i) return def;
        return atof(s.substr(b, i - b).c_str());
    };
    while (i < s.size()) {
        char c = s[i++];
        if (c == ' ' || c == ';') continue;
        bool blank = false, back = false;
        while (c == 'B' || c == 'N') {
            if (c == 'B') blank = true;
            else back = true;
            if (i >= s.size()) return;
            c = s[i++];
        }
        double ox = gx, oy = gy;
        double dx = 0, dy = 0;
        bool move = true;
        switch (c) {
            case 'U': dy = -1; break;
            case 'D': dy = 1; break;
            case 'L': dx = -1; break;
            case 'R': dx = 1; break;
            case 'E': dx = 1, dy = -1; break;
            case 'F': dx = 1, dy = 1; break;
            case 'G': dx = -1, dy = 1; break;
            case 'H': dx = -1, dy = -1; break;
            case 'M': {
                while (i < s.size() && s[i] == ' ') ++i;
                bool rel = i < s.size() && (s[i] == '+' || s[i] == '-');
                double x = number(0);
                while (i < s.size() && (s[i] == ' ' || s[i] == ',')) ++i;
                double y = number(0);
                double nx = rel ? gx + x * drawScale / 4.0 : x, ny = rel ? gy + y * drawScale / 4.0 : y;
                int a, b, cc, d;
                physical(gx, gy, a, b);
                physical(nx, ny, cc, d);
                if (!blank) lineTo(a, b, cc, d, color);
                gx = nx;
                gy = ny;
                if (back) {
                    gx = ox;
                    gy = oy;
                }
                move = false;
                continue;
            }
            case 'C': color = (int)number(fg); move = false; continue;
            case 'S': drawScale = std::max(1, (int)number(4)); move = false; continue;
            case 'A': drawAngle = (int)number(0) & 3; drawTurn = drawAngle * 90; move = false; continue;
            case 'T':
                if (i < s.size() && s[i] == 'A') ++i;
                drawTurn = number(0);
                move = false;
                continue;
            case 'P': {
                int pc = (int)number(fg);
                while (i < s.size() && (s[i] == ' ' || s[i] == ',')) ++i;
                int bc = (int)number(pc);
                int a, b;
                physical(gx, gy, a, b);
                paint(a, b, pc, bc);
                move = false;
                continue;
            }
            case 'X': fail(73, "DRAW X");
            default: move = false; continue;
        }
        if (!move) continue;
        double n = number(1) * drawScale / 4.0;
        double rad = -drawTurn * 3.141592653589793 / 180.0;
        double rx = dx * std::cos(rad) - dy * std::sin(rad), ry = dx * std::sin(rad) + dy * std::cos(rad);
        double nx = gx + rx * n, ny = gy + ry * n;
        int a, b, cc, d;
        physical(gx, gy, a, b);
        physical(nx, ny, cc, d);
        if (!blank) lineTo(a, b, cc, d, color);
        gx = nx;
        gy = ny;
        if (back) {
            gx = ox;
            gy = oy;
        }
    }
}

// ---------------------------------------------------------------- PLAY
void Runner::play(const std::string& s0) {
    std::string s = upperS(s0);
    static int octave = 4, length = 4, tempo = 120;
    static double style = 7.0 / 8;
    size_t i = 0;
    double totalMs = 0;
    auto number = [&](int def) {
        size_t b = i;
        while (i < s.size() && isdigit((unsigned char)s[i])) ++i;
        return b == i ? def : atoi(s.substr(b, i - b).c_str());
    };
    auto note = [&](int n, int len, int dots) {  // n: 0 = rest, 1..84
        double ms = 60000.0 * 4 / tempo / len;
        double d = ms;
        for (int k = 0; k < dots; ++k) {
            d /= 2;
            ms += d;
        }
        if (n <= 0) H.sound(0, ms);
        else {
            double hz = 440.0 * std::pow(2.0, (n - 46) / 12.0);  // N 37 is middle C (O3 C), N 46 the A of 440 Hz
            H.sound(hz, ms * style);
            if (style < 1) H.sound(0, ms * (1 - style));
        }
        totalMs += ms;
    };
    while (i < s.size()) {
        char c = s[i++];
        if (c == ' ' || c == ';') continue;
        if (c >= 'A' && c <= 'G') {
            static const int semis[7] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
            int n = semis[c - 'A'];
            if (i < s.size() && (s[i] == '#' || s[i] == '+')) {
                ++n;
                ++i;
            } else if (i < s.size() && s[i] == '-') {
                --n;
                ++i;
            }
            int len = number(length);
            int dots = 0;
            while (i < s.size() && s[i] == '.') {
                ++dots;
                ++i;
            }
            note(octave * 12 + n + 1, std::max(1, len), dots);
        } else if (c == 'O') octave = std::clamp(number(4), 0, 6);
        else if (c == '<') octave = std::max(0, octave - 1);
        else if (c == '>') octave = std::min(6, octave + 1);
        else if (c == 'L') length = std::clamp(number(4), 1, 64);
        else if (c == 'T') tempo = std::clamp(number(120), 32, 255);
        else if (c == 'P' || c == 'R') {
            int len = number(length);
            int dots = 0;
            while (i < s.size() && s[i] == '.') {
                ++dots;
                ++i;
            }
            note(0, std::max(1, len), dots);
        } else if (c == 'N') {
            int n = number(0);
            note(n, length, 0);
        } else if (c == 'M') {
            char m = i < s.size() ? s[i++] : 'N';
            if (m == 'N') style = 7.0 / 8;
            else if (m == 'L') style = 1;
            else if (m == 'S') style = 3.0 / 4;
        } else if (c == 'X') fail(73, "PLAY X");
    }
    // foreground music: the program waits while it plays
    long long until = M.nowMs() + (long long)totalMs;
    while (M.nowMs() < until) waitTurn(4);  // SLEEPING
}

// ---------------------------------------------------------------- files
QFile& Runner::fileOf(double num) {
    auto it = files.find((int)num);
    if (it == files.end()) fail(52);
    return it->second;
}
void Runner::openFile(const Node* n, Frame& f) {
    std::string path = str(n->a[0].get(), f);
    int num = (int)this->num(n->a[1].get(), f);
    int mode = n->op;
    if (mode == 9) {  // OPEN "O", #1, "file"
        std::string m = upperS(str(n->a[2].get(), f));
        mode = m == "I" ? 1 : m == "O" ? 2 : m == "A" ? 3 : m == "B" ? 4 : 5;
    }
    if (num < 1 || num > 255) fail(52);
    if (files.count(num)) fail(55);
    if (mode == 4 || mode == 5) fail(73, "OPEN FOR RANDOM / BINARY");
    QFile qf;
    qf.mode = mode;
    qf.path = H.fullPath(path);
    if (mode == 1) {
        if (!H.readFile(qf.path, qf.data)) fail(53);
    } else if (mode == 2) {
        if (!H.writeFile(qf.path, "", false)) fail(75);
    } else if (mode == 3) {
        if (!H.exists(qf.path) && !H.writeFile(qf.path, "", false)) fail(75);
    }
    files[num] = qf;
}
// the next field of a sequential file (INPUT #): commas and new lines separate; quotes keep
std::string Runner::fileField(QFile& qf) {
    std::string& d = qf.data;
    size_t& p = qf.pos;
    while (p < d.size() && (d[p] == ' ' || d[p] == '\r' || d[p] == '\n')) ++p;
    if (p >= d.size()) fail(62);
    std::string out;
    if (d[p] == '"') {
        size_t e = d.find('"', p + 1);
        out = d.substr(p + 1, e == std::string::npos ? std::string::npos : e - p - 1);
        p = e == std::string::npos ? d.size() : e + 1;
        while (p < d.size() && d[p] == ' ') ++p;
        if (p < d.size() && d[p] == ',') ++p;
        else {
            if (p < d.size() && d[p] == '\r') ++p;
            if (p < d.size() && d[p] == '\n') ++p;
        }
        return out;
    }
    while (p < d.size() && d[p] != ',' && d[p] != '\r' && d[p] != '\n') out += d[p++];
    if (p < d.size() && d[p] == ',') ++p;
    else {
        if (p < d.size() && d[p] == '\r') ++p;
        if (p < d.size() && d[p] == '\n') ++p;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// ---------------------------------------------------------------- PRINT
std::string Runner::usingFormat(const std::string& fmt, const std::vector<Value>& vals) {
    std::string out;
    size_t vi = 0, i = 0;
    bool usedAny = false;
    auto nextVal = [&]() -> const Value* {
        if (vi >= vals.size()) return nullptr;
        return &vals[vi++];
    };
    while (vi < vals.size()) {
        if (i >= fmt.size()) {
            if (!usedAny) fail(5);
            i = 0;  // the format is used again for the rest
        }
        char c = fmt[i];
        if (c == '_' && i + 1 < fmt.size()) {
            out += fmt[i + 1];
            i += 2;
            continue;
        }
        if (c == '!') {
            const Value* v = nextVal();
            if (!v->isStr()) fail(13);
            out += v->s.empty() ? ' ' : v->s[0];
            ++i;
            usedAny = true;
            continue;
        }
        if (c == '&') {
            const Value* v = nextVal();
            if (!v->isStr()) fail(13);
            out += v->s;
            ++i;
            usedAny = true;
            continue;
        }
        if (c == '\\') {
            size_t e = fmt.find('\\', i + 1);
            if (e != std::string::npos) {
                size_t w = e - i + 1;
                const Value* v = nextVal();
                if (!v->isStr()) fail(13);
                std::string s = v->s.substr(0, w);
                s.append(w - s.size(), ' ');
                out += s;
                i = e + 1;
                usedAny = true;
                continue;
            }
        }
        // a number field: [+] [**|$$|**$] #... [,] [.#...] [^^^^] [+|-]
        size_t s = i;
        bool plus = false, star = false, dollar = false, comma = false, trailSign = false, expo = false;
        int intDigits = 0, decDigits = -1;
        if (fmt[i] == '+') {
            plus = true;
            ++i;
        }
        if (fmt.compare(i, 2, "**") == 0) {
            star = true;
            intDigits += 2;
            i += 2;
            if (i < fmt.size() && fmt[i] == '$') {
                dollar = true;
                ++i;
            }
        } else if (fmt.compare(i, 2, "$$") == 0) {
            dollar = true;
            intDigits += 1;
            i += 2;
        }
        bool any = star || dollar;
        while (i < fmt.size() && (fmt[i] == '#' || fmt[i] == ',')) {
            if (fmt[i] == ',') comma = true;
            else ++intDigits;
            ++i;
            any = true;
        }
        if (i < fmt.size() && fmt[i] == '.' && (any || (i + 1 < fmt.size() && fmt[i + 1] == '#'))) {
            ++i;
            decDigits = 0;
            while (i < fmt.size() && fmt[i] == '#') {
                ++decDigits;
                ++i;
            }
            any = true;
        }
        if (!any) {
            out += c;
            i = s + 1;
            continue;
        }
        if (fmt.compare(i, 4, "^^^^") == 0) {
            expo = true;
            i += 4;
        }
        if (i < fmt.size() && (fmt[i] == '+' || fmt[i] == '-') && !plus) {
            trailSign = true;
            plus = fmt[i] == '+';
            ++i;
        }
        const Value* v = nextVal();
        if (v->isStr()) fail(13);
        usedAny = true;
        double x = v->n;
        int dec = decDigits < 0 ? 0 : decDigits;
        char b[128];
        std::string body;
        if (expo) {
            snprintf(b, sizeof b, "%.*E", dec, std::fabs(x));
            body = b;
        } else {
            snprintf(b, sizeof b, "%.*f", dec, std::fabs(x));
            body = b;
            if (comma) {
                size_t dot = body.find('.');
                std::string ip = body.substr(0, dot), fp = dot == std::string::npos ? "" : body.substr(dot);
                std::string w;
                int cnt = 0;
                for (size_t k = ip.size(); k-- > 0;) {
                    w.insert(w.begin(), ip[k]);
                    if (++cnt % 3 == 0 && k > 0) w.insert(w.begin(), ',');
                }
                body = w + fp;
                intDigits += (int)(w.size() - ip.size());
            }
            if (body.rfind("0.", 0) == 0 && intDigits == 0) body = body.substr(1);
        }
        std::string sign = x < 0 ? "-" : plus ? "+" : "";
        if (dollar) body = "$" + body;
        if (!trailSign) body = sign + body;
        int width = intDigits + (decDigits >= 0 ? decDigits + 1 : 0) + (plus && !trailSign ? 1 : 0) + (dollar ? 1 : 0);
        if (expo) width = (int)body.size();
        if ((int)body.size() > width && !expo) body = "%" + body;
        while ((int)body.size() < width) body = (star ? "*" : " ") + body;
        if (trailSign) body += x < 0 ? "-" : plus ? "+" : " ";
        out += body;
    }
    // the format's literal text after the last field
    while (i < fmt.size() && std::string("#!&\\+$*").find(fmt[i]) == std::string::npos) out += fmt[i++];
    return out;
}

void Runner::printItems(const Node* n, Frame& f, std::string* toFile) {
    size_t k = (n->flags & 1) ? 1 : 0;
    std::string line;
    int col = toFile ? 0 : M.curX;
    auto emit = [&](const std::string& s) {
        if (toFile) {
            *toFile += s;
            for (char c : s) col = (c == '\n') ? 0 : col + 1;
        } else {
            out(s);
            col = M.curX;
        }
    };
    bool newlineAtEnd = true;
    if (n->flags & 2) {  // USING
        std::string fmt = str(n->a[k].get(), f);
        ++k;
        std::vector<Value> vals;
        for (; k < n->a.size(); ++k) {
            const Node* it = n->a[k].get();
            if (it->k == N_SEP) {
                newlineAtEnd = false;
                continue;
            }
            vals.push_back(eval(it, f));
            newlineAtEnd = true;
        }
        if (!vals.empty()) emit(usingFormat(fmt, vals));
        if (newlineAtEnd) emit("\r\n");
        return;
    }
    for (; k < n->a.size(); ++k) {
        const Node* it = n->a[k].get();
        if (it->k == N_SEP) {
            newlineAtEnd = false;
            if (it->op == ',') {
                int next = (col / 14 + 1) * 14;
                if (!toFile && next >= M.cols) emit("\r\n");
                else emit(std::string(next - col, ' '));
            }
            continue;
        }
        newlineAtEnd = true;
        if (it->k == N_BUILTIN && (it->op == B_TAB || it->op == B_SPC)) {
            int v = (int)num(it->a[0].get(), f);
            if (it->op == B_SPC) emit(std::string(std::max(0, v), ' '));
            else {
                int target = std::max(1, v) - 1;
                if (!toFile) target %= M.cols;
                if (target < col) {
                    emit("\r\n");
                    col = 0;
                }
                emit(std::string(target - col, ' '));
            }
            newlineAtEnd = k + 1 >= n->a.size();
            continue;
        }
        Value v = eval(it, f);
        std::string s;
        if (v.isStr()) s = v.s;
        else s = (v.n < 0 ? "" : " ") + numText(v.n, v.vt) + " ";
        if (!toFile && col + (int)s.size() > M.cols && col > 0 && (int)s.size() <= M.cols) emit("\r\n");
        emit(s);
    }
    if (newlineAtEnd) emit("\r\n");
}

// ---------------------------------------------------------------- INPUT
std::string Runner::readLine(bool echo) {
    std::string buf;
    M.cursorOn = true;
    int x0 = M.curX, y0 = M.curY;
    (void)x0;
    (void)y0;
    for (;;) {
        while (M.keyQueue().empty()) waitTurn(2);  // WAIT_INPUT
        int k = M.keyQueue().front();
        M.keyQueue().pop_front();
        if (k == 13) break;
        if (k == 8) {
            if (!buf.empty()) {
                buf.pop_back();
                if (echo) {
                    if (M.curX > 0) --M.curX;
                    else if (M.curY > 0) {
                        --M.curY;
                        M.curX = M.cols - 1;
                    }
                    if (M.mode == 0) M.cells[(size_t)M.curY * M.cols + M.curX] = Cell{' ', textAttr()};
                    else gtextChar(M.curX, M.curY, ' ');
                    M.stampScreen();
                }
            }
            continue;
        }
        if (k == 27) {
            while (!buf.empty()) {
                buf.pop_back();
                if (echo && M.curX > 0) {
                    --M.curX;
                    if (M.mode == 0) M.cells[(size_t)M.curY * M.cols + M.curX] = Cell{' ', textAttr()};
                    else gtextChar(M.curX, M.curY, ' ');
                }
            }
            M.stampScreen();
            continue;
        }
        if (k >= 32 && k < 256 && buf.size() < 255) {
            buf += (char)k;
            if (echo) outChar((uint8_t)k);
        }
    }
    M.cursorOn = false;
    return buf;
}

void Runner::inputStmt(const Node* n, Frame& f, bool lineIn) {
    size_t k = 0;
    if (n->flags & 1) {  // from a file
        QFile& qf = fileOf(num(n->a[0].get(), f));
        if (qf.mode != 1) fail(54);
        for (k = 1; k < n->a.size(); ++k) {
            Value& dst = lvalue(n->a[k].get(), f);
            if (lineIn) {
                if (qf.pos >= qf.data.size()) fail(62);
                size_t e = qf.data.find('\n', qf.pos);
                std::string l = qf.data.substr(qf.pos, e == std::string::npos ? std::string::npos : e - qf.pos);
                if (!l.empty() && l.back() == '\r') l.pop_back();
                qf.pos = e == std::string::npos ? qf.data.size() : e + 1;
                assign(dst, Value::str(l));
            } else {
                std::string fld = fileField(qf);
                if (dst.isStr()) assign(dst, Value::str(fld));
                else assign(dst, Value::num(atof(fld.c_str())));
            }
        }
        return;
    }
    for (;;) {
        if (n->flags & 4) out(n->str);
        if (!lineIn && (n->flags & 8)) out("? ");
        std::string l = readLine(true);
        if (!(n->flags & 2)) out("\r\n");
        if (lineIn) {
            assign(lvalue(n->a[0].get(), f), Value::str(l));
            return;
        }
        // the fields: commas separate, quotes keep commas
        std::vector<std::string> fields;
        std::string cur;
        bool q = false;
        for (char c : l) {
            if (c == '"') {
                q = !q;
                continue;
            }
            if (c == ',' && !q) {
                fields.push_back(cur);
                cur.clear();
                continue;
            }
            cur += c;
        }
        fields.push_back(cur);
        bool ok = fields.size() == n->a.size();
        std::vector<Value> vals;
        for (size_t i = 0; ok && i < fields.size(); ++i) {
            Value& dst = lvalue(n->a[i].get(), f);
            std::string fs = fields[i];
            if (dst.isStr()) vals.push_back(Value::str(fs));
            else {
                std::string t = fs;
                t.erase(0, t.find_first_not_of(' '));
                while (!t.empty() && t.back() == ' ') t.pop_back();
                char* end = nullptr;
                double v = t.empty() ? 0 : strtod(t.c_str(), &end);
                if (!t.empty() && end && *end) ok = false;
                vals.push_back(Value::num(v));
            }
        }
        if (!ok) {
            out("Redo from start\r\n");
            continue;
        }
        for (size_t i = 0; i < vals.size(); ++i) assign(lvalue(n->a[i].get(), f), vals[i]);
        return;
    }
}

void Runner::readData(Value& dst) {
    if (dataPtr >= P.data.size()) fail(4);
    const Value& v = P.data[dataPtr++].second;
    if (dst.isStr()) {
        if (v.isStr()) assign(dst, v);
        else assign(dst, Value::str(numText(v.n, VT_DOUBLE)));
        return;
    }
    if (v.isStr()) {
        if (v.fixedLen != -1) fail(13);
        std::string t = v.s;
        char* end = nullptr;
        double x = strtod(t.c_str(), &end);
        if (end == t.c_str() && !t.empty()) fail(2);
        assign(dst, Value::num(x));
        return;
    }
    assign(dst, v);
}

// ---------------------------------------------------------------- statements
int Runner::exec(const Node* n, Frame& f) {
    auto argOr = [&](size_t k, double def) -> double {
        return k < n->a.size() && n->a[k] ? num(n->a[k].get(), f) : def;
    };
    auto has = [&](size_t k) { return k < n->a.size() && n->a[k] != nullptr; };
    switch (n->k) {
        case S_LET: assign(lvalue(n->a[0].get(), f), eval(n->a[1].get(), f)); break;
        case S_PRINT:
            if (n->flags & 1) {
                QFile& qf = fileOf(num(n->a[0].get(), f));
                if (qf.mode == 1) fail(54);
                std::string s;
                printItems(n, f, &s);
                if (!H.writeFile(qf.path, s, true)) fail(61);
            } else if (n->flags & 8) {
                std::string s;  // LPRINT: there is no printer
                printItems(n, f, &s);
            } else printItems(n, f, nullptr);
            break;
        case S_WRITE: {
            std::string s;
            size_t k = (n->flags & 1) ? 1 : 0;
            for (size_t j = k; j < n->a.size(); ++j) {
                if (j > k) s += ",";
                Value v = eval(n->a[j].get(), f);
                s += v.isStr() ? "\"" + v.s + "\"" : numText(v.n, v.vt);
            }
            s += "\r\n";
            if (n->flags & 1) {
                QFile& qf = fileOf(num(n->a[0].get(), f));
                if (qf.mode == 1) fail(54);
                if (!H.writeFile(qf.path, s, true)) fail(61);
            } else out(s);
            break;
        }
        case S_INPUT: inputStmt(n, f, false); break;
        case S_LINEINPUT: inputStmt(n, f, true); break;
        case S_CLS: clearScreen((int)argOr(0, 0)); break;
        case S_COLOR: {
            if (M.mode == 0) {
                if (has(0)) fg = (int)num(n->a[0].get(), f) & 31;
                if (has(1)) bg = (int)num(n->a[1].get(), f) & 15;
            } else if (M.mode == 1) {
                if (has(0)) M.palette[0] = kEga[(int)num(n->a[0].get(), f) & 15];
                if (has(1)) {
                    int pal = (int)num(n->a[1].get(), f) & 1;
                    M.palette[1] = pal ? 0x55FFFF : 0x55FF55;
                    M.palette[2] = pal ? 0xFF55FF : 0xFF5555;
                    M.palette[3] = pal ? 0xFFFFFF : 0xFFFF55;
                }
            } else {
                if (has(0)) fg = (int)num(n->a[0].get(), f);
                if (has(1) && (M.mode == 7 || M.mode == 8 || M.mode == 9)) {
                    bg = (int)num(n->a[1].get(), f) & 15;
                    M.palette[0] = kEga[bg];
                }
            }
            M.stampScreen();
            break;
        }
        case S_LOCATE: {
            if (has(0)) {
                int r = (int)num(n->a[0].get(), f);
                if (r < 1 || r > M.rows) fail(5);
                M.curY = r - 1;
            }
            if (has(1)) {
                int c = (int)num(n->a[1].get(), f);
                if (c < 1 || c > M.cols) fail(5);
                M.curX = c - 1;
            }
            if (has(2)) M.cursorOn = num(n->a[2].get(), f) != 0;
            break;
        }
        case S_BEEP: H.sound(800, 250); break;
        case S_SOUND: {
            double hz = argOr(0, 0), ticks = argOr(1, 1);
            if (hz != 0 && (hz < 37 || hz > 32767)) fail(5);
            double ms = ticks * 1000.0 / 18.2;
            H.sound(hz, ms);
            long long until = M.nowMs() + (long long)ms;
            while (M.nowMs() < until) waitTurn(4);
            break;
        }
        case S_PLAY: play(str(n->a[0].get(), f)); break;
        case S_SLEEP: {
            double s = argOr(0, 0);
            long long until = s > 0 ? M.nowMs() + (long long)(s * 1000) : -1;
            size_t keysBefore = M.keyQueue().size();
            while ((until < 0 || M.nowMs() < until) && M.keyQueue().size() <= keysBefore) waitTurn(4);
            break;
        }
        case S_RANDOMIZE: {
            double seed = has(0) ? num(n->a[0].get(), f) : H.timer();
            uint32_t bits;
            float fs = (float)seed;
            memcpy(&bits, &fs, 4);
            rnd = (rnd & 0xFF) | (((bits >> 16) ^ (bits & 0xFFFF)) << 8);
            rnd &= 0xFFFFFF;
            break;
        }
        case S_DIM: {
            if (n->op == 1) {  // an array
                std::shared_ptr<Array>& a = arr(n, f);
                if (n->flags & 4) {  // DIM A(): dynamic, sized later
                    break;
                }
                if (a && !(n->flags & 1) && !a->dynamic) fail(10);
                std::vector<int> lo, hi;
                for (const auto& pr : n->a) {
                    lo.push_back(pr->a[0] ? (int)std::lround(num(pr->a[0].get(), f)) : optionBase);
                    hi.push_back((int)std::lround(num(pr->a[1].get(), f)));
                }
                a = dimArray(n, lo, hi);
                a->dynamic = (n->flags & 1) != 0;
                if (n->flags & 1) a->dynamic = true;
            } else {
                Value& v = var(n, f);
                if (v.vt != n->vt || (n->vt == VT_RECORD && !v.rec)) v = fresh(n->vt, n->recType, n->fixedLen);
                else if (n->vt == VT_STRING && n->fixedLen) v = fresh(n->vt, -1, n->fixedLen);
            }
            break;
        }
        case S_ERASE:
            for (const auto& a : n->a) {
                std::shared_ptr<Array>& ar = arr(a.get(), f);
                if (!ar) continue;
                if (ar->dynamic) ar.reset();
                else {
                    Value init = fresh(ar->vt, ar->recType, ar->fixedLen);
                    for (auto& v : ar->data) v = ar->vt == VT_RECORD ? deepCopy(init) : init;
                }
            }
            break;
        case S_READ:
            for (const auto& t : n->a) readData(lvalue(t.get(), f));
            break;
        case S_RESTORE:
            if (n->str.empty()) dataPtr = 0;
            else {
                auto it = P.dataLabels.find(n->str);
                if (it == P.dataLabels.end()) fail(8);
                dataPtr = it->second;
            }
            break;
        case S_SWAP: {
            Value& a = lvalue(n->a[0].get(), f);
            Value& b = lvalue(n->a[1].get(), f);
            if (a.vt != b.vt) fail(13);
            std::swap(a, b);
            if (a.fixedLen != b.fixedLen) {
                Value ta = a, tb = b;
                std::swap(a.fixedLen, b.fixedLen);
                a = coerce(ta, a.vt, a.fixedLen);
                b = coerce(tb, b.vt, b.fixedLen);
            }
            break;
        }
        case S_CALL: callProc(n->proc.get(), n->a, f, n->line); break;
        case S_ONGOTO: {
            int k = (int)std::lround(num(n->a[0].get(), f));
            if (k < 0 || k > 255) fail(5);
            if (k < 1 || k >= (int)n->a.size()) break;
            auto it = f.proc->labels.find(n->a[k]->str);
            if (it == f.proc->labels.end()) fail(8);
            if (n->op == 1) f.gosubs.push_back(f.pc + 1);
            return it->second;
        }
        case S_OPEN: openFile(n, f); break;
        case S_CLOSE:
            if (n->a.empty()) files.clear();
            for (const auto& a : n->a) files.erase((int)num(a.get(), f));
            break;
        case S_KILL: {
            std::string p = H.fullPath(str(n->a[0].get(), f));
            if (!H.exists(p)) fail(53);
            if (!H.removeFile(p)) fail(75);
            break;
        }
        case S_NAME: {
            std::string a = H.fullPath(str(n->a[0].get(), f)), b = H.fullPath(str(n->a[1].get(), f));
            if (!H.exists(a)) fail(53);
            if (H.exists(b)) fail(58);
            if (!H.renameFile(a, b)) fail(75);
            break;
        }
        case S_MIDSTMT: {
            Value& s = lvalue(n->a[0].get(), f);
            if (!s.isStr()) fail(13);
            long long st = std::llround(num(n->a[1].get(), f));
            std::string r = str(n->a[3].get(), f);
            long long len = n->a[2] ? std::llround(num(n->a[2].get(), f)) : (long long)r.size();
            if (st < 1 || len < 0) fail(5);
            for (long long k = 0; k < len && k < (long long)r.size() && st - 1 + k < (long long)s.s.size(); ++k) s.s[st - 1 + k] = r[k];
            break;
        }
        case S_LSET:
        case S_RSET: {
            Value& d = lvalue(n->a[0].get(), f);
            std::string v = str(n->a[1].get(), f);
            if (!d.isStr()) fail(13);
            size_t w = d.s.size();
            v = v.substr(0, w);
            if (n->k == S_LSET) d.s = v + std::string(w - v.size(), ' ');
            else d.s = std::string(w - v.size(), ' ') + v;
            break;
        }
        case S_SCREEN: {
            if (has(0)) {
                int m = (int)num(n->a[0].get(), f);
                if (m != M.mode) setMode(m);
            }
            break;
        }
        case S_PSET: {
            if (M.mode == 0) fail(5);
            double x = num(n->a[0]->a[0].get(), f), y = num(n->a[0]->a[1].get(), f);
            if (n->flags & 1) {
                x += gx;
                y += gy;
            }
            int c = n->a[1] ? (int)num(n->a[1].get(), f) : (n->op ? 0 : fg);
            int px, py;
            physical(x, y, px, py);
            pset(px, py, c);
            gx = x;
            gy = y;
            M.stampScreen();
            break;
        }
        case S_LINE: {
            if (M.mode == 0) fail(5);
            double x1 = gx, y1 = gy;
            if (n->a[0]) {
                x1 = num(n->a[0]->a[0].get(), f);
                y1 = num(n->a[0]->a[1].get(), f);
                if (n->flags & 1) {
                    x1 += gx;
                    y1 += gy;
                }
            }
            double x2 = num(n->a[1]->a[0].get(), f), y2 = num(n->a[1]->a[1].get(), f);
            if (n->flags & 2) {
                x2 += x1;
                y2 += y1;
            }
            int c = n->a[2] ? (int)num(n->a[2].get(), f) : fg;
            unsigned style = n->a[3] ? (unsigned)((long long)num(n->a[3].get(), f) & 0xFFFF) : 0xFFFF;
            int a, b, cc, d;
            physical(x1, y1, a, b);
            physical(x2, y2, cc, d);
            if (n->op == 0) lineTo(a, b, cc, d, c, style);
            else box(a, b, cc, d, c, n->op == 2);
            gx = x2;
            gy = y2;
            break;
        }
        case S_CIRCLE: {
            if (M.mode == 0) fail(5);
            double x = num(n->a[0]->a[0].get(), f), y = num(n->a[0]->a[1].get(), f);
            if (n->flags & 1) {
                x += gx;
                y += gy;
            }
            double r = num(n->a[1].get(), f);
            int c = has(2) ? (int)num(n->a[2].get(), f) : fg;
            bool arc = has(3) || has(4);
            double a1 = has(3) ? num(n->a[3].get(), f) : 0, a2 = has(4) ? num(n->a[4].get(), f) : 6.283185307179586;
            bool r1 = a1 < 0, r2 = a2 < 0;
            double defAspect = 4.0 * M.ph / (3.0 * M.pw);
            double aspect = has(5) ? num(n->a[5].get(), f) : defAspect;
            circle(x, y, r, c, std::fabs(a1), std::fabs(a2), aspect, arc, r1, r2);
            gx = x;
            gy = y;
            break;
        }
        case S_PAINT: {
            if (M.mode == 0) fail(5);
            double x = num(n->a[0]->a[0].get(), f), y = num(n->a[0]->a[1].get(), f);
            if (n->flags & 1) {
                x += gx;
                y += gy;
            }
            int c = fg;
            if (has(1)) {
                Value v = eval(n->a[1].get(), f);
                c = v.isStr() ? (v.s.empty() ? fg : (uint8_t)v.s[0] & 15) : (int)v.n;
            }
            int border = has(2) ? (int)num(n->a[2].get(), f) : c;
            int px, py;
            physical(x, y, px, py);
            paint(px, py, c, border);
            gx = x;
            gy = y;
            break;
        }
        case S_DRAW: draw(str(n->a[0].get(), f), f); M.stampScreen(); break;
        case S_PALETTE: {
            if (!has(0)) {
                resetPalette();
                M.stampScreen();
                break;
            }
            int a = (int)num(n->a[0].get(), f);
            long long c = (long long)num(n->a[1].get(), f);
            if (a < 0 || a > 255) fail(5);
            if (M.mode == 12 || M.mode == 13 || M.mode == 11) {
                int r = (int)(c & 63), g = (int)((c >> 8) & 63), b = (int)((c >> 16) & 63);
                M.palette[a] = (uint32_t)(((r * 255 / 63) << 16) | ((g * 255 / 63) << 8) | (b * 255 / 63));
            } else if (M.mode == 0) {
                if (a < 16) M.palette[a] = egaColor((int)(c & 63));
            } else M.palette[a] = egaColor((int)(c & 63));
            M.stampScreen();
            break;
        }
        case S_GET:
        case S_PUT: {
            if (M.mode == 0) fail(5);
            double x1 = num(n->a[0]->a[0].get(), f), y1 = num(n->a[0]->a[1].get(), f);
            if (n->flags & 1) {
                x1 += gx;
                y1 += gy;
            }
            const Node* an = n->a[2].get();
            std::shared_ptr<Array>& ar = arr(an, f);
            if (!ar) fail(5);
            size_t idx = 0;
            if (!(an->flags & 1)) element(an, f, &idx);
            int px1, py1;
            physical(x1, y1, px1, py1);
            if (n->k == S_GET) {
                double x2 = num(n->a[1]->a[0].get(), f), y2 = num(n->a[1]->a[1].get(), f);
                if (n->flags & 2) {
                    x2 += x1;
                    y2 += y1;
                }
                int px2, py2;
                physical(x2, y2, px2, py2);
                if (px1 > px2) std::swap(px1, px2);
                if (py1 > py2) std::swap(py1, py2);
                if (px1 < 0 || py1 < 0 || px2 >= M.pw || py2 >= M.ph) fail(5);
                Sprite sp;
                sp.w = px2 - px1 + 1;
                sp.h = py2 - py1 + 1;
                for (int y = py1; y <= py2; ++y)
                    for (int x = px1; x <= px2; ++x) sp.px.push_back((uint8_t)pget(x, y));
                sprites[{ar.get(), idx}] = sp;
                // QBasic's header in the array: width (bits) and height
                if (idx < ar->data.size() && ar->data[idx].vt != VT_STRING && ar->data[idx].vt != VT_RECORD) {
                    int bpp = M.mode == 13 ? 8 : M.mode == 1 ? 2 : (M.mode == 2 || M.mode == 11) ? 1 : 1;
                    ar->data[idx].n = sp.w * bpp;
                    if (idx + 1 < ar->data.size()) ar->data[idx + 1].n = sp.h;
                }
            } else {
                auto it = sprites.find({ar.get(), idx});
                if (it == sprites.end()) fail(5);
                const Sprite& sp = it->second;
                if (px1 < 0 || py1 < 0 || px1 + sp.w > M.pw || py1 + sp.h > M.ph) fail(5);
                for (int y = 0; y < sp.h; ++y)
                    for (int x = 0; x < sp.w; ++x) {
                        int s = sp.px[(size_t)y * sp.w + x], d = pget(px1 + x, py1 + y), r = s;
                        int mask = M.mode == 13 ? 255 : M.mode == 1 ? 3 : (M.mode == 2 || M.mode == 11) ? 1 : 15;
                        switch (n->op) {
                            case 0: r = s; break;
                            case 1: r = ~s & mask; break;
                            case 2: r = s & d; break;
                            case 3: r = s | d; break;
                            default: r = s ^ d; break;
                        }
                        M.pix[(size_t)(py1 + y) * M.pw + px1 + x] = (uint8_t)r;
                    }
                M.stampScreen();
            }
            break;
        }
        case S_VIEWPRINT: {
            if (n->a.empty()) {
                viewTop = 0;
                viewBottom = M.rows - 1;
            } else {
                int t = (int)num(n->a[0].get(), f), b = (int)num(n->a[1].get(), f);
                if (t < 1 || b > M.rows || t > b) fail(5);
                viewTop = t - 1;
                viewBottom = b - 1;
            }
            M.curX = 0;
            M.curY = viewTop;
            break;
        }
        case S_VIEW: {
            if (n->a.empty()) {
                vx1 = vy1 = 0;
                vx2 = M.pw - 1;
                vy2 = M.ph - 1;
                viewRel = false;
                break;
            }
            vx1 = (int)num(n->a[0]->a[0].get(), f);
            vy1 = (int)num(n->a[0]->a[1].get(), f);
            vx2 = (int)num(n->a[1]->a[0].get(), f);
            vy2 = (int)num(n->a[1]->a[1].get(), f);
            if (vx1 > vx2) std::swap(vx1, vx2);
            if (vy1 > vy2) std::swap(vy1, vy2);
            vx1 = std::max(0, vx1);
            vy1 = std::max(0, vy1);
            vx2 = std::min(M.pw - 1, vx2);
            vy2 = std::min(M.ph - 1, vy2);
            viewRel = n->op == 0;
            if (has(2)) box(vx1, vy1, vx2, vy2, (int)num(n->a[2].get(), f), true);
            if (has(3)) {
                int b = (int)num(n->a[3].get(), f);
                int sx1 = vx1, sy1 = vy1, sx2 = vx2, sy2 = vy2;
                vx1 = 0, vy1 = 0, vx2 = M.pw - 1, vy2 = M.ph - 1;
                box(sx1 - 1, sy1 - 1, sx2 + 1, sy2 + 1, b, false);
                vx1 = sx1, vy1 = sy1, vx2 = sx2, vy2 = sy2;
            }
            break;
        }
        case S_WINDOW: {
            if (n->a.empty()) {
                window = false;
                break;
            }
            window = true;
            windowScreen = n->op == 1;
            wx1 = num(n->a[0]->a[0].get(), f);
            wy1 = num(n->a[0]->a[1].get(), f);
            wx2 = num(n->a[1]->a[0].get(), f);
            wy2 = num(n->a[1]->a[1].get(), f);
            if (wx1 > wx2) std::swap(wx1, wx2);
            if (wy1 > wy2) std::swap(wy1, wy2);
            if (wx1 == wx2 || wy1 == wy2) fail(5);
            break;
        }
        case S_ONERROR:
            errLabel = n->str == "0" ? "" : n->str;
            if (!errLabel.empty() && !P.main.labels.count(errLabel)) fail(8);
            break;
        case S_RESUME: {
            if (!inHandler) fail(20);
            inHandler = false;
            int back = resumePc;
            if (n->op == 1) ++back;
            else if (n->op == 2) {
                auto it = P.main.labels.find(n->str);
                if (it == P.main.labels.end()) fail(8);
                back = it->second;
            }
            return back;
        }
        case S_ERROR: {
            int c = (int)num(n->a[0].get(), f);
            if (c < 1 || c > 255) fail(5);
            fail(c);
        }
        case S_NOP:
            if (n->op == 1) optionBase = (int)num(n->a[0].get(), f) ? 1 : 0;
            break;
        case S_CLEAR:
            initFrame(mod, &P.main);
            files.clear();
            break;
        default: break;
    }
    return -1;
}

// ---------------------------------------------------------------- built-in functions
Value Runner::builtinCall(const Node* n, Frame& f) {
    auto A = [&](size_t k) { return eval(n->a[k].get(), f); };
    auto N = [&](size_t k) { return num(n->a[k].get(), f); };
    auto S = [&](size_t k) { return str(n->a[k].get(), f); };
    auto single = [&](double v, size_t argIdx = 0) {
        Vt t = VT_SINGLE;
        if (argIdx < n->a.size()) {
            Value a = A(argIdx);
            if (a.vt == VT_DOUBLE) t = VT_DOUBLE;
        }
        return Value::num(t == VT_SINGLE ? (double)(float)v : v, t);
    };
    switch ((Bi)n->op) {
        case B_ABS: {
            Value v = A(0);
            if (v.isStr()) fail(13);
            v.n = std::fabs(v.n);
            return v;
        }
        case B_ASC: {
            std::string s = S(0);
            if (s.empty()) fail(5);
            return Value::num((uint8_t)s[0], VT_INT);
        }
        case B_ATN: return single(std::atan(N(0)));
        case B_CDBL: return Value::num(N(0), VT_DOUBLE);
        case B_CHR: {
            double c = N(0);
            if (c < 0 || c > 255) fail(5);
            return Value::str(std::string(1, (char)(int)c));
        }
        case B_CINT: return coerce(Value::num(N(0)), VT_INT);
        case B_CLNG: return coerce(Value::num(N(0)), VT_LONG);
        case B_COS: return single(std::cos(N(0)));
        case B_CSNG: return Value::num((double)(float)N(0), VT_SINGLE);
        case B_CSRLIN: return Value::num(M.curY + 1, VT_INT);
        case B_DATE: return Value::str(H.date());
        case B_ENVIRON: return Value::str("");
        case B_EOF: {
            QFile& qf = fileOf(N(0));
            if (qf.mode != 1) return Value::num(-1, VT_INT);
            size_t p = qf.pos;
            while (p < qf.data.size() && (qf.data[p] == '\r' || qf.data[p] == '\n' || qf.data[p] == 26)) ++p;
            return Value::num(p >= qf.data.size() ? -1 : 0, VT_INT);
        }
        case B_ERL: return Value::num(errLine, VT_LONG);
        case B_ERR: return Value::num(errCode, VT_INT);
        case B_EXP: {
            double v = N(0);
            if (v > 88.02969) fail(6);
            return single(std::exp(v));
        }
        case B_FIX: {
            Value v = A(0);
            v.n = std::trunc(toNum(v));
            return v;
        }
        case B_FREEFILE: {
            for (int k = 1; k < 256; ++k)
                if (!files.count(k)) return Value::num(k, VT_INT);
            fail(67);
        }
        case B_HEX:
        case B_OCT: {
            long long v = ival(N(0));
            if (v < 0) v &= v >= -32768 ? 0xFFFF : 0xFFFFFFFFLL;
            char b[32];
            snprintf(b, sizeof b, n->op == B_HEX ? "%llX" : "%llo", v);
            return Value::str(b);
        }
        case B_INKEY: {
            if (M.keyQueue().empty()) return Value::str("");
            int k = M.keyQueue().front();
            M.keyQueue().pop_front();
            if (k >= 0x100) return Value::str(std::string(1, '\0') + (char)(k - 0x100));
            return Value::str(std::string(1, (char)k));
        }
        case B_INPUTS: {
            int cnt = (int)N(0);
            if (cnt < 0) fail(5);
            if (n->a.size() > 1) {
                QFile& qf = fileOf(N(1));
                std::string s = qf.data.substr(qf.pos, cnt);
                qf.pos += s.size();
                if ((int)s.size() < cnt) fail(62);
                return Value::str(s);
            }
            std::string s;
            while ((int)s.size() < cnt) {
                while (M.keyQueue().empty()) waitTurn(3);  // WAIT_KEY
                int k = M.keyQueue().front();
                M.keyQueue().pop_front();
                s += (char)(k >= 0x100 ? 0 : k);
            }
            return Value::str(s);
        }
        case B_INSTR: {
            size_t start = 1;
            std::string a, b;
            if (n->a.size() == 3) {
                start = (size_t)std::max(1.0, N(0));
                a = S(1);
                b = S(2);
            } else {
                a = S(0);
                b = S(1);
            }
            if (start > a.size()) return Value::num(0, VT_INT);
            if (b.empty()) return Value::num((double)start, VT_INT);
            size_t p = a.find(b, start - 1);
            return Value::num(p == std::string::npos ? 0 : (double)(p + 1), VT_INT);
        }
        case B_INT: {
            Value v = A(0);
            v.n = std::floor(toNum(v));
            return v;
        }
        case B_LBOUND:
        case B_UBOUND: {
            std::shared_ptr<Array>& a = arr(n->a[0].get(), f);
            if (!a) fail(9);
            int d = n->a.size() > 1 ? (int)N(1) : 1;
            if (d < 1 || d > (int)a->lo.size()) fail(9);
            return Value::num(n->op == B_LBOUND ? a->lo[d - 1] : a->hi[d - 1], VT_INT);
        }
        case B_LCASE: {
            std::string s = S(0);
            for (char& c : s) c = (char)tolower((unsigned char)c);
            return Value::str(s);
        }
        case B_UCASE: return Value::str(upperS(S(0)));
        case B_LEFT: {
            std::string s = S(0);
            double k = N(1);
            if (k < 0) fail(5);
            return Value::str(s.substr(0, (size_t)k));
        }
        case B_RIGHT: {
            std::string s = S(0);
            double k = N(1);
            if (k < 0) fail(5);
            size_t kk = (size_t)k;
            return Value::str(kk >= s.size() ? s : s.substr(s.size() - kk));
        }
        case B_MID: {
            std::string s = S(0);
            double st = N(1);
            if (st < 1) fail(5);
            double len = n->a.size() > 2 ? N(2) : 1e9;
            if (len < 0) fail(5);
            if ((size_t)st > s.size()) return Value::str("");
            return Value::str(s.substr((size_t)st - 1, (size_t)std::min(len, 1e9)));
        }
        case B_LEN: {
            const Node* a = n->a[0].get();
            Value v = A(0);
            if (v.isStr()) return Value::num((double)v.s.size(), VT_INT);
            (void)a;
            int sz = v.vt == VT_INT ? 2 : v.vt == VT_LONG || v.vt == VT_SINGLE ? 4 : v.vt == VT_DOUBLE ? 8 : 0;
            if (v.vt == VT_RECORD) {
                sz = 0;
                for (const auto& fl : P.types[v.recType].fields)
                    sz += fl.vt == VT_INT ? 2 : fl.vt == VT_STRING ? fl.fixedLen : fl.vt == VT_DOUBLE ? 8 : 4;
            }
            return Value::num(sz, VT_INT);
        }
        case B_LOC: {
            QFile& qf = fileOf(N(0));
            return Value::num((double)(qf.pos / 128), VT_LONG);
        }
        case B_LOF: {
            QFile& qf = fileOf(N(0));
            std::string d;
            if (qf.mode != 1) H.readFile(qf.path, d);
            return Value::num((double)(qf.mode == 1 ? qf.data.size() : d.size()), VT_LONG);
        }
        case B_LOG: {
            double v = N(0);
            if (v <= 0) fail(5);
            return single(std::log(v));
        }
        case B_LTRIM: {
            std::string s = S(0);
            size_t k = s.find_first_not_of(' ');
            return Value::str(k == std::string::npos ? "" : s.substr(k));
        }
        case B_RTRIM: {
            std::string s = S(0);
            while (!s.empty() && s.back() == ' ') s.pop_back();
            return Value::str(s);
        }
        case B_PEEK: {
            int addr = (int)N(0);
            if (addr == 0x417) return Value::num(0, VT_INT);  // the keyboard flags
            return Value::num(0, VT_INT);
        }
        case B_POINT: {
            if (n->a.size() == 1) {
                int w = (int)N(0);
                int px, py;
                physical(gx, gy, px, py);
                return Value::num(w == 0 ? px : w == 1 ? py : w == 2 ? gx : gy, VT_SINGLE);
            }
            int px, py;
            physical(N(0), N(1), px, py);
            if (px < vx1 || px > vx2 || py < vy1 || py > vy2) return Value::num(-1, VT_INT);
            return Value::num(pget(px, py), VT_INT);
        }
        case B_POS: return Value::num(M.curX + 1, VT_INT);
        case B_RND: {
            double a = n->a.empty() ? 1 : N(0);
            if (a == 0) return Value::num((double)rnd / 16777216.0, VT_SINGLE);
            if (a < 0) {
                float fs = (float)a;
                uint32_t bits;
                memcpy(&bits, &fs, 4);
                rnd = (bits + (bits >> 24)) & 0xFFFFFF;
            }
            rnd = (rnd * 0xFD43FDu + 0xC39EC3u) & 0xFFFFFF;  // QBasic's generator
            return Value::num((double)(float)((double)rnd / 16777216.0), VT_SINGLE);
        }
        case B_SCREENF: {
            int r = (int)N(0) - 1, c = (int)N(1) - 1;
            if (r < 0 || c < 0 || r >= M.rows || c >= M.cols) fail(5);
            bool attr = n->a.size() > 2 && N(2) != 0;
            if (M.mode != 0) return Value::num(attr ? 0 : 32, VT_INT);
            const Cell& cl = M.cells[(size_t)r * M.cols + c];
            return Value::num(attr ? cl.at : cl.ch, VT_INT);
        }
        case B_SGN: {
            double v = N(0);
            return Value::num(v > 0 ? 1 : v < 0 ? -1 : 0, VT_INT);
        }
        case B_SIN: return single(std::sin(N(0)));
        case B_SPACE:
        case B_SPC: {
            double k = N(0);
            if (k < 0) fail(5);
            return Value::str(std::string((size_t)k, ' '));
        }
        case B_SQR: {
            double v = N(0);
            if (v < 0) fail(5);
            return single(std::sqrt(v));
        }
        case B_STR: {
            Value v = A(0);
            if (v.isStr()) fail(13);
            return Value::str((v.n < 0 ? "" : " ") + numText(v.n, v.vt));
        }
        case B_STRING: {
            double k = N(0);
            if (k < 0) fail(5);
            Value c = A(1);
            char ch = c.isStr() ? (c.s.empty() ? (fail(5), ' ') : c.s[0]) : (char)(int)c.n;
            return Value::str(std::string((size_t)k, ch));
        }
        case B_TAB: return Value::str(std::string((size_t)std::max(0.0, N(0) - 1 - M.curX), ' '));
        case B_TAN: return single(std::tan(N(0)));
        case B_TIME: return Value::str(H.time());
        case B_TIMER: return Value::num((double)(float)H.timer(), VT_SINGLE);
        case B_VAL: {
            std::string s = S(0);
            std::string t;
            for (char c : s)
                if (c != ' ' && c != '\t') t += c;
            if (t.rfind("&H", 0) == 0 || t.rfind("&h", 0) == 0) return Value::num((double)strtoll(t.c_str() + 2, nullptr, 16), VT_LONG);
            if (t.rfind("&O", 0) == 0 || t.rfind("&o", 0) == 0) return Value::num((double)strtoll(t.c_str() + 2, nullptr, 8), VT_LONG);
            for (char& c : t)
                if (c == 'D' || c == 'd') c = 'E';
            return Value::num(atof(t.c_str()), VT_DOUBLE);
        }
        case B_INP: return Value::num(0, VT_INT);
        case B_FRE: return Value::num(60000, VT_LONG);
        case B_COMMAND: return Value::str("");
        case B_MKI: {
            int v = (int)coerce(Value::num(N(0)), VT_INT).n;
            return Value::str(std::string{(char)(v & 0xFF), (char)((v >> 8) & 0xFF)});
        }
        case B_CVI: {
            std::string s = S(0);
            if (s.size() < 2) fail(5);
            int16_t v = (int16_t)((uint8_t)s[0] | ((uint8_t)s[1] << 8));
            return Value::num(v, VT_INT);
        }
        case B_VARPTR: return Value::num(0, VT_INT);
        default: break;
    }
    fail(5);
}

}  // namespace qb
