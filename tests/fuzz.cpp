// Randomized check: range-based undo/redo and incremental layout vs full rebuild
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include "editor.h"
#include "revise.h"
#include "util.h"

static std::string ser(const Document& d) {
    std::string s;
    for (auto& P : d.paras) {
        s += "[" + std::to_string(P.align) + "," + std::to_string(P.indL) + "," + std::to_string(P.indR) + "," +
             std::to_string(P.pageBefore) + "," + std::to_string(P.tabSet) + "," + std::to_string(P.table) + "," +
             std::to_string(P.row) + "," + std::to_string(P.col) + "," + std::to_string(P.ncols) + "]";
        for (auto& c : P.t) {
            s += toUtf8(std::u32string(1, (char32_t)c.c));
            if (c.a) s += "{" + std::to_string((int)c.a) + "}";
        }
        s += "\n";
    }
    return s;
}

static bool sameLayout(const Layout& a, const Layout& b) {
    if (a.lines.size() != b.lines.size()) { printf("  line count %zu vs %zu\n", a.lines.size(), b.lines.size()); return false; }
    for (size_t i = 0; i < a.lines.size(); ++i) {
        const VLine &x = a.lines[i], &y = b.lines[i];
        if (x.kind != y.kind || x.p != y.p || x.s != y.s || x.e != y.e || x.col0 != y.col0 || x.page != y.page ||
            x.lineInPage != y.lineInPage || x.lastOfPara != y.lastOfPara || x.x0 != y.x0 ||
            (x.extra >= 0) != (y.extra >= 0) ||
            (x.extra >= 0 && (a.extras[x.extra].segs.size() != b.extras[y.extra].segs.size() ||
                              a.extras[x.extra].deco != b.extras[y.extra].deco))) {
            printf("  line %zu: inc(k%d p%d s%d e%d c%d pg%d ln%d last%d) full(k%d p%d s%d e%d c%d pg%d ln%d last%d)\n", i,
                   x.kind, x.p, x.s, x.e, x.col0, x.page, x.lineInPage, x.lastOfPara, y.kind, y.p, y.s, y.e, y.col0, y.page,
                   y.lineInPage, y.lastOfPara);
            return false;
        }
    }
    return true;
}

// tables must stay well-formed: contiguous, rows grouped, every column present in order
static const char* tableProblem(const Document& d) {
    int n = (int)d.paras.size();
    for (int p = 0; p < n;) {
        if (!d.paras[p].table) { ++p; continue; }
        int t = d.paras[p].table, q = p;
        while (q + 1 < n && d.paras[q + 1].table == t) ++q;
        const TableDef* def = d.tableOf(d.paras[p]);
        if (!def) return "missing table def";
        int ncol = (int)def->widths.size();
        for (int a = p; a <= q;) {
            int b = a;
            while (b + 1 <= q && d.paras[b + 1].row == d.paras[a].row) ++b;
            int want = 0;
            for (int k = a; k <= b; ++k) {
                int c = d.paras[k].col;
                if (c == want) ++want;
                else if (c != want - 1) return "columns out of order";
            }
            if (want != ncol) return "row with missing/extra columns";
            a = b + 1;
        }
        p = q + 1;
    }
    return nullptr;
}

// visible text for comparing documents: paragraphs (empty ones left out) without references
static std::string plainText(const Document& d) {
    std::string s;
    for (auto& P : d.paras) {
        std::u32string t;
        for (auto& c : P.t)
            if (!isSpecialChar(c.c)) t += c.c;
        if (t.empty()) continue;
        s += toUtf8(t) + "|";
    }
    return s;
}

// accept (or reject) everything in a copy
static Document resolvedCopy(const Document& d, bool accept) {
    Document c;
    c.paras = d.paras;
    c.tables = d.tables;
    c.tabSets = d.tabSets;
    resolveRevisions(c, Pos{0, 0}, c.end(), accept);
    return c;
}

int main(int argc, char** argv) {
    int seed = argc > 1 ? atoi(argv[1]) : 1;
    std::mt19937 rng(seed);
    auto R = [&](int n) { return (int)(rng() % (unsigned)n); };
    const char* words[] = {"alpha", "beta", "gamma", "delta", "the", "quick", "brown", "fox", "jumps", "over", "lazy", "dog"};
    Editor e(std::make_unique<Document>());
    std::u32string init;
    for (int p = 0; p < 40; ++p) {
        int nw = R(30);
        for (int w = 0; w < nw; ++w) init += U(words[R(12)]) + U(" ");
        init += U"\n";
    }
    e.doc->paras = Document::fragFromText(init);
    e.doc->touch();
    e.lp.width = 30;
    e.lp.linesPerPage = 20;
    int fails = 0, checks = 0;
    long rebuilt = 0, ops = 0;
    for (int batch = 0; batch < 60; ++batch) {
        e.doc->undoStack.clear();
        e.doc->redoStack.clear();
        std::string s0 = ser(*e.doc);
        Document older;  // for the compare check at the end of the batch
        older.paras = e.doc->paras;
        older.tables = e.doc->tables;
        older.tabSets = e.doc->tabSets;
        older.notes = e.doc->notes;
        older.comments = e.doc->comments;
        std::vector<std::string> atDepth(1, s0);
        std::vector<int> opAtDepth(1, -1);
        int nops = 20 + R(60);
        for (int k = 0; k < nops; ++k) {
            int np = (int)e.doc->paras.size();
            Pos rp{R(np), 0};
            rp.o = R((int)e.doc->paras[rp.p].t.size() + 1);
            if (R(3) == 0) e.moveTo(rp, false);
            std::string before = ser(*e.doc);
            size_t undoDepth = e.doc->undoStack.size();
            int op = getenv("FUZZ_NOTABLE") ? R(16) : R(41);
            if (getenv("FUZZ_TRACE")) printf("op %d kind %d at %d:%d depth %zu np %d\n", k, op, e.cur.p, e.cur.o, e.doc->undoStack.size(), np);
            auto rec = [&]() {  // record the state after a sub-step of a multi-step op
                size_t d = e.doc->undoStack.size();
                if (atDepth.size() <= d) { atDepth.resize(d + 1); opAtDepth.resize(d + 1); }
                atDepth[d] = ser(*e.doc);
                opAtDepth[d] = op;
            };
            switch (op) {
                case 0: case 1: case 2: e.typeChar(U"abc xyz"[R(7)]); break;
                case 3: e.newline(); break;
                case 4: e.backspace(); break;
                case 5: e.del(); break;
                case 6: { Pos b{R(np), 0}; b.o = R((int)e.doc->paras[b.p].t.size() + 1); e.moveTo(b, true); e.deleteSel(); break; }
                case 7: e.insertFrag(Document::fragFromText(U"pasted one\ntwo\nthree "), false); break;
                case 8: { Pos b{std::min(np - 1, rp.p + R(3)), 0}; e.moveTo(b, true); e.toggleAttr(A_BOLD); e.endSel(); break; }
                case 9: e.setAlign(AL_CENTER); break;
                case 10: e.indent(5, R(2) * 5); break;
                case 11: e.delLine(); break;
                case 12: e.hardPage(); break;
                case 13: { Pos a, b; if (e.wordAt(a, b)) e.replaceWord(a, b, U"Replaced"); break; }
                case 14: e.delWordRight(); break;
                case 15: e.overwrite = !e.overwrite; e.typeChar(U'Q'); e.overwrite = false; break;
                case 16: if (R(4) == 0) e.insertTable(1 + R(3), 1 + R(3)); break;
                case 17: e.typeChar(U'\t'); break;
                case 18: e.tableInsertRow(R(2)); break;
                case 19: e.tableInsertCol(R(2)); break;
                case 20: e.tableDeleteRow(); break;
                case 21: e.tableDeleteCol(); break;
                case 22: e.setColumns(R(3) + 1, R(2)); break;
                case 23: e.insertFootnote(Document::fragFromText(U"note text here")); break;
                case 24: e.setTabStops({TabStop{(int16_t)(3 + R(10)), (uint8_t)R(4)}, TabStop{(int16_t)(15 + R(10)), (uint8_t)R(4)}}, R(2)); break;
                case 25: { e.moveTo(Pos{R(np), 0}, false); e.down(R(2)); e.up(false); e.lineEnd(R(2)); e.lineHome(false); break; }
                // 1.7 revisions and comments
                case 26: case 27: e.setTracking(!e.tracking()); break;
                case 28: if (R(2)) e.acceptRevisions(R(5) == 0); else e.rejectRevisions(R(5) == 0); break;
                case 29: { e.nextRevision(R(2) ? 1 : -1); rec(); if (R(2)) { if (R(2)) e.acceptRevisions(false); else e.rejectRevisions(false); } else e.typeChar(U'R'); break; }
                case 30: { int id = e.insertComment(Document::fragFromText(U"a comment"), U"Fuzz Tester"); rec(); if (R(2)) e.setCommentText(id, Document::fragFromText(U"changed\ntext")); break; }
                case 31: { if (int id = e.commentAt()) e.deleteComment(id); else e.backspace(); break; }
                case 32: for (int q = 0; q < 1 + R(6); ++q) { e.backspace(); rec(); } break;
                case 33: for (int q = 0; q < 1 + R(6); ++q) { e.del(); rec(); } break;
                case 34: { e.find.text = U"the"; e.find.repl = U"THE"; e.find.backward = R(2); e.moveTo(Pos{R(np), 0}, false);
                           if (R(3) == 0) e.replaceAll(); else if (e.findNext()) e.replaceCurrent(); e.find.backward = false; break; }
                case 35: { Pos b{R(np), 0}; b.o = R((int)e.doc->paras[b.p].t.size() + 1); e.moveTo(b, true); e.typeChar(U'W'); break; }  // (deleteSel + typing)
                // 1.7 styles / outline / headers
                case 36: e.moveTo(Pos{R(np), 0}, false); e.setStyle(R(STY_BUILTIN), R(4) == 0); break;
                case 37: e.moveTo(Pos{R(np), 0}, false); e.outlineMove(R(2) ? 1 : -1); break;
                case 38: e.outlineLevel(R(2) ? 1 : -1); break;
                case 39: e.renumberHeadings(R(3) != 0); break;
                case 40: if (R(2)) e.setHeader(R(2), Document::fragFromText(U"Header text")); else e.setPageNumbers(R(9), 1 + R(3), R(3)); break;
            }
            ++ops;
            {
                size_t d = e.doc->undoStack.size();
                if (atDepth.size() <= d) { atDepth.resize(d + 1); opAtDepth.resize(d + 1); }
                atDepth[d] = ser(*e.doc);
                opAtDepth[d] = op;
            }
            if (getenv("FUZZ_PEEK")) {  // undo on a copy must give the state recorded at that depth
                Document c(*e.doc);
                c.untrack(&e.cur); c.untrack(&e.anchor); c.untrack(&e.bb); c.untrack(&e.bk);
                for (auto& m : e.marks) c.untrack(&m);
                Pos q;
                while (c.undo(q)) {
                    size_t d = c.undoStack.size();
                    if (d < atDepth.size() && !atDepth[d].empty() && ser(c) != atDepth[d]) {
                        printf("PEEK: op %d (k=%d) broke undo to depth %zu\n--want--\n%s--got--\n%s", op, k, d, atDepth[d].c_str(), ser(c).c_str());
                        return 1;
                    }
                    if (!getenv("FUZZ_PEEKALL")) break;
                }
            }
            if (getenv("FUZZ_STEP") && e.doc->undoStack.size() > undoDepth) {
                std::string after = ser(*e.doc);
                Pos keep = e.cur;
                size_t n = e.doc->undoStack.size() - undoDepth;
                for (size_t q = 0; q < n; ++q) e.undo();
                if (ser(*e.doc) != before) {
                    printf("STEP UNDO MISMATCH op kind %d (k=%d)\n--before--\n%s--got--\n%s", op, k, before.c_str(), ser(*e.doc).c_str());
                    return 1;
                }
                for (size_t q = 0; q < n; ++q) e.redo();
                if (ser(*e.doc) != after) { printf("STEP REDO MISMATCH op kind %d\n", op); return 1; }
                e.cur = e.doc->clamp(keep);
            }
            for (auto& P : e.doc->paras)
                for (auto& c : P.t)
                    if ((c.a & A_INS) && (c.a & A_DEL)) { printf("BOTH INS AND DEL after op %d (k=%d)\n", op, k); return 1; }
            if (const char* why = tableProblem(*e.doc)) {
                printf("TABLE BROKEN after op %d (k=%d): %s\n%s", op, k, why, ser(*e.doc).c_str());
                return 1;
            }
            // incremental layout must equal a fresh one
            e.ensureLayout();
            rebuilt += e.lay.rebuiltParas;
            Layout fresh;
            fresh.build(*std::make_unique<Document>(*e.doc), e.lp);
            ++checks;
            if (!sameLayout(e.lay, fresh)) {
                printf("LAYOUT MISMATCH seed %d batch %d op %d\n", seed, batch, k);
                ++fails;
                break;
            }
            {   // the cursor's line holds the cursor, and posAt/colOf agree
                int li = e.lay.lineOf(e.cur);
                LSeg sg;
                if (!e.lay.segOf(li, e.cur, sg)) { printf("CURSOR NOT ON ITS LINE op %d k=%d\n", op, k); ++fails; break; }
                Pos q = e.lay.posAt(*e.doc, li, e.lay.colOf(*e.doc, e.cur));
                if (e.lay.lineOf(q) != li) { printf("POSAT/COLOF DISAGREE op %d k=%d\n", op, k); ++fails; break; }
            }
        }
        std::string s1 = ser(*e.doc);
        {   // compare the batch's start with its end: accepting everything gives the new text,
            // rejecting everything the old one; tables stay well-formed
            Document cur;
            cur.paras = e.doc->paras;
            cur.tables = e.doc->tables;
            cur.tabSets = e.doc->tabSets;
            cur.notes = e.doc->notes;
            cur.comments = e.doc->comments;
            Document plainOld = resolvedCopy(older, true), plainNew = resolvedCopy(cur, true);
            Document out;
            compareDocuments(plainOld, plainNew, out);
            if (const char* why = tableProblem(out)) { printf("COMPARE TABLE BROKEN: %s\n%s", why, ser(out).c_str()); return 1; }
            if (plainText(resolvedCopy(out, true)) != plainText(plainNew)) {
                printf("COMPARE ACCEPT MISMATCH seed %d batch %d\n--want--\n%s\n--got--\n%s\n", seed, batch, plainText(plainNew).c_str(),
                       plainText(resolvedCopy(out, true)).c_str());
                ++fails;
            }
            if (plainText(resolvedCopy(out, false)) != plainText(plainOld)) {
                printf("COMPARE REJECT MISMATCH seed %d batch %d\n--want--\n%s\n--got--\n%s\n", seed, batch, plainText(plainOld).c_str(),
                       plainText(resolvedCopy(out, false)).c_str());
                ++fails;
            }
        }
        int steps = 0;
        while (!e.doc->undoStack.empty()) {
            e.undo();
            ++steps;
            e.ensureLayout();
            size_t d = e.doc->undoStack.size();
            // (an op that pushes several undo steps leaves the depths in between unrecorded)
            if (d < atDepth.size() && !atDepth[d].empty() && ser(*e.doc) != atDepth[d]) {
                printf("first bad undo to depth %zu (op that ended there: %d, next op: %d)\n--expected--\n%s--got--\n%s", d, opAtDepth[d],
                       d + 1 < opAtDepth.size() ? opAtDepth[d + 1] : -1, atDepth[d].c_str(), ser(*e.doc).c_str());
                return 1;
            }
        }
        if (ser(*e.doc) != s0) { printf("UNDO MISMATCH seed %d batch %d (%d steps)\n", seed, batch, steps); ++fails; }
        while (!e.doc->redoStack.empty()) { e.redo(); e.ensureLayout(); }
        if (ser(*e.doc) != s1) { printf("REDO MISMATCH seed %d batch %d\n", seed, batch); ++fails; }
        Layout fresh;
        fresh.build(*std::make_unique<Document>(*e.doc), e.lp);
        e.ensureLayout();
        if (!sameLayout(e.lay, fresh)) { printf("LAYOUT MISMATCH after undo/redo seed %d batch %d\n", seed, batch); ++fails; }
        if (fails > 3) break;
    }
    printf("seed %d: %ld ops, %d layout checks, avg paragraphs rewrapped per edit %.2f (of ~%zu), %d failures\n", seed, ops,
           checks, ops ? (double)rebuilt / ops : 0.0, e.doc->paras.size(), fails);
    return fails ? 1 : 0;
}
