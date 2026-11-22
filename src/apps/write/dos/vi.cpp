// vi.cpp - vi look: Bill Joy's visual editor as it was used on 1980s terminals (4.3BSD vi /
// nvi behaviour, not vim).
//
// Full-screen text with '~' past the end of the file and '@' for a long line that does not fit
// at the bottom, long lines folded at the screen edge (vi has no word wrap), the bottom line for
// messages and ':' commands, no mode indicator unless ':set showmode'.  Command mode is parsed
// from a small typeahead string ("3dw", "\"a2yy", "d/foo") so counts, buffers, operators and
// '.' work the way they did.  'u' undoes the last change and 'u' again undoes the undo; in the
// nvi way '.' after 'u' keeps going in the same direction, Ctrl-R redoes.  ex commands include
// ranges, :s with a small ed-style regular expression engine, :g, :m, :t, :r, :w, :e, :n, :set,
// plus RetroWrite extras (:spell, :thes, :enc, :tail, :look, :help).
#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cwctype>
#include <map>
#include "fileio.h"
#include "look.h"
#include "revise.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
using namespace look;
typedef std::u32string ustr;

// private key codes for keys that have no character
enum : char32_t {
    K_UP = 0xE001, K_DOWN, K_LEFT, K_RIGHT, K_PGUP, K_PGDN, K_HOME, K_END, K_DEL, K_INS, K_PASTE
};
const char32_t ESC = 27, CR = 13, BS = 8;
constexpr char32_t ctl(char c) { return (char32_t)(c & 0x1F); }

bool isDigit(char32_t c) { return c >= U'0' && c <= U'9'; }
bool isBlank(char32_t c) { return c == U' ' || c == U'\t'; }
bool isWordC(char32_t c) { return Editor::isWordChar(c); }
char32_t lowerC(char32_t c) { return c < 0x10000 ? (char32_t)towlower((wint_t)c) : c; }
char32_t upperC(char32_t c) { return c < 0x10000 ? (char32_t)towupper((wint_t)c) : c; }
bool isUpperC(char32_t c) { return c < 0x10000 && iswupper((wint_t)c); }
bool isLowerC(char32_t c) { return c < 0x10000 && iswlower((wint_t)c); }

ustr trim(const ustr& s) {
    size_t a = 0, b = s.size();
    while (a < b && isBlank(s[a])) ++a;
    while (b > a && isBlank(s[b - 1])) --b;
    return s.substr(a, b - a);
}
ustr chars(const std::vector<Ch>& t) {
    ustr s;
    s.reserve(t.size());
    for (const Ch& c : t) s += (char32_t)c.c;
    return s;
}
int toInt(const ustr& s, int def) {
    if (s.empty()) return def;
    long long v = 0;
    for (char32_t c : s) {
        if (!isDigit(c)) return def;
        v = std::min(v * 10 + (c - U'0'), (long long)INT_MAX);
    }
    return (int)v;
}

// ======================================================================= regular expressions
// ed/vi style: literal chars, . * ^ $ [class] [^class] \( \) \< \> and \ escapes.
struct RNode {
    enum T { CH, ANY, CLS, BOL, EOL, WB, WE, GS, GE } t = CH;
    char32_t c = 0;
    bool star = false, neg = false;
    int g = 0, bits = 0;  // bits: 1 alpha 2 digit 4 space 8 upper 16 lower 32 punct 64 alnum
    std::vector<std::pair<char32_t, char32_t>> rg;
};

class Regex {
public:
    std::vector<RNode> n;
    bool icase = false;
    int ngroups = 0;
    int gs[10], ge[10];

    bool compile(const ustr& p, bool magic, ustr& err) {
        n.clear();
        ngroups = 0;
        std::vector<int> open;
        for (size_t i = 0; i < p.size(); ++i) {
            char32_t c = p[i];
            RNode r;
            if (c == U'\\' && i + 1 < p.size()) {
                char32_t d = p[++i];
                if (d == U'(') {
                    if (ngroups >= 9) { err = U("Too many \\("); return false; }
                    r.t = RNode::GS;
                    r.g = ++ngroups;
                    open.push_back(r.g);
                } else if (d == U')') {
                    if (open.empty()) { err = U("Unmatched \\)"); return false; }
                    r.t = RNode::GE;
                    r.g = open.back();
                    open.pop_back();
                } else if (d == U'<') r.t = RNode::WB;
                else if (d == U'>') r.t = RNode::WE;
                else if (d == U't') r.c = U'\t';
                else if (!magic && d == U'.') r.t = RNode::ANY;
                else if (!magic && d == U'*') {
                    if (canStar()) { n.back().star = true; continue; }
                    r.c = U'*';
                } else if (!magic && d == U'[') {
                    if (!parseClass(p, i, r, err)) return false;
                } else r.c = d;
                n.push_back(r);
                continue;
            }
            if (c == U'^' && (n.empty() || n.back().t == RNode::GS)) r.t = RNode::BOL;
            else if (c == U'$' && (i + 1 == p.size() || (p[i + 1] == U'\\' && i + 2 < p.size() && p[i + 2] == U')')))
                r.t = RNode::EOL;
            else if (magic && c == U'.') r.t = RNode::ANY;
            else if (magic && c == U'*') {
                if (canStar()) { n.back().star = true; continue; }
                r.c = U'*';
            } else if (magic && c == U'[') {
                if (!parseClass(p, i, r, err)) return false;
            } else r.c = c;
            n.push_back(r);
        }
        if (!open.empty()) { err = U("Unmatched \\("); return false; }
        return true;
    }
    // first match starting at or after `from`
    bool search(const Ch* t, int len, int from, int& s, int& e) {
        t_ = t;
        len_ = len;
        bool bol = !n.empty() && n[0].t == RNode::BOL;
        for (int st = from; st <= len; ++st) {
            if (bol && st > 0) break;
            clearGroups();
            int end;
            if (matchHere(0, st, end)) {
                s = st;
                e = end;
                gs[0] = s;
                ge[0] = e;
                return true;
            }
        }
        return false;
    }
    // last match starting before `before`
    bool searchBack(const Ch* t, int len, int before, int& s, int& e) {
        t_ = t;
        len_ = len;
        for (int st = std::min(before - 1, len); st >= 0; --st) {
            clearGroups();
            int end;
            if (matchHere(0, st, end)) {
                s = st;
                e = end;
                gs[0] = s;
                ge[0] = e;
                return true;
            }
        }
        return false;
    }

private:
    const Ch* t_ = nullptr;
    int len_ = 0;
    bool canStar() const {
        return !n.empty() && !n.back().star &&
               (n.back().t == RNode::CH || n.back().t == RNode::ANY || n.back().t == RNode::CLS);
    }
    void clearGroups() {
        for (int i = 0; i < 10; ++i) gs[i] = ge[i] = -1;
    }
    static bool parseClass(const ustr& p, size_t& i, RNode& r, ustr& err) {
        r.t = RNode::CLS;
        size_t j = i + 1;
        if (j < p.size() && p[j] == U'^') { r.neg = true; ++j; }
        bool first = true;
        for (; j < p.size(); ++j) {
            char32_t c = p[j];
            if (c == U']' && !first) {
                i = j;
                return true;
            }
            first = false;
            if (c == U'[' && j + 1 < p.size() && p[j + 1] == U':') {
                size_t k = p.find(U":]", j + 2);
                if (k != ustr::npos) {
                    ustr nm = p.substr(j + 2, k - j - 2);
                    if (nm == U"alpha") r.bits |= 1;
                    else if (nm == U"digit") r.bits |= 2;
                    else if (nm == U"space" || nm == U"blank") r.bits |= 4;
                    else if (nm == U"upper") r.bits |= 8;
                    else if (nm == U"lower") r.bits |= 16;
                    else if (nm == U"punct") r.bits |= 32;
                    else if (nm == U"alnum") r.bits |= 64;
                    j = k + 1;
                    continue;
                }
            }
            if (c == U'\\' && j + 1 < p.size()) {
                c = p[++j];
                if (c == U't') c = U'\t';
            }
            if (j + 2 < p.size() && p[j + 1] == U'-' && p[j + 2] != U']') {
                r.rg.push_back({c, p[j + 2]});
                j += 2;
            } else r.rg.push_back({c, c});
        }
        err = U("Missing ]");
        return false;
    }
    bool one(const RNode& r, int pos) const {
        char32_t ch = t_[pos].c;
        switch (r.t) {
            case RNode::ANY: return true;
            case RNode::CH: return icase ? lowerC(ch) == lowerC(r.c) : ch == r.c;
            case RNode::CLS: {
                bool in = false;
                for (auto& g : r.rg) {
                    if (ch >= g.first && ch <= g.second) in = true;
                    else if (icase) {
                        char32_t l = lowerC(ch), u = upperC(ch);
                        if ((l >= g.first && l <= g.second) || (u >= g.first && u <= g.second)) in = true;
                    }
                    if (in) break;
                }
                if (!in && r.bits) {
                    if ((r.bits & 1) && ch < 0x10000 && iswalpha((wint_t)ch)) in = true;
                    if ((r.bits & 2) && isDigit(ch)) in = true;
                    if ((r.bits & 4) && (ch == U' ' || ch == U'\t')) in = true;
                    if ((r.bits & 8) && isUpperC(ch)) in = true;
                    if ((r.bits & 16) && isLowerC(ch)) in = true;
                    if ((r.bits & 32) && ch < 0x10000 && iswpunct((wint_t)ch)) in = true;
                    if ((r.bits & 64) && ch < 0x10000 && iswalnum((wint_t)ch)) in = true;
                }
                return in != r.neg;
            }
            default: return false;
        }
    }
    bool matchHere(size_t ni, int pos, int& end) {
        if (ni == n.size()) {
            end = pos;
            return true;
        }
        const RNode& r = n[ni];
        switch (r.t) {
            case RNode::BOL: return pos == 0 && matchHere(ni + 1, pos, end);
            case RNode::EOL: return pos == len_ && matchHere(ni + 1, pos, end);
            case RNode::WB:
                return pos < len_ && isWordC(t_[pos].c) && (pos == 0 || !isWordC(t_[pos - 1].c)) &&
                       matchHere(ni + 1, pos, end);
            case RNode::WE:
                return pos > 0 && isWordC(t_[pos - 1].c) && (pos == len_ || !isWordC(t_[pos].c)) &&
                       matchHere(ni + 1, pos, end);
            case RNode::GS: {
                int save = gs[r.g];
                gs[r.g] = pos;
                if (matchHere(ni + 1, pos, end)) return true;
                gs[r.g] = save;
                return false;
            }
            case RNode::GE: {
                int save = ge[r.g];
                ge[r.g] = pos;
                if (matchHere(ni + 1, pos, end)) return true;
                ge[r.g] = save;
                return false;
            }
            default: break;
        }
        if (!r.star) return pos < len_ && one(r, pos) && matchHere(ni + 1, pos + 1, end);
        int k = pos;
        while (k < len_ && one(r, k)) ++k;
        for (; k >= pos; --k)
            if (matchHere(ni + 1, k, end)) return true;
        return false;
    }
};

// ======================================================================= options
struct OptDef {
    const char* name;
    const char* abbr;
    bool num;
    int def;
};
enum {
    O_AI, O_AW, O_IC, O_LIST, O_MAGIC, O_NU, O_REPORT, O_RU, O_SW, O_SM, O_SMD, O_TS, O_TERSE, O_WARN, O_WM, O_WS,
    O_COLORS, O_MATCHPAREN, O_COUNT
};
const OptDef kOpts[O_COUNT] = {
    {"autoindent", "ai", false, 0}, {"autowrite", "aw", false, 0}, {"ignorecase", "ic", false, 0},
    {"list", "list", false, 0},     {"magic", "magic", false, 1},   {"number", "nu", false, 0},
    {"report", "report", true, 5},  {"ruler", "ru", false, 0},      {"shiftwidth", "sw", true, 8},
    {"showmatch", "sm", false, 0},  {"showmode", "smd", false, 0},  {"tabstop", "ts", true, 8},
    {"terse", "terse", false, 0},   {"warn", "warn", false, 1},     {"wrapmargin", "wm", true, 0},
    {"wrapscan", "ws", false, 1},
    {"colors", "colors", false, 0}, {"matchparen", "mp", false, 1},  // RetroWrite extras (vim-like)
};

// ======================================================================= commands
enum MType { M_EXCL, M_INCL, M_LINE };

struct Cmd {
    char32_t reg = 0;  // "x buffer
    int count = 0;     // 0 = none typed
    char32_t op = 0;   // d c y < > !
    char32_t m = 0;    // command or motion
    char32_t m2 = 0;   // second key of gg, ZZ, z., [[ ...
    char32_t arg = 0;  // character after f t F T r m ' `
    ustr pat;          // pattern of / ?, command of !
};

bool isOpKey(char32_t c) { return c == U'd' || c == U'c' || c == U'y' || c == U'<' || c == U'>' || c == U'!'; }
bool isMotionKey(char32_t c) {
    static const char32_t ms[] = U"hjklwWbBeE0^$|GHMLfFtT;,%(){}/?nN'`g+-_[] ";
    if (c == CR || c == BS || c == ctl('J') || c == ctl('N') || c == ctl('P')) return true;
    for (const char32_t* p = ms; *p; ++p)
        if (*p == c) return true;
    return false;
}
bool isCmdKey(char32_t c) {
    static const char32_t cs[] = U"xXDCsSrJpPuU.iaIAoOR~mZYz&:Qq@";
    for (const char32_t* p = cs; *p; ++p)
        if (*p == c) return true;
    return c == ctl('F') || c == ctl('B') || c == ctl('D') || c == ctl('U') || c == ctl('E') || c == ctl('Y') ||
           c == ctl('G') || c == ctl('L') || c == ctl('R') || c == 30 /* ^^ */;
}
bool needsArg(char32_t c) {
    return c == U'f' || c == U'F' || c == U't' || c == U'T' || c == U'\'' || c == U'`' || c == U'r' || c == U'm' ||
           c == U'q' || c == U'@';
}
bool validReg(char32_t c) {
    return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= U'0' && c <= U'9') || c == U'"' ||
           c == U'*' || c == U'+';
}
// 1 = complete, 0 = need more keys, -1 = error (beep), -2 = cancelled quietly
int parseCmd(const ustr& s, Cmd& c) {
    c = Cmd{};
    size_t i = 0, n = s.size();
    if (i < n && s[i] == U'"') {
        if (i + 1 >= n) return 0;
        c.reg = s[i + 1];
        if (!validReg(c.reg)) return -1;
        i += 2;
    }
    long long c1 = 0;
    bool has1 = false;
    while (i < n && isDigit(s[i]) && (s[i] != U'0' || has1)) {
        c1 = std::min(c1 * 10 + (s[i] - U'0'), 9999999LL);
        has1 = true;
        ++i;
    }
    if (i >= n) return 0;
    char32_t k = s[i++];
    if (isOpKey(k)) {
        c.op = k;
        long long c2 = 0;
        bool has2 = false;
        while (i < n && isDigit(s[i]) && (s[i] != U'0' || has2)) {
            c2 = std::min(c2 * 10 + (s[i] - U'0'), 9999999LL);
            has2 = true;
            ++i;
        }
        if (i >= n) return 0;
        if (has1 || has2) c.count = (int)std::min((has1 ? c1 : 1) * (has2 ? c2 : 1), 9999999LL);
        k = s[i++];
        if (k == ESC) return -2;
        if (k == c.op) {
            c.m = k;
            return 1;
        }
        if (!isMotionKey(k)) return -1;
    } else {
        c.count = has1 ? (int)c1 : 0;
    }
    c.m = k;
    if (k == U'g' || k == U'Z' || k == U'z' || k == U'[' || k == U']') {
        if (i >= n) return 0;
        c.m2 = s[i++];
        if (c.m2 == ESC) return -2;
        if (k == U'g' && c.m2 != U'g') return -1;
        if (k == U'Z' && c.m2 != U'Z' && c.m2 != U'Q') return -1;
        if ((k == U'[' || k == U']') && c.m2 != k) return -1;
        if (k == U'z' && c.m2 != CR && c.m2 != U'.' && c.m2 != U'-' && c.m2 != U'+') return -1;
        if (c.op && (k == U'Z' || k == U'z')) return -1;
    }
    if (needsArg(k)) {
        if (i >= n) return 0;
        c.arg = s[i++];
        if (c.arg == ESC) return -2;
        if (c.op && (k == U'r' || k == U'm' || k == U'q' || k == U'@')) return -1;
    }
    if (!c.op && !isCmdKey(k) && !isMotionKey(k)) return -1;
    return 1;
}

struct Reg {
    Frag f;
    bool line = false;
    bool set = false;
};

// per-document vi state (marks are tracked by the document so they follow edits)
struct DocState {
    std::weak_ptr<Document> wdoc;  // expires with the document (split windows share one)
    Document* doc = nullptr;
    Pos marks[26];
    bool markSet[26] = {};
    Pos ctx;  // previous context: '' and ``
    bool ctxSet = false;
    int uLine = -1;  // U: the line as it was before the first change on it
    std::vector<Ch> uText;
};

const char* kHelp[] = {
    "RetroWrite vi -- command summary (an extra: classic vi had no help screen)",
    "",
    "MOVE    h j k l  w W b B e E  0 ^ $ |  f F t T ; ,  ( ) { } [[ ]]  %  H M L",
    "        G gg + - Enter  'x `x ''  /pat ?pat n N  ^F ^B ^D ^U ^E ^Y  z<CR> z. z-",
    "INSERT  i a I A o O R, Esc ends.  In insert mode: ^H ^W ^U ^V ^T ^D",
    "CHANGE  x X r s S C D J ~  dd cc yy << >> !!  d c y < > ! + motion  p P",
    "        u (u again undoes the undo)  ^R redo  U line  . repeat  & repeat :s",
    "        \"a-\"z buffers (\"A appends)  \"* \"+ Windows clipboard  mx mark",
    "FILES   ZZ  ^G file info  ^^ alternate file",
    "",
    ":w [file]  :w! file  :wq  :x  :q  :q!  :e file  :e!  :e #  :n :N :rew :args",
    ":r file  :r !cmd  :f name  :cd dir  :pwd  :!cmd  :sh  :[range]!cmd (filter)",
    ":[range]s/pat/rep/[g]  :&  :[range]g/pat/cmd  :v/pat/cmd  :d [x] [n]",
    ":y [x]  :pu [x]  :j  :m addr  :t addr  :> :<  :=  :p :nu :# :l  :k x  :u",
    "ranges: n  .  $  %  'x  /pat/  ?pat?  +n  -n  a,b",
    "",
    ":set ai ic list nu ruler showmode sm ws aw magic  (no... turns off)",
    ":set ts=n sw=n wm=n report=n  :set all  :set ff=unix|dos|mac",
    ":set fenc=utf-8|utf-8-bom|latin1|cp437|utf-16le|utf-16be",
    "",
    "RetroWrite extras: :spell [n|add|ignore]  :thes [n]  :enc  :tail  :look [n]",
    ":ab [lhs rhs]  :una lhs  abbreviations, expanded as you type (as in real vi)",
    "",
    "COMPILE :make  compile this file (:make! does not jump to the first error)",
    "        :run   compile and run it (RetroWrite extra)   :!cmd  shell command",
    "        :cn :cp  next / previous error   :cc n  error n   :cl  list errors",
    "        :cfirst :clast   ^C stops a running :make",
    "MACROS  qa ... q  record into a (a-z)   @a  play   3@a  three times   @@ again",
    "        @a with no recording executes the text in buffer a as commands",
    "WORDS   :wc  word count (:wc! opens the counter with the word goal)",
    "        :set spell  mark misspellings as you type   :set backup  keep name.BAK",
    "        :set swapfile  timed backup copies for recovery",
    "REVISE  :track [on|off]  :changes [n]  :accept[!]  :reject[!] (! = all)",
    "        :compare file  marks what changed since file (new buffer)",
    "        :comment text  annotate here (:comment shows it, :comment! deletes it)",
    "DOCUMENT :outline  :merge (mail merge)  :header text  :footer text  (% = page",
    "        number; ! removes)  :pagenum tl|tc|tr|bl|bc|br|top|bottom|none [start]",
    "",
    "vim-style extras (classic vi had none of these):",
    ":syntax on|off  colouring of code files (:set colors for colour, else bold/dim)",
    ":set matchparen  highlight the bracket that pairs with the one at the cursor",
    ":sp [file]  :new  split the window (same file: own cursor)   :close  :only",
    "^W w/W next/previous window  ^W j/k down/up  ^W t/b top/bottom  ^W p last",
    "^W s split  ^W n new  ^W c close  ^W o only  ^W q quit window",
    ":ls :buffers :files  list (% current, # alternate, a shown, + modified)",
    ":b n  :bn  :bp  switch buffer in this window   :q in a split closes it",
    nullptr};

// ======================================================================= the look
class VITheme : public LookBase {
public:
    explicit VITheme(App& a) : LookBase(a) {
        for (int i = 0; i < O_COUNT; ++i) {
            std::string k = std::string("vi.") + kOpts[i].name;
            ov[i] = A.opt(k.c_str(), kOpts[i].def);
        }
        synMode = A.opt("vi.syntax", 0) ? 1 : 0;
    }
    ~VITheme() override {
        for (auto& st : states) {
            auto d = st->wdoc.lock();
            if (!d) continue;
            for (auto& m : st->marks) d->untrack(&m);
            d->untrack(&st->ctx);
        }
    }
    const wchar_t* name() const override { return L"vi"; }

    void onActivate() override { lastEd = nullptr; }

    bool requestClose() override {
        if (++closeTries >= 2) {
            pr = Prompt{};
            exitCheck();
            return false;
        }
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i]->doc->dirty) {
                A.selectDoc(i);
                mode = CMD;
                pending.clear();
                error("No write since last change (:quit! overrides)");
                return false;
            }
        return true;
    }

protected:
    bool busy() const override { return mode != CMD || !pending.empty() || !out.empty() || winPrefix; }

private:
    enum Mode { CMD, INS, EX } mode = CMD;
    int ov[O_COUNT];
    std::vector<std::unique_ptr<DocState>> states;
    std::map<char32_t, Reg> regs;
    ustr pending;  // command-mode typeahead
    int closeTries = 0;
    int pendingLook = -1;
    bool quitWarned = false;

    // screen geometry from the last draw
    int gut = 0, tw = 80, th = 24;
    struct RowInfo {
        int line, sub, win = -1;
    };
    std::vector<RowInfo> rowMap;

    // cursor column memory for j/k
    int wantCol = 0;
    bool wantEnd = false;

    // insert mode
    char32_t insKind = U'i';  // i a o c R (for showmode)
    int insCount = 1;
    ustr insText;
    bool insSnapped = false;
    int insLine = 0, insStartO = 0;  // can't back up before this on insLine
    int chgLeft = 0;                 // characters after the cursor still to be removed at Esc
    bool chgDollar = false;          // show '$' at the end of the change (cw)
    bool aiOnly = false;             // line holds nothing but autoindent
    std::vector<Ch> rStack;          // R: original characters (c == 0xFFFFFF: was appended)
    bool literalNext = false;
    bool smOn = false;  // showmatch flash
    Pos smPos;
    std::chrono::steady_clock::time_point smUntil;

    // ex line
    char32_t exKind = U':';
    ustr exBuf, lastEx;
    std::vector<ustr> exHist;
    int exHistPos = -1;
    Cmd searchCmd;  // the command waiting for a / or ? pattern
    bool searchReady = false;

    // repeat / undo
    Cmd lastCmd;
    bool lastCmdValid = false;
    ustr lastIns;
    bool replaying = false;
    int undoDir = 0;  // +1 last u was an undo, -1 a redo (for u u and . after u)
    bool noSnap = false;

    // searching
    ustr lastPat;
    bool lastDirFwd = true;
    char32_t lastF = 0, lastFArg = 0;
    ustr lastRepl;
    bool lastSubG = false;
    bool inGlobal = false;
    ustr lastBang;

    // files
    Editor* lastEd = nullptr;
    std::wstring lastPath, altPath;
    std::map<std::wstring, Pos> seenAt;  // where the cursor was in files we left (:e #)

    // multi-line output ("[Hit return to continue]")
    std::vector<ustr> out;
    size_t outPos = 0;

    // 1.7: :make / :run, q / @ macros, abbreviations
    bool runWatch = false, runJump = false;
    ustr runLabel, afterOut;  // afterOut: the message shown once the output is dismissed
    bool viRec = false;
    char32_t recReg = 0, lastAt = 0;
    int execDepth = 0;
    std::map<ustr, ustr> abbrevs;

    // spelling
    bool spellValid = false;
    Pos spellA, spellB;
    ustr spellWord;
    std::vector<ustr> spellSugg;

    // ------------------------------------------------------------------ windows (vim :split)
    // Windows are editors stacked top to bottom.  The current window is always A.ed(): a
    // second window on the same file is an App view, and it trades places with the
    // document's entry in A.eds when it becomes current, so all the code below that works on
    // E() works on the current window.  While other windows are drawn, drawEd points at them.
    std::vector<Editor*> wins;
    int act = 0, prevWin = -1;
    Editor* drawEd = nullptr;
    int synMode = 0;  // :syntax on (1) / off (0)

    Editor& E() { return drawEd ? *drawEd : A.ed(); }
    bool alive(const Editor* p) const {
        for (auto& e : A.eds)
            if (e.get() == p) return true;
        for (auto& v : A.views)
            if (v.get() == p) return true;
        return false;
    }
    int shownIn(const Document* d, int except = -1) const {  // windows showing d
        int n = 0;
        for (int k = 0; k < (int)wins.size(); ++k)
            if (k != except && wins[k]->doc.get() == d) ++n;
        return n;
    }
    int maxWins() const { return std::max(1, (H - 1) / 2); }
    // keep the window list in step with the App (documents closed or opened from outside)
    void syncWins() {
        wins.erase(std::remove_if(wins.begin(), wins.end(), [this](Editor* p) { return !alive(p); }), wins.end());
        Editor* cur = &A.ed();
        if (wins.empty()) {
            wins.push_back(cur);
            act = 0;
        }
        act = std::clamp(act, 0, (int)wins.size() - 1);
        if (wins[act] != cur) {
            auto it = std::find(wins.begin(), wins.end(), cur);
            if (it != wins.end()) act = (int)(it - wins.begin());
            else wins[act] = cur;  // a file was opened into this window
        }
        if (prevWin >= (int)wins.size()) prevWin = -1;
        // views nobody shows any more
        std::vector<Editor*> orphans;
        for (auto& v : A.views)
            if (std::find(wins.begin(), wins.end(), v.get()) == wins.end()) orphans.push_back(v.get());
        for (Editor* v : orphans) A.closeView(v);
    }
    // make window k current
    void activateWin(int k) {
        if (k < 0 || k >= (int)wins.size()) return;
        Editor* w = wins[k];
        bool done = false;
        for (int i = 0; i < (int)A.eds.size() && !done; ++i)
            if (A.eds[i].get() == w) {
                A.selectDoc(i);
                done = true;
            }
        for (auto& v : A.views) {
            if (done) break;
            if (v.get() != w) continue;
            for (int i = 0; i < (int)A.eds.size(); ++i)
                if (A.eds[i]->doc == w->doc) {
                    std::swap(A.eds[i], v);  // the view takes the document's place in A.eds
                    A.selectDoc(i);
                    done = true;
                    break;
                }
        }
        if (k != act) prevWin = act;
        act = k;
        // a quiet switch: no file message, but forget half-typed commands
        lastEd = &A.ed();
        lastPath = A.ed().doc->path;
        pending.clear();
        clampCmd();
        rememberCol();
    }
    // a new window above the current one, showing w (a view is made if w is shown already)
    bool splitWin(Editor* w) {
        if ((int)wins.size() >= maxWins()) {
            error("Not enough room");
            return false;
        }
        if (std::find(wins.begin(), wins.end(), w) != wins.end()) {
            Editor* v = A.newView(*w);
            v->top = w->top;
            v->leftCol = w->leftCol;
            w = v;
        }
        wins.insert(wins.begin() + act, w);
        int old = act + 1;
        act = old;  // so activateWin records the previous window
        activateWin(old - 1);
        return true;
    }
    // close the current window (not the last one); its file stays in the buffer list
    bool closeWin(bool quitting, bool bang) {
        syncWins();
        if (wins.size() < 2) {
            error("Cannot close last window");
            return false;
        }
        Editor* w = wins[act];
        if (quitting && !bang && w->doc->dirty && shownIn(w->doc.get(), act) == 0) {
            error("No write since last change (:quit! overrides)");
            return false;
        }
        wins.erase(wins.begin() + act);
        int k = std::min(act, (int)wins.size() - 1);
        if (act > 0 && act >= (int)wins.size()) k = act - 1;
        act = k;
        prevWin = -1;
        activateWin(k);
        syncWins();
        return true;
    }
    void onlyWin() {
        syncWins();
        Editor* w = wins[act];
        wins.assign(1, w);
        act = 0;
        prevWin = -1;
        syncWins();
    }
    // show buffer i of A.eds in the current window
    void showBuffer(int i, bool bang) {
        syncWins();
        if (i < 0 || i >= (int)A.eds.size()) {
            error("Buffer does not exist");
            return;
        }
        Editor* cur = wins[act];
        Editor* target = A.eds[i].get();
        if (target->doc == cur->doc) return;
        if (cur->doc->dirty && !bang && shownIn(cur->doc.get(), act) == 0) {
            if (ov[O_AW] && !cur->doc->path.empty()) {
                if (!saveTo(L"")) return;
            } else {
                error("No write since last change (add ! to override)");
                return;
            }
        }
        if (std::find(wins.begin(), wins.end(), target) != wins.end()) {
            target = A.newView(*target);
        }
        wins[act] = target;
        activateWin(act);
        syncWins();
        say(fileInfo(true));
    }
    void bufferList() {
        int alt = -1;
        for (int k = 0; k < (int)A.eds.size(); ++k)
            if (!altPath.empty() && lowerW(A.eds[k]->doc->path) == lowerW(altPath)) alt = k;
        for (int k = 0; k < (int)A.eds.size(); ++k) {
            Editor& e = *A.eds[k];
            ustr num = itou(k + 1);
            while (num.size() < 3) num = U(" ") + num;
            ustr flags;
            flags += k == A.curEd ? U'%' : k == alt ? U'#' : U' ';
            flags += shownIn(e.doc.get()) ? U'a' : U'h';
            flags += U' ';
            flags += e.doc->dirty ? U'+' : U' ';
            ustr name = U("\"") + (e.doc->path.empty() ? U("[No Name]") : fromW(fileNameOf(e.doc->path))) + U("\"");
            ustr line = num + U(" ") + flags + U(" ") + name;
            while (line.size() < 40) line += U' ';
            out.push_back(line + U(" line ") + itou(e.cur.p + 1));
        }
        if (out.size() == 1) out.push_back(U(""));  // keep it on screen like vim does
        showOut();
    }
    // Ctrl-W <key>
    void winCmd(char32_t c) {
        syncWins();
        int n = (int)wins.size();
        switch (c) {
            case U'w': case 23 /* ^W */: activateWin((act + 1) % n); break;
            case U'W': activateWin((act + n - 1) % n); break;
            case U'j': case K_DOWN: case 10 /* ^J */: if (act + 1 < n) activateWin(act + 1); break;
            case U'k': case K_UP: case 11 /* ^K */: if (act > 0) activateWin(act - 1); break;
            case U't': case 20 /* ^T */: activateWin(0); break;
            case U'b': case 2 /* ^B */: activateWin(n - 1); break;
            case U'p': case 16 /* ^P */:
                if (prevWin >= 0 && prevWin < n) activateWin(prevWin);
                else A.beep();
                break;
            case U's': case U'S': case 19 /* ^S */: splitWin(&E()); break;
            case U'n': case 14 /* ^N */: ex(U"new"); break;
            case U'c': ex(U"close"); break;
            case U'o': case 15 /* ^O */: onlyWin(); break;
            case U'q': case 17 /* ^Q */: ex(U"quit"); break;
            case U'=': break;  // windows always share the screen equally
            case ESC: break;
            default: A.beep(); break;
        }
    }
    bool winPrefix = false;

    // ------------------------------------------------------------------ basics
    Document& D() { return *E().doc; }
    int nl() { return (int)D().paras.size(); }
    std::vector<Ch>& L(int p) { return D().paras[p].t; }
    int len(int p) { return (int)D().paras[p].t.size(); }
    Pos& C() { return E().cur; }
    int ts() const { return std::max(1, std::min(ov[O_TS], 32)); }
    int sw() const { return std::max(1, ov[O_SW]); }
    // marks etc. belong to the document (all windows on it share them)
    DocState& S() {
        Editor* e = &E();
        // forget documents that are gone
        states.erase(std::remove_if(states.begin(), states.end(),
                                    [](const std::unique_ptr<DocState>& s) { return s->wdoc.expired(); }),
                     states.end());
        for (auto& st : states)
            if (st->doc == e->doc.get()) return *st;
        states.push_back(std::make_unique<DocState>());
        DocState& st = *states.back();
        st.wdoc = e->doc;
        st.doc = e->doc.get();
        for (auto& m : st.marks) st.doc->track(&m);
        st.doc->track(&st.ctx);
        return st;
    }
    void resetState() {
        DocState& st = S();
        for (bool& b : st.markSet) b = false;
        st.ctxSet = false;
        st.uLine = -1;
        st.uText.clear();
    }
    void setOptV(int i, int v) {
        ov[i] = v;
        std::string k = std::string("vi.") + kOpts[i].name;
        A.setOpt(k.c_str(), v);
    }
    void msgClear() { msg.clear(); }

    char32_t charAt(Pos p) {
        if (p.o < len(p.p)) return L(p.p)[p.o].c;
        return U'\n';
    }
    // step forward over characters and line ends; false at the end of the buffer
    bool fwd(Pos& p) {
        if (p.o < len(p.p)) {
            ++p.o;
            return true;
        }
        if (p.p + 1 >= nl()) return false;
        p = Pos{p.p + 1, 0};
        return true;
    }
    bool back(Pos& p) {
        if (p.o > 0) {
            --p.o;
            return true;
        }
        if (p.p == 0) return false;
        p = Pos{p.p - 1, len(p.p - 1)};
        return true;
    }
    int firstNB(int p) {
        const auto& t = L(p);
        int o = 0;
        while (o < (int)t.size() && isBlank(t[o].c)) ++o;
        if (o >= (int)t.size()) o = std::max(0, (int)t.size() - 1);
        return o;
    }
    Pos fnbPos(int p) {
        p = std::clamp(p, 0, nl() - 1);
        return Pos{p, firstNB(p)};
    }
    // keep the cursor on a character in command mode
    void clampCmd() {
        Pos& c = C();
        c = D().clamp(c);
        if (mode != INS && c.o > 0 && c.o >= len(c.p)) c.o = len(c.p) - 1;
        E().selOn = false;
    }
    void clampEditor() {
        Editor& e = E();
        e.cur = D().clamp(e.cur);
        e.anchor = e.cur;
        e.bb = D().clamp(e.bb);
        e.bk = D().clamp(e.bk);
        for (auto& m : e.marks) m = D().clamp(m);
    }

    // ------------------------------------------------------------------ display columns
    int cw(char32_t c, int col) const {
        if (c == U'\t') return ov[O_LIST] ? 2 : ts() - col % ts();
        if (c < 32 || c == 127) return 2;
        if (isNoteRef(c)) {  // shown as [n]
            int id = (int)(c - NOTE_BASE), w = 3;
            while (id >= 10) id /= 10, ++w;
            return w;
        }
        return 1;
    }
    int colOf(int p, int o) {
        const auto& t = L(p);
        int col = 0;
        for (int i = 0; i < o && i < (int)t.size(); ++i) col += cw(t[i].c, col);
        return col;
    }
    int lineWidth(int p) {
        int w = colOf(p, len(p));
        return w + (ov[O_LIST] ? 1 : 0);
    }
    // the column the cursor shows at: on a tab, vi sits on its last column in command mode
    int cursorCol(int p, int o) {
        int col = colOf(p, o);
        if (mode != INS && o < len(p) && L(p)[o].c == U'\t' && !ov[O_LIST]) col += cw(U'\t', col) - 1;
        return col;
    }
    int offsetAtCol(int p, int want) {
        const auto& t = L(p);
        int col = 0;
        for (int i = 0; i < (int)t.size(); ++i) {
            int nc = col + cw(t[i].c, col);
            if (want < nc) return i;
            col = nc;
        }
        return std::max(0, (int)t.size() - (mode == INS ? 0 : 1));
    }
    int rowsOf(int p) {
        int w = lineWidth(p);
        if (p == C().p) w = std::max(w, cursorCol(p, C().o) + 1);
        return std::max(1, (w + tw - 1) / tw);
    }
    void moveToLine(int p) {  // j/k: keep the remembered column
        p = std::clamp(p, 0, nl() - 1);
        int o = wantEnd ? std::max(0, len(p) - 1) : offsetAtCol(p, wantCol);
        C() = Pos{p, o};
        clampCmd();
    }
    void rememberCol() {
        wantEnd = false;
        wantCol = cursorCol(C().p, C().o);
    }

    // ------------------------------------------------------------------ scrolling
    int bottomLine() {  // last line wholly on screen
        int rows = 0, p = E().top, n = nl();
        for (; p < n; ++p) {
            rows += rowsOf(p);
            if (rows > th) break;
        }
        return std::max(E().top, std::min(p, n) - 1);
    }
    int fitTop(int cp) {  // smallest top that still shows cp at the bottom
        int rows = rowsOf(cp), t = cp;
        while (t > 0 && rows + rowsOf(t - 1) <= th) rows += rowsOf(--t);
        return t;
    }
    int centerTop(int cp) {
        int rows = rowsOf(cp), t = cp;
        while (t > 0 && rows + rowsOf(t - 1) <= th / 2 + 1) rows += rowsOf(--t);
        return t;
    }
    void fixScroll() {
        Editor& e = E();
        int n = nl(), cp = C().p;
        e.top = std::clamp(e.top, 0, n - 1);
        if (cp < e.top) {
            e.top = (e.top - cp > th / 2) ? centerTop(cp) : cp;
            return;
        }
        if (cp - e.top >= th + th / 2) {
            e.top = centerTop(cp);
            return;
        }
        int rows = 0;
        for (int p = e.top; p <= cp; ++p) {
            rows += rowsOf(p);
            if (rows > th) break;
        }
        if (rows > th) {
            int ft = fitTop(cp);
            e.top = (ft - e.top > th / 2) ? centerTop(cp) : ft;
        }
    }

    // ------------------------------------------------------------------ undo
    void captureU(int p0, int p1) {
        DocState& st = S();
        if (p0 == p1) {
            if (st.uLine != p0) {
                st.uLine = p0;
                st.uText = L(p0);
            }
        } else st.uLine = -1;
    }
    // snapshot paragraphs p0..p1 (padded by one each way; the region may grow) as one undo step
    void snap(int p0, int p1) {
        if (noSnap) return;
        int n = nl();
        p0 = std::clamp(p0, 0, n - 1);
        p1 = std::clamp(p1, p0, n - 1);
        captureU(p0, p1);
        D().pushUndo(C(), std::max(0, p0 - 1), std::min(n - 1, p1 + 1));
        undoDir = 0;
    }
    void snapAll() {
        if (noSnap) return;
        S().uLine = -1;
        D().pushUndo(C());
        undoDir = 0;
    }
    void lineDelta(int before, const char* more, const char* fewer) {
        int d = nl() - before;
        if (d >= ov[O_REPORT] && ov[O_REPORT] > 0 && more) say(itou(d) + U(more));
        else if (-d >= ov[O_REPORT] && ov[O_REPORT] > 0 && fewer) say(itou(-d) + U(fewer));
    }
    void doUndo(bool redo) {
        Document& d = D();
        int before = nl();
        if (!redo) {
            if (d.undoStack.empty()) {
                error("Nothing to undo");
                return;
            }
            Pos dummy = C();
            d.undo(dummy);
            C() = d.clamp(dummy);
        } else {
            if (d.redoStack.empty()) {
                error("Nothing to redo");
                return;
            }
            int p0 = d.redoStack.back().p0;
            Pos c = C();
            d.redo(c);
            C() = d.clamp(Pos{std::min(p0 + 1, nl() - 1), 0});
            if (p0 == 0) C() = Pos{0, 0};
        }
        S().uLine = -1;
        clampEditor();
        clampCmd();
        lineDelta(before, " more lines", " fewer lines");
        rememberCol();
    }

    // ------------------------------------------------------------------ edits
    void ins(Pos at, const Frag& f) { D().insert(at, f, false); }
    void era(Pos a, Pos b) { D().erase(a, b); }
    static Frag oneLine(const std::vector<Ch>& t) {
        Frag f(1);
        f[0].t = t;
        return f;
    }
    static Frag textFrag(const ustr& s) { return Document::fragFromText(s, 0); }
    static void fragAppend(Frag& a, const Frag& b) {
        if (b.empty()) return;
        if (a.empty()) {
            a = b;
            return;
        }
        a.back().t.insert(a.back().t.end(), b[0].t.begin(), b[0].t.end());
        a.insert(a.end(), b.begin() + 1, b.end());
    }
    Frag linesFrag(int a, int b) {
        Frag f(D().paras.begin() + a, D().paras.begin() + b + 1);
        for (auto& p : f) p.pageBefore = false;
        return f;
    }
    // delete whole lines a..b (caller snapped)
    void deleteLines(int a, int b) {
        int n = nl();
        if (b + 1 < n) era(Pos{a, 0}, Pos{b + 1, 0});
        else if (a > 0) era(Pos{a - 1, len(a - 1)}, D().end());
        else era(Pos{0, 0}, D().end());
    }
    // insert whole lines after line p (p = -1: before the first line)
    void insertLinesAfter(int p, const Frag& lines) {
        if (lines.empty()) return;
        if (p < 0) {
            Frag f = lines;
            f.emplace_back();
            ins(Pos{0, 0}, f);
        } else {
            Frag f(1);
            f.insert(f.end(), lines.begin(), lines.end());
            ins(Pos{p, len(p)}, f);
        }
    }
    std::vector<Ch> indentOf(int p) {
        std::vector<Ch> r;
        for (const Ch& c : L(p)) {
            if (!isBlank(c.c)) break;
            r.push_back(c);
        }
        return r;
    }
    int indentWidth(const std::vector<Ch>& ind) {
        int col = 0;
        for (const Ch& c : ind) col = c.c == U'\t' ? (col / ts() + 1) * ts() : col + 1;
        return col;
    }
    std::vector<Ch> makeIndent(int w) {
        std::vector<Ch> r;
        for (int i = 0; i < w / ts(); ++i) r.push_back(Ch{U'\t', 0});
        for (int i = 0; i < w % ts(); ++i) r.push_back(Ch{U' ', 0});
        return r;
    }
    void setIndent(int p, int w) {
        int old = (int)indentOf(p).size();
        era(Pos{p, 0}, Pos{p, old});
        auto ni = makeIndent(std::max(0, w));
        if (!ni.empty()) ins(Pos{p, 0}, oneLine(ni));
    }
    void shiftLines(int a, int b, int dir, int times) {
        for (int p = a; p <= b; ++p) {
            if (L(p).empty()) continue;
            int w = indentWidth(indentOf(p));
            int nw = dir > 0 ? w + sw() * times : std::max(0, w - sw() * times);
            setIndent(p, nw);
        }
    }

    // ------------------------------------------------------------------ registers
    void clipboardSet(Pos a, Pos b) {
        Editor& e = E();
        Pos sc = e.cur, sa = e.anchor;
        bool so = e.selOn;
        e.anchor = a;
        e.cur = b;
        e.selOn = true;
        A.copy(e);
        e.cur = sc;
        e.anchor = sa;
        e.selOn = so;
    }
    // store text [a,b) (or whole lines a.p..b.p) in the named / unnamed / numbered buffers
    void storeReg(char32_t r, Pos a, Pos b, bool line, bool del) {
        Reg nr;
        nr.set = true;
        nr.line = line;
        if (line) nr.f = linesFrag(a.p, b.p);
        else nr.f = D().extract(a, b);
        if (r == U'*' || r == U'+') {
            if (line) {
                Pos e = b.p + 1 < nl() ? Pos{b.p + 1, 0} : Pos{b.p, len(b.p)};
                clipboardSet(Pos{a.p, 0}, e);
            } else clipboardSet(a, b);
        } else if (r >= U'A' && r <= U'Z') {
            Reg& t = regs[lowerC(r)];
            if (!t.set) t = nr;
            else if (!t.line && !nr.line) fragAppend(t.f, nr.f);
            else {
                t.f.insert(t.f.end(), nr.f.begin(), nr.f.end());
                t.line = true;
            }
            nr = t;
        } else if (r && r != U'"') {
            regs[r] = nr;
        }
        if (del && (line || a.p != b.p) && !(r >= U'0' && r <= U'9')) {
            for (char32_t k = U'9'; k > U'1'; --k) regs[k] = std::move(regs[k - 1]);
            regs[U'1'] = nr;
        }
        if (!del && !r) regs[U'0'] = nr;
        regs[U'"'] = nr;
    }
    bool getReg(char32_t r, Reg& out) {
        if (r == U'*' || r == U'+') {
            ustr t = A.clipboardText();
            if (t.empty()) return false;
            out.set = true;
            out.line = !t.empty() && (t.back() == U'\n' || t.back() == U'\r');
            if (out.line) {
                while (!t.empty() && (t.back() == U'\n' || t.back() == U'\r')) t.pop_back();
            }
            out.f = textFrag(t);
            return true;
        }
        if (!r) r = U'"';
        if (r >= U'A' && r <= U'Z') r = lowerC(r);
        auto it = regs.find(r);
        if (it == regs.end() || !it->second.set) return false;
        out = it->second;
        return true;
    }

    // ------------------------------------------------------------------ motions
    int cls(char32_t c, bool big) {
        if (c == U' ' || c == U'\t' || c == U'\n') return 0;
        if (big) return 1;
        return isWordC(c) ? 1 : 2;
    }
    Pos wordFwd(Pos p, bool big, bool& hitEnd) {
        hitEnd = false;
        int k = cls(charAt(p), big);
        if (k) {
            while (p.o < len(p.p) && cls(L(p.p)[p.o].c, big) == k) ++p.o;
        }
        for (;;) {
            if (p.o >= len(p.p)) {
                if (p.p + 1 >= nl()) {
                    hitEnd = true;
                    return p;
                }
                p = Pos{p.p + 1, 0};
                if (len(p.p) == 0) return p;
                continue;
            }
            if (isBlank(L(p.p)[p.o].c)) {
                ++p.o;
                continue;
            }
            return p;
        }
    }
    Pos wordEnd(Pos p, bool big) {
        if (!fwd(p)) return p;
        for (;;) {
            if (cls(charAt(p), big)) break;
            if (!fwd(p)) return p;
        }
        int k = cls(charAt(p), big);
        while (p.o + 1 < len(p.p) && cls(L(p.p)[p.o + 1].c, big) == k) ++p.o;
        return p;
    }
    Pos wordBack(Pos p, bool big) {
        if (!back(p)) return p;
        for (;;) {
            char32_t c = charAt(p);
            if (c == U'\n') {
                if (len(p.p) == 0) return p;
                if (!back(p)) return p;
                continue;
            }
            if (isBlank(c)) {
                if (!back(p)) return p;
                continue;
            }
            break;
        }
        int k = cls(charAt(p), big);
        while (p.o > 0 && cls(L(p.p)[p.o - 1].c, big) == k) --p.o;
        return p;
    }
    bool sentenceStart(Pos q) {
        if (len(q.p) == 0) return q.o == 0 && (q.p == 0 || len(q.p - 1) > 0);
        char32_t c = charAt(q);
        if (isBlank(c) || c == U'\n') return false;
        Pos p = q;
        int blanks = 0;
        for (;;) {
            if (!back(p)) return true;  // start of the buffer
            char32_t b = charAt(p);
            if (b == U'\n' && len(p.p) == 0) return true;  // after an empty line
            if (b == U'\n' || isBlank(b)) {
                ++blanks;
                continue;
            }
            if (!blanks) return false;
            while (b == U')' || b == U']' || b == U'"' || b == U'\'') {
                if (!back(p)) return false;
                b = charAt(p);
            }
            return b == U'.' || b == U'!' || b == U'?';
        }
    }
    bool parStart(int p) { return len(p) == 0 && p > 0 && len(p - 1) > 0; }

    // Moves `to` for motion c from `from`.  forOp: an operator is waiting.  Returns false (beep)
    // if the motion fails.  jump: sets the '' context mark.  keepCol: j/k style column memory.
    bool motion(Cmd& c, bool forOp, Pos from, Pos& to, MType& mt, bool& jump, bool& keepCol) {
        int cnt = std::max(1, c.count);
        int n = nl();
        to = from;
        mt = M_EXCL;
        jump = false;
        keepCol = false;
        switch (c.m) {
            case U'h':
            case BS:
                if (from.o == 0) return false;
                to.o = std::max(0, from.o - cnt);
                return true;
            case U'l':
            case U' ': {
                int L0 = len(from.p);
                int lim = forOp ? L0 : std::max(0, L0 - 1);
                if (from.o >= lim) return false;
                to.o = std::min(lim, from.o + cnt);
                return true;
            }
            case U'j':
            case ctl('J'):
            case ctl('N'):
                if (from.p + cnt >= n) {
                    if (from.p + 1 >= n) return false;
                    cnt = n - 1 - from.p;
                }
                to.p = from.p + cnt;
                mt = M_LINE;
                keepCol = true;
                return true;
            case U'k':
            case ctl('P'):
                if (from.p == 0) return false;
                to.p = std::max(0, from.p - cnt);
                mt = M_LINE;
                keepCol = true;
                return true;
            case U'+':
            case CR:
                if (from.p + cnt >= n) return false;
                to = fnbPos(from.p + cnt);
                mt = M_LINE;
                return true;
            case U'-':
                if (from.p - cnt < 0) return false;
                to = fnbPos(from.p - cnt);
                mt = M_LINE;
                return true;
            case U'_':
                to = fnbPos(std::min(n - 1, from.p + cnt - 1));
                mt = M_LINE;
                return true;
            case U'0':
                to.o = 0;
                return true;
            case U'^':
                to.o = firstNB(from.p);
                return true;
            case U'|':
                to.o = std::min(offsetAtCol(from.p, cnt - 1), std::max(0, len(from.p) - 1));
                return true;
            case U'$':
                to.p = std::min(n - 1, from.p + cnt - 1);
                to.o = std::max(0, len(to.p) - (forOp ? 1 : 1));
                if (len(to.p) == 0) to.o = 0;
                mt = M_INCL;
                if (forOp && len(to.p) == 0) mt = M_EXCL;
                return true;
            case U'w':
            case U'W': {
                bool big = c.m == U'W', end = false;
                Pos p = from, lastStart = from;
                for (int i = 0; i < cnt; ++i) {
                    lastStart = p;
                    p = wordFwd(p, big, end);
                    if (end) break;
                }
                if (end) {
                    p = Pos{p.p, len(p.p)};
                    if (!forOp) p.o = std::max(0, p.o - 1);
                    if (!forOp && p == from) return false;
                }
                if (forOp && p.p > lastStart.p) p = Pos{lastStart.p, len(lastStart.p)};
                to = p;
                return true;
            }
            case U'e':
            case U'E': {
                Pos p = from;
                for (int i = 0; i < cnt; ++i) p = wordEnd(p, c.m == U'E');
                if (p == from) return false;
                to = p;
                mt = M_INCL;
                return true;
            }
            case U'b':
            case U'B': {
                Pos p = from;
                for (int i = 0; i < cnt; ++i) p = wordBack(p, c.m == U'B');
                if (p == from) return false;
                to = p;
                return true;
            }
            case U'G':
                to = fnbPos(c.count ? std::min(c.count, n) - 1 : n - 1);
                mt = M_LINE;
                jump = true;
                return true;
            case U'g':  // gg
                to = fnbPos(c.count ? std::min(c.count, n) - 1 : 0);
                mt = M_LINE;
                jump = true;
                return true;
            case U'H':
                to = fnbPos(std::min(E().top + cnt - 1, bottomLine()));
                mt = M_LINE;
                jump = true;
                return true;
            case U'L':
                to = fnbPos(std::max(E().top, bottomLine() - cnt + 1));
                mt = M_LINE;
                jump = true;
                return true;
            case U'M':
                to = fnbPos((E().top + bottomLine()) / 2);
                mt = M_LINE;
                jump = true;
                return true;
            case U'f':
            case U'F':
            case U't':
            case U'T':
                lastF = c.m;
                lastFArg = c.arg;
                return findChar(c.m, c.arg, cnt, from, to, mt, false);
            case U';':
            case U',': {
                if (!lastF) return false;
                char32_t k = lastF;
                if (c.m == U',') k = (k == U'f') ? U'F' : (k == U'F') ? U'f' : (k == U't') ? U'T' : U't';
                return findChar(k, lastFArg, cnt, from, to, mt, true);
            }
            case U'%':
                if (c.count) {  // N% : go to N percent of the file
                    to = fnbPos((std::min(c.count, 100) * n + 99) / 100 - 1);
                    mt = M_LINE;
                    jump = true;
                    return true;
                }
                if (!matchPair(from, to)) return false;
                mt = M_INCL;
                jump = true;
                return true;
            case U')': {
                Pos p = from;
                for (int i = 0; i < cnt; ++i) {
                    Pos q = p;
                    bool found = false;
                    while (fwd(q)) {
                        if (q.o >= len(q.p) && len(q.p) > 0) continue;
                        if (sentenceStart(q)) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        q = D().end();
                        if (!forOp && q.o > 0) --q.o;
                        if (q == p) return i > 0;
                        p = q;
                        break;
                    }
                    p = q;
                }
                to = p;
                return true;
            }
            case U'(': {
                Pos p = from;
                for (int i = 0; i < cnt; ++i) {
                    Pos q = p;
                    bool found = false;
                    while (back(q)) {
                        if (q.o >= len(q.p) && len(q.p) > 0) continue;
                        if (sentenceStart(q)) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        if (p == Pos{0, 0}) return i > 0;
                        p = Pos{0, 0};
                        break;
                    }
                    p = q;
                }
                to = p;
                return true;
            }
            case U'}': {
                int p = from.p;
                for (int i = 0; i < cnt; ++i) {
                    int q = p + 1;
                    while (q < n && !parStart(q)) ++q;
                    if (q >= n) {
                        if (p == n - 1 && i == 0 && from.o >= std::max(0, len(p) - 1)) return false;
                        to = Pos{n - 1, len(n - 1)};
                        if (!forOp && to.o > 0) --to.o;
                        if (forOp) mt = M_EXCL;
                        return true;
                    }
                    p = q;
                }
                to = Pos{p, 0};
                return true;
            }
            case U'{': {
                int p = from.p;
                if (from.p == 0 && from.o == 0) return false;
                for (int i = 0; i < cnt; ++i) {
                    int q = p - 1;
                    while (q > 0 && !parStart(q)) --q;
                    if (q <= 0) {
                        p = 0;
                        break;
                    }
                    p = q;
                }
                to = Pos{p, 0};
                return true;
            }
            case U'[':
            case U']': {  // [[ ]] : sections (lines starting with '{' or a form feed)
                int p = from.p;
                for (int i = 0; i < cnt; ++i) {
                    int q = p;
                    for (;;) {
                        q += c.m == U']' ? 1 : -1;
                        if (q < 0 || q >= n) break;
                        if (len(q) && (L(q)[0].c == U'{' || L(q)[0].c == U'\f')) break;
                    }
                    if (q < 0) q = 0;
                    if (q >= n) q = n - 1;
                    p = q;
                }
                to = Pos{p, 0};
                if (c.m == U']' && p == n - 1 && !(len(p) && L(p)[0].c == U'{')) to = Pos{p, std::max(0, len(p) - 1)};
                jump = true;
                return true;
            }
            case U'\'':
            case U'`': {
                Pos mp;
                if (!markPos(c.arg, mp)) return false;
                jump = true;
                if (c.m == U'\'') {
                    to = fnbPos(mp.p);
                    mt = M_LINE;
                } else {
                    to = mp;
                }
                return true;
            }
            case U'/':
            case U'?':
            case U'n':
            case U'N': {
                bool fwdDir;
                ustr pat;
                int lineOff = 0;
                bool hasOff = false;
                if (c.m == U'/' || c.m == U'?') {
                    fwdDir = c.m == U'/';
                    pat = splitPattern(c.pat, c.m, lineOff, hasOff);
                    if (pat.empty()) pat = lastPat;
                    lastPat = pat;
                    lastDirFwd = fwdDir;
                } else {
                    pat = lastPat;
                    fwdDir = c.m == U'n' ? lastDirFwd : !lastDirFwd;
                }
                if (pat.empty()) {
                    error("No previous regular expression");
                    return false;
                }
                Pos p = from;
                for (int i = 0; i < cnt; ++i)
                    if (!searchPat(pat, fwdDir, p, p, true)) return false;
                to = p;
                jump = true;
                if (hasOff) {
                    to = fnbPos(std::clamp(to.p + lineOff, 0, n - 1));
                    mt = M_LINE;
                }
                return true;
            }
            default: return false;
        }
    }
    bool findChar(char32_t k, char32_t ch, int cnt, Pos from, Pos& to, MType& mt, bool repeat) {
        const auto& t = L(from.p);
        int o = from.o, L0 = (int)t.size();
        bool f = k == U'f' || k == U't';
        for (int i = 0; i < cnt; ++i) {
            int start = o;
            // ; after t must not stick on the character it stopped before
            if (repeat && i == 0 && (k == U't' || k == U'T')) start += f ? 1 : -1;
            int q = f ? start + 1 : start - 1;
            while (q >= 0 && q < L0 && t[q].c != ch) q += f ? 1 : -1;
            if (q < 0 || q >= L0) return false;
            o = q;
        }
        if (k == U't') --o;
        if (k == U'T') ++o;
        to = Pos{from.p, o};
        mt = f ? M_INCL : M_EXCL;
        return true;
    }
    bool matchPair(Pos from, Pos& to) {
        static const char32_t open[] = U"([{", close[] = U")]}";
        const auto& t = L(from.p);
        int o = from.o;
        while (o < (int)t.size()) {
            char32_t c = t[o].c;
            if (std::u32string(U"()[]{}").find(c) != ustr::npos) break;
            ++o;
        }
        if (o >= (int)t.size()) return false;
        char32_t c = t[o].c, want;
        int dir;
        size_t k = ustr(open).find(c);
        if (k != ustr::npos) {
            want = close[k];
            dir = 1;
        } else {
            k = ustr(close).find(c);
            want = open[k];
            dir = -1;
        }
        Pos p{from.p, o};
        int depth = 0;
        for (;;) {
            char32_t x = charAt(p);
            if (x == c) ++depth;
            else if (x == want && --depth == 0) {
                to = p;
                return true;
            }
            if (dir > 0 ? !fwd(p) : !back(p)) return false;
        }
    }
    bool markPos(char32_t m, Pos& p) {
        DocState& st = S();
        if (m == U'\'' || m == U'`') {
            if (!st.ctxSet) {
                p = Pos{0, 0};
                return true;
            }
            p = D().clamp(st.ctx);
            return true;
        }
        if (m < U'a' || m > U'z') {
            error("Marks are ' and a-z");
            return false;
        }
        if (!st.markSet[m - U'a']) {
            error("Mark not set");
            return false;
        }
        p = D().clamp(st.marks[m - U'a']);
        return true;
    }
    void setCtx(Pos p) {
        DocState& st = S();
        st.ctx = p;
        st.ctxSet = true;
    }

    // ------------------------------------------------------------------ searching
    // "pat/+1" -> pat and a line offset
    ustr splitPattern(const ustr& s, char32_t delim, int& off, bool& hasOff) {
        ustr pat;
        size_t i = 0;
        for (; i < s.size(); ++i) {
            if (s[i] == U'\\' && i + 1 < s.size()) {
                if (s[i + 1] != delim) pat += s[i];
                pat += s[++i];
                continue;
            }
            if (s[i] == delim) break;
            pat += s[i];
        }
        hasOff = false;
        off = 0;
        if (i < s.size()) {
            ustr o = trim(s.substr(i + 1));
            if (!o.empty()) {
                hasOff = true;
                int sign = 1;
                size_t j = 0;
                if (o[0] == U'+' || o[0] == U'-') {
                    sign = o[0] == U'-' ? -1 : 1;
                    j = 1;
                }
                ustr num = o.substr(j);
                off = sign * (num.empty() ? 1 : toInt(num, 0));
            }
        }
        return pat;
    }
    bool compileRe(const ustr& pat, Regex& re) {
        ustr err;
        re.icase = ov[O_IC] != 0;
        if (!re.compile(pat, ov[O_MAGIC] != 0, err)) {
            msg = err;
            A.beep();
            return false;
        }
        return true;
    }
    bool searchPat(const ustr& pat, bool fwdDir, Pos from, Pos& to, bool report) {
        Regex re;
        if (!compileRe(pat, re)) return false;
        int n = nl(), s, e;
        if (fwdDir) {
            for (int k = 0; k <= n; ++k) {
                int p = from.p + k;
                bool wrapped = p >= n;
                if (wrapped) {
                    if (!ov[O_WS]) break;
                    p -= n;
                }
                const auto& t = L(p);
                int start = (k == 0) ? from.o + 1 : 0;
                if (k == 0 && start > (int)t.size()) continue;
                if (re.search(t.data(), (int)t.size(), start, s, e)) {
                    if (k == n && s > from.o) break;
                    to = Pos{p, s};
                    return true;
                }
            }
        } else {
            for (int k = 0; k <= n; ++k) {
                int p = from.p - k;
                if (p < 0) {
                    if (!ov[O_WS]) break;
                    p += n;
                }
                const auto& t = L(p);
                int before = (k == 0) ? from.o : (int)t.size() + 1;
                if (re.searchBack(t.data(), (int)t.size(), before, s, e)) {
                    if (k == n && s < from.o) break;
                    to = Pos{p, s};
                    return true;
                }
            }
        }
        if (report) {
            if (!ov[O_WS]) error(fwdDir ? "Address search hit BOTTOM without matching pattern"
                                        : "Address search hit TOP without matching pattern");
            else error("Pattern not found");
        }
        return false;
    }

    // ------------------------------------------------------------------ command mode
    void cmdKey(char32_t c) {
        switch (c) {
            case K_LEFT: c = U'h'; break;
            case K_RIGHT: c = U'l'; break;
            case K_UP: c = U'k'; break;
            case K_DOWN: c = U'j'; break;
            case K_PGUP: c = ctl('B'); break;
            case K_PGDN: c = ctl('F'); break;
            case K_HOME: c = U'0'; break;
            case K_END: c = U'$'; break;
            case K_DEL: c = U'x'; break;
            case K_INS: c = U'i'; break;
            case K_PASTE:  // Shift+Insert: "*P
                if (pending.empty()) put(U'*', false, 1);
                return;
            default: break;
        }
        if (c == ESC) {
            if (pending.empty()) A.beep();
            pending.clear();
            return;
        }
        if (c == ctl('C')) {  // interrupt: stops a running :make / :run
            pending.clear();
            if (A.run.running) {
                A.runStop();
                say(U("Interrupted"));
            } else A.beep();
            return;
        }
        if (viRec && !A.macroRecording()) viRec = false;  // stopped from outside (Ctrl-Shift-R)
        if (c == U'q' && pending.empty() && viRec) {
            viRec = false;
            A.macroStop();  // the q itself is not part of the macro
            msgClear();
            return;
        }
        pending += c;
        Cmd cmd;
        int r = parseCmd(pending, cmd);
        if (r == 0) return;
        pending.clear();
        if (r == -1) A.beep();
        if (r < 0) return;
        run(cmd);
    }

    bool isChange(const Cmd& c) {
        if (c.op) return c.op != U'y';
        static const char32_t ch[] = U"xXDCsSrJpPiaIAoOR~&";
        for (const char32_t* p = ch; *p; ++p)
            if (*p == c.m) return true;
        return false;
    }

    void run(Cmd c) {
        if (c.m != U'u' && c.m != U'.') undoDir = 0;
        if (!replaying && isChange(c)) {
            lastCmd = c;
            lastCmdValid = true;
        }
        if (c.op) {
            doOp(c);
            return;
        }
        if (c.m == U'/' || c.m == U'?') {
            searchCmd = c;
            startEx(c.m);
            return;
        }
        if (isMotionKey(c.m)) {
            Pos to;
            MType mt;
            bool jump, keep;
            Pos from = C();
            if (!motion(c, false, from, to, mt, jump, keep)) {
                if (msg.empty()) A.beep();
                return;
            }
            if (jump) setCtx(from);
            C() = to;
            if (keep) moveToLine(to.p);
            else {
                clampCmd();
                if (c.m == U'$') wantEnd = true, wantCol = cursorCol(C().p, C().o);
                else rememberCol();
            }
            return;
        }
        command(c);
    }

    void doOp(Cmd c) {
        Pos from = C(), to;
        MType mt = M_LINE;
        int cnt = std::max(1, c.count);
        if (c.m == c.op) {  // dd cc yy << >> !!
            if (from.p + cnt > nl()) {
                if (c.op != U'c' && c.op != U'y' && from.p + 1 > nl()) {
                    A.beep();
                    return;
                }
                cnt = nl() - from.p;
            }
            to = Pos{from.p + cnt - 1, 0};
        } else {
            bool wasW = false;
            if (c.op == U'c' && (c.m == U'w' || c.m == U'W') && !isBlank(charAt(from)) && charAt(from) != U'\n') {
                c.m = c.m == U'w' ? U'e' : U'E';  // cw is ce
                wasW = true;
            }
            if ((c.m == U'/' || c.m == U'?') && !searchReady && !replaying) {
                searchCmd = c;
                startEx(c.m);
                return;
            }
            bool jump, keep;
            if (wasW) {
                // ce on the last character of a word changes just that word
                Pos p = from;
                int k = cls(charAt(p), c.m == U'E');
                bool atEnd = k && (p.o + 1 >= len(p.p) || cls(L(p.p)[p.o + 1].c, c.m == U'E') != k);
                if (atEnd) {
                    Cmd c2 = c;
                    c2.count = cnt - 1;
                    if (cnt - 1 > 0) {
                        if (!motion(c2, true, from, to, mt, jump, keep)) to = from;
                    } else to = from;
                    mt = M_INCL;
                    goto have;
                }
            }
            if (!motion(c, true, from, to, mt, jump, keep)) {
                if (msg.empty()) A.beep();
                return;
            }
            if (jump) setCtx(from);
        }
    have:
        Pos a = from, b = to;
        if (b < a) std::swap(a, b);
        // exclusive motion ending at the start of a line: stops at the end of the line before
        if (mt == M_EXCL && b.p > a.p && b.o == 0 && c.m != c.op) {
            b = Pos{b.p - 1, len(b.p - 1)};
            if (a.o <= firstNBIns(a.p)) mt = M_LINE;
        }
        apply(c, a, b, mt, from, to);
    }

    void apply(const Cmd& c, Pos a, Pos b, MType mt, Pos from, Pos to) {
        char32_t op = c.op;
        int before = nl();
        if (mt == M_LINE) {
            int la = a.p, lb = b.p, k = lb - la + 1;
            switch (op) {
                case U'y':
                    storeReg(c.reg, Pos{la, 0}, Pos{lb, 0}, true, false);
                    if (to.p < from.p) C() = D().clamp(Pos{la, from.o});
                    clampCmd();
                    if (k >= ov[O_REPORT] && ov[O_REPORT] > 0) say(itou(k) + U(" lines yanked"));
                    return;
                case U'd':
                    snap(la, lb);
                    storeReg(c.reg, Pos{la, 0}, Pos{lb, 0}, true, true);
                    deleteLines(la, lb);
                    C() = fnbPos(std::min(la, nl() - 1));
                    rememberCol();
                    if (k >= ov[O_REPORT] && ov[O_REPORT] > 0) say(itou(k) + U(" lines deleted"));
                    return;
                case U'c': {
                    snap(la, lb);
                    storeReg(c.reg, Pos{la, 0}, Pos{lb, 0}, true, true);
                    std::vector<Ch> ind = ov[O_AI] ? indentOf(la) : std::vector<Ch>();
                    era(Pos{la, 0}, Pos{lb, len(lb)});
                    if (!ind.empty()) ins(Pos{la, 0}, oneLine(ind));
                    startInsert(U'c', Pos{la, (int)ind.size()}, true, 1);
                    aiOnly = !ind.empty();
                    return;
                }
                case U'<':
                case U'>':
                    snap(la, lb);
                    shiftLines(la, lb, op == U'>' ? 1 : -1, 1);
                    C() = fnbPos(la);
                    rememberCol();
                    if (k >= ov[O_REPORT] && ov[O_REPORT] > 0) say(itou(k) + U(" lines ") + ustr(1, op) + U("ed"));
                    return;
                case U'!':
                    if (replaying && !c.pat.empty()) {
                        filterLines(la, lb, c.pat);
                        return;
                    }
                    startEx(U':');
                    exBuf = (la == lb ? U(".") : U(".,.+") + itou(lb - la)) + U("!");
                    if (la != C().p) exBuf = itou(la + 1) + U(",") + itou(lb + 1) + U("!");
                    return;
            }
            (void)before;
            return;
        }
        if (mt == M_INCL && b.o < len(b.p)) ++b.o;
        switch (op) {
            case U'y':
                storeReg(c.reg, a, b, false, false);
                C() = a;
                clampCmd();
                rememberCol();
                return;
            case U'd':
                if (a == b) return;
                snap(a.p, b.p);
                storeReg(c.reg, a, b, false, true);
                era(a, b);
                C() = a;
                clampCmd();
                rememberCol();
                return;
            case U'c':
                snap(a.p, b.p);
                storeReg(c.reg, a, b, false, true);
                if (a.p == b.p && !replaying && b.o > a.o) {
                    startInsert(U'c', a, true, 1);
                    chgLeft = b.o - a.o;
                    chgDollar = true;
                } else {
                    era(a, b);
                    startInsert(U'c', a, true, 1);
                }
                return;
            case U'<':
            case U'>':
                snap(a.p, b.p);
                shiftLines(a.p, b.p, op == U'>' ? 1 : -1, 1);
                C() = fnbPos(a.p);
                return;
            case U'!':
                if (replaying && !c.pat.empty()) {
                    filterLines(a.p, b.p, c.pat);
                    return;
                }
                startEx(U':');
                exBuf = (a.p == b.p ? U(".") : U(".,.+") + itou(b.p - a.p)) + U("!");
                if (a.p != C().p) exBuf = itou(a.p + 1) + U(",") + itou(b.p + 1) + U("!");
                return;
        }
    }

    // put register contents
    void put(char32_t r, bool after, int cnt) {
        Reg rg;
        if (!getReg(r, rg)) {
            if (r && r != U'"') error("Buffer is empty");
            else error("Nothing in the buffer");
            return;
        }
        cnt = std::max(1, cnt);
        int before = nl();
        Pos c = C();
        if (rg.line) {
            Frag lines;
            for (int i = 0; i < cnt; ++i) lines.insert(lines.end(), rg.f.begin(), rg.f.end());
            snap(c.p, c.p);
            int at = after ? c.p : c.p - 1;
            insertLinesAfter(at, lines);
            C() = fnbPos(at + 1);
            lineDelta(before, " more lines", nullptr);
        } else {
            Frag f;
            for (int i = 0; i < cnt; ++i) fragAppend(f, rg.f);
            snap(c.p, c.p);
            Pos at = c;
            if (after && len(c.p) > 0) at.o = std::min(c.o + 1, len(c.p));
            Pos e = D().insert(at, f, false);
            if (f.size() == 1) C() = Pos{e.p, std::max(at.o, e.o - 1)};
            else C() = at;
            lineDelta(before, " more lines", nullptr);
        }
        clampCmd();
        rememberCol();
    }

    void joinLines(int a, int b, bool spaces) {
        for (int i = a; i < b && a + 1 < nl(); ++i) {
            int L0 = len(a);
            const auto& nx = L(a + 1);
            int skip = 0;
            if (spaces)
                while (skip < (int)nx.size() && isBlank(nx[skip].c)) ++skip;
            ustr sep;
            if (spaces && skip < (int)nx.size() && L0 > 0) {
                char32_t last = L(a)[L0 - 1].c, first = nx[skip].c;
                if (isBlank(last) || first == U')') sep = U"";
                else if (last == U'.' || last == U'?' || last == U'!') sep = U"  ";
                else sep = U" ";
            }
            era(Pos{a, L0}, Pos{a + 1, skip});
            if (!sep.empty()) ins(Pos{a, L0}, textFrag(sep));
            C() = Pos{a, L0};
        }
        clampCmd();
    }

    void scrollLines(int d) {  // ^E ^Y
        Editor& e = E();
        int n = nl();
        int nt = std::clamp(e.top + d, 0, n - 1);
        if (nt == e.top) {
            A.beep();
            return;
        }
        e.top = nt;
        if (C().p < e.top) moveToLine(e.top);
        int bl = bottomLine();
        if (C().p > bl) moveToLine(bl);
    }

    void command(Cmd c) {
        int cnt = std::max(1, c.count);
        Pos cur = C();
        switch (c.m) {
            case U'x':
            case U'X': {
                if (len(cur.p) == 0) {
                    A.beep();
                    return;
                }
                Cmd d = c;
                d.op = U'd';
                d.m = c.m == U'x' ? U'l' : U'h';
                if (c.m == U'X' && cur.o == 0) {
                    A.beep();
                    return;
                }
                doOp(d);
                return;
            }
            case U'D':
            case U'C': {
                Cmd d = c;
                d.op = c.m == U'D' ? U'd' : U'c';
                d.m = U'$';
                if (len(cur.p) == 0 && d.op == U'd') return;
                if (len(cur.p) == 0) {
                    snap(cur.p, cur.p);
                    startInsert(U'c', cur, true, 1);
                    return;
                }
                doOp(d);
                return;
            }
            case U's': {
                if (len(cur.p) == 0) {
                    snap(cur.p, cur.p);
                    startInsert(U'c', cur, true, 1);
                    return;
                }
                Cmd d = c;
                d.op = U'c';
                d.m = U'l';
                doOp(d);
                return;
            }
            case U'S': {
                Cmd d = c;
                d.op = U'c';
                d.m = U'c';
                doOp(d);
                return;
            }
            case U'Y': {
                Cmd d = c;
                d.op = U'y';
                d.m = U'y';
                doOp(d);
                return;
            }
            case U'r': {
                if (cur.o + cnt > len(cur.p)) {
                    A.beep();
                    return;
                }
                snap(cur.p, cur.p);
                if (c.arg == CR) {
                    era(cur, Pos{cur.p, cur.o + cnt});
                    Frag f(2);
                    if (ov[O_AI]) f[1].t = indentOf(cur.p);
                    ins(cur, f);
                    C() = Pos{cur.p + 1, (int)f[1].t.size()};
                } else {
                    for (int i = 0; i < cnt; ++i) L(cur.p)[cur.o + i].c = c.arg & 0xFFFFFF;
                    D().touchParas(cur.p, cur.p);
                    C() = Pos{cur.p, cur.o + cnt - 1};
                }
                clampCmd();
                rememberCol();
                return;
            }
            case U'~': {
                if (len(cur.p) == 0) {
                    A.beep();
                    return;
                }
                snap(cur.p, cur.p);
                int e = std::min(len(cur.p), cur.o + cnt);
                for (int i = cur.o; i < e; ++i) {
                    char32_t ch = L(cur.p)[i].c;
                    if (isUpperC(ch)) L(cur.p)[i].c = lowerC(ch);
                    else if (isLowerC(ch)) L(cur.p)[i].c = upperC(ch);
                }
                D().touchParas(cur.p, cur.p);
                C() = Pos{cur.p, e};
                clampCmd();
                rememberCol();
                return;
            }
            case U'J': {
                int k = std::max(2, cnt);
                if (cur.p + 1 >= nl()) {
                    A.beep();
                    return;
                }
                int b = std::min(nl() - 1, cur.p + k - 1);
                snap(cur.p, b);
                joinLines(cur.p, b, true);
                rememberCol();
                return;
            }
            case U'p':
            case U'P': put(c.reg, c.m == U'p', cnt); return;
            case U'u':
                if (undoDir == 1 && !D().redoStack.empty() && !(replaying && false)) {
                    doUndo(true);
                    undoDir = -1;
                } else {
                    doUndo(false);
                    undoDir = 1;
                }
                return;
            case ctl('R'): doUndo(true); return;
            case U'U': {
                DocState& st = S();
                if (st.uLine != cur.p || st.uLine >= nl()) {
                    A.beep();
                    return;
                }
                std::vector<Ch> old = st.uText;
                D().pushUndo(C(), cur.p, cur.p);
                st.uText = L(cur.p);
                L(cur.p) = old;
                D().touchParas(cur.p, cur.p);
                C() = Pos{cur.p, 0};
                clampCmd();
                return;
            }
            case U'.': {
                if (undoDir != 0) {  // nvi: . after u keeps undoing (or redoing)
                    if (undoDir == 1) doUndo(false);
                    else doUndo(true);
                    return;
                }
                if (!lastCmdValid) {
                    A.beep();
                    return;
                }
                Cmd r = lastCmd;
                if (c.count) r.count = c.count;
                if (r.reg >= U'1' && r.reg < U'9') {  // "1p... : each . takes the next numbered buffer
                    ++r.reg;
                    lastCmd.reg = r.reg;
                }
                if (c.count) lastCmd.count = c.count;
                replaying = true;
                run(r);
                if (mode == INS) {
                    flushPending();
                    insText = lastIns;
                    insertString(lastIns);
                    finishInsert();
                }
                replaying = false;
                return;
            }
            case U'i': startInsert(U'i', cur, false, cnt); return;
            case U'a': {
                Pos p = cur;
                if (len(p.p) > 0) ++p.o;
                startInsert(U'a', p, false, cnt);
                return;
            }
            case U'I': startInsert(U'i', Pos{cur.p, firstNBIns(cur.p)}, false, cnt); return;
            case U'A': startInsert(U'a', Pos{cur.p, len(cur.p)}, false, cnt); return;
            case U'o':
            case U'O': {
                snap(cur.p, cur.p);
                std::vector<Ch> ind = ov[O_AI] ? indentOf(cur.p) : std::vector<Ch>();
                if (c.m == U'o') {
                    Frag f(2);
                    f[1].t = ind;
                    ins(Pos{cur.p, len(cur.p)}, f);
                    startInsert(U'o', Pos{cur.p + 1, (int)ind.size()}, true, cnt);
                } else {
                    Frag f(2);
                    f[0].t = ind;
                    ins(Pos{cur.p, 0}, f);
                    startInsert(U'o', Pos{cur.p, (int)ind.size()}, true, cnt);
                }
                aiOnly = !ind.empty();
                return;
            }
            case U'R': startInsert(U'R', cur, false, cnt); return;
            case U'm':
                if (c.arg < U'a' || c.arg > U'z') {
                    A.beep();
                    return;
                }
                S().marks[c.arg - U'a'] = cur;
                S().markSet[c.arg - U'a'] = true;
                return;
            case U'Z':
                if (c.m2 == U'Z') ex(U"x");
                else ex(U"q!");
                return;
            case U'&': ex(U"&"); return;
            case U':':
                startEx(U':');
                if (c.count) exBuf = c.count == 1 ? U(".") : U(".,.+") + itou(c.count - 1);
                return;
            case U'Q': error("Q: the line-oriented ex mode is not available (use :)"); return;
            case U'q': {  // vim: qa ... q records into a (RetroWrite keystroke macro "VI_a")
                char32_t r = c.arg >= U'A' && c.arg <= U'Z' ? lowerC(c.arg) : c.arg;
                if (r < U'a' || r > U'z') {
                    A.beep();
                    return;
                }
                A.macroRecord(U("VI_") + ustr(1, r));
                viRec = true;
                recReg = r;
                return;
            }
            case U'@': playReg(c.arg, cnt); return;
            case U'z': {
                int p = c.count ? std::min(c.count, nl()) - 1 : cur.p;
                C() = fnbPos(p);
                if (c.m2 == CR || c.m2 == U'+') E().top = p;
                else if (c.m2 == U'.') E().top = centerTop(p);
                else E().top = fitTop(p);
                rememberCol();
                return;
            }
            case ctl('F'): {
                Editor& e = E();
                int n = nl();
                for (int i = 0; i < cnt; ++i) {
                    int nt = std::max(e.top + 1, bottomLine() - 1);
                    if (e.top >= n - 1) {
                        A.beep();
                        break;
                    }
                    e.top = std::min(nt, n - 1);
                }
                if (C().p < e.top) moveToLine(e.top), C() = fnbPos(C().p);
                return;
            }
            case ctl('B'): {
                Editor& e = E();
                if (e.top == 0) {
                    A.beep();
                    return;
                }
                for (int i = 0; i < cnt; ++i) e.top = std::max(0, e.top - std::max(1, th - 2));
                int bl = bottomLine();
                if (C().p > bl) C() = fnbPos(bl);
                return;
            }
            case ctl('D'):
            case ctl('U'): {
                static int scroll = 0;
                if (c.count) scroll = c.count;
                int amt = scroll ? scroll : std::max(1, th / 2);
                int n = nl();
                Editor& e = E();
                if (c.m == ctl('D')) {
                    if (cur.p >= n - 1) {
                        A.beep();
                        return;
                    }
                    e.top = std::min(std::max(0, n - 1), e.top + amt);
                    C() = fnbPos(std::min(n - 1, cur.p + amt));
                } else {
                    if (cur.p == 0) {
                        A.beep();
                        return;
                    }
                    e.top = std::max(0, e.top - amt);
                    C() = fnbPos(std::max(0, cur.p - amt));
                }
                rememberCol();
                return;
            }
            case ctl('E'): scrollLines(cnt); return;
            case ctl('Y'): scrollLines(-cnt); return;
            case ctl('G'): say(fileStatus()); return;
            case ctl('L'): msgClear(); return;
            case 30: ex(U"e #"); return;
            default: A.beep(); return;
        }
    }
    // @x: the macro recorded with qx, else (classic vi) the text in buffer x run as commands
    void playReg(char32_t r, int cnt) {
        if (r == U'@') {
            if (!lastAt) {
                error("No previous @ command");
                return;
            }
            r = lastAt;
        }
        if (r == U':') {  // @: repeats the last ex command (vim)
            if (lastEx.empty()) {
                error("No previous command line");
                return;
            }
            lastAt = r;
            for (int i = 0; i < cnt; ++i) ex(lastEx);
            return;
        }
        if (r >= U'A' && r <= U'Z') r = lowerC(r);
        if (!((r >= U'a' && r <= U'z') || (r >= U'0' && r <= U'9') || r == U'"' || r == U'*' || r == U'+')) {
            A.beep();
            return;
        }
        lastAt = r;
        if (viRec && r == recReg) {
            error("Can't play the buffer being recorded");
            return;
        }
        ustr name = U("VI_") + ustr(1, r);
        bool have = false;
        if (r >= U'a' && r <= U'z')
            for (const ustr& n : A.macroNames())
                if (n.size() == name.size() && lowerC(n.back()) == r && (n[0] == U'V' || n[0] == U'v')) have = true;
        if (have) {
            if (!A.macroPlay(name, cnt)) {
                ustr n = A.notice;
                A.notice.clear();
                msg = n.empty() ? U("Can't play @") + ustr(1, r) : n;
                A.beep();
            }
            return;
        }
        Reg reg;
        if (!getReg(r, reg)) {
            msg = U("Buffer ") + ustr(1, r) + U(" is empty");
            A.beep();
            return;
        }
        if (execDepth >= 8) {
            error("@ nested too deeply");
            return;
        }
        ustr text;
        for (size_t k = 0; k < reg.f.size(); ++k) text += (k ? U("\n") : U("")) + chars(reg.f[k].t);
        if (reg.line) text += U'\n';
        ++execDepth;
        for (int i = 0; i < cnt; ++i)
            for (char32_t ch : text) key(ch == U'\n' ? CR : ch);
        --execDepth;
    }
    // quickfix message without its "file:line:col:" location (vim shows "(2 of 5): error: ...")
    ustr qfText(const App::RunMsg& m) {
        ustr t = m.text;
        if (m.line > 0) {
            ustr ln = itou(m.line);
            size_t at = t.find(U(":") + ln);
            if (at == ustr::npos) at = t.find(U("(") + ln);
            if (at != ustr::npos) {
                size_t j = at + 1 + ln.size();
                while (j < t.size() && (t[j] == U':' || t[j] == U')' || t[j] == U',' || isDigit(t[j]))) ++j;
                while (j < t.size() && t[j] == U' ') ++j;
                if (j < t.size()) t = t.substr(j);
            }
        }
        return trim(t);
    }
    void quickfixSay(int k) {
        A.notice.clear();
        clampCmd();
        rememberCol();
        if (k < 0 || k >= (int)A.run.msgs.size()) return;
        say(U("(") + itou(k + 1) + U(" of ") + itou((int)A.run.msgs.size()) + U("): ") + qfText(A.run.msgs[k]));
    }
    // a :make / :run finished: its output, then (vim) the first error
    void pollRun() {
        if (!runWatch || A.run.running) return;
        runWatch = false;
        ustr n = A.notice;
        A.notice.clear();
        out.clear();
        outPos = 0;
        lastEx = runLabel;
        for (const ustr& l : A.run.output) out.push_back(l);
        afterOut = n;
        if (runJump && mode == CMD && pr.type == Prompt::NONE) {
            A.run.cur = -1;
            int k = A.runNext(1);
            A.notice.clear();
            if (k >= 0) {
                syncWins();
                clampCmd();
                rememberCol();
                afterOut = U("(") + itou(k + 1) + U(" of ") + itou((int)A.run.msgs.size()) + U("): ") + qfText(A.run.msgs[k]);
            }
        }
        if (out.empty()) {
            msg = afterOut;
            afterOut.clear();
            return;
        }
        if (out.size() == 1) out.push_back(U(""));
        showOut();
    }
    // classic vi: an abbreviation typed as a word expands when a non-word character follows
    void abbrevCheck() {
        if (abbrevs.empty() || insKind == U'R') return;
        Pos c = C();
        const auto& t = L(c.p);
        int o = std::min(c.o, (int)t.size()), s0 = o;
        while (s0 > 0 && isWordC(t[s0 - 1].c)) --s0;
        if (s0 == o || (c.p == insLine && s0 < insStartO)) return;
        ustr w;
        for (int i = s0; i < o; ++i) w += t[i].c;
        auto it = abbrevs.find(w);
        if (it == abbrevs.end()) return;
        ensureSnap();
        era(Pos{c.p, s0}, Pos{c.p, o});
        C() = Pos{c.p, s0};
        for (size_t i = 0; i < w.size() && !insText.empty(); ++i) insText.pop_back();
        for (char32_t ch : it->second) typeIns(ch, true);
    }
    int firstNBIns(int p) {
        const auto& t = L(p);
        int o = 0;
        while (o < (int)t.size() && isBlank(t[o].c)) ++o;
        return o;
    }

    // ------------------------------------------------------------------ insert mode
    void startInsert(char32_t kind, Pos at, bool snapped, int count) {
        mode = INS;
        insKind = kind;
        insCount = std::max(1, count);
        C() = D().clamp(at);
        insLine = C().p;
        insStartO = C().o;
        insText.clear();
        insSnapped = snapped;
        chgLeft = 0;
        chgDollar = false;
        aiOnly = false;
        rStack.clear();
        literalNext = false;
    }
    void ensureSnap() {
        if (!insSnapped) {
            snap(C().p, C().p);
            insSnapped = true;
        }
    }
    void flushPending() {
        if (chgLeft > 0) {
            Pos c = C();
            era(c, Pos{c.p, std::min(len(c.p), c.o + chgLeft)});
            C() = c;
        }
        chgLeft = 0;
        chgDollar = false;
    }
    void typeIns(char32_t ch, bool record) {
        ensureSnap();
        Pos c = C();
        if (insKind == U'R' && c.o < len(c.p)) {
            rStack.push_back(L(c.p)[c.o]);
            L(c.p)[c.o] = Ch{ch, 0};
            D().touchParas(c.p, c.p);
            C() = Pos{c.p, c.o + 1};
        } else if (chgLeft > 0) {
            L(c.p)[c.o] = Ch{ch, 0};
            D().touchParas(c.p, c.p);
            C() = Pos{c.p, c.o + 1};
            --chgLeft;
            if (!chgLeft) chgDollar = false;
        } else {
            if (insKind == U'R') rStack.push_back(Ch{0xFFFFFF, 0});
            Frag f(1);
            f[0].t.push_back(Ch{ch, 0});
            D().insert(c, f, false);
            C() = Pos{c.p, c.o + 1};
        }
        if (record) insText += ch;
        if (!isBlank(ch)) aiOnly = false;
        if (ov[O_WM] > 0 && !isBlank(ch) && chgLeft == 0 && insKind != U'R') wrapMargin(record);
    }
    // :set wrapmargin: break the line at the last blank once typing passes the margin
    void wrapMargin(bool record) {
        int p = C().p;
        int limit = tw - ov[O_WM];
        if (cursorCol(p, C().o) <= limit) return;
        const auto& t = L(p);
        int o = C().o - 1;
        while (o > 0 && !isBlank(t[o].c)) --o;
        if (o <= 0 || o < firstNBIns(p)) return;
        int s = o;
        while (s > 0 && isBlank(t[s - 1].c)) --s;
        int keep = C().o - (o + 1);
        std::vector<Ch> ind = ov[O_AI] ? indentOf(p) : std::vector<Ch>();
        era(Pos{p, s}, Pos{p, o + 1});
        Frag f(2);
        f[1].t = ind;
        ins(Pos{p, s}, f);
        C() = Pos{p + 1, (int)ind.size() + keep};
        insLine = p + 1;
        insStartO = std::min(insStartO, (int)ind.size());
        if (record) {
            // keep '.' honest: the typed text now contains a line break
            size_t sp = insText.find_last_of(U" \t");
            if (sp != ustr::npos) insText[sp] = U'\n';
        }
    }
    void newlineIns(bool record) {
        flushPending();
        ensureSnap();
        int p = C().p;
        std::vector<Ch> ind = ov[O_AI] ? indentOf(p) : std::vector<Ch>();
        if ((int)ind.size() > C().o) ind.resize(C().o);
        if (aiOnly) {  // a line of nothing but autoindent is left empty
            int k = (int)indentOf(p).size();
            if (k == len(p)) {
                era(Pos{p, 0}, Pos{p, k});
                C() = Pos{p, 0};
            }
        }
        Frag f(2);
        f[1].t = ind;
        Pos c = C();
        D().insert(c, f, true);
        C() = Pos{c.p + 1, (int)ind.size()};
        insLine = C().p;
        insStartO = C().o;
        rStack.clear();
        aiOnly = !ind.empty();
        if (record) insText += U'\n';
    }
    void backIns(int k) {  // move back over typed text (removed at Esc unless retyped)
        Pos c = C();
        if (insKind == U'R') {
            for (int i = 0; i < k && !rStack.empty() && C().o > 0; ++i) {
                Ch o = rStack.back();
                rStack.pop_back();
                int x = C().o - 1;
                if (o.c == 0xFFFFFF) era(Pos{c.p, x}, Pos{c.p, x + 1});
                else {
                    L(c.p)[x] = o;
                    D().touchParas(c.p, c.p);
                }
                C() = Pos{c.p, x};
                if (!insText.empty()) insText.pop_back();
            }
            return;
        }
        int lim = (c.p == insLine) ? insStartO : 0;
        if (c.o <= lim) {
            A.beep();
            return;
        }
        k = std::min(k, c.o - lim);
        C() = Pos{c.p, c.o - k};
        chgLeft += k;
        for (int i = 0; i < k && !insText.empty(); ++i) insText.pop_back();
    }
    void insertString(const ustr& s) {
        for (char32_t ch : s) {
            if (ch == U'\n') newlineIns(false);
            else typeIns(ch, false);
        }
    }
    void finishInsert() {
        flushPending();
        int p = C().p;
        if (aiOnly && (int)indentOf(p).size() == len(p) && len(p) > 0) {
            era(Pos{p, 0}, Pos{p, len(p)});
            C() = Pos{p, 0};
        }
        if (insCount > 1 && !insText.empty()) {
            ustr t = insText;
            for (int i = 1; i < insCount; ++i) {
                if (insKind == U'o') {
                    Pos c = C();
                    Frag f(2);
                    ins(Pos{c.p, len(c.p)}, f);
                    C() = Pos{c.p + 1, 0};
                }
                insertString(t);
            }
        }
        if (!replaying) lastIns = insText;
        mode = CMD;
        if (C().o > 0) --C().o;
        clampCmd();
        rememberCol();
    }
    void insKey(char32_t c) {
        if (literalNext) {
            literalNext = false;
            if (c >= 0xE000 && c < 0xE100) return;
            typeIns(c, true);
            return;
        }
        switch (c) {
            case ESC:
                abbrevCheck();
                finishInsert();
                return;
            case CR:
            case ctl('J'):
                abbrevCheck();
                newlineIns(true);
                return;
            case BS: backIns(1); return;
            case ctl('W'): {
                Pos p = C();
                int lim = (p.p == insLine) ? insStartO : 0;
                int o = p.o;
                const auto& t = L(p.p);
                while (o > lim && isBlank(t[o - 1].c)) --o;
                if (o > lim && isWordC(t[o - 1].c))
                    while (o > lim && isWordC(t[o - 1].c)) --o;
                else
                    while (o > lim && !isBlank(t[o - 1].c) && !isWordC(t[o - 1].c)) --o;
                if (o == p.o) {
                    A.beep();
                    return;
                }
                backIns(p.o - o);
                return;
            }
            case ctl('U'): {
                Pos p = C();
                int lim = (p.p == insLine) ? insStartO : 0;
                if (p.o > lim) backIns(p.o - lim);
                return;
            }
            case ctl('V'): literalNext = true; return;
            case ctl('T'):
            case ctl('D'): {
                Pos p = C();
                auto ind = indentOf(p.p);
                if (c == ctl('D') && (p.o > (int)ind.size() || ind.empty())) {
                    if (ind.empty()) A.beep();
                    return;
                }
                flushPending();
                ensureSnap();
                int w = indentWidth(ind);
                int nw = c == ctl('T') ? (w / sw() + 1) * sw() : ((w - 1) / sw()) * sw();
                int rest = C().o - (int)ind.size();
                setIndent(p.p, std::max(0, nw));
                int ni = (int)indentOf(p.p).size();
                C() = Pos{p.p, ni + std::max(0, rest)};
                if (p.p == insLine) insStartO = std::min(insStartO, ni);
                return;
            }
            case U'\t':
                abbrevCheck();
                typeIns(U'\t', true);
                return;
            case K_LEFT:
            case K_RIGHT:
            case K_UP:
            case K_DOWN:
            case K_HOME:
            case K_END:
            case K_PGUP:
            case K_PGDN: {
                // a cursor key starts a new insertion (like vim; 1980s terminals had no such keys)
                flushPending();
                Pos p = C();
                int n = nl();
                if (c == K_LEFT && p.o > 0) --p.o;
                else if (c == K_RIGHT && p.o < len(p.p)) ++p.o;
                else if (c == K_UP && p.p > 0) p = Pos{p.p - 1, std::min(len(p.p - 1), offsetAtCol(p.p - 1, colOf(p.p, p.o)))};
                else if (c == K_DOWN && p.p + 1 < n) p = Pos{p.p + 1, std::min(len(p.p + 1), offsetAtCol(p.p + 1, colOf(p.p, p.o)))};
                else if (c == K_HOME) p.o = 0;
                else if (c == K_END) p.o = len(p.p);
                else if (c == K_PGUP) p = Pos{std::max(0, p.p - th), 0};
                else if (c == K_PGDN) p = Pos{std::min(n - 1, p.p + th), 0};
                C() = p;
                insLine = p.p;
                insStartO = 0;
                insSnapped = false;
                insText.clear();
                insCount = 1;
                rStack.clear();
                aiOnly = false;
                return;
            }
            case K_DEL: {
                flushPending();
                Pos p = C();
                if (p.o < len(p.p)) {
                    ensureSnap();
                    era(p, Pos{p.p, p.o + 1});
                }
                return;
            }
            case K_PASTE: {
                ustr t = A.clipboardText();
                ustr clean;
                for (size_t i = 0; i < t.size(); ++i) {
                    if (t[i] == U'\r') {
                        if (i + 1 < t.size() && t[i + 1] == U'\n') ++i;
                        clean += U'\n';
                    } else clean += t[i];
                }
                flushPending();
                for (char32_t ch : clean) {
                    if (ch == U'\n') {
                        aiOnly = false;
                        bool ai = ov[O_AI] != 0;
                        ov[O_AI] = 0;  // pasted text brings its own indentation
                        newlineIns(true);
                        ov[O_AI] = ai;
                    } else typeIns(ch, true);
                }
                return;
            }
            case K_INS:
                if (insKind == U'R') insKind = U'i';
                else {
                    flushPending();
                    insKind = U'R';
                    rStack.clear();
                }
                return;
            default:
                if (c < 32 && c != U'\t') {
                    if (c == ctl('R') || c == ctl('L') || c == ctl('G')) return;
                    typeIns(c, true);  // other control characters go in as they are (^X shows)
                    return;
                }
                if (c >= 0xE000 && c < 0xE100) return;
                if (!isWordC(c)) abbrevCheck();
                typeIns(c, true);
                if (ov[O_SM] && (c == U')' || c == U']' || c == U'}')) {
                    Pos m;
                    Pos at{C().p, C().o - 1};
                    if (!matchPair(at, m)) A.beep();
                    else {  // the cursor visits the match for a second (or until the next key)
                        smPos = m;
                        smUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
                        smOn = true;
                    }
                }
                return;
        }
    }

    // ------------------------------------------------------------------ ex line
    void startEx(char32_t kind) {
        mode = EX;
        exKind = kind;
        exBuf.clear();
        exHistPos = -1;
        literalNext = false;
        msgClear();
    }
    void exKey(char32_t c) {
        if (literalNext) {
            literalNext = false;
            if (c < 0xE000 || c >= 0xE100) exBuf += c;
            return;
        }
        switch (c) {
            case ESC:
                mode = CMD;
                return;
            case CR:
            case ctl('J'): {
                mode = CMD;
                ustr line = exBuf;
                if (exKind == U':') {
                    if (!trim(line).empty()) {
                        exHist.erase(std::remove(exHist.begin(), exHist.end(), line), exHist.end());
                        exHist.push_back(line);
                        if (exHist.size() > 50) exHist.erase(exHist.begin());
                    }
                    lastEx = line;
                    ex(line);
                } else {
                    Cmd sc = searchCmd;
                    sc.pat = line;
                    if (sc.op && sc.op != U'y') {
                        lastCmd = sc;
                        lastCmdValid = true;
                    }
                    searchReady = true;  // pattern is known now
                    if (sc.op) doOp(sc);
                    else {
                        Pos to;
                        MType mt;
                        bool jump, keep;
                        Pos from = C();
                        if (motion(sc, false, from, to, mt, jump, keep)) {
                            setCtx(from);
                            C() = to;
                            clampCmd();
                            rememberCol();
                        }
                    }
                    searchReady = false;
                }
                return;
            }
            case BS:
                if (exBuf.empty()) {
                    mode = CMD;
                    return;
                }
                exBuf.pop_back();
                return;
            case ctl('U'): exBuf.clear(); return;
            case ctl('W'): {
                while (!exBuf.empty() && isBlank(exBuf.back())) exBuf.pop_back();
                while (!exBuf.empty() && !isBlank(exBuf.back())) exBuf.pop_back();
                return;
            }
            case ctl('V'): literalNext = true; return;
            case K_UP:
            case K_DOWN:
                if (exKind != U':' || exHist.empty()) return;
                if (c == K_UP) exHistPos = exHistPos < 0 ? (int)exHist.size() - 1 : std::max(0, exHistPos - 1);
                else if (exHistPos >= 0) exHistPos = exHistPos + 1 < (int)exHist.size() ? exHistPos + 1 : -1;
                exBuf = exHistPos < 0 ? ustr() : exHist[exHistPos];
                return;
            case U'\t': exBuf += c; return;
            default:
                if (c < 32 || (c >= 0xE000 && c < 0xE100)) return;
                exBuf += c;
                return;
        }
    }

    // --- ex addresses
    bool exAddr(const ustr& s, size_t& i, int& line, bool& got) {
        got = false;
        int base = C().p;
        while (i < s.size() && isBlank(s[i])) ++i;
        if (i < s.size()) {
            char32_t c = s[i];
            if (c == U'.') {
                ++i;
                got = true;
            } else if (c == U'$') {
                base = nl() - 1;
                ++i;
                got = true;
            } else if (isDigit(c)) {
                long long v = 0;
                while (i < s.size() && isDigit(s[i])) v = std::min(v * 10 + (s[i++] - U'0'), 99999999LL);
                base = (int)v - 1;
                got = true;
            } else if (c == U'\'') {
                if (i + 1 >= s.size()) {
                    error("Marks are ' and a-z");
                    return false;
                }
                Pos mp;
                if (!markPos(s[i + 1], mp)) return false;
                base = mp.p;
                i += 2;
                got = true;
            } else if (c == U'/' || c == U'?') {
                char32_t d = c;
                ustr pat;
                ++i;
                while (i < s.size() && s[i] != d) {
                    if (s[i] == U'\\' && i + 1 < s.size()) {
                        if (s[i + 1] != d) pat += s[i];
                        ++i;
                    }
                    pat += s[i++];
                }
                if (i < s.size()) ++i;
                if (pat.empty()) pat = lastPat;
                if (pat.empty()) {
                    error("No previous regular expression");
                    return false;
                }
                lastPat = pat;
                Pos to;
                // ex searches start on the next (previous) line
                Pos from = d == U'/' ? Pos{base, std::max(0, len(base))} : Pos{base, 0};
                if (!searchPat(pat, d == U'/', from, to, true)) return false;
                base = to.p;
                got = true;
            }
        }
        for (;;) {
            while (i < s.size() && isBlank(s[i])) ++i;
            if (i < s.size() && (s[i] == U'+' || s[i] == U'-')) {
                int sign = s[i] == U'-' ? -1 : 1;
                ++i;
                int v = 1;
                if (i < s.size() && isDigit(s[i])) {
                    v = 0;
                    while (i < s.size() && isDigit(s[i])) v = std::min(v * 10 + (int)(s[i++] - U'0'), 99999999);
                }
                base += sign * v;
                got = true;
            } else break;
        }
        line = base;
        return true;
    }

    ustr expandName(const ustr& s) {
        ustr r;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == U'\\' && i + 1 < s.size() && (s[i + 1] == U'%' || s[i + 1] == U'#')) {
                r += s[++i];
            } else if (s[i] == U'%') r += fromW(D().path);
            else if (s[i] == U'#') r += fromW(altPath);
            else r += s[i];
        }
        return trim(r);
    }

    ustr quoteName(const std::wstring& p) { return U("\"") + (p.empty() ? U("No file") : fromW(fileNameOf(p))) + U("\""); }
    long long docChars() {
        long long n = 0;
        for (const Para& p : D().paras) n += (long long)p.t.size() + 1;
        return n;
    }
    ustr fileInfo(bool loaded) {
        Document& d = D();
        ustr s = quoteName(d.path) + U(" ");
        if (d.path.empty()) return loaded && !d.dirty ? ustr() : U("\"No file\" [Modified] ") + itou(nl()) + U(" lines");
        if (loaded && d.diskSize < 0) return s + U("[New file]");
        if (d.dirty) s += U("[Modified] ");
        long long ch = d.diskSize >= 0 && !d.dirty ? d.diskSize : docChars();
        return s + itou(nl()) + U(" lines, ") + itou(ch) + U(" characters");
    }
    ustr fileStatus() {
        Document& d = D();
        int n = nl(), l = C().p + 1;
        ustr s = quoteName(d.path) + U(" ");
        if (d.dirty) s += U("[Modified] ");
        if (d.follow) s += U("[Following] ");
        s += U("line ") + itou(l) + U(" of ") + itou(n) + U(" --") + itou((long long)l * 100 / std::max(1, n)) + U("%--");
        return s;
    }

    bool writeFile(int a1, int a2, bool whole, const ustr& name0, bool bang) {
        Editor& e = E();
        ustr name = expandName(name0);
        if (!name.empty() && name.substr(0, 2) == U">>") {
            error("Appending to a file (:w >>) is not supported");
            return false;
        }
        if (!name.empty() && name[0] == U'!') {
            error("Writing to a command (:w !cmd) is not supported");
            return false;
        }
        std::wstring path = name.empty() ? e.doc->path : A.fullPath(toW(name));
        if (path.empty()) {
            error("No current filename");
            return false;
        }
        bool same = !e.doc->path.empty() && lowerW(path) == lowerW(e.doc->path);
        bool existed = fileExists(path);
        std::wstring err;
        if (!same && existed && !bang) {
            msg = U("\"") + name + U("\" File exists - use \"w! ") + name + U("\" to overwrite");
            A.beep();
            return false;
        }
        if (whole && (same || e.doc->path.empty())) {
            if (!A.save(e, path, err)) {
                error(err);
                return false;
            }
        } else if (whole) {
            if (!A.save(e, path, err, FMT_NONE, ENC_AUTO, true)) {
                error(err);
                return false;
            }
        } else {
            Document tmp;
            tmp.paras = linesFrag(a1, a2);
            tmp.textEnc = e.doc->textEnc;
            tmp.bom = e.doc->bom;
            tmp.eol = e.doc->eol;
            tmp.finalNewline = true;
            tmp.set = e.doc->set;
            if (!saveDocument(path, fmtFromExt(extOf(path)), tmp, err)) {
                error(err);
                return false;
            }
        }
        unsigned long long mt = 0;
        long long sz = -1;
        fileStamp(path, mt, sz);
        int lines = whole ? nl() : a2 - a1 + 1;
        if (A.notice.empty())
            say(quoteName(path) + (existed ? U("") : U(" [New file]")) + U(" ") + itou(lines) + U(" lines, ") +
                itou(sz < 0 ? 0 : sz) + U(" characters"));
        return true;
    }

    bool anyOtherDirty(int& which) {
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (A.eds[i]->doc->dirty) {
                which = i;
                return true;
            }
        return false;
    }
    void quitCmd(bool bang) {
        syncWins();
        if (wins.size() > 1) {  // :wq, :x and ZZ in a split close that window
            closeWin(true, bang);
            return;
        }
        if (!bang) {
            int w;
            if (anyOtherDirty(w)) {
                if (w != A.curEd) A.selectDoc(w);
                error("No write since last change (:quit! overrides)");
                return;
            }
            if (A.eds.size() > 1 && !quitWarned) {
                quitWarned = true;
                msg = itou((long long)A.eds.size() - 1) + U(" more file") + (A.eds.size() > 2 ? U("s") : U("")) +
                      U(" to edit");
                A.beep();
                return;
            }
        }
        for (auto& x : A.eds) x->doc->dirty = false;
        A.quit();
    }

    // load path into the current window (vi :e)
    void editFile(const std::wstring& path, bool bang) {
        Editor& e = E();
        for (int i = 0; i < (int)A.eds.size(); ++i)
            if (lowerW(A.eds[i]->doc->path) == lowerW(path)) {
                if (i == A.curEd) {
                    if (!bang && e.doc->dirty) {
                        error("No write since last change (:edit! overrides)");
                        return;
                    }
                    std::wstring err;
                    if (!A.reload(e, ENC_AUTO, err)) {
                        error(err);
                        return;
                    }
                    resetState();
                    C() = Pos{0, 0};
                    say(fileInfo(true));
                    return;
                }
                if (!bang && e.doc->dirty && !ov[O_AW]) {
                    error("No write since last change (:edit! overrides)");
                    return;
                }
                if (e.doc->dirty && ov[O_AW] && !e.doc->path.empty()) saveTo(L"");
                showBuffer(i, true);
                clampCmd();
                say(fileInfo(true));
                return;
            }
        syncWins();
        bool shared = shownIn(e.doc.get(), act) > 0;  // another window shows this file too
        if (e.doc->dirty && !bang && !shared) {
            if (ov[O_AW] && !e.doc->path.empty()) {
                if (!saveTo(L"")) return;
            } else {
                error("No write since last change (:edit! overrides)");
                return;
            }
        }
        if (!e.doc->path.empty()) seenAt[lowerW(e.doc->path)] = e.cur;
        if (shared) {  // load into a new buffer, not into the text the other window shows
            Editor* ne = A.newDoc();
            wins[act] = ne;
            activateWin(act);
            editFile(path, true);
            return;
        }
        std::wstring err;
        if (!A.openInto(e, path, err)) {
            if (fileExists(path) || isDir(path)) {
                error(err);
                return;
            }
            e.doc->clear();
            e.doc->path = path;
            e.doc->fmt = fmtFromExt(extOf(path));
            e.doc->diskSize = -1;
            e.doc->diskMtime = 0;
            e.doc->follow = false;
            e.cur = Pos{0, 0};
            e.top = 0;
            A.addRecent(path);
        }
        resetState();
        C() = Pos{0, 0};
        auto it = seenAt.find(lowerW(path));
        if (it != seenAt.end()) {
            C() = D().clamp(it->second);
            E().top = std::max(0, C().p - th / 2);
        }
        say(fileInfo(true));
    }
    void switchDoc(int idx, bool bang) {
        Editor& e = E();
        if (e.doc->dirty && !bang) {
            if (ov[O_AW] && !e.doc->path.empty()) {
                if (!saveTo(L"")) return;
            } else {
                error("No write since last change (:next! overrides)");
                return;
            }
        }
        showBuffer(idx, true);
        clampCmd();
        say(fileInfo(true));
    }

    // ex command names: full name and the shortest abbreviation
    struct ExName {
        const char* full;
        int min;
    };
    ustr exLookup(const ustr& nm) {
        static const ExName tbl[] = {
            {"split", 2},    {"new", 3},        {"close", 3},      {"only", 2},     {"ls", 2},
            {"buffer", 1},   {"buffers", 7},    {"files", 5},      {"bnext", 2},    {"bNext", 2},
            {"bprevious", 2}, {"bdelete", 2},   {"syntax", 2},     {"vsplit", 2},
            {"append", 1},   {"args", 2},       {"abbreviate", 2}, {"cd", 2},       {"chdir", 3},   {"change", 1},
            {"copy", 2},     {"delete", 1},     {"edit", 1},       {"encoding", 3}, {"file", 1},    {"global", 1},
            {"help", 1},     {"insert", 1},     {"join", 1},       {"k", 1},        {"list", 1},    {"look", 2},
            {"map", 3},      {"mark", 2},       {"move", 1},       {"next", 1},     {"Next", 1},    {"number", 2},
            {"nohlsearch", 3}, {"open", 1},     {"print", 1},      {"put", 2},      {"pwd", 2},     {"previous", 4},
            {"preserve", 3}, {"quit", 1},       {"read", 1},       {"recover", 3},  {"redo", 3},    {"rewind", 3},
            {"substitute", 1}, {"set", 2},      {"shell", 2},      {"source", 2},   {"spell", 3},   {"stop", 2},
            {"suspend", 3},  {"t", 1},          {"tail", 2},       {"tag", 3},      {"thesaurus", 2}, {"undo", 1},
            {"unabbreviate", 3}, {"unmap", 3},  {"version", 2},    {"vglobal", 1},  {"visual", 2},  {"write", 1},
            {"wq", 2},       {"xit", 1},        {"yank", 1},       {"z", 1},
            // 1.7: quickfix (vim), revisions, document extras
            {"make", 3},     {"run", 3},        {"cnext", 2},      {"cNext", 2},    {"cprevious", 2}, {"cc", 2},
            {"clist", 2},    {"cfirst", 3},     {"crewind", 2},    {"clast", 3},    {"changes", 7}, {"accept", 3},
            {"reject", 3},   {"track", 2},      {"compare", 4},    {"comment", 4},  {"outline", 3}, {"header", 3},
            {"footer", 2},   {"pagenum", 3},    {"merge", 3},      {"wc", 2},       {"wordcount", 5},
        };
        std::string n = toUtf8(nm);
        for (const ExName& x : tbl) {
            std::string f = x.full;
            if ((int)n.size() >= x.min && n.size() <= f.size() && f.compare(0, n.size(), n) == 0) return U(x.full);
        }
        return U"";
    }

    void ex(const ustr& line0) {
        ustr s = line0;
        size_t i = 0;
        while (i < s.size() && (isBlank(s[i]) || s[i] == U':')) ++i;
        if (i >= s.size()) return;
        int n = nl();
        int a1 = C().p, a2 = C().p, naddr = 0;
        if (s[i] == U'%') {
            a1 = 0;
            a2 = n - 1;
            naddr = 2;
            ++i;
        } else {
            int v;
            bool got;
            if (!exAddr(s, i, v, got)) return;
            if (got) {
                a1 = a2 = v;
                naddr = 1;
            }
            int last = got ? v : C().p;
            while (i < s.size() && (s[i] == U',' || s[i] == U';')) {
                if (s[i] == U';') C() = D().clamp(Pos{std::max(0, last), 0});
                ++i;
                if (!exAddr(s, i, v, got)) return;
                int nv = got ? v : C().p;
                a1 = last;
                a2 = nv;
                last = nv;
                naddr = 2;
            }
        }
        while (i < s.size() && isBlank(s[i])) ++i;
        // command name
        ustr nm;
        if (i < s.size() && ((s[i] >= U'a' && s[i] <= U'z') || (s[i] >= U'A' && s[i] <= U'Z'))) {
            while (i < s.size() && ((s[i] >= U'a' && s[i] <= U'z') || (s[i] >= U'A' && s[i] <= U'Z'))) nm += s[i++];
        } else if (i < s.size()) {
            nm = s[i++];
            if (nm == U">" || nm == U"<")
                while (i < s.size() && s[i] == nm[0]) nm += s[i++];
        }
        bool bang = false;
        if (nm != U"!" && i < s.size() && s[i] == U'!') {
            bang = true;
            ++i;
        }
        ustr args = trim(s.substr(i));
        ustr full = nm.empty() ? ustr() : (nm[0] < 0x80 && iswalpha((wint_t)nm[0]) ? exLookup(nm) : nm);
        // :ka  (mark without a blank) and :s with flags glued on, like :sg
        if (full.empty() && nm.size() == 2 && nm[0] == U'k') {
            full = U"k";
            args = nm.substr(1);
        }
        if (full.empty() && !nm.empty() && nm[0] == U's' && nm.size() <= 3) {
            bool flags = true;
            for (size_t k = 1; k < nm.size(); ++k)
                if (nm[k] != U'g' && nm[k] != U'c') flags = false;
            if (flags) {
                full = U"&";
                args = nm.substr(1) + U(" ") + args;
            }
        }
        if (full != U"quit" && full != U"xit" && full != U"wq") quitWarned = false;

        if (nm.empty()) {  // just an address: go there
            if (naddr == 0) return;
            if (a2 < 0 || a2 >= n) {
                if (a2 >= n) a2 = n - 1;
                else a2 = 0;
            }
            setCtx(C());
            C() = fnbPos(a2);
            rememberCol();
            return;
        }
        if (full.empty()) {
            msg = U("The ") + nm + U(" command is unknown");
            A.beep();
            return;
        }
        // range checks
        auto rangeOk = [&](bool allowZero) {
            if (a1 > a2) std::swap(a1, a2);
            if (a1 < (allowZero ? -1 : 0) || a2 >= n) {
                error(a2 >= n ? "Not that many lines in buffer" : "Address out of range");
                return false;
            }
            if (!allowZero && a1 < 0) {
                error("Address out of range");
                return false;
            }
            return true;
        };
        auto argReg = [&](ustr& a, char32_t& reg) {
            reg = 0;
            if (!a.empty() && !isDigit(a[0]) && validReg(a[0])) {
                reg = a[0];
                a = trim(a.substr(1));
            }
        };
        auto argCount = [&](ustr& a) {
            if (!a.empty() && isDigit(a[0])) {
                int k = toInt(trim(a), 0);
                if (k > 0) {
                    a1 = a2;
                    a2 = std::min(n - 1, a1 + k - 1);
                }
                a.clear();
            }
        };

        if (full == U"write" || full == U"wq" || full == U"xit") {
            bool whole = naddr == 0 || (std::min(a1, a2) == 0 && std::max(a1, a2) == n - 1);
            if (!whole && !rangeOk(false)) return;
            if (full == U"xit" && !D().dirty && args.empty()) {
                quitCmd(false);
                return;
            }
            if (!writeFile(std::min(a1, a2), std::max(a1, a2), whole, args, bang)) return;
            if (full != U"write") quitCmd(bang);
            return;
        }
        if (full == U"quit") {
            syncWins();
            if (wins.size() > 1) {
                closeWin(true, bang);
                return;
            }
            if (bang) quitCmd(true);
            else if (D().dirty) error("No write since last change (:quit! overrides)");
            else quitCmd(false);
            return;
        }
        if (full == U"edit" || full == U"visual" || full == U"open") {
            if (full != U"edit" && args.empty()) return;
            ustr nmx = expandName(args);
            if (args == U"#" && altPath.empty()) {
                error("No alternate filename to substitute for #");
                return;
            }
            if (nmx.empty()) {
                if (D().path.empty()) {
                    error("No current filename");
                    return;
                }
                editFile(D().path, bang);
                return;
            }
            editFile(A.fullPath(toW(nmx)), bang);
            return;
        }
        if (full == U"next" || full == U"Next" || full == U"previous" || full == U"rewind") {
            int k = A.curEd, m = (int)A.eds.size();
            if (full == U"next" && !args.empty()) {  // :n file ...: edit those
                editFile(A.fullPath(toW(expandName(args))), bang);
                return;
            }
            if (full == U"next") {
                if (k + 1 >= m) {
                    error("No more files to edit");
                    return;
                }
                switchDoc(k + 1, bang);
            } else if (full == U"rewind") {
                switchDoc(0, bang);
            } else {
                if (k == 0) {
                    error("No previous files to edit");
                    return;
                }
                switchDoc(k - 1, bang);
            }
            return;
        }
        if (full == U"args") {
            ustr r;
            for (int k = 0; k < (int)A.eds.size(); ++k) {
                ustr nmk = A.eds[k]->doc->path.empty() ? U("[No file]") : fromW(fileNameOf(A.eds[k]->doc->path));
                if (k) r += U" ";
                r += k == A.curEd ? U("[") + nmk + U("]") : nmk;
            }
            say(r);
            return;
        }
        if (full == U"file") {
            if (!args.empty()) {
                D().path = A.fullPath(toW(expandName(args)));
                D().fmt = fmtFromExt(extOf(D().path));
                D().diskSize = -1;
                D().dirty = true;
            }
            say(fileStatus());
            return;
        }
        if (full == U"read") {
            if (naddr == 0) a2 = C().p;
            if (a2 < -1 || a2 >= n) {
                error("Not that many lines in buffer");
                return;
            }
            Frag lines;
            ustr label;
            if (!args.empty() && args[0] == U'!') {
                ustr cmd = bangExpand(trim(args.substr(1)));
                ustr outp;
                if (!runFilter(cmd, U"", outp)) return;
                if (!outp.empty() && outp.back() == U'\n') outp.pop_back();
                lines = textFrag(outp);
                label = U("!") + cmd;
            } else {
                ustr nmx = expandName(args);
                if (nmx.empty()) nmx = fromW(D().path);
                if (nmx.empty()) {
                    error("No current filename");
                    return;
                }
                std::wstring p = A.fullPath(toW(nmx));
                Document tmp;
                std::wstring err;
                if (!loadDocument(p, tmp, err)) {
                    msg = quoteName(p) + U(" ") + fromW(err);
                    A.beep();
                    return;
                }
                lines = tmp.paras;
                if (lines.size() > 1 && lines.back().t.empty() && tmp.finalNewline) lines.pop_back();
                label = quoteName(p) + U(" ") + itou((long long)lines.size()) + U(" lines, ") +
                        itou(tmp.diskSize < 0 ? 0 : tmp.diskSize) + U(" characters");
            }
            snap(std::max(0, a2), std::max(0, a2));
            insertLinesAfter(a2, lines);
            C() = fnbPos(a2 + 1);
            say(label);
            return;
        }
        if (full == U"substitute" || full == U"&" || full == U"~") {
            if (naddr == 0) a1 = a2 = C().p;
            if (!rangeOk(false)) return;
            substitute(a1, a2, full == U"substitute" ? args : ustr(), full == U"substitute" ? U"" : args);
            return;
        }
        if (full == U"global" || full == U"vglobal") {
            if (inGlobal) {
                error("Cannot use a global within a global command");
                return;
            }
            if (naddr == 0) {
                a1 = 0;
                a2 = n - 1;
            }
            if (!rangeOk(false)) return;
            global(a1, a2, args, full == U"vglobal" || bang);
            return;
        }
        if (full == U"delete" || full == U"yank") {
            char32_t reg;
            argReg(args, reg);
            argCount(args);
            if (!rangeOk(false)) return;
            int k = a2 - a1 + 1;
            if (full == U"yank") {
                storeReg(reg, Pos{a1, 0}, Pos{a2, 0}, true, false);
                if (k >= ov[O_REPORT] && ov[O_REPORT] > 0) say(itou(k) + U(" lines yanked"));
                return;
            }
            snap(a1, a2);
            storeReg(reg, Pos{a1, 0}, Pos{a2, 0}, true, true);
            deleteLines(a1, a2);
            C() = fnbPos(std::min(a1, nl() - 1));
            if (k >= ov[O_REPORT] && ov[O_REPORT] > 0 && !inGlobal) say(itou(k) + U(" lines deleted"));
            return;
        }
        if (full == U"put") {
            char32_t reg;
            argReg(args, reg);
            if (naddr == 0) a2 = C().p;
            if (a2 < -1 || a2 >= n) {
                error("Not that many lines in buffer");
                return;
            }
            Reg rg;
            if (!getReg(reg, rg)) {
                error("Nothing in the buffer");
                return;
            }
            Frag f = rg.f;
            snap(std::max(0, a2), std::max(0, a2));
            insertLinesAfter(a2, f);
            C() = fnbPos(a2 + (int)f.size());
            return;
        }
        if (full == U"join") {
            if (naddr < 2) a2 = a1 + 1;
            argCount(args);
            if (naddr < 2 && a2 == a1) a2 = a1 + 1;
            if (a2 >= n) a2 = n - 1;
            if (!rangeOk(false)) return;
            if (a1 == a2) return;
            snap(a1, a2);
            joinLines(a1, a2, !bang);
            return;
        }
        if (full == U">" || full == U"<" || nm[0] == U'>' || nm[0] == U'<') {
            argCount(args);
            if (!rangeOk(false)) return;
            snap(a1, a2);
            shiftLines(a1, a2, nm[0] == U'>' ? 1 : -1, (int)nm.size());
            C() = fnbPos(a2);
            int k = a2 - a1 + 1;
            if (k >= ov[O_REPORT] && ov[O_REPORT] > 0) say(itou(k) + U(" lines ") + ustr(1, nm[0]) + U("ed"));
            return;
        }
        if (full == U"move" || full == U"copy" || full == U"t") {
            if (!rangeOk(false)) return;
            size_t j = 0;
            int dst;
            bool got;
            if (!exAddr(args, j, dst, got)) return;
            if (!got) {
                error("Destination address required");
                return;
            }
            if (dst < -1 || dst >= n) {
                error("Not that many lines in buffer");
                return;
            }
            Frag lines = linesFrag(a1, a2);
            int k = a2 - a1 + 1;
            if (full == U"move") {
                if (dst >= a1 && dst < a2) {
                    error("Move to a moved line");
                    return;
                }
                if (dst == a2 || dst == a1 - 1) return;
                snap(std::min(a1, std::max(0, dst)), std::max(a2, dst));
                deleteLines(a1, a2);
                if (dst > a2) dst -= k;
                insertLinesAfter(dst, lines);
                C() = fnbPos(dst + k);
            } else {
                snap(std::max(0, dst), std::max(0, dst));
                insertLinesAfter(dst, lines);
                C() = fnbPos(dst + k);
            }
            return;
        }
        if (full == U"undo") {
            doUndo(false);
            return;
        }
        if (full == U"redo") {
            doUndo(true);
            return;
        }
        if (full == U"k" || full == U"mark") {
            ustr a = trim(args);
            if (a.size() != 1 || a[0] < U'a' || a[0] > U'z') {
                error("Mark must be a single lower case letter");
                return;
            }
            if (a2 < 0 || a2 >= n) {
                error("Not that many lines in buffer");
                return;
            }
            S().marks[a[0] - U'a'] = Pos{a2, 0};
            S().markSet[a[0] - U'a'] = true;
            return;
        }
        if (full == U"print" || full == U"number" || full == U"#" || full == U"list") {
            argCount(args);
            if (!rangeOk(false)) return;
            bool num = full != U"print" && full != U"list";
            if (args.find(U'#') != ustr::npos) num = true;
            for (int p = a1; p <= a2 && out.size() < 100000; ++p) out.push_back(printLine(p, num, full == U"list"));
            C() = fnbPos(a2);
            showOut();
            return;
        }
        if (full == U"=") {
            say(itou(naddr ? a2 + 1 : n));
            return;
        }
        if (full == U"set") {
            setCmd(args);
            return;
        }
        if (full == U"!") {
            ustr cmd = bangExpand(args);
            if (cmd.empty()) {
                error("No previous command to repeat");
                return;
            }
            if (naddr) {
                if (!rangeOk(false)) return;
                lastCmd = Cmd{};
                lastCmd.op = U'!';
                lastCmd.m = U'!';
                lastCmd.count = a2 - a1 + 1;
                lastCmd.pat = cmd;
                lastCmdValid = true;
                filterLines(a1, a2, cmd);
                return;
            }
            ustr pre = D().dirty && ov[O_WARN] ? U("[No write since last change]  ") : U("");
            A.runCommand(toW(cmd));
            say(pre + U("!") + cmd);
            return;
        }
        if (full == U"shell") {
            A.runCommand(L"");
            say(D().dirty && ov[O_WARN] ? U("[No write since last change]") : U(""));
            return;
        }
        if (full == U"cd" || full == U"chdir") {
            ustr d = expandName(args);
            std::wstring w = d.empty() ? std::wstring(_wgetenv(L"USERPROFILE") ? _wgetenv(L"USERPROFILE") : L".")
                                       : A.fullPath(toW(d));
            if (!isDir(w)) {
                msg = fromW(w) + U(": No such file or directory");
                A.beep();
                return;
            }
            A.setCwd(w);
            say(fromW(A.cwd()));
            return;
        }
        if (full == U"pwd") {
            say(fromW(A.cwd()));
            return;
        }
        if (full == U"version") {
            say(U("Version 3.7, 6/7/85 (4.3BSD) -- as reproduced by RetroWrite vi"));
            return;
        }
        if (full == U"help") {
            for (int k = 0; kHelp[k]; ++k) out.push_back(U(kHelp[k]));
            showOut();
            return;
        }
        if (full == U"spell") {
            spellCmd(args);
            return;
        }
        if (full == U"thesaurus") {
            thesCmd(args);
            return;
        }
        if (full == U"encoding") {
            encCmd(args);
            return;
        }
        if (full == U"tail") {
            if (D().path.empty()) {
                error("No current filename");
                return;
            }
            bool on = !D().follow;
            if (on && D().dirty && !bang) {
                error("No write since last change (:tail! overrides)");
                return;
            }
            if (on && bang) D().dirty = false;
            A.setFollow(E(), on);
            if (on) C() = fnbPos(nl() - 1);
            say(on ? U("Following ") + quoteName(D().path) + U(" (it reloads as it grows); :tail again stops")
                   : U("No longer following ") + quoteName(D().path));
            return;
        }
        if (full == U"look") {
            lookCmd(args);
            return;
        }
        if (full == U"split" || full == U"new") {
            syncWins();
            if ((int)wins.size() >= maxWins()) {
                error("Not enough room");
                return;
            }
            ustr nmx = expandName(args);
            if (full == U"split" && nmx.empty()) {
                splitWin(&E());
                return;
            }
            std::wstring path = nmx.empty() ? std::wstring() : A.fullPath(toW(nmx));
            for (int k = 0; k < (int)A.eds.size() && !path.empty(); ++k)
                if (lowerW(A.eds[k]->doc->path) == lowerW(path)) {
                    if (splitWin(A.eds[k].get())) say(fileInfo(true));
                    return;
                }
            Editor* ne = A.newDoc();
            splitWin(ne);
            if (!path.empty()) editFile(path, true);
            return;
        }
        if (full == U"vsplit") {
            error("Vertical splits are not supported (use :split)");
            return;
        }
        if (full == U"close") {
            closeWin(false, bang);
            return;
        }
        if (full == U"only") {
            onlyWin();
            return;
        }
        if (full == U"ls" || full == U"buffers" || full == U"files") {
            bufferList();
            return;
        }
        if (full == U"buffer") {
            if (args.empty()) {
                say(fileStatus());
                return;
            }
            int k = toInt(args, -1);
            if (k < 0 || !isDigit(args[0])) {  // by (part of) the name
                k = -1;
                int hits = 0;
                for (int j = 0; j < (int)A.eds.size(); ++j) {
                    ustr nmj = fromW(lowerW(fileNameOf(A.eds[j]->doc->path)));
                    ustr want;
                    for (char32_t c : args) want += lowerC(c);
                    if (nmj.find(want) != ustr::npos) k = j + 1, ++hits;
                }
                if (hits != 1) {
                    error(hits ? "More than one match" : "No matching buffer");
                    return;
                }
            }
            showBuffer(k - 1, bang);
            return;
        }
        if (full == U"bnext" || full == U"bprevious" || full == U"bNext") {
            int m = (int)A.eds.size(), d = full == U"bnext" ? 1 : -1;
            int cnt = std::max(1, toInt(args, 1));
            showBuffer((((A.curEd + d * cnt) % m) + m) % m, bang);
            return;
        }
        if (full == U"bdelete") {
            int k = args.empty() ? A.curEd : toInt(args, 0) - 1;
            if (k < 0 || k >= (int)A.eds.size()) {
                error("Buffer does not exist");
                return;
            }
            if (A.eds[k]->doc->dirty && !bang) {
                msg = U("No write since last change for buffer ") + itou(k + 1) + U(" (add ! to override)");
                A.beep();
                return;
            }
            A.eds[k]->doc->dirty = false;
            A.closeDoc(k);
            syncWins();
            clampCmd();
            return;
        }
        if (full == U"syntax") {
            ustr a = trim(args);
            if (a == U"on" || a == U"enable") synMode = 1;
            else if (a == U"off" || a == U"clear") synMode = 0;
            else if (!a.empty()) {
                msg = U("Usage: :syntax on|off");
                A.beep();
                return;
            }
            A.setOpt("vi.syntax", synMode);
            int lang = synLangFor(D().path);
            say(U("syntax ") + (synMode ? U("on") : U("off")) +
                (lang != SL_NONE ? U(" (") + U(synLangName(lang)) + U(")") : U(" (no colouring for this file type)")));
            return;
        }
        // ---- 1.7: compile / quickfix (vim's :make, :cn ...), RetroWrite :run
        if (full == U"make" || full == U"run") {
            if (D().path.empty()) {
                error("No current filename");
                return;
            }
            if (A.run.running) {
                error("A command is still running (^C stops it)");
                return;
            }
            bool runIt = full == U"run";
            if (!A.runBuild(E(), runIt ? App::RUN_BUILDRUN : App::RUN_COMPILE)) {
                ustr n = A.notice;
                A.notice.clear();
                msg = n;
                A.beep();
                return;
            }
            runWatch = true;
            runJump = !runIt && !bang;
            runLabel = full;
            say(U(":") + full + U(": ") + fromW(A.run.cmd) + U("  (^C stops)"));
            return;
        }
        if (full == U"cnext" || full == U"cNext" || full == U"cprevious") {
            int dir = full == U"cnext" ? 1 : -1;
            int cnt = std::max(1, toInt(args, 1)), k = -1;
            for (int i = 0; i < cnt; ++i) {
                int r = A.runNext(dir);
                if (r < 0) break;
                k = r;
            }
            if (k < 0) {
                error(A.run.msgs.empty() ? "No Errors" : "No more items");
                A.notice.clear();
                return;
            }
            quickfixSay(k);
            return;
        }
        if (full == U"cc" || full == U"cfirst" || full == U"crewind" || full == U"clast") {
            int k = -1;
            if (full == U"cc") k = args.empty() ? std::max(0, A.run.cur) : toInt(args, 0) - 1;
            else
                for (int i = 0; i < (int)A.run.msgs.size(); ++i)
                    if (!A.run.msgs[i].file.empty() && (k < 0 || full == U"clast")) k = i;
            if (A.run.msgs.empty()) {
                error("No Errors");
                return;
            }
            if (k < 0 || k >= (int)A.run.msgs.size() || !A.runGoto(k)) {
                ustr n = A.notice;
                A.notice.clear();
                if (!n.empty()) msg = n, A.beep();
                else error("No such error");
                return;
            }
            quickfixSay(k);
            return;
        }
        if (full == U"clist") {
            if (A.run.msgs.empty() && !bang) {
                error("No Errors");
                return;
            }
            if (bang)
                for (const ustr& l : A.run.output) out.push_back(l);
            else
                for (int i = 0; i < (int)A.run.msgs.size(); ++i) {
                    const App::RunMsg& m = A.run.msgs[i];
                    if (m.file.empty()) continue;
                    ustr n = itou(i + 1);
                    while (n.size() < 3) n = U(" ") + n;
                    ustr line = n + U(" ") + fromW(fileNameOf(m.file)) + U(":") + itou(m.line);
                    if (m.col > 0) line += U(" col ") + itou(m.col);
                    line += U(": ") + qfText(m);
                    if (i == A.run.cur) line = U(">") + line.substr(1);
                    out.push_back(line);
                }
            if (out.empty()) out.push_back(U("No Errors"));
            if (out.size() == 1) out.push_back(U(""));
            showOut();
            return;
        }
        // ---- 1.7: revisions, comments, compare
        if (full == U"track") {
            ustr a = trim(args);
            bool on = a == U"on" ? true : a == U"off" ? false : !E().tracking();
            if (!a.empty() && a != U"on" && a != U"off") {
                msg = U("Usage: :track [on|off]");
                A.beep();
                return;
            }
            E().setTracking(on);
            say(on ? U("Track changes on: insertions and deletions are marked") : U("Track changes off"));
            return;
        }
        if (full == U"changes") {
            std::vector<RevRun> runs;
            Pos from{0, 0};
            RevRun r;
            while (runs.size() < 100000 && nextRevRun(D(), from, 1, r)) {
                if (!runs.empty() && !(runs.back().a < r.a)) break;
                runs.push_back(r);
                if (!(from < r.b)) break;
                from = r.b;
            }
            if (runs.empty()) {
                say(U("No changes"));
                return;
            }
            if (!args.empty()) {
                int k = toInt(args, 0);
                if (k < 1 || k > (int)runs.size()) {
                    error("No such change");
                    return;
                }
                setCtx(C());
                C() = D().clamp(runs[k - 1].a);
                clampCmd();
                rememberCol();
                say(U("change ") + itou(k) + U(" of ") + itou((int)runs.size()) + U(" (:accept / :reject)"));
                return;
            }
            out.push_back(U("change line  kind      text"));
            for (int i = 0; i < (int)runs.size(); ++i) {
                ustr n = itou(i + 1), ln = itou(runs[i].a.p + 1);
                while (n.size() < 6) n = U(" ") + n;
                while (ln.size() < 5) ln = U(" ") + ln;
                ustr t = D().text(runs[i].a, runs[i].b);
                for (auto& ch : t)
                    if (ch < 32 || isSpecialChar(ch)) ch = U' ';
                if ((int)t.size() > W - 28) t = t.substr(0, std::max(0, W - 31)) + U("...");
                ustr kind = (runs[i].kind & A_INS) && (runs[i].kind & A_DEL) ? U("ins+del  ")
                            : (runs[i].kind & A_DEL) ? U("deleted  ") : U("inserted ");
                out.push_back(n + U(" ") + ln + U("  ") + kind + U(" ") + t);
            }
            showOut();
            return;
        }
        if (full == U"accept" || full == U"reject") {
            bool acc = full == U"accept";
            snapAll();
            int k = acc ? E().acceptRevisions(bang) : E().rejectRevisions(bang);
            E().endSel();
            clampCmd();
            if (!k) {
                error(bang ? "No changes" : "No change at the cursor (:changes lists them)");
                return;
            }
            say(itou(k) + (k == 1 ? U(" change ") : U(" changes ")) + (acc ? U("accepted") : U("rejected")));
            return;
        }
        if (full == U"compare") {
            ustr nmx = expandName(args);
            if (nmx.empty()) {
                error("Usage: :compare file (the older version)");
                return;
            }
            std::wstring path = A.fullPath(toW(nmx));
            Document older;
            std::wstring err;
            if (!loadDocument(path, older, err)) {
                msg = quoteName(path) + U(": ") + fromW(err);
                A.beep();
                return;
            }
            std::shared_ptr<Document> newer = E().doc;
            Document res;
            if (!compareDocuments(older, *newer, res)) {
                say(U("No differences: the buffer matches ") + quoteName(path));
                return;
            }
            Editor* ne = A.newDoc();
            if (!ne) return;
            ne->doc->takeContent(std::move(res));
            ne->doc->dirty = true;
            ne->moveTo(Pos{0, 0}, false);
            syncWins();
            say(U("[Compare] ") + itou(ne->revisionCount()) + U(" changes against ") + quoteName(path) +
                U(" (:changes, :accept, :reject)"));
            return;
        }
        if (full == U"comment") {
            Editor& e = E();
            int id = e.commentAt();
            if (bang) {
                if (id <= 0) {
                    error("No comment at the cursor");
                    return;
                }
                e.deleteComment(id);
                clampCmd();
                say(U("Comment deleted"));
                return;
            }
            if (args.empty()) {
                auto it = id > 0 ? D().comments.find(id) : D().comments.end();
                if (it == D().comments.end()) {
                    say(U("No comment at the cursor (:comment text adds one)"));
                    return;
                }
                ustr t;
                for (size_t k = 0; k < it->second.text.size(); ++k) t += (k ? U(" ") : U("")) + chars(it->second.text[k].t);
                say(U("[") + it->second.author + U("] ") + t);
                return;
            }
            if (id > 0) e.setCommentText(id, textFrag(args));
            else e.insertComment(textFrag(args), fromW(A.set.userName));
            clampCmd();
            say(id > 0 ? U("Comment changed") : U("Comment added"));
            return;
        }
        // ---- 1.7: document extras
        if (full == U"outline") {
            A.openOutline(E());
            return;
        }
        if (full == U"merge") {
            A.openMerge(E());
            return;
        }
        if (full == U"header" || full == U"footer") {
            bool foot = full == U"footer";
            const std::vector<Para>& cur = foot ? D().set.footer : D().set.header;
            if (bang) {
                E().setHeader(foot, Frag());
                say(full + U(" removed"));
                return;
            }
            if (args.empty()) {
                ustr t;
                for (size_t k = 0; k < cur.size(); ++k) {
                    if (k) t += U" | ";
                    for (const Ch& c : cur[k].t) t += c.c == FIELD_PAGE ? U'%' : c.c == FIELD_PAGES ? U'#' : c.c;
                }
                say(cur.empty() ? U("No ") + full + U(" (:") + full + U(" text, % = page number)") : full + U(": ") + t);
                return;
            }
            Frag f(1);
            for (size_t i = 0; i < args.size(); ++i) {
                char32_t c = args[i];
                if (c == U'\\' && i + 1 < args.size() && args[i + 1] == U'%') {
                    f[0].t.push_back(Ch{U'%', 0});
                    ++i;
                } else f[0].t.push_back(Ch{c == U'%' ? FIELD_PAGE : c, 0});
            }
            E().setHeader(foot, f);
            say(full + U(" set (printed in the ") + (foot ? U("bottom") : U("top")) + U(" margin)"));
            return;
        }
        if (full == U"pagenum") {
            static const char* names[] = {"none", "tl", "tc", "tr", "top", "bl", "bc", "br", "bottom"};
            DocSettings& ds = D().set;
            std::vector<ustr> toks, raw;  // lower case / as typed
            ustr cur;
            for (char32_t c : args + U(" ")) {
                if (isBlank(c)) {
                    if (!cur.empty()) raw.push_back(cur);
                    cur.clear();
                } else cur += c;
            }
            for (const ustr& t : raw) {
                ustr l;
                for (char32_t c : t) l += lowerC(c);
                toks.push_back(l);
            }
            if (toks.empty()) {
                const char* f[] = {"1", "i", "I"};
                say(U("pagenum ") + U(names[std::clamp((int)ds.pageNumPos, 0, 8)]) + U(" start ") + itou(ds.pageNumStart) +
                    U(" format ") + U(f[std::clamp((int)ds.pageNumFmt, 0, 2)]) +
                    U("   (tl tc tr bl bc br, top/bottom alternate, none)"));
                return;
            }
            int pos = -1;
            for (int k = 0; k < 9; ++k)
                if (toks[0] == U(names[k])) pos = k;
            if (toks[0] == U"off") pos = 0;
            if (pos < 0 && toks[0].size() == 1 && isDigit(toks[0][0])) pos = toks[0][0] - U'0';
            if (pos < 0 || pos > 8) {
                msg = U("Usage: :pagenum tl|tc|tr|bl|bc|br|top|bottom|none [start] [arabic|i|I]");
                A.beep();
                return;
            }
            int start = ds.pageNumStart, fmt = ds.pageNumFmt;
            for (size_t k = 1; k < toks.size(); ++k) {
                if (raw[k] == U"I" || raw[k] == U"ROMAN") fmt = 2;
                else if (toks[k] == U"i" || toks[k] == U"roman") fmt = 1;
                else if (toks[k] == U"arabic") fmt = 0;
                else if (toInt(toks[k], -1) > 0) start = toInt(toks[k], 1);
                else {
                    msg = U("Bad page number setting: ") + raw[k];
                    A.beep();
                    return;
                }
            }
            E().setPageNumbers(pos, start, fmt);
            say(pos ? U("Page numbers ") + U(names[pos]) + U(", starting at ") + itou(start) : U("No page numbers"));
            return;
        }
        if (full == U"wc" || full == U"wordcount") {
            if (bang) {
                A.openWordCount();
                return;
            }
            App::WordStats st = A.wordStats(E());
            ustr m = itou(st.words) + U(" words, ") + itou(st.chars) + U(" characters (") + itou(st.charsNoSpace) +
                     U(" without spaces), ") + itou(st.paras) + U(" paragraphs, ") + itou(st.pages) +
                     (st.pages == 1 ? U(" page") : U(" pages"));
            if (D().wordGoal > 0) m += U("; goal ") + itou(D().wordGoal);
            say(m);
            return;
        }
        // ---- abbreviations (expanded in insert mode after a word)
        if (full == U"abbreviate") {
            if (args.empty()) {
                for (auto& kv : abbrevs) out.push_back(kv.first + ustr(std::max<size_t>(1, 12 - std::min<size_t>(12, kv.first.size())), U' ') + kv.second);
                if (out.empty()) {
                    say(U("No abbreviations"));
                    return;
                }
                if (out.size() == 1) out.push_back(U(""));
                showOut();
                return;
            }
            size_t sp = 0;
            while (sp < args.size() && !isBlank(args[sp])) ++sp;
            ustr lhs = args.substr(0, sp), rhs = trim(args.substr(sp));
            bool ok = !lhs.empty();
            for (char32_t c : lhs)
                if (!isWordC(c)) ok = false;
            if (!ok || rhs.empty()) {
                error(ok ? "Usage: :ab lhs rhs" : "Abbreviations must be made of letters and digits");
                return;
            }
            abbrevs[lhs] = rhs;
            return;
        }
        if (full == U"unabbreviate") {
            if (!abbrevs.erase(trim(args))) {
                msg = U("\"") + trim(args) + U("\" is not an abbreviation");
                A.beep();
            }
            return;
        }
        if (full == U"nohlsearch") return;
        if (full == U"z") return;
        msg = U("The ") + full + U(" command is not supported by this vi");
        A.beep();
    }

    ustr printLine(int p, bool num, bool list) {
        ustr r;
        if (num) {
            ustr k = itou(p + 1);
            while (k.size() < 6) k = U(" ") + k;
            r = k + U("  ");
        }
        for (const Ch& c : L(p)) {
            char32_t x = c.c;
            if (x == U'\t' && !list) r += x;
            else if (x < 32) r += U("^") + ustr(1, x + 64);
            else if (x == 127) r += U("^?");
            else r += x;
        }
        if (list) r += U"$";
        // expand tabs for display
        ustr o;
        for (char32_t x : r) {
            if (x == U'\t') {
                int k = ts() - (int)o.size() % ts();
                o.append(k, U' ');
            } else o += x;
        }
        return o;
    }

    ustr bangExpand(const ustr& s) {
        ustr r;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == U'\\' && i + 1 < s.size() && (s[i + 1] == U'!' || s[i + 1] == U'%' || s[i + 1] == U'#')) {
                r += s[++i];
            } else if (s[i] == U'!') r += lastBang;
            else if (s[i] == U'%') r += fromW(D().path);
            else if (s[i] == U'#') r += fromW(altPath);
            else r += s[i];
        }
        r = trim(r);
        if (!r.empty()) lastBang = r;
        return r;
    }

    // --- :s
    // parses /pat/rep/flags [count]; empty spec = repeat the last one (with flags in `flagsOnly`)
    void substitute(int a1, int a2, const ustr& spec, const ustr& flagsOnly) {
        ustr pat, rep, flags;
        bool reuse = spec.empty() || isBlank(spec[0]) || (spec[0] < 0x80 && iswalnum((wint_t)spec[0]));
        if (reuse) {
            if (lastPat.empty()) {
                error("No previous substitute to repeat");
                return;
            }
            pat = lastPat;
            rep = lastRepl;
            flags = spec.empty() ? flagsOnly : spec;
        } else {
            char32_t d = spec[0];
            size_t i = 1;
            for (; i < spec.size() && spec[i] != d; ++i) {
                if (spec[i] == U'\\' && i + 1 < spec.size()) {
                    if (spec[i + 1] != d) pat += spec[i];
                    ++i;
                }
                pat += spec[i];
            }
            if (i < spec.size()) ++i;
            for (; i < spec.size() && spec[i] != d; ++i) {
                if (spec[i] == U'\\' && i + 1 < spec.size()) {
                    if (spec[i + 1] != d) rep += spec[i];
                    ++i;
                }
                rep += spec[i];
            }
            if (i < spec.size()) ++i;
            flags = spec.substr(std::min(i, spec.size()));
            if (pat.empty()) pat = lastPat;
            if (pat.empty()) {
                error("No previous regular expression");
                return;
            }
            if (ov[O_MAGIC]) {  // ~ in the replacement is the previous replacement
                ustr r2;
                for (size_t k = 0; k < rep.size(); ++k) {
                    if (rep[k] == U'\\' && k + 1 < rep.size()) {
                        r2 += rep[k];
                        r2 += rep[++k];
                    } else if (rep[k] == U'~') r2 += lastRepl;
                    else r2 += rep[k];
                }
                rep = r2;
            }
            lastRepl = rep;
        }
        bool g = false;
        ustr f = trim(flags);
        size_t j = 0;
        for (; j < f.size(); ++j) {
            if (f[j] == U'g') g = true;
            else if (f[j] == U'c') {
                error("The c (confirm) flag is not supported");
                return;
            } else if (f[j] == U'&') g = g || lastSubG;
            else break;
        }
        ustr rest = trim(f.substr(j));
        if (!rest.empty() && isDigit(rest[0])) {
            int k = toInt(rest, 1);
            a1 = a2;
            a2 = std::min(nl() - 1, a1 + k - 1);
        }
        lastPat = pat;
        lastSubG = g;
        Regex re;
        if (!compileRe(pat, re)) return;
        int s, e;
        int first = -1;
        for (int p = a1; p <= a2; ++p) {
            const auto& t = L(p);
            if (re.search(t.data(), (int)t.size(), 0, s, e)) {
                first = p;
                break;
            }
        }
        if (first < 0) {
            if (!inGlobal) error("Substitute pattern match failed");
            return;
        }
        snap(first, a2);
        long long nsubs = 0;
        int nlines = 0, lastLine = first;
        for (int p = first; p <= a2; ++p) {
            std::vector<Ch>& t = L(p);
            int L0 = (int)t.size();
            int pos = 0;
            bool changed = false;
            std::vector<Ch> outv;
            while (pos <= L0 && re.search(t.data(), L0, pos, s, e)) {
                outv.insert(outv.end(), t.begin() + pos, t.begin() + s);
                expandRepl(rep, re, t, outv);
                changed = true;
                ++nsubs;
                if (e == s) {
                    if (s < L0) outv.push_back(t[s]);
                    pos = s + 1;
                } else pos = e;
                if (!g) break;
            }
            if (changed) {
                if (pos < L0) outv.insert(outv.end(), t.begin() + pos, t.end());
                t.swap(outv);
                ++nlines;
                lastLine = p;
            }
        }
        D().touchParas(first, a2);
        clampEditor();
        C() = fnbPos(lastLine);
        rememberCol();
        if (!inGlobal && nlines >= ov[O_REPORT] && ov[O_REPORT] > 0)
            say(itou(nsubs) + U(" substitution") + (nsubs == 1 ? U("") : U("s")) + U(" on ") + itou(nlines) +
                U(" lines"));
    }
    void expandRepl(const ustr& rep, Regex& re, const std::vector<Ch>& t, std::vector<Ch>& outv) {
        int caseOne = 0, caseAll = 0;  // 1 upper, 2 lower
        auto put = [&](char32_t c, uint8_t a) {
            if (caseOne) {
                c = caseOne == 1 ? upperC(c) : lowerC(c);
                caseOne = 0;
            } else if (caseAll) c = caseAll == 1 ? upperC(c) : lowerC(c);
            outv.push_back(Ch{c, a});
        };
        auto group = [&](int g) {
            if (g > re.ngroups && g != 0) return;
            int s = re.gs[g], e = re.ge[g];
            if (s < 0 || e < s) return;
            for (int k = s; k < e; ++k) put(t[k].c, (uint8_t)t[k].a);
        };
        for (size_t i = 0; i < rep.size(); ++i) {
            char32_t c = rep[i];
            if (c == U'\\' && i + 1 < rep.size()) {
                char32_t d = rep[++i];
                if (isDigit(d)) group(d - U'0');
                else if (d == U'u') caseOne = 1;
                else if (d == U'l') caseOne = 2;
                else if (d == U'U') caseAll = 1;
                else if (d == U'L') caseAll = 2;
                else if (d == U'E' || d == U'e') caseAll = 0;
                else if (d == U't') put(U'\t', 0);
                else put(d, 0);
            } else if (c == U'&' && ov[O_MAGIC]) group(0);
            else put(c, 0);
        }
    }

    // --- :g
    void global(int a1, int a2, const ustr& args, bool invert) {
        if (args.empty()) {
            error("Global needs a pattern");
            return;
        }
        char32_t d = args[0];
        ustr pat;
        size_t i = 1;
        for (; i < args.size() && args[i] != d; ++i) {
            if (args[i] == U'\\' && i + 1 < args.size()) {
                if (args[i + 1] != d) pat += args[i];
                ++i;
            }
            pat += args[i];
        }
        if (i < args.size()) ++i;
        ustr cmd = trim(args.substr(std::min(i, args.size())));
        if (cmd.empty()) cmd = U"p";
        if (pat.empty()) pat = lastPat;
        if (pat.empty()) {
            error("No previous regular expression");
            return;
        }
        lastPat = pat;
        Regex re;
        if (!compileRe(pat, re)) return;
        std::vector<int> hit;
        int s, e;
        for (int p = a1; p <= a2; ++p) {
            const auto& t = L(p);
            if (re.search(t.data(), (int)t.size(), 0, s, e) != invert) hit.push_back(p);
        }
        if (hit.empty()) {
            error(invert ? "No lines outside the pattern" : "No match");
            return;
        }
        int before = nl();
        if (cmd == U"d" || cmd == U"delete") {  // fast path for big files
            snapAll();
            std::vector<Para>& P = D().paras;
            std::vector<Para> keep;
            keep.reserve(P.size() - hit.size());
            size_t h = 0;
            for (int p = 0; p < (int)P.size(); ++p) {
                if (h < hit.size() && hit[h] == p) {
                    ++h;
                    continue;
                }
                keep.push_back(std::move(P[p]));
            }
            if (keep.empty()) keep.emplace_back();
            P.swap(keep);
            D().touch();
            clampEditor();
            C() = fnbPos(std::min(hit[0], nl() - 1));
            lineDelta(before, nullptr, " fewer lines");
            return;
        }
        bool printing = cmd == U"p" || cmd == U"print" || cmd == U"nu" || cmd == U"number" || cmd == U"#" ||
                        cmd == U"l" || cmd == U"list";
        if (printing) {
            bool num = cmd == U"nu" || cmd == U"number" || cmd == U"#";
            for (int p : hit) {
                if (out.size() >= 100000) break;
                out.push_back(printLine(p, num, cmd == U"l" || cmd == U"list"));
            }
            C() = fnbPos(hit.back());
            showOut();
            return;
        }
        snapAll();
        noSnap = true;
        inGlobal = true;
        int off = 0;
        for (int p : hit) {
            int line = p + off;
            if (line < 0 || line >= nl()) break;
            C() = Pos{line, 0};
            int nb = nl();
            ex(cmd);
            off += nl() - nb;
            if (mode != CMD) break;
        }
        noSnap = false;
        inGlobal = false;
        clampEditor();
        clampCmd();
        lineDelta(before, " more lines", " fewer lines");
    }

    // --- filters (!motion cmd, :range!cmd, :r !cmd)
    bool runFilter(const ustr& cmd, const ustr& input, ustr& output) {
#ifdef _WIN32
        wchar_t tmpDir[MAX_PATH], tmpIn[MAX_PATH];
        GetTempPathW(MAX_PATH, tmpDir);
        GetTempFileNameW(tmpDir, L"rwv", 0, tmpIn);
        std::string in = toUtf8(input);
        writeFileBytes(tmpIn, in);
        SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
        HANDLE rd, wr;
        if (!CreatePipe(&rd, &wr, &sa, 0)) {
            error("Cannot create a pipe");
            return false;
        }
        SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        HANDLE hin = CreateFileW(tmpIn, GENERIC_READ, FILE_SHARE_READ, &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW si = {sizeof si};
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = hin;
        si.hStdOutput = wr;
        si.hStdError = wr;
        PROCESS_INFORMATION pi;
        std::wstring line = L"cmd.exe /c " + toW(cmd);
        std::vector<wchar_t> buf(line.begin(), line.end());
        buf.push_back(0);
        std::wstring dir = A.cwd();
        BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(),
                                 &si, &pi);
        CloseHandle(wr);
        if (hin != INVALID_HANDLE_VALUE) CloseHandle(hin);
        std::string raw;
        if (ok) {
            char b[4096];
            DWORD got;
            while (ReadFile(rd, b, sizeof b, &got, nullptr) && got) raw.append(b, got);
            WaitForSingleObject(pi.hProcess, 30000);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
        CloseHandle(rd);
        DeleteFileW(tmpIn);
        if (!ok) {
            msg = cmd + U(": cannot run the command");
            A.beep();
            return false;
        }
        bool valid = true;
        output = fromUtf8(raw, &valid);
        if (!valid) output = fromCodepage(raw, 437);
        ustr o;
        for (size_t i = 0; i < output.size(); ++i)
            if (output[i] != U'\r') o += output[i];
        output = o;
        return true;
#else
        (void)cmd;
        output = input;
        return true;
#endif
    }
    void filterLines(int a, int b, const ustr& cmd) {
        ustr in;
        for (int p = a; p <= b; ++p) in += chars(L(p)) + U("\n");
        ustr outp;
        if (!runFilter(cmd, in, outp)) return;
        if (!outp.empty() && outp.back() == U'\n') outp.pop_back();
        int before = nl();
        snap(a, b);
        Frag f = textFrag(outp);
        deleteLines(a, b);
        bool wasEmptyDoc = nl() == 1 && len(0) == 0 && a == 0 && b + 1 >= before;
        if (wasEmptyDoc) {
            ins(Pos{0, 0}, f);
        } else insertLinesAfter(a - 1, f);
        C() = fnbPos(a);
        lineDelta(before, " more lines", " fewer lines");
        if (msg.empty()) say(U("!") + cmd);
    }

    // --- :set
    int findOpt(const ustr& nm) {
        std::string n = toUtf8(nm);
        for (int i = 0; i < O_COUNT; ++i)
            if (n == kOpts[i].name || n == kOpts[i].abbr) return i;
        return -1;
    }
    ustr optStr(int i) {
        if (kOpts[i].num) return U(kOpts[i].name) + U("=") + itou(ov[i]);
        return (ov[i] ? U("") : U("no")) + U(kOpts[i].name);
    }
    ustr ffName() {
        Eol e = D().eol;
        return e == EOL_LF ? U("unix") : e == EOL_CR ? U("mac") : U("dos");
    }
    ustr fencName() { return U(encName(D().textEnc, D().bom)); }
    bool setFF(const ustr& v) {
        Document& d = D();
        if (v == U"unix") d.eol = EOL_LF;
        else if (v == U"dos") d.eol = EOL_CRLF;
        else if (v == U"mac") d.eol = EOL_CR;
        else return false;
        d.mixedEol = false;
        d.dirty = true;
        return true;
    }
    bool setFenc(const ustr& v0) {
        ustr v;
        for (char32_t c : v0) v += lowerC(c);
        Document& d = D();
        if (v == U"utf-8" || v == U"utf8") d.textEnc = ENC_UTF8, d.bom = false;
        else if (v == U"utf-8-bom" || v == U"utf8-bom") d.textEnc = ENC_UTF8, d.bom = true;
        else if (v == U"latin1" || v == U"cp1252" || v == U"ansi" || v == U"windows-1252") d.textEnc = ENC_CP1252, d.bom = false;
        else if (v == U"cp437" || v == U"oem" || v == U"ibm437") d.textEnc = ENC_CP437, d.bom = false;
        else if (v == U"utf-16le" || v == U"utf-16" || v == U"ucs-2le" || v == U"unicode") d.textEnc = ENC_UTF16LE, d.bom = true;
        else if (v == U"utf-16be" || v == U"ucs-2be") d.textEnc = ENC_UTF16BE, d.bom = true;
        else return false;
        d.dirty = true;
        return true;
    }
    // RetroWrite settings under vim option names: spell (as you type), backup (name.BAK), swapfile (timed backup)
    static int extraOpt(const ustr& nm) {
        if (nm == U"spell") return 0;
        if (nm == U"backup" || nm == U"bk") return 1;
        if (nm == U"swapfile" || nm == U"swf") return 2;
        return -1;
    }
    bool extraVal(int k) const { return k == 0 ? A.set.liveSpell : k == 1 ? A.set.keepBak : A.set.backupMinutes > 0; }
    void setExtraVal(int k, bool v) {
        if (k == 0) A.set.liveSpell = v;
        else if (k == 1) A.set.keepBak = v;
        else A.set.backupMinutes = v ? (A.set.backupMinutes > 0 ? A.set.backupMinutes : 10) : 0;
        A.saveSettings();
    }
    ustr extraStr(int k) const {
        static const char* nm[] = {"spell", "backup", "swapfile"};
        return (extraVal(k) ? U("") : U("no")) + U(nm[k]);
    }
    void setCmd(const ustr& args) {
        std::vector<ustr> toks;
        ustr cur;
        for (char32_t c : args) {
            if (isBlank(c)) {
                if (!cur.empty()) toks.push_back(cur);
                cur.clear();
            } else cur += c;
        }
        if (!cur.empty()) toks.push_back(cur);
        if (toks.empty() || toks[0] == U"all") {
            bool all = !toks.empty();
            std::vector<ustr> items;
            for (int i = 0; i < O_COUNT; ++i)
                if (all || ov[i] != kOpts[i].def) items.push_back(optStr(i));
            for (int k = 0; k < 3; ++k)
                if (all || extraVal(k) != (k == 2)) items.push_back(extraStr(k));
            if (all || D().eol != EOL_CRLF) items.push_back(U("fileformat=") + ffName());
            if (all || D().textEnc != ENC_UTF8) items.push_back(U("fileencoding=") + fencName());
            if (items.empty()) {
                say(U(""));
                return;
            }
            // columns, like vi's :set all
            size_t wmax = 0;
            for (auto& it : items) wmax = std::max(wmax, it.size());
            int colw = (int)wmax + 2;
            int ncol = std::max(1, W / colw);
            int nrow = ((int)items.size() + ncol - 1) / ncol;
            if (!all && nrow == 1) {
                ustr r;
                for (auto& it : items) r += it + U("  ");
                say(trim(r));
                return;
            }
            for (int r = 0; r < nrow; ++r) {
                ustr line;
                for (int c = 0; c < ncol; ++c) {
                    int k = c * nrow + r;
                    if (k >= (int)items.size()) break;
                    ustr it = items[k];
                    while ((int)it.size() < colw) it += U' ';
                    line += it;
                }
                out.push_back(line);
            }
            showOut();
            return;
        }
        ustr shown;
        for (ustr t : toks) {
            bool query = !t.empty() && t.back() == U'?';
            if (query) t.pop_back();
            ustr val;
            bool hasVal = false;
            size_t eq = t.find(U'=');
            if (eq != ustr::npos) {
                val = t.substr(eq + 1);
                t = t.substr(0, eq);
                hasVal = true;
            }
            if (t == U"ff" || t == U"fileformat") {
                if (hasVal && !setFF(val)) {
                    msg = U("fileformat must be unix, dos or mac");
                    A.beep();
                    return;
                }
                if (!hasVal) shown += U("fileformat=") + ffName() + U(" ");
                continue;
            }
            if (t == U"fenc" || t == U"fileencoding") {
                if (hasVal && !setFenc(val)) {
                    msg = U("fileencoding must be utf-8, utf-8-bom, latin1, cp437, utf-16le or utf-16be");
                    A.beep();
                    return;
                }
                if (!hasVal) shown += U("fileencoding=") + fencName() + U(" ");
                continue;
            }
            {
                ustr base = t;
                bool no2 = false, inv2 = false;
                if (extraOpt(base) < 0 && base.size() > 2 && base.substr(0, 2) == U"no") base = base.substr(2), no2 = true;
                if (extraOpt(base) < 0 && base.size() > 3 && base.substr(0, 3) == U"inv") base = base.substr(3), inv2 = true;
                int x = extraOpt(base);
                if (x >= 0) {
                    if (hasVal) {
                        msg = U("Option ") + base + U(" is not numeric");
                        A.beep();
                        return;
                    }
                    if (query) shown += extraStr(x) + U(" ");
                    else setExtraVal(x, inv2 ? !extraVal(x) : !no2);
                    continue;
                }
            }
            bool no = false, inv = false;
            int k = findOpt(t);
            if (k < 0 && t.size() > 2 && t.substr(0, 2) == U"no") {
                k = findOpt(t.substr(2));
                no = true;
            }
            if (k < 0 && t.size() > 3 && t.substr(0, 3) == U"inv") {
                k = findOpt(t.substr(3));
                inv = true;
            }
            if (k < 0 && !t.empty() && t.back() == U'!') {
                k = findOpt(t.substr(0, t.size() - 1));
                inv = true;
            }
            if (k < 0) {
                msg = t + U(": No such option - 'set all' gives all option values");
                A.beep();
                return;
            }
            if (query || (kOpts[k].num && !hasVal && !no)) {
                shown += optStr(k) + U(" ");
                continue;
            }
            if (kOpts[k].num) {
                if (no) {
                    msg = U("Option ") + U(kOpts[k].name) + U(" is not a toggle");
                    A.beep();
                    return;
                }
                int v = toInt(val, -1);
                if (v < 0 || (k == O_TS && (v < 1 || v > 32)) || (k == O_SW && v < 1)) {
                    msg = U("Bad value for ") + U(kOpts[k].name);
                    A.beep();
                    return;
                }
                setOptV(k, v);
            } else {
                if (hasVal) {
                    msg = U("Option ") + U(kOpts[k].name) + U(" is not numeric");
                    A.beep();
                    return;
                }
                setOptV(k, inv ? !ov[k] : !no);
            }
        }
        if (!shown.empty()) say(trim(shown));
    }

    // --- extras
    void spellCmd(const ustr& args0) {
        ustr args = trim(args0);
        if (!spellAvailable()) {
            error("The spelling checker is not available");
            return;
        }
        if (args == U"add" || args == U"ignore") {
            if (!spellValid) {
                error("No misspelled word yet (use :spell)");
                return;
            }
            if (args == U"add") spellAdd(spellWord);
            else spellIgnore(spellWord);
            say(U("\"") + spellWord + (args == U"add" ? U("\" added to the dictionary") : U("\" ignored")));
            spellValid = false;
            return;
        }
        if (!args.empty() && isDigit(args[0])) {
            int k = toInt(args, 0);
            if (!spellValid || k < 1 || k > (int)spellSugg.size()) {
                error("No such suggestion");
                return;
            }
            if (spellA.p >= nl() || spellB.o > len(spellA.p) || D().text(spellA, spellB) != spellWord) {
                error("The word has changed; use :spell again");
                return;
            }
            snap(spellA.p, spellA.p);
            era(spellA, spellB);
            Pos e = D().insert(spellA, textFrag(spellSugg[k - 1]), false);
            C() = e;
            spellValid = false;
        }
        Pos a, b;
        ustr w;
        std::vector<ustr> sugg;
        Pos from = C();
        if (mode != INS && from.o < len(from.p)) ++from.o;
        if (!nextMisspelling(from, a, b, w, sugg)) {
            spellValid = false;
            say(U("No more misspelled words"));
            clampCmd();
            return;
        }
        setCtx(C());
        C() = a;
        clampCmd();
        rememberCol();
        spellValid = true;
        spellA = a;
        spellB = b;
        spellWord = w;
        spellSugg = sugg;
        ustr m = U("\"") + w + U("\" misspelled");
        if (sugg.empty()) m += U(" (no suggestions)");
        else {
            m += U(":");
            for (size_t k = 0; k < sugg.size(); ++k) m += U(" ") + itou((long long)k + 1) + U(" ") + sugg[k];
        }
        m += U("  (:spell n, add, ignore)");
        say(m);
    }
    void thesCmd(const ustr& args) {
        if (!thesAvailable()) {
            error("The thesaurus is not available");
            return;
        }
        Pos a, b;
        ustr head;
        std::vector<ustr> words, lines;
        E().selOn = false;
        if (!synonyms(a, b, head, words, &lines)) {
            error("No synonyms for the word under the cursor");
            return;
        }
        ustr t = trim(args);
        if (!t.empty() && isDigit(t[0])) {
            int k = toInt(t, 0);
            if (k < 1 || k > (int)words.size()) {
                error("No such synonym");
                return;
            }
            ustr orig = D().text(a, b), w = words[k - 1];
            bool allUp = orig.size() > 1, firstUp = !orig.empty() && isUpperC(orig[0]);
            for (char32_t c : orig)
                if (c < 0x10000 && iswalpha((wint_t)c) && !isUpperC(c)) allUp = false;
            if (allUp) for (auto& c : w) c = upperC(c);
            else if (firstUp && !w.empty()) w[0] = upperC(w[0]);
            snap(a.p, a.p);
            era(a, b);
            D().insert(a, textFrag(w), false);
            C() = a;
            clampCmd();
            say(U("\"") + orig + U("\" -> \"") + w + U("\""));
            return;
        }
        out.push_back(U("Synonyms for \"") + head + U("\":"));
        for (auto& l : lines) out.push_back(U("  ") + l);
        ustr nums;
        for (size_t k = 0; k < words.size() && k < 60; ++k) {
            ustr item = itou((long long)k + 1) + U(" ") + words[k] + U("  ");
            if ((int)(nums.size() + item.size()) > W - 2) {
                out.push_back(nums);
                nums.clear();
            }
            nums += item;
        }
        if (!nums.empty()) out.push_back(nums);
        out.push_back(U("Use :thes n to replace the word"));
        showOut();
    }
    void encCmd(const ustr& args) {
        ustr a = trim(args);
        if (!a.empty()) {
            ustr t;
            std::vector<ustr> toks;
            for (char32_t c : a + U(" ")) {
                if (isBlank(c)) {
                    if (!t.empty()) toks.push_back(t);
                    t.clear();
                } else t += c;
            }
            for (auto& k : toks)
                if (!setFF(k) && !setFenc(k)) {
                    msg = k + U(": use unix, dos, mac, utf-8, utf-8-bom, latin1, cp437, utf-16le or utf-16be");
                    A.beep();
                    return;
                }
        }
        say(quoteName(D().path) + U(" ") + A.encLabel(E()) + U("  (fileformat=") + ffName() + U(", fileencoding=") +
            fencName() + U("; :set ff=unix|dos|mac  :set fenc=...)"));
    }
    void lookCmd(const ustr& args) {
        ustr a = trim(args);
        if (a.empty()) {
            for (int k = 0; k < TH_COUNT; ++k)
                out.push_back(itou(k + 1) + U("  ") + U(themeName(k)) + U(" (") + U(themeYear(k)) + U(")") +
                              (k == TH_VI ? U("  <- this one") : U("")));
            out.push_back(U("Use :look n or :look name to switch (Ctrl-Shift-L opens the picker)"));
            showOut();
            return;
        }
        int id = -1;
        if (isDigit(a[0])) id = toInt(a, 0) - 1;
        else {
            std::string want = toUtf8(a);
            for (auto& ch : want) ch = (char)tolower((unsigned char)ch);
            for (int k = 0; k < TH_COUNT && id < 0; ++k) {
                std::string nmk = themeName(k);
                for (auto& ch : nmk) ch = (char)tolower((unsigned char)ch);
                if (nmk.compare(0, want.size(), want) == 0 || nmk.find(want) != std::string::npos) id = k;
            }
        }
        if (id < 0 || id >= TH_COUNT) {
            error("No such look (:look lists them)");
            return;
        }
        if (id != TH_VI) pendingLook = id;
    }

    // ------------------------------------------------------------------ output pane
    void showOut() {
        if (out.empty()) return;
        if (out.size() == 1) {
            say(out[0]);
            out.clear();
            return;
        }
        outPos = 0;
    }
    void outKey(char32_t c) {
        size_t page = (size_t)std::max(1, H - 1);
        if (outPos + page < out.size() && c != ESC && c != U'q') {
            outPos += page;
            return;
        }
        out.clear();
        outPos = 0;
        msgClear();
        if (!afterOut.empty()) {
            msg = afterOut;
            afterOut.clear();
        }
        if (c == U':') startEx(U':');
    }

    // ------------------------------------------------------------------ key entry
    void noteSwitch() {
        Editor* e = &E();
        if (e != lastEd || e->doc->path != lastPath) {
            bool first = lastEd == nullptr;
            if (!lastPath.empty()) altPath = lastPath;
            if (lastEd != nullptr && e != lastEd) {
                // a document opened from outside (Explorer, drag and drop)
                if (msg.empty() && mode == CMD) say(fileInfo(true));
            }
            if (first && msg.empty()) say(fileInfo(true));
            lastEd = e;
            lastPath = e->doc->path;
            if (mode == INS && !first) mode = CMD;
            pending.clear();
            clampCmd();
        }
    }
    void key(char32_t c) {
        closeTries = 0;
        smOn = false;
        noteSwitch();
        if (!out.empty()) {
            outKey(c);
            return;
        }
        syncWins();
        if (mode == CMD && winPrefix) {
            winPrefix = false;
            winCmd(c);
        } else if (mode == CMD && pending.empty() && c == ctl('W')) {
            winPrefix = true;
            return;
        } else switch (mode) {
            case CMD: cmdKey(c); break;
            case INS: insKey(c); break;
            case EX: exKey(c); break;
        }
        syncWins();
        if (mode != INS) clampCmd();
        if (A.eds.empty()) return;
        noteSwitch();
        DocState& st = S();
        if (st.uLine != C().p) st.uLine = -1;  // U only works while you stay on the line
    }
    bool doPendingLook() {
        if (pendingLook < 0) return false;
        int id = pendingLook;
        pendingLook = -1;
        A.switchTheme(id);  // deletes this
        return true;
    }
    static char32_t keyCode(const Key& k) {
        if (k.alt && !k.ctrl) return 0;
        if (k.ctrl && !k.alt) {
            if (k.vk >= 'A' && k.vk <= 'Z') return (char32_t)(k.vk - 'A' + 1);
            if (k.vk == 0xDB) return ESC;          // ^[
            if (k.vk == '6' || k.vk == 0xDE) return 30;  // ^^
            if (k.vk == VK_RETURN) return CR;
            return 0;
        }
        switch (k.vk) {
            case VK_ESCAPE: return ESC;
            case VK_RETURN: return CR;
            case VK_BACK: return BS;
            case VK_TAB: return U'\t';
            case VK_UP: return K_UP;
            case VK_DOWN: return K_DOWN;
            case VK_LEFT: return K_LEFT;
            case VK_RIGHT: return K_RIGHT;
            case VK_PRIOR: return K_PGUP;
            case VK_NEXT: return K_PGDN;
            case VK_HOME: return K_HOME;
            case VK_END: return K_END;
            case VK_DELETE: return K_DEL;
            case VK_INSERT: return k.shift ? K_PASTE : K_INS;
            default: return 0;
        }
    }

public:
    void onKey(const Key& k) override {
        if (promptKey(k)) return;
        char32_t c = keyCode(k);
        if (!c) return;
        eatChar = false;
        key(c);
        doPendingLook();
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        key(c);
        doPendingLook();
    }
    void onWheel(int lines) override {
        if (mode != CMD || !out.empty()) return;
        noteSwitch();
        Editor& e = E();
        e.top = std::clamp(e.top + lines, 0, nl() - 1);
        if (C().p < e.top) moveToLine(e.top);
        int bl = bottomLine();
        if (C().p > bl) moveToLine(bl);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN || !out.empty() || mode == EX || y < 0 || y >= (int)rowMap.size()) return;
        noteSwitch();
        RowInfo r = rowMap[y];
        if (r.win < 0) return;
        if (r.win != act) {
            if (mode != CMD) return;
            syncWins();
            activateWin(r.win);
        }
        if (r.line < 0 || r.line >= nl()) return;
        int col = r.sub * tw + std::max(0, x - gut);
        if (mode == INS) {
            flushPending();
            insSnapped = false;
            insText.clear();
            insCount = 1;
        }
        int o = offsetAtCol(r.line, col);
        if (mode == INS && col >= colOf(r.line, len(r.line))) o = len(r.line);
        C() = Pos{r.line, o};
        if (mode == INS) {
            insLine = r.line;
            insStartO = 0;
        }
        clampCmd();
        rememberCol();
    }

    // ------------------------------------------------------------------ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        if (!A.eds.empty()) pollRun();
        takeNotice();
        if (A.eds.empty()) return;
        syncWins();
        noteSwitch();
        const uint8_t at = AT(LIGHTGRAY, BLACK);
        s.clear(at);
        gut = ov[O_NU] ? 8 : 0;
        tw = std::max(1, W - gut);
        int n = (int)wins.size();
        // too many windows for the screen (it shrank): keep the ones around the current one
        while (n > maxWins()) {
            int k = act == 0 ? n - 1 : 0;
            wins.erase(wins.begin() + k);
            if (k < act) --act;
            --n;
            prevWin = -1;
        }
        syncWins();
        rowMap.assign(H, RowInfo{-1, 0, -1});
        int avail = H - 1, y = 0, curRow = -1, curX = 0, actTh = th;
        for (int k = 0; k < n; ++k) {
            int hk = avail / n + (k < avail % n ? 1 : 0);
            int rows = std::max(1, n > 1 ? hk - 1 : hk);
            bool isAct = k == act;
            Mode saved = mode;
            if (!isAct) {
                drawEd = wins[k];
                mode = CMD;
            }
            th = rows;
            drawWin(s, y, k, isAct, at, curRow, curX);
            if (isAct) actTh = rows;
            if (n > 1) drawStatus(s, y + rows, *wins[k], isAct);
            mode = saved;
            drawEd = nullptr;
            y += hk;
        }
        th = actTh;
        Editor& e = E();
        Pos cur = C();
        // the '$' that marks the end of a cw change
        if (mode == INS && chgDollar && chgLeft > 0) {
            int o = cur.o + chgLeft - 1;
            int cc = colOf(cur.p, o);
            for (int r = 0; r < H; ++r)
                if (rowMap[r].win == act && rowMap[r].line == cur.p && rowMap[r].sub == cc / tw)
                    s.put(gut + cc % tw, r, U'$', at);
        }
        (void)e;
        // bottom line
        int yb = H - 1;
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, yb, at, at);
            return;
        }
        if (mode == EX) {
            ustr line = ustr(1, exKind) + exBuf;
            ustr shown;
            for (char32_t c : line) {
                if (c < 32 && c != U'\t') shown += U("^") + ustr(1, c + 64);
                else if (c == U'\t') shown += U' ';
                else shown += c;
            }
            int off = std::max(0, (int)shown.size() - (W - 1));
            s.text(0, yb, shown.substr(off), at, W);
            s.curX = (int)shown.size() - off;
            s.curY = yb;
            s.curOn = true;
            s.curBlock = false;
            return;
        }
        ustr right;
        if (ov[O_SMD]) {
            if (mode == INS) {
                switch (insKind) {
                    case U'a': right = U("APPEND MODE"); break;
                    case U'o': right = U("OPEN MODE"); break;
                    case U'c': right = U("CHANGE MODE"); break;
                    case U'R': right = U("REPLACE MODE"); break;
                    default: right = U("INPUT MODE"); break;
                }
            } else if (!pending.empty() && pending.back() == U'r') right = U("REPLACE 1 CHAR");
        }
        int rx = W;
        if (ov[O_RU] && n == 1) {  // with several windows the ruler is in each status line
            ustr ru = itou(cur.p + 1) + U(",") + itou(cursorCol(cur.p, cur.o) + 1);
            rx = W - 18;
            s.text(rx, yb, ru, at);
        }
        if (viRec && A.macroRecording()) right = U("recording @") + ustr(1, recReg);
        if (winPrefix) right = U("^W");
        if (!right.empty()) {
            int x = std::max(0, rx - (int)right.size() - 2);
            rx = x;
            s.text(x, yb, right, at);
        }
        ustr m = msg;
        for (auto& c : m)
            if (c < 32) c = U' ';
        s.text(0, yb, m, at, rx < W ? std::max(0, rx - 1) : W);
        if (!out.empty()) {
            drawOut(s, at);
            return;
        }
        if (smOn && std::chrono::steady_clock::now() < smUntil && smPos.p < nl()) {
            int cc = colOf(smPos.p, smPos.o);
            for (int r = 0; r < H; ++r)
                if (rowMap[r].win == act && rowMap[r].line == smPos.p && rowMap[r].sub == cc / tw) {
                    curRow = r;
                    curX = gut + cc % tw;
                }
        } else smOn = false;
        if (curRow >= 0 && curRow < H - 1) {
            s.curX = std::min(curX, W - 1);
            s.curY = curRow;
            s.curOn = true;
            s.curBlock = mode != INS;
        }
    }
    // vim's status line under each window when the screen is split
    void drawStatus(Screen& s, int y, Editor& e, bool current) {
        uint8_t a = current ? AT(BLACK, WHITE) : AT(BLACK, LIGHTGRAY);
        s.fill(0, y, W, 1, U' ', a);
        ustr name = e.doc->path.empty() ? U("[No Name]") : fromW(fileNameOf(e.doc->path));
        if (e.doc->dirty) name += U(" [+]");
        s.text(0, y, name, a, W);
        if (ov[O_RU]) {
            Editor* saved = drawEd;
            drawEd = &e;
            Pos c = D().clamp(e.cur);
            ustr ru = itou(c.p + 1) + U(",") + itou(colOf(c.p, c.o) + 1);
            drawEd = saved;
            int n = (int)e.doc->paras.size();
            ustr where = e.top == 0 ? U("Top") : U("") + itou((long long)e.top * 100 / std::max(1, n)) + U("%");
            s.text(std::max((int)name.size() + 2, W - 18), y, ru, a);
            s.text(W - 4, y, where, a);
        }
    }
    // one window's text in rows y0 .. y0+th-1 (th set by the caller)
    void drawWin(Screen& s, int y0, int k, bool isAct, uint8_t at, int& curRow, int& curX) {
        Editor& e = E();
        setLayout(e, false, 0, ts(), 0, false);
        if (!D().notes.empty()) e.ensureLayout();  // footnote numbers
        if (mode != INS) clampCmd();
        fixScroll();
        // syntax colours and the bracket pair for this window
        winLang = synMode ? synLangFor(e.doc->path) : SL_NONE;
        brkOn = ov[O_MATCHPAREN] && A.set.bracketMatch && mode != EX && matchBracket(*e.doc, e.cur, brkA, brkB);
        int n = nl();
        int row = 0;
        Pos cur = C();
        int p = e.top;
        // a line taller than the window: show the part with the cursor
        int skip = 0;
        if (cur.p == p) {
            int cr = cursorCol(cur.p, cur.o) / tw;
            if (cr >= th) skip = cr - th + 1;
        }
        for (; row < th; ++p) {
            if (p >= n) {
                s.put(0, y0 + row, U'~', at);
                ++row;
                continue;
            }
            int rows = rowsOf(p) - (p == e.top ? skip : 0);
            if (row + rows > th && row > 0) {
                for (; row < th; ++row) s.put(0, y0 + row, U'@', at);
                break;
            }
            int sk = p == e.top ? skip : 0;
            if (ov[O_NU] && sk == 0) {
                ustr num = itou(p + 1);
                while (num.size() < 6) num = U(" ") + num;
                s.text(0, y0 + row, num, at);
            }
            drawLine(s, p, y0 + row, th - row, sk, at);
            for (int r = 0; r < rows && row + r < th; ++r) rowMap[y0 + row + r] = RowInfo{p, r + sk, k};
            if (isAct && p == cur.p) {
                int cc = cursorCol(cur.p, cur.o);
                curRow = y0 + row + cc / tw - sk;
                curX = gut + cc % tw;
            }
            row += rows;
        }
    }
    int winLang = SL_NONE;
    bool brkOn = false;
    Pos brkA, brkB;
    std::vector<uint8_t> synCls;
    // vim's default colours on a dark screen (Statement yellow, Type green, Constant magenta ...)
    uint8_t vimColor(int cls, uint8_t at) {
        uint8_t bg = at & 0xF0;
        switch (cls) {
            case SY_KEYWORD: case SY_TAG: return bg | YELLOW;
            case SY_TYPE: case SY_ATTR: return bg | LIGHTGREEN;
            case SY_STRING: case SY_NUMBER: return bg | LIGHTMAGENTA;
            case SY_COMMENT: return bg | CYAN;
            case SY_PREPROC: return bg | LIGHTBLUE;
            case SY_HEADING: return bg | WHITE;
            case SY_VARIABLE: return bg | LIGHTCYAN;
            default: return at;
        }
    }
    // bold/dim like synAttr style 2, which turns dark grey on black into black (see report)
    uint8_t monoAttr(int cls, uint8_t at) {
        uint8_t bg = at & 0xF0;
        switch (cls) {
            case SY_KEYWORD: case SY_PREPROC: case SY_TAG: case SY_HEADING: return bg | WHITE;
            case SY_COMMENT: return bg | DARKGRAY;
            default: return at;
        }
    }
    int noteNum(char32_t c) {
        int id = (int)(c - NOTE_BASE);
        int k = E().lay.noteNumber(id);
        return k > 0 ? k : id;
    }
    void drawLine(Screen& s, int p, int row0, int maxRows, int skipRows, uint8_t at) {
        const auto& t = L(p);
        int col = 0;
        bool list = ov[O_LIST] != 0;
        uint8_t ca = at, cfx = 0;
        auto cell = [&](int c, char32_t g) {
            int r = c / tw - skipRows;
            if (r >= 0 && r < maxRows) s.put(gut + c % tw, row0 + r, g, ca, cfx);
        };
        if (winLang != SL_NONE) synLine(D(), winLang, p, synCls);
        // 1.7: misspellings when spelling as you type is on (:set spell)
        std::vector<SpellErr> spErr;
        if (const std::vector<SpellErr>* se = A.spellLive(D(), p)) spErr = *se;
        for (int i = 0; i < (int)t.size(); ++i) {
            const Ch& ch = t[i];
            char32_t c = ch.c;
            ca = at;
            cfx = 0;
            if (winLang != SL_NONE && i < (int)synCls.size() && synCls[i] != SY_TEXT)
                ca = ov[O_COLORS] ? vimColor(synCls[i], at) : monoAttr(synCls[i], at);
            if (ch.a & (A_INS | A_DEL)) {  // revisions: inserted underlined, deleted struck out
                ca = revisionAttr(ch.a, ca);
                cfx = revisionFx(ch.a);
            }
            for (const SpellErr& er : spErr)
                if (i >= er.start && i < er.start + er.len) {
                    cfx |= FX_WAVY;
                    break;
                }
            if (brkOn && ((p == brkA.p && i == brkA.o) || (p == brkB.p && i == brkB.o)))
                ca = ov[O_COLORS] ? AT(BLACK, CYAN) : AT(BLACK, LIGHTGRAY);
            if (isCommentRef(c)) {  // comment anchor
                ca = commentAttr(at);
                cell(col++, COMMENT_GLYPH);
                continue;
            }
            if (c == U'\t' && !list) {
                col += ts() - col % ts();
                continue;
            }
            if (isNoteRef(c)) {  // footnote reference: [n] in the width cw() gives it
                int w = cw(c, col);
                ustr lab = U("[") + itou(noteNum(c)) + U("]");
                if ((int)lab.size() > w) lab = lab.substr(0, w - 1) + U("]");
                while ((int)lab.size() < w) lab += U' ';
                if (ca == at) ca = AT(WHITE, BLACK);
                for (char32_t g : lab) cell(col++, g);
                continue;
            }
            if (c < 32 || c == 127) {
                cell(col, U'^');
                cell(col + 1, c == 127 ? U'?' : c + 64);
                col += 2;
                continue;
            }
            cell(col++, c);
            if (col / tw - skipRows >= maxRows) return;
        }
        ca = at;
        cfx = 0;
        if (list) cell(col, U'$');
    }
    void drawOut(Screen& s, uint8_t at) {
        // the screen scrolls up like a terminal's: output lines, then the prompt
        size_t page = (size_t)std::max(1, H - 1);
        size_t k = std::min(page, out.size() - outPos);
        int shift = (int)k + 1;
        if (outPos > 0 || shift >= H) {
            s.clear(at);
        } else {
            // the text scrolls up; the ':' line that produced the output stays just above it
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    int sy = y + shift;
                    Cell c;
                    c.at = at;
                    if (sy < H) c = s.c[(size_t)sy * W + x];
                    s.c[(size_t)y * W + x] = c;
                }
            s.fill(0, H - 2 - (int)k, W, 1, U' ', at);
            s.text(0, H - 2 - (int)k, U(":") + lastEx, at, W);
        }
        for (size_t i = 0; i < k; ++i) s.text(0, H - 1 - (int)k + (int)i, out[outPos + i], at, W);
        const char* pm = "[Hit return to continue]";
        s.fill(0, H - 1, W, 1, U' ', at);
        int x = s.text(0, H - 1, pm, at);
        s.curX = x;
        s.curY = H - 1;
        s.curOn = true;
        s.curBlock = true;
    }
};

}  // namespace

Theme* makeVITheme(App& a) { return new VITheme(a); }
