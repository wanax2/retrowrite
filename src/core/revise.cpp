// revise.cpp - document compare, revisions (track changes) and comments (1.7)
//
// Model:   characters carry A_INS / A_DEL; Document::insert / erase do the tracking (doc.cpp,
//          see revise.h). Paragraph breaks are not revisions: Enter really splits, deleting just
//          a break really joins; a break inside a deleted range stays unless the paragraph on one
//          side of it was wholly inserted.
// Here:    revision runs, accept / reject, compare, comments, and the Ctrl-Shift-D overlay
//          (Windows only; the rest compiles natively for the fuzz tests).
#include "revise.h"
#include <algorithm>
#include <ctime>
#include <map>
#include <unordered_map>
#include "editor.h"

// ================================================================ revision runs
static uint8_t kindAt(const Document& d, int p, int i) { return revKind(d.paras[p].t[i]); }

// does the run holding character (p, 0) continue from the end of paragraph p-1?
static bool continuesFromPrev(const Document& d, int p) {
    if (p <= 0) return false;
    const Para &P = d.paras[p], &Q = d.paras[p - 1];
    if (P.t.empty() || Q.t.empty() || !P.sameRegion(Q)) return false;
    uint8_t k = revKind(P.t[0]);
    return k && revKind(Q.t.back()) == k;
}

static bool runStartsAt(const Document& d, int p, int i) {
    uint8_t k = kindAt(d, p, i);
    if (!k) return false;
    if (i > 0) return kindAt(d, p, i - 1) != k;
    return !continuesFromPrev(d, p);
}

bool revRunAt(const Document& d, Pos at, RevRun& r) {
    at = d.clamp(at);
    if (at.o >= (int)d.paras[at.p].t.size()) return false;
    uint8_t k = kindAt(d, at.p, at.o);
    if (!k) return false;
    Pos a = at, b = at;
    for (;;) {  // left
        while (a.o > 0 && kindAt(d, a.p, a.o - 1) == k) --a.o;
        if (a.o == 0 && continuesFromPrev(d, a.p)) a = Pos{a.p - 1, (int)d.paras[a.p - 1].t.size() - 1};
        else break;
    }
    for (;;) {  // right
        const auto& t = d.paras[b.p].t;
        while (b.o < (int)t.size() && revKind(t[b.o]) == k) ++b.o;
        if (b.o == (int)t.size() && b.p + 1 < (int)d.paras.size() && continuesFromPrev(d, b.p + 1)) b = Pos{b.p + 1, 0};
        else break;
    }
    r.a = a;
    r.b = b;
    r.kind = k;
    return true;
}

bool nextRevRun(const Document& d, Pos from, int dir, RevRun& r) {
    from = d.clamp(from);
    const int np = (int)d.paras.size();
    if (dir > 0) {
        for (int p = from.p; p < np; ++p) {
            const auto& t = d.paras[p].t;
            for (int i = p == from.p ? from.o : 0; i < (int)t.size(); ++i)
                if (revKind(t[i])) return revRunAt(d, Pos{p, i}, r);
        }
    } else {
        for (int p = from.p; p >= 0; --p) {
            const auto& t = d.paras[p].t;
            for (int i = (p == from.p ? from.o : (int)t.size()) - 1; i >= 0; --i)
                if (revKind(t[i])) return revRunAt(d, Pos{p, i}, r);
        }
    }
    return false;
}

int countRevRuns(const Document& d) {
    int n = 0;
    for (int p = 0; p < (int)d.paras.size(); ++p) {
        const auto& t = d.paras[p].t;
        for (int i = 0; i < (int)t.size(); ++i)
            if (revKind(t[i]) && runStartsAt(d, p, i)) ++n;
    }
    return n;
}

bool hasRevisions(const Document& d) {
    for (const Para& P : d.paras)
        for (const Ch& c : P.t)
            if (revKind(c)) return true;
    return false;
}

int resolveRevisions(Document& d, Pos a, Pos b, bool accept) {
    a = d.clamp(a);
    b = d.clamp(b);
    if (b < a) std::swap(a, b);
    int runs = 0;
    for (int p = a.p; p <= b.p; ++p) {
        const auto& t = d.paras[p].t;
        int s = p == a.p ? a.o : 0, e = p == b.p ? b.o : (int)t.size();
        for (int i = s; i < e; ++i)
            if (revKind(t[i]) && ((p == a.p && i == a.o) || runStartsAt(d, p, i))) ++runs;  // a run reaching in counts once
    }
    if (!runs) return 0;
    RawEdit raw(d);
    const uint8_t gone = accept ? A_DEL : A_INS;
    for (int p = b.p; p >= a.p; --p) {
        int size0 = (int)d.paras[p].t.size();
        int s = p == a.p ? a.o : 0, e = p == b.p ? std::min(b.o, size0) : size0;
        bool changed = false;
        int i = e;
        while (i > s) {
            auto& t = d.paras[p].t;
            if (t[i - 1].a & gone) {
                int j = i - 1;
                while (j > s && (t[j - 1].a & gone)) --j;
                d.erase(Pos{p, j}, Pos{p, i});
                i = j;
                continue;
            }
            if (t[i - 1].a & A_REV) {
                t[i - 1].a = (uint8_t)(t[i - 1].a & ~A_REV);
                changed = true;
            }
            --i;
        }
        if (changed) d.touchParas(p, p);
        // a paragraph that was nothing but the text that went: the paragraph goes too
        if (size0 > 0 && s == 0 && e == size0 && d.paras[p].t.empty() && d.paras.size() > 1) {
            const Para& P = d.paras[p];
            bool prevSame = p > 0 && d.paras[p - 1].sameRegion(P), nextSame = p + 1 < (int)d.paras.size() && d.paras[p + 1].sameRegion(P);
            bool ok = P.table ? (prevSame || nextSame)
                              : ((p > 0 && !d.paras[p - 1].table) || (p + 1 < (int)d.paras.size() && !d.paras[p + 1].table));
            if (ok) {
                bool pb = P.pageBefore;
                d.eraseParas(p, 1);
                if (pb && p < (int)d.paras.size() && !d.paras[p].table) d.paras[p].pageBefore = true;
            }
        }
    }
    return runs;
}

// ================================================================ small helpers
std::u32string isoNowUtc() {
    std::time_t t = std::time(nullptr);
    std::tm g{};
#ifdef _WIN32
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &g);
    std::u32string s;
    for (const char* c = b; *c; ++c) s += (char32_t)(unsigned char)*c;
    return s;
}

std::u32string initialsOf(const std::u32string& name) {
    std::u32string r;
    bool start = true;
    for (char32_t c : name) {
        if (c == U' ' || c == U'.' || c == U'-' || c == U'_' || c == U'\\' || c == U'@') {
            start = true;
            continue;
        }
        if (start) r += (c >= U'a' && c <= U'z') ? c - 32 : c;
        start = false;
        if (r.size() >= 4) break;
    }
    return r.empty() ? std::u32string(U"?") : r;
}

// ================================================================ compare
namespace {
enum : uint8_t { OP_EQ = 0, OP_DEL = 1, OP_INS = 2 };

// shortest edit script (Myers); within each changed stretch deletions come before insertions.
// Gives up (everything in the middle deleted, then inserted) past maxD differences.
std::vector<uint8_t> diffSeq(const std::vector<int>& A, const std::vector<int>& B, int maxD = 3000) {
    int n = (int)A.size(), m = (int)B.size();
    int pre = 0;
    while (pre < n && pre < m && A[pre] == B[pre]) ++pre;
    int suf = 0;
    while (suf < n - pre && suf < m - pre && A[n - 1 - suf] == B[m - 1 - suf]) ++suf;
    std::vector<uint8_t> mid;
    const int N = n - pre - suf, M = m - pre - suf;
    const int* a = A.data() + pre;
    const int* b = B.data() + pre;
    if (N == 0 || M == 0) {
        mid.assign(N, OP_DEL);
        mid.insert(mid.end(), M, OP_INS);
    } else {
        const int MAX = N + M, off = MAX + 1;
        std::vector<int> V(2 * MAX + 3, 0);
        std::vector<std::vector<int>> trace;  // V[-d..d] before step d
        int found = -1;
        for (int d = 0; d <= MAX && d <= maxD; ++d) {
            trace.emplace_back(V.begin() + off - d, V.begin() + off + d + 1);
            for (int k = -d; k <= d; k += 2) {
                int x = (k == -d || (k != d && V[off + k - 1] < V[off + k + 1])) ? V[off + k + 1] : V[off + k - 1] + 1;
                int y = x - k;
                while (x < N && y < M && a[x] == b[y]) ++x, ++y;
                V[off + k] = x;
                if (x >= N && y >= M) {
                    found = d;
                    break;
                }
            }
            if (found >= 0) break;
        }
        if (found < 0) {
            mid.assign(N, OP_DEL);
            mid.insert(mid.end(), M, OP_INS);
        } else {
            std::vector<uint8_t> rev;
            int x = N, y = M;
            for (int d = found; d > 0; --d) {
                const std::vector<int>& Vd = trace[d];  // V before step d: indices -d..d
                auto get = [&](int k) { return Vd[k + d]; };
                int k = x - y;
                int pk = (k == -d || (k != d && get(k - 1) < get(k + 1))) ? k + 1 : k - 1;
                int px = get(pk), py = px - pk;
                while (x > px && y > py) {
                    rev.push_back(OP_EQ);
                    --x, --y;
                }
                if (pk == k + 1) rev.push_back(OP_INS), --y;
                else rev.push_back(OP_DEL), --x;
            }
            while (x > 0 && y > 0) rev.push_back(OP_EQ), --x, --y;
            mid.assign(rev.rbegin(), rev.rend());
        }
    }
    std::vector<uint8_t> ops(pre, OP_EQ);
    // reorder each changed stretch: deletions first
    for (size_t i = 0; i < mid.size();) {
        if (mid[i] == OP_EQ) {
            ops.push_back(OP_EQ);
            ++i;
            continue;
        }
        size_t j = i;
        int nd = 0, ni = 0;
        while (j < mid.size() && mid[j] != OP_EQ) (mid[j] == OP_DEL ? nd : ni)++, ++j;
        ops.insert(ops.end(), nd, OP_DEL);
        ops.insert(ops.end(), ni, OP_INS);
        i = j;
    }
    ops.insert(ops.end(), suf, OP_EQ);
    return ops;
}

// comparison key of a character: references compare equal whatever their ids; comment anchors
// are not text (0: left out)
char32_t cmpKey(char32_t c) {
    if (isNoteRef(c)) return NOTE_BASE;
    if (isCommentRef(c)) return 0;
    return c;
}

struct Interner {
    std::unordered_map<std::u32string, int> ids;
    int id(const std::u32string& s) { return ids.emplace(s, (int)ids.size()).first->second; }
};

// words, runs of blanks, and single other characters (a comment anchor is a token on its own)
void tokens(const std::vector<Ch>& t, std::vector<std::pair<int, int>>& out) {
    out.clear();
    int n = (int)t.size();
    for (int i = 0; i < n;) {
        int j = i + 1;
        char32_t c = t[i].c;
        if (Editor::isWordChar(c) && !isSpecialChar(c)) {
            while (j < n && Editor::isWordChar(t[j].c) && !isSpecialChar(t[j].c)) ++j;
        } else if (c == U' ' || c == U'\t') {
            while (j < n && (t[j].c == U' ' || t[j].c == U'\t')) ++j;
        }
        out.push_back({i, j});
        i = j;
    }
}

std::u32string keyOf(const std::vector<Ch>& t, int s, int e) {
    std::u32string k;
    k.reserve(e - s);
    for (int i = s; i < e; ++i)
        if (char32_t c = cmpKey(t[i].c)) k += c;
    return k;
}

// word-level diff of two paragraphs
struct WordDiff {
    std::vector<std::pair<int, int>> to, tn;
    std::vector<uint8_t> ops;
    double sim = 0;  // share of words in common (0..1)
    int wo = 0, wn = 0;
};

void wordDiff(const Para& Po, const Para& Pn, WordDiff& w) {
    tokens(Po.t, w.to);
    tokens(Pn.t, w.tn);
    Interner in;
    std::vector<int> A, B;
    for (auto& r : w.to) A.push_back(in.id(keyOf(Po.t, r.first, r.second)));
    for (auto& r : w.tn) B.push_back(in.id(keyOf(Pn.t, r.first, r.second)));
    w.ops = diffSeq(A, B);
    auto isWord = [](const std::vector<Ch>& t, std::pair<int, int> r) { return Editor::isWordChar(t[r.first].c) && !isSpecialChar(t[r.first].c); };
    w.wo = w.wn = 0;
    for (auto& r : w.to) w.wo += isWord(Po.t, r);
    for (auto& r : w.tn) w.wn += isWord(Pn.t, r);
    int same = 0, j = 0;
    for (uint8_t op : w.ops) {
        if (op == OP_EQ) same += isWord(Pn.t, w.tn[j]);
        if (op != OP_DEL) ++j;
    }
    w.sim = w.wo + w.wn ? 2.0 * same / (w.wo + w.wn) : 1.0;
}

// may these two paragraphs be shown as one changed paragraph?
bool pairable(const Para& Po, const Para& Pn, const WordDiff& w) {
    if ((bool)Po.table != (bool)Pn.table) return false;
    if (w.sim >= 0.34) return true;
    return w.sim > 0 && w.wo <= 3 && w.wn <= 3;
}

// the newer paragraph with the older one's differences marked
void mergePara(const Para& Po, const Para& Pn, const WordDiff& w, Para& out) {
    out = Pn;
    out.t.clear();
    int i = 0, j = 0;
    for (uint8_t op : w.ops) {
        if (op == OP_EQ) {
            for (int k = w.tn[j].first; k < w.tn[j].second; ++k) out.t.push_back(Ch{Pn.t[k].c, (uint8_t)(Pn.t[k].a & ~A_REV)});
            ++i, ++j;
        } else if (op == OP_DEL) {
            // (the older paragraph's footnotes and comments are not carried into a changed paragraph)
            for (int k = w.to[i].first; k < w.to[i].second; ++k)
                if (!isSpecialChar(Po.t[k].c)) out.t.push_back(Ch{Po.t[k].c, (uint8_t)((Po.t[k].a & ~A_REV) | A_DEL)});
            ++i;
        } else {
            for (int k = w.tn[j].first; k < w.tn[j].second; ++k) {
                uint8_t at = (uint8_t)(Pn.t[k].a & ~A_REV);
                if (!isCommentRef(Pn.t[k].c)) at |= A_INS;
                out.t.push_back(Ch{Pn.t[k].c, at});
            }
            ++j;
        }
    }
}

// the document as it reads with its own revisions accepted
std::vector<Para> acceptedParas(const Document& d) {
    Document v;
    v.paras = d.paras;
    if (hasRevisions(v)) resolveRevisions(v, Pos{0, 0}, v.end(), true);
    return std::move(v.paras);
}
}  // namespace

bool compareDocuments(const Document& older, const Document& newer, Document& out) {
    // what each document says now (revisions they already hold are accepted first)
    const std::vector<Para> OP = acceptedParas(older), NP = acceptedParas(newer);
    Interner in;
    std::vector<int> A, B;
    auto paraKey = [](const Para& P) {
        std::u32string k = keyOf(P.t, 0, (int)P.t.size());
        k += P.table ? U'\x1' : U'\x2';
        return k;
    };
    for (const Para& P : OP) A.push_back(in.id(paraKey(P)));
    for (const Para& P : NP) B.push_back(in.id(paraKey(P)));
    std::vector<uint8_t> ops = diffSeq(A, B, 2000);
    bool differs = false;
    for (uint8_t op : ops)
        if (op != OP_EQ) differs = true;

    // the result starts as the newer document
    out.clear();
    out.set = newer.set;
    out.set.trackChanges = false;
    out.tabSets = newer.tabSets;
    out.tables = newer.tables;
    out.notes = newer.notes;
    out.nextNote = newer.nextNote;
    out.comments = newer.comments;
    out.nextComment = newer.nextComment;
    out.styles = newer.styles;

    std::vector<Para> res;
    std::vector<char> fromOld;  // paragraph only in the older document (needs a place to live)
    res.reserve(NP.size() + 16);
    auto emitOld = [&](const Para& Po) {
        Para P = Po;
        P.table = 0;
        P.row = 0;
        P.col = 0;
        P.pageBefore = false;
        std::vector<Para> one(1, P);
        out.adopt(older, one);  // its tab set, style, notes and comments
        for (Ch& c : one[0].t)
            if (!isCommentRef(c.c)) c.a = (uint8_t)((c.a & ~A_REV) | A_DEL);
        res.push_back(std::move(one[0]));
        fromOld.push_back(1);
    };
    auto emitNew = [&](const Para& Pn, bool inserted) {
        Para P = Pn;
        for (Ch& c : P.t) {
            c.a = (uint8_t)(c.a & ~A_REV);
            if (inserted && !isCommentRef(c.c)) c.a = (uint8_t)(c.a | A_INS);
        }
        res.push_back(std::move(P));
        fromOld.push_back(0);
    };
    size_t i = 0, j = 0;
    for (size_t k = 0; k < ops.size();) {
        if (ops[k] == OP_EQ) {
            emitNew(NP[j++], false);
            ++i;
            ++k;
            continue;
        }
        // a changed stretch: older paragraphs dels replaced by newer paragraphs inss. Pair up the
        // ones that are similar enough (in order, most words in common) and show those as changed
        // paragraphs; the rest are deleted / inserted paragraphs
        std::vector<size_t> dels, inss;
        while (k < ops.size() && ops[k] != OP_EQ) {
            if (ops[k] == OP_DEL) dels.push_back(i++);
            else inss.push_back(j++);
            ++k;
        }
        const size_t X = dels.size(), Y = inss.size();
        std::vector<std::pair<size_t, size_t>> pairs;  // (index in dels, index in inss)
        std::map<std::pair<size_t, size_t>, WordDiff> diffs;
        if (X && Y && X * Y <= 2500) {
            std::vector<std::vector<double>> sc(X, std::vector<double>(Y, -1));
            for (size_t a = 0; a < X; ++a)
                for (size_t b = 0; b < Y; ++b) {
                    WordDiff& w = diffs[{a, b}];
                    wordDiff(OP[dels[a]], NP[inss[b]], w);
                    if (pairable(OP[dels[a]], NP[inss[b]], w)) sc[a][b] = 0.01 + w.sim;
                }
            std::vector<std::vector<double>> best(X + 1, std::vector<double>(Y + 1, 0));
            for (size_t a = 1; a <= X; ++a)
                for (size_t b = 1; b <= Y; ++b) {
                    double v = std::max(best[a - 1][b], best[a][b - 1]);
                    if (sc[a - 1][b - 1] >= 0) v = std::max(v, best[a - 1][b - 1] + sc[a - 1][b - 1]);
                    best[a][b] = v;
                }
            for (size_t a = X, b = Y; a && b;) {
                if (sc[a - 1][b - 1] >= 0 && best[a][b] == best[a - 1][b - 1] + sc[a - 1][b - 1]) {
                    pairs.push_back({a - 1, b - 1});
                    --a, --b;
                } else if (best[a][b] == best[a - 1][b]) --a;
                else --b;
            }
            std::reverse(pairs.begin(), pairs.end());
        } else {  // too many to weigh: pair them in order
            for (size_t q = 0; q < std::min(X, Y); ++q) {
                WordDiff& w = diffs[{q, q}];
                wordDiff(OP[dels[q]], NP[inss[q]], w);
                if (pairable(OP[dels[q]], NP[inss[q]], w)) pairs.push_back({q, q});
            }
        }
        size_t a = 0, b = 0;
        pairs.push_back({X, Y});  // sentinel
        for (auto& pr : pairs) {
            while (a < pr.first) emitOld(OP[dels[a++]]);
            while (b < pr.second) emitNew(NP[inss[b++]], true);
            if (pr.first == X) break;
            Para merged;
            mergePara(OP[dels[a]], NP[inss[b]], diffs[{a, b}], merged);
            res.push_back(std::move(merged));
            fromOld.push_back(0);
            ++a, ++b;
        }
    }
    // older-only paragraphs between paragraphs of one table cell join that cell; elsewhere body text
    for (size_t p = 0; p < res.size(); ++p) {
        if (!fromOld[p]) continue;
        const Para* prev = p > 0 ? &res[p - 1] : nullptr;
        size_t nx = p + 1;
        while (nx < res.size() && fromOld[nx]) ++nx;
        const Para* next = nx < res.size() ? &res[nx] : nullptr;
        if (prev && prev->table && next && next->table == prev->table) {
            res[p].table = prev->table;
            res[p].row = prev->row;
            res[p].col = prev->col;
            res[p].ncols = 0;
        } else {
            res[p].ncols = prev && !prev->table ? prev->ncols : next && !next->table ? next->ncols : 0;
        }
    }
    if (res.empty()) res.resize(1);
    out.paras = std::move(res);
    out.journalAll();
    out.dirty = true;
    ++out.version;
    return differs;
}

// ================================================================ Editor: revisions
void Editor::setTracking(bool on) {
    if (doc->set.trackChanges == on) return;
    doc->set.trackChanges = on;
    doc->dirty = true;
}

bool Editor::nextRevision(int dir) {
    Pos from = cur;
    if (hasSel()) {
        Pos a, b;
        selRange(a, b);
        from = dir > 0 ? b : a;
    }
    RevRun r;
    if (!nextRevRun(*doc, from, dir, r)) return false;
    selSticky = false;
    if (dir > 0) {
        anchor = r.a;
        cur = r.b;
    } else {
        anchor = r.b;
        cur = r.a;
    }
    selOn = true;
    goalCol = -1;
    return true;
}

// the range accept / reject work on: everything, the selection, or the run at / just before the cursor
static bool revRange(Editor& e, bool all, Pos& a, Pos& b) {
    Document& d = *e.doc;
    if (all) {
        int p0 = -1, p1 = -1;
        for (int p = 0; p < (int)d.paras.size(); ++p)
            for (const Ch& c : d.paras[p].t)
                if (revKind(c)) {
                    if (p0 < 0) p0 = p;
                    p1 = p;
                    break;
                }
        if (p0 < 0) return false;
        a = Pos{p0, 0};
        b = Pos{p1, (int)d.paras[p1].t.size()};
        return true;
    }
    if (e.hasSel()) {
        e.selRange(a, b);
        return true;
    }
    RevRun r;
    if (revRunAt(d, e.cur, r) || (e.cur.o > 0 && revRunAt(d, Pos{e.cur.p, e.cur.o - 1}, r))) {
        a = r.a;
        b = r.b;
        return true;
    }
    return false;
}

static int resolve(Editor& e, bool all, bool accept) {
    Pos a, b;
    if (!revRange(e, all, a, b)) return 0;
    Document& d = *e.doc;
    // anything to do?
    bool any = false;
    for (int p = a.p; p <= b.p && !any; ++p) {
        const auto& t = d.paras[p].t;
        int s = p == a.p ? a.o : 0, en = p == b.p ? b.o : (int)t.size();
        for (int i = s; i < en; ++i)
            if (revKind(t[i])) {
                any = true;
                break;
            }
    }
    if (!any) return 0;
    e.beginEdit(0, a.p, std::min(b.p + 1, (int)d.paras.size() - 1));  // (+1: a removed paragraph's page break moves on)
    Pos keep = a;
    d.track(&keep);
    int n = resolveRevisions(d, a, b, accept);
    d.untrack(&keep);
    e.selOn = false;
    e.selSticky = false;
    if (!all) e.cur = d.clamp(keep);
    e.cur = d.clamp(e.cur);
    e.goalCol = -1;
    return n;
}

int Editor::acceptRevisions(bool all) { return resolve(*this, all, true); }
int Editor::rejectRevisions(bool all) { return resolve(*this, all, false); }
int Editor::revisionCount() const { return countRevRuns(*doc); }

// ================================================================ Editor: comments
int Editor::insertComment(const Frag& text, const std::u32string& author) {
    Comment c;
    c.author = author.empty() ? std::u32string(U"RetroWrite") : author;
    c.initials = initialsOf(c.author);
    c.date = isoNowUtc();
    c.text = text.empty() ? Frag(1) : text;
    int id = doc->newComment(c);
    if (selOn && selSticky) endSel();
    selOn = false;
    beginEdit(0, cur.p, cur.p);
    {
        RawEdit raw(*doc);  // an anchor is not a revision
        Frag f(1);
        f[0].t.push_back(Ch{COMMENT_BASE + (char32_t)id, 0});
        doc->insert(cur, f, false);
    }
    lastEditKind_ = 0;
    afterEdit();
    return id;
}

int Editor::commentAt() const {
    const auto& t = doc->paras[cur.p].t;
    if (cur.o < (int)t.size() && isCommentRef(t[cur.o].c)) return (int)(t[cur.o].c - COMMENT_BASE);
    if (cur.o > 0 && cur.o <= (int)t.size() && isCommentRef(t[cur.o - 1].c)) return (int)(t[cur.o - 1].c - COMMENT_BASE);
    return 0;
}

void Editor::setCommentText(int id, const Frag& text) {
    auto it = doc->comments.find(id);
    if (it == doc->comments.end()) return;
    doc->pushNoteUndo(cur, -id);  // undoable (a negative id is a comment)
    lastEditKind_ = 0;
    it->second.text = text.empty() ? Frag(1) : text;
    doc->dirty = true;
    ++doc->version;
}

void Editor::deleteComment(int id) {
    const char32_t ch = COMMENT_BASE + (char32_t)id;
    for (int p = 0; p < (int)doc->paras.size(); ++p) {
        const auto& t = doc->paras[p].t;
        for (int o = 0; o < (int)t.size(); ++o) {
            if (t[o].c != ch) continue;
            beginEdit(0, p, p);
            RawEdit raw(*doc);
            doc->erase(Pos{p, o}, Pos{p, o + 1});  // the comment's text stays in the map (undo brings the anchor back)
            selOn = false;
            afterEdit();
            return;
        }
    }
}

