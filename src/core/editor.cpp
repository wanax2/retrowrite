#include "editor.h"
#include <algorithm>
#include "revise.h"
#include "util.h"
#include <cwctype>
#include <regex>

bool Editor::globalRegex = false;

Editor::Editor(std::shared_ptr<Document> d) : doc(std::move(d)) {
    find.regex = globalRegex;  // the RetroWrite setting is the default; a look's own switch overrides it
    doc->track(&cur);
    doc->track(&anchor);
    doc->track(&bb);
    doc->track(&bk);
    for (auto& m : marks) doc->track(&m);
}

Editor::~Editor() {
    doc->untrack(&cur);
    doc->untrack(&anchor);
    doc->untrack(&bb);
    doc->untrack(&bk);
    for (auto& m : marks) doc->untrack(&m);
}

void Editor::relayout() { lay.build(*doc, lp); }

int Editor::curLine() {
    ensureLayout();
    return lay.lineOf(cur);
}

int Editor::curCol() {
    ensureLayout();
    return lay.colOf(*doc, cur);
}

bool Editor::isWordChar(char32_t c) {
    if (c == U'_') return true;
    if (c < 0x80) return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z');
    if (c < 0x10000) return iswalnum((wint_t)c) != 0;
    return true;
}

// ---------------------------------------------------------------- selection
void Editor::selRange(Pos& a, Pos& b) const {
    a = anchor;
    b = cur;
    if (b < a) std::swap(a, b);
}

void Editor::startSel(bool sticky) {
    anchor = cur;
    selOn = true;
    selSticky = sticky;
}

void Editor::endSel() {
    selOn = false;
    selSticky = false;
}

bool Editor::getBlock(Pos& a, Pos& b) const {
    if (hasSel()) {
        selRange(a, b);
        return true;
    }
    if (blockValid() && !blockHidden) {
        a = bb;
        b = bk;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- movement
void Editor::moveTo(Pos p, bool extend, bool keepGoal) {
    if (extend && !selOn) startSel(false);
    if (!extend && selOn && !selSticky) selOn = false;
    cur = doc->clamp(p);
    if (!keepGoal) goalCol = -1;
    typingAttr = attrAtCursor();
}

void Editor::left(bool ext) {
    if (hasSel() && !ext && !selSticky) {
        Pos a, b;
        selRange(a, b);
        moveTo(a, false);
        return;
    }
    Pos p = cur;
    if (p.o > 0) --p.o;
    else if (p.p > 0) p = Pos{p.p - 1, (int)doc->paras[p.p - 1].t.size()};
    moveTo(p, ext);
}

void Editor::right(bool ext) {
    if (hasSel() && !ext && !selSticky) {
        Pos a, b;
        selRange(a, b);
        moveTo(b, false);
        return;
    }
    Pos p = cur;
    if (p.o < (int)doc->paras[p.p].t.size()) ++p.o;
    else if (p.p + 1 < (int)doc->paras.size()) p = Pos{p.p + 1, 0};
    moveTo(p, ext);
}

void Editor::up(bool ext, int n) {
    ensureLayout();
    int line = lay.lineOf(cur);
    int col = goalCol >= 0 ? goalCol : lay.colOf(*doc, cur);
    int target = line;
    for (int i = 0; i < n; ++i) {
        int t = lay.nextText(target, -1);
        if (t < 0) break;
        target = t;
    }
    if (target == line) {
        if (n > 0 && line == lay.nextText(-1, 1)) moveTo(Pos{0, 0}, ext, true);
    } else {
        moveTo(lay.posAt(*doc, target, col), ext, true);
    }
    goalCol = col;
}

void Editor::down(bool ext, int n) {
    ensureLayout();
    int line = lay.lineOf(cur);
    int col = goalCol >= 0 ? goalCol : lay.colOf(*doc, cur);
    int target = line;
    for (int i = 0; i < n; ++i) {
        int t = lay.nextText(target, 1);
        if (t < 0) break;
        target = t;
    }
    if (target == line) moveTo(doc->end(), ext, true);
    else moveTo(lay.posAt(*doc, target, col), ext, true);
    goalCol = col;
}

void Editor::wordLeft(bool ext) {
    Pos p = cur;
    if (p.o == 0) {
        if (p.p > 0) p = Pos{p.p - 1, (int)doc->paras[p.p - 1].t.size()};
        moveTo(p, ext);
        return;
    }
    auto& t = doc->paras[p.p].t;
    while (p.o > 0 && !isWordChar(t[p.o - 1].c)) --p.o;
    while (p.o > 0 && isWordChar(t[p.o - 1].c)) --p.o;
    moveTo(p, ext);
}

void Editor::wordRight(bool ext) {
    Pos p = cur;
    auto& t = doc->paras[p.p].t;
    int n = (int)t.size();
    if (p.o >= n) {
        if (p.p + 1 < (int)doc->paras.size()) p = Pos{p.p + 1, 0};
        moveTo(p, ext);
        return;
    }
    if (isWordChar(t[p.o].c)) {
        while (p.o < n && isWordChar(t[p.o].c)) ++p.o;
    } else if (t[p.o].c != U' ' && t[p.o].c != U'\t') {
        ++p.o;
    }
    while (p.o < n && (t[p.o].c == U' ' || t[p.o].c == U'\t')) ++p.o;
    moveTo(p, ext);
}

void Editor::lineHome(bool ext) {
    ensureLayout();
    LSeg s;
    if (!lay.segOf(lay.lineOf(cur), cur, s)) return;
    moveTo(Pos{s.p, s.s}, ext);
}

void Editor::lineEnd(bool ext) {
    ensureLayout();
    LSeg s;
    if (!lay.segOf(lay.lineOf(cur), cur, s)) return;
    int o = s.lastOfPara ? s.e : std::max(s.s, s.e - 1);
    moveTo(Pos{s.p, o}, ext);
}

void Editor::docHome(bool ext) { moveTo(Pos{0, 0}, ext); }
void Editor::docEnd(bool ext) { moveTo(doc->end(), ext); }

void Editor::pageUp(int rows, bool ext) {
    top = std::max(0, top - rows);
    up(ext, rows);
}

void Editor::pageDown(int rows, bool ext) {
    ensureLayout();
    top = std::min(std::max(0, (int)lay.lines.size() - 1), top + rows);
    down(ext, rows);
}

void Editor::scrollToCursor(int rows, int cols) {
    ensureLayout();
    int line = lay.lineOf(cur);
    if (rows < 1) rows = 1;
    if (line < top) top = line;
    if (line >= top + rows) top = line - rows + 1;
    int maxTop = std::max(0, (int)lay.lines.size() - 1);
    top = std::clamp(top, 0, maxTop);
    int col = lay.colOf(*doc, cur);
    if (cols > 0) {
        if (col < leftCol) leftCol = std::max(0, col - 8);
        if (col >= leftCol + cols) leftCol = col - cols + 8;
        if (lp.wrap && lp.width <= cols) leftCol = 0;
    }
}

// ---------------------------------------------------------------- editing
// track changes: text the cursor walks over without deleting again (already deleted, comment anchors)
static bool skipWhenTracking(const Ch& c) { return (c.a & A_DEL) || isCommentRef(c.c); }

// a forward delete (Delete word, to end of line, line ...): while tracking the text stays (marked
// deleted), so the cursor goes past it - the next press deletes what comes after
static void eraseForward(Editor& ed, Pos a, Pos b) {
    Pos e = b;
    ed.doc->track(&e);
    ed.doc->erase(a, b);
    ed.doc->untrack(&e);
    ed.cur = ed.tracking() ? ed.doc->clamp(e) : ed.doc->clamp(a);
}

void Editor::beginEdit(int kind, int p0, int p1) {
    // consecutive typing (or deleting) at the same spot is one undo step, up to 60 keystrokes
    // the group must still be the top undo entry and cover the paragraph being edited
    const Document::Snap* top = doc->undoStack.empty() ? nullptr : &doc->undoStack.back();
    bool covers = top && top == lastSnap_ && doc->undoStack.size() == lastSnapDepth_ && p0 == p1 &&
                  top->total == (int)doc->paras.size() && p0 >= top->p0 && p0 < top->p0 + top->count;
    if (kind == 0 || kind != lastEditKind_ || cur != lastEditPos_ || !covers || ++groupLen_ > 60) {
        doc->pushUndo(cur, p0, p1);
        groupLen_ = 0;
        lastSnap_ = doc->undoStack.empty() ? nullptr : &doc->undoStack.back();
        lastSnapDepth_ = doc->undoStack.size();
    }
    lastEditKind_ = kind;
}

void Editor::afterEdit() {
    lastEditPos_ = cur;
    goalCol = -1;
}

void Editor::typeChar(char32_t c) {
    if (c == U'\t' && !hasSel() && inTable()) {  // Tab moves between table cells
        nextCell(1);
        return;
    }
    if (selOn && selSticky) endSel();
    if (hasSel()) deleteSel();
    selOn = false;
    beginEdit(1, cur.p, cur.p);
    auto& t = doc->paras[cur.p].t;
    const uint8_t ta = (uint8_t)(typingAttr & ~A_REV);  // revision marks come from tracking, not typing
    if (overwrite && cur.o < (int)t.size() && tracking()) {
        // overwrite while tracking: the old character is marked deleted, the new one inserted after it
        int i = cur.o;
        while (i < (int)t.size() && skipWhenTracking(t[i])) ++i;
        Frag f(1);
        f[0].t.push_back(Ch{c, ta});
        if (i < (int)t.size() && (t[i].a & A_INS)) {
            t[i] = Ch{c, (uint8_t)(ta | A_INS)};
            doc->touchParas(cur.p, cur.p);
            cur = Pos{cur.p, i + 1};
        } else if (i < (int)t.size()) {
            doc->erase(Pos{cur.p, i}, Pos{cur.p, i + 1});
            cur = doc->insert(Pos{cur.p, i}, f, false);
        } else {
            cur = doc->insert(Pos{cur.p, i}, f, false);
        }
    } else if (overwrite && cur.o < (int)t.size()) {
        t[cur.o] = Ch{c, ta};
        doc->touchParas(cur.p, cur.p);
        ++cur.o;
    } else {
        Frag f(1);
        f[0].t.push_back(Ch{c, ta});
        doc->insert(cur, f, false);
    }
    lastEditKind_ = 1;
    afterEdit();
}

void Editor::newline() {
    if (selOn && selSticky) endSel();
    if (hasSel()) deleteSel();
    selOn = false;
    beginEdit(0, cur.p, cur.p);
    Frag f(2);
    if (autoIndent) {
        auto& t = doc->paras[cur.p].t;
        for (int i = 0; i < cur.o && i < (int)t.size(); ++i) {
            if (t[i].c == U' ' || t[i].c == U'\t') f[1].t.push_back(t[i]);
            else break;
        }
    }
    bool atStart = cur.o == 0 && !doc->paras[cur.p].t.empty();
    doc->insert(cur, f, true);
    if (enterEndsFormat) {
        Para& P = doc->paras[atStart ? cur.p - 1 : cur.p];
        P.align = AL_LEFT;
        P.indL = P.indR = 0;
    }
    afterEdit();
}

void Editor::hardPage() {
    newline();
    doc->paras[cur.p].pageBefore = true;
    doc->touchParas(cur.p, cur.p);
}

void Editor::deleteSel() {
    if (colSel && hasSel()) {
        colDelete();
        return;
    }
    Pos a, b;
    selRange(a, b);
    selOn = false;
    selSticky = false;
    if (a == b) return;
    beginEdit(0, a.p, b.p);
    doc->erase(a, b);
    cur = a;
    afterEdit();
}

void Editor::backspace() {
    if (selOn && selSticky) endSel();
    if (hasSel()) {
        deleteSel();
        return;
    }
    selOn = false;
    if (cur.o > 0 && tracking()) {
        // walk left over text that is already deleted; mark (or, if inserted, remove) the next one
        const auto& t = doc->paras[cur.p].t;
        int i = std::min(cur.o, (int)t.size());
        while (i > 0 && skipWhenTracking(t[i - 1])) --i;
        if (i > 0) {
            beginEdit(2, cur.p, cur.p);
            doc->erase(Pos{cur.p, i - 1}, Pos{cur.p, i});
            cur = Pos{cur.p, i - 1};
            lastEditKind_ = 2;
            afterEdit();
            return;
        }
        cur.o = 0;  // only deleted text to the left: on to the paragraph start
    }
    if (cur.o > 0) {
        beginEdit(2, cur.p, cur.p);
        doc->erase(Pos{cur.p, cur.o - 1}, cur);
        lastEditKind_ = 2;
        afterEdit();
        return;
    }
    Para& P = doc->paras[cur.p];
    // at paragraph start: remove formatting "codes" first (WordPerfect style)
    if (P.pageBefore) {
        beginEdit(0, cur.p, cur.p);
        P.pageBefore = false;
        doc->touchParas(cur.p, cur.p);
        afterEdit();
        return;
    }
    if (P.align != AL_LEFT || P.indL > 0 || P.indR > 0) {
        beginEdit(0, cur.p, cur.p);
        if (P.align != AL_LEFT) P.align = AL_LEFT;
        else {
            int tab = std::max(1, doc->set.tab);
            if (P.indR > 0 && P.indR >= P.indL) P.indR = (int16_t)std::max(0, P.indR - tab);
            if (P.indL > 0) P.indL = (int16_t)std::max(0, P.indL - tab);
        }
        doc->touchParas(cur.p, cur.p);
        afterEdit();
        return;
    }
    if (cur.p == 0) return;
    beginEdit(0, cur.p - 1, cur.p);
    Pos prev{cur.p - 1, (int)doc->paras[cur.p - 1].t.size()};
    doc->erase(prev, cur);
    afterEdit();
}

void Editor::del() {
    if (selOn && selSticky) {
        deleteSel();
        return;
    }
    if (hasSel()) {
        deleteSel();
        return;
    }
    selOn = false;
    auto& t = doc->paras[cur.p].t;
    if (tracking() && cur.o < (int)t.size()) {
        // step over text that is already deleted; mark the next character and move past it
        int i = cur.o;
        while (i < (int)t.size() && skipWhenTracking(t[i])) ++i;
        if (i < (int)t.size()) {
            beginEdit(2, cur.p, cur.p);
            bool ins = (t[i].a & A_INS) != 0;
            doc->erase(Pos{cur.p, i}, Pos{cur.p, i + 1});
            cur = Pos{cur.p, ins ? i : i + 1};
            lastEditKind_ = 2;
            afterEdit();
            return;
        }
        cur.o = i;  // only deleted text to the right: on to the paragraph end
    }
    if (cur.o < (int)t.size()) {
        beginEdit(2, cur.p, cur.p);
        doc->erase(cur, Pos{cur.p, cur.o + 1});
        lastEditKind_ = 2;
    } else if (cur.p + 1 < (int)doc->paras.size()) {
        beginEdit(0, cur.p, cur.p + 1);
        doc->erase(cur, Pos{cur.p + 1, 0});
    } else return;
    afterEdit();
}

void Editor::delWordRight() {
    auto& t = doc->paras[cur.p].t;
    int n = (int)t.size();
    if (cur.o >= n) {
        del();
        return;
    }
    int e = cur.o;
    if (isWordChar(t[e].c)) while (e < n && isWordChar(t[e].c)) ++e;
    else if (t[e].c != U' ' && t[e].c != U'\t') ++e;
    while (e < n && (t[e].c == U' ' || t[e].c == U'\t')) ++e;
    beginEdit(0, cur.p, cur.p);
    eraseForward(*this, cur, Pos{cur.p, e});
    afterEdit();
}

void Editor::delWordAt() {
    auto& t = doc->paras[cur.p].t;
    int n = (int)t.size();
    int s = cur.o, e = cur.o;
    if (s < n && isWordChar(t[s].c)) {
        while (s > 0 && isWordChar(t[s - 1].c)) --s;
    } else if (s > 0 && isWordChar(t[s - 1].c)) {
        // just after a word: delete that word (and the blank we are on)
        e = s;
        while (s > 0 && isWordChar(t[s - 1].c)) --s;
    } else if (s >= n) {
        backspace();
        return;
    }
    while (e < n && isWordChar(t[e].c)) ++e;
    while (e < n && (t[e].c == U' ' || t[e].c == U'\t')) ++e;
    if (e == s) e = std::min(n, s + 1);
    beginEdit(0, cur.p, cur.p);
    eraseForward(*this, Pos{cur.p, s}, Pos{cur.p, e});
    afterEdit();
}

void Editor::delToLineEnd() {
    ensureLayout();
    LSeg sg;
    if (!lay.segOf(lay.lineOf(cur), cur, sg)) return;
    Pos e{sg.p, sg.e};
    if (e <= cur) return;
    beginEdit(0, cur.p, e.p);
    eraseForward(*this, cur, e);
    afterEdit();
}

void Editor::delLine() {
    beginEdit(0, std::max(0, cur.p - 1), std::min((int)doc->paras.size() - 1, cur.p + 1));
    int p = cur.p, n = (int)doc->paras.size();
    if (p + 1 < n && tracking()) {  // the line stays, marked deleted: go on to the next one
        eraseForward(*this, Pos{p, 0}, Pos{p + 1, 0});
        selOn = false;
        afterEdit();
        return;
    }
    if (p + 1 < n) doc->erase(Pos{p, 0}, Pos{p + 1, 0});
    else if (p > 0) doc->erase(Pos{p - 1, (int)doc->paras[p - 1].t.size()}, doc->end());
    else doc->erase(Pos{0, 0}, doc->end());
    cur = doc->clamp(Pos{std::min(p, (int)doc->paras.size() - 1), 0});
    selOn = false;
    afterEdit();
}

void Editor::delToPageEnd() {
    ensureLayout();
    int li = lay.lineOf(cur);
    int page = lay.lines[li].page;
    int last = li;
    for (int i = li; i < (int)lay.lines.size(); ++i) {
        if (lay.lines[i].kind != LK_TEXT) {
            if (lay.lines[i].page != page || lay.lines[i].kind != LK_TEXT) break;
            continue;
        }
        if (lay.lines[i].page != page) break;
        last = i;
    }
    Pos e{lay.lines[last].p, lay.lines[last].e};
    if (e <= cur) return;
    beginEdit(0, cur.p, e.p);
    eraseForward(*this, cur, e);
    afterEdit();
}

void Editor::insertFrag(const Frag& f, bool inherit) {
    if (selOn && selSticky) endSel();
    if (hasSel()) deleteSel();
    selOn = false;
    beginEdit(0, cur.p, cur.p);
    doc->insert(cur, f, inherit);
    afterEdit();
}

void Editor::insertText(const std::u32string& s) { insertFrag(Document::fragFromText(s, typingAttr), true); }

uint8_t Editor::attrAtCursor() const {
    const auto& t = doc->paras[cur.p].t;
    if (cur.o > 0 && cur.o <= (int)t.size()) return (uint8_t)(t[cur.o - 1].a & ~A_REV);
    if (!t.empty()) return (uint8_t)(t[0].a & ~A_REV);
    return 0;
}

void Editor::setAttr(uint8_t mask, bool on) {
    Pos a, b;
    if (!getBlock(a, b)) {
        typingAttr = on ? (typingAttr | mask) : (typingAttr & ~mask);
        return;
    }
    beginEdit(0, a.p, b.p);
    for (int p = a.p; p <= b.p; ++p) {
        auto& t = doc->paras[p].t;
        int s = (p == a.p) ? a.o : 0, e = (p == b.p) ? b.o : (int)t.size();
        for (int i = s; i < e; ++i) t[i].a = on ? (t[i].a | mask) : (t[i].a & ~mask);
    }
    doc->touchParas(a.p, b.p);
    afterEdit();
}

void Editor::toggleAttr(uint8_t mask) {
    Pos a, b;
    if (!getBlock(a, b)) {
        typingAttr ^= mask;
        return;
    }
    bool all = true;
    for (int p = a.p; p <= b.p && all; ++p) {
        auto& t = doc->paras[p].t;
        int s = (p == a.p) ? a.o : 0, e = (p == b.p) ? b.o : (int)t.size();
        for (int i = s; i < e; ++i)
            if (!(t[i].a & mask) && t[i].c != U' ') {
                all = false;
                break;
            }
    }
    setAttr(mask, !all);
}

void Editor::setAlign(uint8_t al) {
    Pos a = cur, b = cur;
    if (hasSel()) selRange(a, b);
    bool all = true;
    for (int p = a.p; p <= b.p; ++p)
        if (doc->paras[p].align != al) all = false;
    beginEdit(0, a.p, b.p);
    for (int p = a.p; p <= b.p; ++p) doc->paras[p].align = all ? AL_LEFT : al;
    doc->touchParas(a.p, b.p);
    afterEdit();
}

void Editor::indent(int l, int r) {
    Pos a = cur, b = cur;
    if (hasSel()) selRange(a, b);
    beginEdit(0, a.p, b.p);
    for (int p = a.p; p <= b.p; ++p) {
        Para& P = doc->paras[p];
        P.indL = (int16_t)std::max(0, P.indL + l);
        P.indR = (int16_t)std::max(0, P.indR + r);
    }
    doc->touchParas(a.p, b.p);
    afterEdit();
}

// tracking is a mode, not content: undo / redo leave it as it is
void Editor::undo() {
    bool tr = doc->set.trackChanges;
    bool ok = doc->undo(cur);
    doc->set.trackChanges = tr;
    if (ok) {
        selOn = false;
        lastEditKind_ = 0;
        goalCol = -1;
    }
}

void Editor::redo() {
    bool tr = doc->set.trackChanges;
    bool ok = doc->redo(cur);
    doc->set.trackChanges = tr;
    if (ok) {
        selOn = false;
        lastEditKind_ = 0;
        goalCol = -1;
    }
}

bool Editor::copy() {
    if (colSel && hasSel()) {
        clipText = colText();
        clip = Document::fragFromText(clipText);
        std::u32string t;
        for (char32_t c : clipText) {  // Windows line breaks on the clipboard
            if (c == U'\n') t += U'\r';
            t += c;
        }
        clipText = t;
        return true;
    }
    Pos a, b;
    if (!getBlock(a, b)) return false;
    clip = doc->extract(a, b);
    clipText = Document::fragText(clip, U"\r\n");
    return true;
}

bool Editor::cut() {
    if (colSel && hasSel()) {
        copy();
        colDelete();
        return true;
    }
    Pos a, b;
    if (!getBlock(a, b)) return false;
    copy();
    beginEdit(0, a.p, b.p);
    doc->erase(a, b);
    cur = a;
    selOn = false;
    selSticky = false;
    afterEdit();
    return true;
}

void Editor::paste(const Frag& f) { insertFrag(f, false); }

// ---------------------------------------------------------------- search
static char32_t fold(char32_t c) {
    if (c < 0x10000) return (char32_t)towlower((wint_t)c);
    return c;
}

bool Editor::findNext(bool fromCurrent) {
    const std::u32string& pat = find.text;
    if (pat.empty()) return false;
    find.error.clear();
    if (find.regex) {
        Pos start = cur;
        if (hasSel()) {
            Pos a, b;
            selRange(a, b);
            start = find.backward ? a : (fromCurrent ? a : b);
        }
        return regexFind(start);
    }
    const int m = (int)pat.size();
    auto matchAt = [&](const std::vector<Ch>& t, int i) {
        if (i < 0 || i + m > (int)t.size()) return false;
        for (int k = 0; k < m; ++k) {
            if (t[i + k].a & A_DEL) return false;  // deleted (tracked) text is not found
            char32_t a = t[i + k].c, b = pat[k];
            if (find.matchCase ? a != b : fold(a) != fold(b)) return false;
        }
        if (find.wholeWord) {
            if (i > 0 && isWordChar(t[i - 1].c)) return false;
            if (i + m < (int)t.size() && isWordChar(t[i + m].c)) return false;
        }
        return true;
    };
    Pos start = cur;
    if (hasSel()) {
        Pos a, b;
        selRange(a, b);
        start = find.backward ? a : (fromCurrent ? a : b);
    }
    const int np = (int)doc->paras.size();
    if (!find.backward) {
        for (int p = start.p; p < np; ++p) {
            const auto& t = doc->paras[p].t;
            for (int i = (p == start.p ? start.o : 0); i + m <= (int)t.size(); ++i) {
                if (matchAt(t, i)) {
                    selSticky = false;
                    anchor = Pos{p, i};
                    cur = Pos{p, i + m};
                    selOn = true;
                    goalCol = -1;
                    return true;
                }
            }
        }
    } else {
        for (int p = start.p; p >= 0; --p) {
            const auto& t = doc->paras[p].t;
            int i = (p == start.p ? start.o - 1 : (int)t.size() - m);
            for (; i >= 0; --i) {
                if (matchAt(t, i)) {
                    selSticky = false;
                    anchor = Pos{p, i + m};
                    cur = Pos{p, i};
                    selOn = true;
                    goalCol = -1;
                    return true;
                }
            }
        }
    }
    return false;
}

void Editor::replaceCurrent() {
    if (!hasSel()) return;
    Pos a, b;
    selRange(a, b);
    uint8_t at = doc->paras[a.p].t.empty() || a.o >= (int)doc->paras[a.p].t.size() ? 0 : (uint8_t)(doc->paras[a.p].t[a.o].a & ~A_REV);
    bool rx = find.regex && a == matchA_ && b == matchB_;
    beginEdit(0, a.p, b.p);
    doc->erase(a, b);
    Frag f = Document::fragFromText(rx ? pendingRepl_ : find.repl, at);
    Pos e = doc->insert(a, f, true);
    selOn = false;
    if (find.backward) cur = a;
    else cur = e;
    afterEdit();
}

int Editor::replaceAll() {
    int n = 0;
    doc->pushUndo(cur);
    lastEditKind_ = -1;
    while (findNext()) {
        Pos a, b;
        selRange(a, b);
        uint8_t at = a.o < (int)doc->paras[a.p].t.size() ? (uint8_t)(doc->paras[a.p].t[a.o].a & ~A_REV) : 0;
        bool rx = find.regex && a == matchA_ && b == matchB_;
        doc->erase(a, b);
        Pos e = doc->insert(a, Document::fragFromText(rx ? pendingRepl_ : find.repl, at), true);
        selOn = false;
        cur = find.backward ? a : e;
        if (++n > 100000) break;
    }
    afterEdit();
    return n;
}

void Editor::stats(int& words, int& chars, int& paras) const {
    words = chars = 0;
    paras = (int)doc->paras.size();
    for (const Para& P : doc->paras) {
        bool in = false;
        for (const Ch& c : P.t) {
            if ((c.a & A_DEL) || isCommentRef(c.c)) continue;  // deleted revisions and comment anchors don't count
            ++chars;
            bool w = !(c.c == U' ' || c.c == U'\t');
            if (w && !in) ++words;
            in = w;
        }
    }
}

bool Editor::wordAt(Pos& a, Pos& b) const {
    if (hasSel()) {
        selRange(a, b);
        return a.p == b.p && a.o < b.o;
    }
    const auto& t = doc->paras[cur.p].t;
    int n = (int)t.size();
    auto inWord = [&](int i) {
        if (i < 0 || i >= n) return false;
        char32_t c = t[i].c;
        if (isWordChar(c)) return true;
        // apostrophe / hyphen between letters: "don't", "well-known"
        return (c == U'\'' || c == 0x2019 || c == U'-') && i > 0 && i + 1 < n && isWordChar(t[i - 1].c) &&
               isWordChar(t[i + 1].c);
    };
    int s = cur.o;
    if (!inWord(s) && inWord(s - 1)) s = s - 1;
    if (!inWord(s)) return false;
    int e = s;
    while (s > 0 && inWord(s - 1)) --s;
    while (e < n && inWord(e)) ++e;
    a = Pos{cur.p, s};
    b = Pos{cur.p, e};
    return true;
}

void Editor::replaceWord(Pos a, Pos b, const std::u32string& with) {
    std::u32string orig = doc->text(a, b), w = with;
    auto isUp = [](char32_t c) { return c < 0x10000 && iswupper((wint_t)c); };
    bool allUp = orig.size() > 1, firstUp = !orig.empty() && isUp(orig[0]);
    for (char32_t c : orig)
        if (iswalpha((wint_t)c) && !isUp(c)) allUp = false;
    if (allUp) {
        for (auto& c : w) c = (char32_t)towupper((wint_t)c);
    } else if (firstUp && !w.empty()) {
        w[0] = (char32_t)towupper((wint_t)w[0]);
    }
    uint8_t at = a.o < (int)doc->paras[a.p].t.size() ? (uint8_t)(doc->paras[a.p].t[a.o].a & ~A_REV) : 0;
    beginEdit(0, a.p, b.p);
    doc->erase(a, b);
    Pos e = doc->insert(a, Document::fragFromText(w, at), false);
    selOn = false;
    cur = e;
    afterEdit();
}

// ================================================================ regular expressions
// one paragraph at a time with std::wregex (UTF-16); index maps convert back to characters
static std::wstring toW16(const std::vector<Ch>& t, std::vector<int>& idx) {
    std::wstring w;
    idx.clear();
    w.reserve(t.size());
    for (int i = 0; i < (int)t.size(); ++i) {
        char32_t c = t[i].c;
        if (isNoteRef(c)) c = 0xFFFC;
        if (c >= 0x10000) {
            c -= 0x10000;
            w += (wchar_t)(0xD800 + (c >> 10));
            w += (wchar_t)(0xDC00 + (c & 0x3FF));
            idx.push_back(i);
            idx.push_back(i);
        } else {
            w += (wchar_t)c;
            idx.push_back(i);
        }
    }
    idx.push_back((int)t.size());
    return w;
}

static std::u32string fromW16(const std::wstring& w) {
    std::u32string s;
    for (size_t i = 0; i < w.size(); ++i) {
        char32_t c = (char32_t)(unsigned short)w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size()) {
            c = 0x10000 + ((c - 0xD800) << 10) + ((char32_t)(unsigned short)w[i + 1] - 0xDC00);
            ++i;
        }
        s += c;
    }
    return s;
}

bool Editor::regexFind(Pos start) {
    std::wregex re;
    try {
        std::wstring pat;
        std::vector<int> dummy;
        std::vector<Ch> pc;
        for (char32_t c : find.text) pc.push_back(Ch{c, 0});
        pat = toW16(pc, dummy);
        if (find.wholeWord) pat = L"\\b(?:" + pat + L")\\b";
        auto flags = std::regex_constants::ECMAScript;
        if (!find.matchCase) flags |= std::regex_constants::icase;
        re.assign(pat, flags);
    } catch (const std::regex_error& e) {
        find.error = U"Bad regular expression";
        return false;
    }
    std::wstring repl;
    for (char32_t c : find.repl) {
        if (c >= 0x10000) {
            c -= 0x10000;
            repl += (wchar_t)(0xD800 + (c >> 10));
            repl += (wchar_t)(0xDC00 + (c & 0x3FF));
        } else repl += (wchar_t)c;
    }
    std::vector<int> idx;
    auto take = [&](int p, const std::wsmatch& m, const std::wstring& w) {
        int a = idx[m[0].first - w.cbegin()], b = idx[m[0].second - w.cbegin()];
        selSticky = false;
        matchA_ = Pos{p, a};
        matchB_ = Pos{p, b};
        pendingRepl_ = fromW16(m.format(repl));
        if (find.backward) {
            anchor = matchB_;
            cur = matchA_;
        } else {
            anchor = matchA_;
            cur = matchB_;
        }
        selOn = true;
        goalCol = -1;
        (void)w;
        return true;
    };
    const int np = (int)doc->paras.size();
    try {
        if (!find.backward) {
            for (int p = start.p; p < np; ++p) {
                std::wstring w = toW16(doc->paras[p].t, idx);
                // first UTF-16 index at or after the start offset
                size_t from = 0;
                if (p == start.p)
                    while (from < w.size() && idx[from] < start.o) ++from;
                std::wsmatch m;
                auto it = w.cbegin() + from;
                auto fl = from ? std::regex_constants::match_prev_avail : std::regex_constants::match_default;
                while (std::regex_search(it, w.cend(), m, re, fl)) {
                    if (m.length(0) > 0) return take(p, m, w);
                    if (m[0].second == w.cend()) break;
                    it = m[0].second + 1;
                    fl = std::regex_constants::match_prev_avail;
                }
            }
        } else {
            for (int p = start.p; p >= 0; --p) {
                std::wstring w = toW16(doc->paras[p].t, idx);
                int limit = p == start.p ? start.o : (int)doc->paras[p].t.size() + 1;
                std::wsmatch last;
                bool have = false;
                for (auto it = std::wsregex_iterator(w.begin(), w.end(), re); it != std::wsregex_iterator(); ++it) {
                    if (it->length(0) == 0) continue;
                    if (idx[(*it)[0].first - w.cbegin()] >= limit) break;
                    last = *it;
                    have = true;
                }
                if (have) return take(p, last, w);
            }
        }
    } catch (const std::regex_error&) {
        find.error = U"Regular expression too complex";
    }
    return false;
}

// ================================================================ tables
static void tableRows(const Document& d, int t0, int t1, std::vector<std::pair<int, int>>& rows) {
    rows.clear();
    for (int p = t0; p <= t1;) {
        int q = p;
        while (q + 1 <= t1 && d.paras[q + 1].row == d.paras[p].row) ++q;
        rows.push_back({p, q});
        p = q + 1;
    }
}

void Editor::insertTable(int rows, int cols, int totalWidth) {
    rows = std::clamp(rows, 1, 200);
    cols = std::clamp(cols, 1, 30);
    int W = totalWidth > 0 ? totalWidth : doc->set.width();
    TableDef def;
    def.border = 1;
    int w = std::max(3, (W - (cols + 1)) / cols);
    def.widths.assign(cols, (int16_t)w);
    int id = doc->addTable(def);
    int at = cur.p + 1;
    if (doc->paras[cur.p].table) {  // inside a table: put the new one after it
        int a, b;
        doc->tableRange(cur.p, a, b);
        at = b + 1;
    }
    std::vector<Para> ps;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            Para P;
            P.table = (uint16_t)id;
            P.row = (uint16_t)r;
            P.col = (uint8_t)c;
            ps.push_back(P);
        }
    // keep a body paragraph after the table so there is somewhere to type
    if (at >= (int)doc->paras.size() || doc->paras[at].table) ps.push_back(Para{});
    beginEdit(0, cur.p, std::max(cur.p, at - 1));  // the snapshot must reach the insertion point
    doc->insertParas(at, ps);
    selOn = false;
    cur = Pos{at, 0};
    afterEdit();
}

bool Editor::nextCell(int dir) {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return false;
    const Para& P = doc->paras[cur.p];
    int p = cur.p;
    if (dir > 0) {
        while (p <= t1 && doc->paras[p].row == P.row && doc->paras[p].col == P.col) ++p;
        if (p > t1) {  // Tab in the last cell: add a row
            tableInsertRow(true);
            return true;
        }
    } else {
        while (p >= t0 && doc->paras[p].row == P.row && doc->paras[p].col == P.col) --p;
        if (p < t0) return false;
        // first paragraph of that cell
        while (p > t0 && doc->paras[p - 1].row == doc->paras[p].row && doc->paras[p - 1].col == doc->paras[p].col) --p;
    }
    selOn = false;
    moveTo(Pos{p, 0}, false);
    return true;
}

void Editor::tableInsertRow(bool below) {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return;
    std::vector<std::pair<int, int>> rows;
    tableRows(*doc, t0, t1, rows);
    int ri = 0;
    for (int i = 0; i < (int)rows.size(); ++i)
        if (cur.p >= rows[i].first && cur.p <= rows[i].second) ri = i;
    const Para& P = doc->paras[cur.p];
    const TableDef* def = doc->tableOf(P);
    int ncol = def ? (int)def->widths.size() : 1;
    int at = below ? rows[ri].second + 1 : rows[ri].first;
    beginEdit(0, t0, t1);
    std::vector<Para> ps;
    for (int c = 0; c < ncol; ++c) {
        Para np;
        np.table = P.table;
        np.col = (uint8_t)c;
        ps.push_back(np);
    }
    doc->insertParas(at, ps);
    // renumber all rows of the table
    int t1n = t1 + ncol;
    tableRows(*doc, t0, t1n, rows);  // the new row has row 0 so it groups on its own unless equal to a neighbour
    int r = 0;
    for (int p = t0; p <= t1n;) {
        int q = p;
        bool isNew = p == at;
        if (isNew) q = at + ncol - 1;
        else
            while (q + 1 <= t1n && q + 1 != at && doc->paras[q + 1].row == doc->paras[p].row) ++q;
        for (int k = p; k <= q; ++k) doc->paras[k].row = (uint16_t)r;
        ++r;
        p = q + 1;
    }
    doc->touchParas(t0, t1n);
    selOn = false;
    cur = Pos{at, 0};
    afterEdit();
}

void Editor::tableDeleteRow() {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return;
    std::vector<std::pair<int, int>> rows;
    tableRows(*doc, t0, t1, rows);
    if (rows.size() <= 1) {
        tableDelete();
        return;
    }
    int ri = 0;
    for (int i = 0; i < (int)rows.size(); ++i)
        if (cur.p >= rows[i].first && cur.p <= rows[i].second) ri = i;
    beginEdit(0, t0, t1);
    int a = rows[ri].first, n = rows[ri].second - rows[ri].first + 1;
    doc->eraseParas(a, n);
    selOn = false;
    cur = doc->clamp(Pos{std::min(a, t1 - n), 0});
    afterEdit();
}

void Editor::tableSetWidths(const std::vector<int16_t>& widths) {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1) || widths.empty()) return;
    const TableDef* old = doc->tableOf(doc->paras[cur.p]);
    TableDef def;
    def.border = old ? old->border : 1;
    def.widths = widths;
    for (auto& w : def.widths) w = (int16_t)std::clamp((int)w, 2, 200);
    beginEdit(0, t0, t1);
    int id = doc->addTable(def);
    for (int p = t0; p <= t1; ++p) doc->paras[p].table = (uint16_t)id;
    doc->touchParas(t0, t1);
    afterEdit();
}

void Editor::tableSetBorder(int border) {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return;
    const TableDef* old = doc->tableOf(doc->paras[cur.p]);
    if (!old) return;
    TableDef def = *old;
    def.border = (uint8_t)std::clamp(border, 0, 2);
    beginEdit(0, t0, t1);
    int id = doc->addTable(def);
    for (int p = t0; p <= t1; ++p) doc->paras[p].table = (uint16_t)id;
    doc->touchParas(t0, t1);
    afterEdit();
}

void Editor::tableInsertCol(bool right) {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return;
    const Para& P = doc->paras[cur.p];
    const TableDef* old = doc->tableOf(P);
    if (!old) return;
    int C = P.col, nc = right ? C + 1 : C;
    TableDef def = *old;
    int w = def.widths[std::min(C, (int)def.widths.size() - 1)];
    int half = std::max(3, w / 2);
    if (C < (int)def.widths.size()) def.widths[C] = (int16_t)std::max(3, w - half - 1);
    def.widths.insert(def.widths.begin() + std::min(nc, (int)def.widths.size()), (int16_t)half);
    beginEdit(0, t0, t1);
    int id = doc->addTable(def);
    std::vector<std::pair<int, int>> rows;
    tableRows(*doc, t0, t1, rows);
    int added = 0;
    for (int i = (int)rows.size() - 1; i >= 0; --i) {
        int a = rows[i].first, b = rows[i].second;
        int at = b + 1;
        for (int p = a; p <= b; ++p)
            if (doc->paras[p].col >= nc) {
                at = p;
                break;
            }
        for (int p = a; p <= b; ++p)
            if (doc->paras[p].col >= nc) doc->paras[p].col++;
        Para np;
        np.row = doc->paras[a].row;
        np.col = (uint8_t)nc;
        doc->insertParas(at, {np});
        ++added;
    }
    for (int p = t0; p <= t1 + added; ++p) doc->paras[p].table = (uint16_t)id;
    doc->touchParas(t0, t1 + added);
    afterEdit();
}

void Editor::tableDeleteCol() {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return;
    const Para& P = doc->paras[cur.p];
    const TableDef* old = doc->tableOf(P);
    if (!old || old->widths.size() <= 1) {
        tableDelete();
        return;
    }
    int C = P.col;
    TableDef def = *old;
    if (C < (int)def.widths.size()) def.widths.erase(def.widths.begin() + C);
    beginEdit(0, t0, t1);
    int id = doc->addTable(def);
    int removed = 0;
    for (int p = t1; p >= t0; --p) {
        if (doc->paras[p].col == C) {
            doc->eraseParas(p, 1);
            ++removed;
        }
    }
    int t1n = t1 - removed;
    for (int p = t0; p <= t1n; ++p) {
        doc->paras[p].table = (uint16_t)id;
        if (doc->paras[p].col > C) doc->paras[p].col--;
    }
    doc->touchParas(t0, std::max(t0, t1n));
    selOn = false;
    cur = doc->clamp(Pos{std::min(cur.p, t1n), 0});
    afterEdit();
}

void Editor::tableDelete() {
    int t0, t1;
    if (!doc->tableRange(cur.p, t0, t1)) return;
    beginEdit(0, t0, t1);
    doc->eraseParas(t0, t1 - t0 + 1);
    selOn = false;
    cur = doc->clamp(Pos{t0, 0});
    afterEdit();
}

// ================================================================ columns, tab stops, notes
static void paraRange(const Editor& e, bool toEnd, int& p0, int& p1) {
    Pos a = e.cur, b = e.cur;
    if (e.hasSel()) e.selRange(a, b);
    p0 = a.p;
    p1 = (e.hasSel() || !toEnd) ? b.p : (int)e.doc->paras.size() - 1;
}

void Editor::setColumns(int n, bool toEnd) {
    int p0, p1;
    paraRange(*this, toEnd, p0, p1);
    beginEdit(0, p0, p1);
    for (int p = p0; p <= p1; ++p)
        if (!doc->paras[p].table) doc->paras[p].ncols = (uint8_t)(n >= 2 ? std::min(n, 9) : 0);
    doc->touchParas(p0, p1);
    afterEdit();
}

void Editor::setTabStops(const std::vector<TabStop>& stops, bool toEnd) {
    std::vector<TabStop> st = stops;
    std::sort(st.begin(), st.end(), [](const TabStop& a, const TabStop& b) { return a.pos < b.pos; });
    st.erase(std::unique(st.begin(), st.end(), [](const TabStop& a, const TabStop& b) { return a.pos == b.pos; }), st.end());
    int id = doc->addTabSet(st);
    int p0, p1;
    paraRange(*this, toEnd, p0, p1);
    beginEdit(0, p0, p1);
    for (int p = p0; p <= p1; ++p) doc->paras[p].tabSet = (uint16_t)id;
    doc->touchParas(p0, p1);
    afterEdit();
}

int Editor::insertFootnote(const Frag& text) {
    int id = doc->newNote(text);
    bool ov = overwrite;
    overwrite = false;
    typeChar(NOTE_BASE + (char32_t)id);
    overwrite = ov;
    return id;
}

int Editor::footnoteAt() const {
    const auto& t = doc->paras[cur.p].t;
    if (cur.o < (int)t.size() && isNoteRef(t[cur.o].c)) return (int)(t[cur.o].c - NOTE_BASE);
    if (cur.o > 0 && cur.o <= (int)t.size() && isNoteRef(t[cur.o - 1].c)) return (int)(t[cur.o - 1].c - NOTE_BASE);
    return 0;
}

void Editor::setFootnoteText(int id, const Frag& text) {
    Frag t = text.empty() ? Frag(1) : text;
    doc->pushNoteUndo(cur, id);  // undoable like any other edit
    lastEditKind_ = 0;
    doc->notes[id] = std::move(t);
    doc->touch();
}

// ================================================================ column selection
// first offset of paragraph p whose screen column (as colOf reports it: indent, alignment and
// table/newspaper column offsets included) is at or past col
int Editor::offsetForCol(int p, int col) const {
    int n = (int)doc->paras[p].t.size();
    for (int i = 0; i < n; ++i)
        if (lay.colOf(*doc, Pos{p, i}) >= col) return i;
    return n;
}

bool Editor::colRect(int& p0, int& p1, int& c0, int& c1) const {
    if (!colSel || !hasSel()) return false;
    Editor& self = const_cast<Editor&>(*this);
    self.ensureLayout();
    int ca = lay.colOf(*doc, anchor), cb = lay.colOf(*doc, cur);
    if (goalCol > cb) cb = goalCol;  // moved down through a shorter line: the block keeps its width
    p0 = std::min(anchor.p, cur.p);
    p1 = std::max(anchor.p, cur.p);
    c0 = std::min(ca, cb);
    c1 = std::max(ca, cb);
    if (c1 == c0) ++c1;
    return true;
}

bool Editor::inColRect(int p, int col) const {
    int p0, p1, c0, c1;
    if (!colRect(p0, p1, c0, c1)) return false;
    return p >= p0 && p <= p1 && col >= c0 && col < c1;
}

std::u32string Editor::colText() const {
    int p0, p1, c0, c1;
    if (!colRect(p0, p1, c0, c1)) return U"";
    std::u32string out;
    for (int p = p0; p <= p1; ++p) {
        int a = offsetForCol(p, c0), b = offsetForCol(p, c1);
        for (int i = a; i < b; ++i) out += doc->paras[p].t[i].c;
        if (p < p1) out += U'\n';
    }
    return out;
}

void Editor::colDelete() {
    int p0, p1, c0, c1;
    if (!colRect(p0, p1, c0, c1)) return;
    beginEdit(0, p0, p1);
    for (int p = p0; p <= p1; ++p) {
        int a = offsetForCol(p, c0), b = offsetForCol(p, c1);
        if (b > a) doc->erase(Pos{p, a}, Pos{p, b});
    }
    selOn = false;
    cur = doc->clamp(Pos{p0, offsetForCol(p0, c0)});
    afterEdit();
}

void Editor::colPaste(const std::u32string& text) {
    std::vector<std::u32string> ls(1);
    for (char32_t c : text) {
        if (c == U'\r') continue;
        if (c == U'\n') ls.emplace_back();
        else ls.back() += c;
    }
    if (ls.size() > 1 && ls.back().empty()) ls.pop_back();
    ensureLayout();
    int col = lay.colOf(*doc, cur);
    int p0 = cur.p;
    int last = std::min((int)doc->paras.size() - 1, p0 + (int)ls.size() - 1);
    beginEdit(0, p0, last);
    int need = p0 + (int)ls.size() - (int)doc->paras.size();
    if (need > 0) doc->insertParas((int)doc->paras.size(), std::vector<Para>(need));
    for (int i = 0; i < (int)ls.size(); ++i) {
        int p = p0 + i;
        // pad short lines with spaces up to the column
        Para& P = doc->paras[p];
        ensureLayout();
        int w = lay.colOf(*doc, Pos{p, (int)P.t.size()});
        if (w < col) {
            Frag pad(1);
            for (int k = w; k < col; ++k) pad[0].t.push_back(Ch{U' ', 0});
            doc->insert(Pos{p, (int)P.t.size()}, pad, false);
        }
        int o = offsetForCol(p, col);
        Frag f(1);
        for (char32_t c : ls[i]) f[0].t.push_back(Ch{c, 0});
        doc->insert(Pos{p, o}, f, false);
    }
    selOn = false;
    afterEdit();
}

// ================================================================ 1.7: styles and outline
void Editor::setStyle(int style, bool toEnd) {
    if (style < 0 || style >= (int)doc->styles.size()) return;
    int p0, p1;
    paraRange(*this, toEnd, p0, p1);
    beginEdit(0, p0, p1);
    const StyleDef& sd = doc->styles[style];
    for (int p = p0; p <= p1; ++p) {
        Para& P = doc->paras[p];
        P.style = (uint8_t)style;
        P.align = sd.align;  // the style's paragraph look (the formatting of the text comes from it as drawn)
        P.indL = sd.indL;
        P.indR = sd.indR;
    }
    doc->touchParas(p0, p1);
    afterEdit();
}

int Editor::styleAt() const { return doc->paras[cur.p].style < doc->styles.size() ? doc->paras[cur.p].style : 0; }
int Editor::headingLevelAt() const { return doc->levelOf(doc->paras[cur.p]); }

std::vector<Editor::OutlineItem> Editor::outline() const {
    std::vector<OutlineItem> v;
    for (int p = 0; p < (int)doc->paras.size(); ++p) {
        const Para& P = doc->paras[p];
        int lv = doc->levelOf(P);
        if (!lv) continue;
        OutlineItem it{p, lv, U""};
        for (const Ch& c : P.t)
            if (!isSpecialChar(c.c) && !(c.a & A_DEL)) it.text += c.c == U'\t' ? U' ' : (char32_t)c.c;
        v.push_back(it);
    }
    return v;
}

// the heading at or above paragraph p, and the last paragraph of its section (up to the next
// heading of the same or a higher level); false if p is above every heading
static bool sectionOf(const Document& d, int p, int& s, int& e) {
    s = p;
    while (s >= 0 && !d.levelOf(d.paras[s])) --s;
    if (s < 0) return false;
    int lv = d.levelOf(d.paras[s]);
    e = s + 1;
    while (e < (int)d.paras.size()) {
        int l2 = d.levelOf(d.paras[e]);
        if (l2 && l2 <= lv) break;
        ++e;
    }
    --e;
    return true;
}

// a boundary between paragraphs at / before `at` that does not cut through a table
static bool cleanBoundary(const Document& d, int at) {
    if (at <= 0 || at >= (int)d.paras.size()) return true;
    return !(d.paras[at].table && d.paras[at].table == d.paras[at - 1].table);
}

bool Editor::outlineMove(int dir) {
    int s, e;
    if (!sectionOf(*doc, cur.p, s, e) || doc->paras[s].table) return false;
    int lv = doc->levelOf(doc->paras[s]);
    int n = (int)doc->paras.size();
    int from, to;  // the two neighbouring blocks [from, s-1] + [s, e]  or  [s, e] + [e+1, to]
    if (dir < 0) {
        int q = s - 1;
        while (q >= 0 && !(doc->levelOf(doc->paras[q]) && doc->levelOf(doc->paras[q]) <= lv)) --q;
        if (q < 0) return false;
        from = q;
        to = e;
    } else {
        if (e + 1 >= n) return false;
        int s2, e2;
        if (!sectionOf(*doc, e + 1, s2, e2) || s2 != e + 1) return false;
        from = s;
        to = e2;
    }
    if (!cleanBoundary(*doc, from) || !cleanBoundary(*doc, to + 1) || !cleanBoundary(*doc, s) || !cleanBoundary(*doc, e + 1)) return false;
    int mid = dir < 0 ? s : e + 1;  // the blocks [from, mid-1] and [mid, to] trade places
    beginEdit(0, from, to);
    std::vector<Para> a(doc->paras.begin() + from, doc->paras.begin() + mid), b(doc->paras.begin() + mid, doc->paras.begin() + to + 1);
    int curOff = cur.p - s, curO = cur.o;
    doc->eraseParas(from, to - from + 1);
    std::vector<Para> sw = b;
    sw.insert(sw.end(), a.begin(), a.end());
    doc->insertParas(from, sw);
    int newS = dir < 0 ? from : from + (int)b.size();
    selOn = false;
    cur = doc->clamp(Pos{newS + curOff, curO});
    afterEdit();
    return true;
}

// the style for a heading level (built-in Heading 1-4, added Heading 5-9)
static int headingStyle(Document& d, int level) {
    if (level >= 1 && level <= 4) return STY_HEADING1 + level - 1;
    StyleDef sd;
    sd.name = U"Heading " + std::u32string(1, (char32_t)(U'0' + level));
    sd.attr = A_ITALIC;
    sd.level = (uint8_t)level;
    return d.addStyle(sd);
}

bool Editor::outlineLevel(int delta) {
    int p0, p1;
    paraRange(*this, false, p0, p1);
    bool any = false;
    for (int p = p0; p <= p1; ++p)
        if (doc->levelOf(doc->paras[p])) any = true;
    if (!any) return false;
    beginEdit(0, p0, p1);
    for (int p = p0; p <= p1; ++p) {
        Para& P = doc->paras[p];
        int lv = doc->levelOf(P);
        if (!lv) continue;
        int nl = std::clamp(lv + delta, 1, 9);
        int st = headingStyle(*doc, nl);
        P.style = (uint8_t)st;
        P.align = doc->styles[st].align;
        P.indL = doc->styles[st].indL;
        P.indR = doc->styles[st].indR;
    }
    doc->touchParas(p0, p1);
    afterEdit();
    return true;
}

// Word 5's Library Number: "1." "1.1" "1.1.1" before every heading (off: take them away)
int Editor::renumberHeadings(bool on) {
    int first = -1, last = -1;
    for (int p = 0; p < (int)doc->paras.size(); ++p)
        if (doc->levelOf(doc->paras[p])) {
            if (first < 0) first = p;
            last = p;
        }
    if (first < 0) return 0;
    beginEdit(0, first, last);
    bool was = doc->set.trackChanges;
    doc->set.trackChanges = false;  // numbers are not revisions
    int counters[10] = {};
    int count = 0;
    for (int p = first; p <= last; ++p) {
        Para& P = doc->paras[p];
        int lv = doc->levelOf(P);
        if (!lv) continue;
        // an old number: digits and dots, then spaces
        size_t k = 0;
        bool digits = false;
        while (k < P.t.size() && ((P.t[k].c >= U'0' && P.t[k].c <= U'9') || (P.t[k].c == U'.' && digits))) {
            if (P.t[k].c != U'.') digits = true;
            ++k;
        }
        if (digits && k < P.t.size() && P.t[k].c == U' ') {
            while (k < P.t.size() && P.t[k].c == U' ') ++k;
            doc->erase(Pos{p, 0}, Pos{p, (int)k});
        }
        if (!on) continue;
        ++counters[lv];
        for (int q = lv + 1; q < 10; ++q) counters[q] = 0;
        std::u32string num;
        for (int q = 1; q <= lv; ++q) {
            if (q > 1) num += U'.';
            num += itou(std::max(1, counters[q]));
        }
        if (lv == 1) num += U'.';
        num += U' ';
        Frag f(1);
        for (char32_t c : num) f[0].t.push_back(Ch{c, 0});
        doc->insert(Pos{p, 0}, f, false);
        ++count;
    }
    doc->set.trackChanges = was;
    doc->touchParas(first, last);
    afterEdit();
    return count;
}

// ================================================================ 1.7: headers, footers, page numbers
void Editor::setHeader(bool footer, const Frag& text) {
    beginEdit(0, cur.p, cur.p);  // the snapshot keeps the settings (undo brings the old text back)
    std::vector<Para> t = text;
    for (Para& P : t) {  // header lines are plain paragraphs: no tables, notes or comments
        P.table = P.row = 0;
        P.col = P.ncols = 0;
        P.tabSet = 0;
        P.style = 0;
        P.pageBefore = false;
        P.t.erase(std::remove_if(P.t.begin(), P.t.end(), [](const Ch& c) { return isSpecialChar(c.c) && !isField(c.c); }), P.t.end());
        for (Ch& c : P.t) c.a &= A_FORMAT;
    }
    bool empty = true;
    for (const Para& P : t)
        if (!P.t.empty()) empty = false;
    if (empty) t.clear();
    (footer ? doc->set.footer : doc->set.header) = t;
    doc->touchParas(cur.p, cur.p);
    afterEdit();
}

void Editor::setPageNumbers(int pos, int start, int fmt) {
    beginEdit(0, cur.p, cur.p);
    doc->set.pageNumPos = (uint8_t)std::clamp(pos, 0, 8);
    doc->set.pageNumStart = std::max(0, start);
    doc->set.pageNumFmt = (uint8_t)std::clamp(fmt, 0, 2);
    doc->touchParas(cur.p, cur.p);
    afterEdit();
}

void Editor::setSkipFirstPage(bool on) {
    beginEdit(0, cur.p, cur.p);
    doc->set.hfSkipFirst = on;
    doc->touchParas(cur.p, cur.p);
    afterEdit();
}
