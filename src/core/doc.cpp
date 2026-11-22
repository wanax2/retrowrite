#include "doc.h"
#include <algorithm>
#include "revise.h"

static std::vector<StyleDef> builtinStyles() {
    std::vector<StyleDef> v(STY_BUILTIN);
    v[STY_NORMAL].name = U"Normal";
    v[STY_TITLE] = StyleDef{U"Title", A_BOLD, AL_CENTER, 0, 0, 0, 0};
    v[STY_HEADING1] = StyleDef{U"Heading 1", A_BOLD, AL_LEFT, 0, 0, 1, 1};
    v[STY_HEADING2] = StyleDef{U"Heading 2", A_BOLD, AL_LEFT, 0, 0, 2, 1};
    v[STY_HEADING3] = StyleDef{U"Heading 3", A_BOLD | A_ITALIC, AL_LEFT, 0, 0, 3, 0};
    v[STY_HEADING4] = StyleDef{U"Heading 4", A_ITALIC, AL_LEFT, 0, 0, 4, 0};
    v[STY_QUOTE] = StyleDef{U"Quote", A_ITALIC, AL_LEFT, 5, 5, 0, 0};
    return v;
}

Document::Document() {
    paras.resize(1);
    styles = builtinStyles();
}

static std::u32string lowerAscii(std::u32string s) {
    for (char32_t& c : s)
        if (c >= U'A' && c <= U'Z') c += 32;
    return s;
}

int Document::findStyle(const std::u32string& name) const {
    std::u32string n = lowerAscii(name);
    for (size_t i = 0; i < styles.size(); ++i)
        if (lowerAscii(styles[i].name) == n) return (int)i;
    return -1;
}

int Document::addStyle(const StyleDef& st) {
    int i = findStyle(st.name);
    if (i >= 0) {
        if (i >= STY_BUILTIN) styles[i] = st;  // a document's own definition replaces ours
        return i;
    }
    if (styles.size() >= 255) return 0;
    styles.push_back(st);
    return (int)styles.size() - 1;
}

int Document::newComment(const Comment& c) {
    int id = nextComment++;
    comments[id] = c;
    if (comments[id].text.empty()) comments[id].text.resize(1);
    return id;
}

void Document::track(Pos* p) { tracked_.push_back(p); }
void Document::untrack(Pos* p) {
    tracked_.erase(std::remove(tracked_.begin(), tracked_.end(), p), tracked_.end());
}

Pos Document::end() const {
    return Pos{(int)paras.size() - 1, (int)paras.back().t.size()};
}

Pos Document::clamp(Pos p) const {
    if (p.p < 0) return Pos{0, 0};
    if (p.p >= (int)paras.size()) return end();
    if (p.o < 0) p.o = 0;
    if (p.o > (int)paras[p.p].t.size()) p.o = (int)paras[p.p].t.size();
    return p;
}

void Document::clampTracked() {
    for (Pos* t : tracked_) *t = clamp(*t);
}

void Document::clear() {
    paras.assign(1, Para{});
    tabSets.clear();
    tables.clear();
    notes.clear();
    nextNote = 1;
    comments.clear();
    nextComment = 1;
    styles = builtinStyles();
    {  // a new document keeps the margins and tabs, not the old one's headers or revisions
        DocSettings fresh;
        fresh.marginL = set.marginL;
        fresh.marginR = set.marginR;
        fresh.tab = set.tab;
        fresh.linesPerPage = set.linesPerPage;
        set = fresh;
    }
    undoStack.clear();
    redoStack.clear();
    path.clear();
    fmt = FMT_NONE;
    dirty = false;
    ++version;
    journalAll();
    clampTracked();
}

Pos Document::insert(Pos at, const Frag& f0, bool inheritProps) {
    at = clamp(at);
    if (f0.empty()) return at;
    // track changes: the new text is marked inserted (deleted text in it is left out), and it goes
    // after deleted text right at the insertion point, so a replacement reads "old" then "new"
    Frag tf;
    const Frag* fp = &f0;
    std::vector<Pos*> carry;  // positions inside the deleted text skipped: they end up after the insertion
    if (set.trackChanges) {
        tf = f0;
        for (Para& Q : tf) {
            size_t k = 0;
            for (size_t i = 0; i < Q.t.size(); ++i) {
                Ch c = Q.t[i];
                if (c.a & A_DEL) continue;
                if (!isCommentRef(c.c)) c.a = (uint8_t)(c.a | A_INS);
                Q.t[k++] = c;
            }
            Q.t.resize(k);
        }
        fp = &tf;
        const auto& t0 = paras[at.p].t;
        int o = at.o;
        while (o < (int)t0.size() && (t0[o].a & A_DEL)) ++o;
        if (o != at.o) {
            for (Pos* tp : tracked_)
                if (tp->p == at.p && tp->o >= at.o && tp->o < o) carry.push_back(tp);
            at.o = o;
        }
    }
    const Frag& f = *fp;
    Para& P = paras[at.p];
    std::vector<Ch> tail(P.t.begin() + at.o, P.t.end());
    Para base = P;  // props template
    P.t.resize(at.o);
    P.t.insert(P.t.end(), f[0].t.begin(), f[0].t.end());
    Pos endPos;
    if (f.size() == 1) {
        endPos = Pos{at.p, (int)P.t.size()};
        P.t.insert(P.t.end(), tail.begin(), tail.end());
    } else {
        std::vector<Para> mid;
        for (size_t i = 1; i < f.size(); ++i) {
            Para np = f[i];
            if (inheritProps) {
                np.align = base.align;
                np.indL = base.indL;
                np.indR = base.indR;
                np.pageBefore = false;
                np.tabSet = base.tabSet;
                np.ncols = base.ncols;
            }
            if (base.table) {  // everything typed or pasted into a table cell stays in that cell
                np.table = base.table;
                np.row = base.row;
                np.col = base.col;
                np.pageBefore = false;
            } else if (np.table && i + 1 == f.size()) {
                // a pasted table must not swallow the rest of this paragraph: add a body paragraph
                mid.push_back(std::move(np));
                np = Para{};
                np.align = base.align;
                np.indL = base.indL;
                np.indR = base.indR;
                np.tabSet = base.tabSet;
                np.ncols = base.ncols;
            }
            mid.push_back(std::move(np));
        }
        endPos = Pos{at.p + (int)mid.size(), (int)mid.back().t.size()};
        mid.back().t.insert(mid.back().t.end(), tail.begin(), tail.end());
        paras.insert(paras.begin() + at.p + 1, mid.begin(), mid.end());
    }
    splice(at.p, 1, 1 + (endPos.p - at.p));
    // adjust tracked positions
    for (Pos* t : tracked_) {
        if (t->p == at.p && t->o >= at.o) {
            int d = t->o - at.o;
            *t = Pos{endPos.p, endPos.o + d};
        } else if (t->p > at.p) {
            t->p += endPos.p - at.p;
        }
    }
    for (Pos* t : carry) *t = endPos;
    dirty = true;
    ++version;
    return endPos;
}

// track changes: mark [a,b) deleted. Text that is itself an insertion is really removed, so is a
// paragraph break next to a paragraph that was wholly inserted (in the same table cell / region);
// other breaks stay (paragraph breaks are not revisions). Comment anchors are left alone.
// Returns false when the range holds no characters at all (just breaks): the caller joins them.
static bool trackedErase(Document& d, Pos a, Pos b) {
    struct Part {
        int s, e;
        bool allIns;
    };
    std::vector<Part> parts;
    bool any = false;
    for (int p = a.p; p <= b.p; ++p) {
        const auto& t = d.paras[p].t;
        Part pt{p == a.p ? a.o : 0, p == b.p ? b.o : (int)t.size(), false};
        if (pt.e > pt.s) {
            any = true;
            pt.allIns = true;
            for (int i = pt.s; i < pt.e && pt.allIns; ++i)
                if (!(t[i].a & A_INS) && !isCommentRef(t[i].c)) pt.allIns = false;
        }
        parts.push_back(pt);
    }
    if (!any) return false;
    auto joins = [&](int p) {  // the break after paragraph p goes
        const Part &L = parts[p - a.p], &R = parts[p + 1 - a.p];
        if (!d.paras[p].sameRegion(d.paras[p + 1])) return false;
        return (L.s == 0 && L.allIns) || (R.e == (int)d.paras[p + 1].t.size() && R.allIns);
    };
    std::vector<char> join(parts.size(), 0);
    for (int p = a.p; p < b.p; ++p) join[p - a.p] = joins(p);
    RawEdit raw(d);
    for (int p = b.p; p >= a.p; --p) {
        const Part& pt = parts[p - a.p];
        bool marked = false;
        int i = pt.e;
        while (i > pt.s) {
            auto& t = d.paras[p].t;
            const Ch c = t[i - 1];
            if ((c.a & A_INS) && !isCommentRef(c.c)) {
                int j = i - 1;
                while (j > pt.s && (t[j - 1].a & A_INS) && !isCommentRef(t[j - 1].c)) --j;
                d.erase(Pos{p, j}, Pos{p, i});
                i = j;
                continue;
            }
            if (!isCommentRef(c.c) && !(c.a & A_DEL)) {
                t[i - 1].a = (uint8_t)(c.a | A_DEL);
                marked = true;
            }
            --i;
        }
        if (marked) d.touchParas(p, p);
        if (p > a.p && join[p - 1 - a.p]) d.erase(Pos{p - 1, (int)d.paras[p - 1].t.size()}, Pos{p, 0});
    }
    return true;
}

// erase that never merges paragraphs of different table cells: the range is cut into runs of
// paragraphs from the same region and each run is erased on its own (last first)
void Document::erase(Pos a, Pos b) {
    a = clamp(a);
    b = clamp(b);
    if (b < a) std::swap(a, b);
    if (a == b) return;
    if (set.trackChanges && trackedErase(*this, a, b)) return;
    bool mixed = false;
    for (int p = a.p + 1; p <= b.p && !mixed; ++p)
        if (!paras[p].sameRegion(paras[p - 1])) mixed = true;
    if (!mixed) {
        eraseSimple(a, b);
        return;
    }
    std::vector<std::pair<Pos, Pos>> runs;
    Pos rs = a;
    for (int p = a.p; p <= b.p; ++p) {
        bool last = p == b.p || !paras[p + 1].sameRegion(paras[p]);
        if (!last) continue;
        Pos re = p == b.p ? b : Pos{p, (int)paras[p].t.size()};
        if (rs < re) runs.push_back({rs, re});
        if (p < b.p) rs = Pos{p + 1, 0};
    }
    for (auto it = runs.rbegin(); it != runs.rend(); ++it) eraseSimple(it->first, it->second);
}

void Document::eraseSimple(Pos a, Pos b) {
    if (a == b) return;
    if (a.p == b.p) {
        auto& t = paras[a.p].t;
        t.erase(t.begin() + a.o, t.begin() + b.o);
    } else {
        Para& A = paras[a.p];
        A.t.resize(a.o);
        A.t.insert(A.t.end(), paras[b.p].t.begin() + b.o, paras[b.p].t.end());
        paras.erase(paras.begin() + a.p + 1, paras.begin() + b.p + 1);
    }
    splice(a.p, b.p - a.p + 1, 1);
    for (Pos* t : tracked_) {
        if (*t <= a) continue;
        if (*t <= b) {
            *t = a;
        } else if (t->p == b.p) {
            *t = Pos{a.p, a.o + (t->o - b.o)};
        } else {
            t->p -= (b.p - a.p);
        }
    }
    dirty = true;
    ++version;
}

int Document::addTabSet(const std::vector<TabStop>& stops) {
    if (stops.empty()) return 0;
    for (size_t i = 0; i < tabSets.size(); ++i)
        if (tabSets[i] == stops) return (int)i + 1;
    tabSets.push_back(stops);
    return (int)tabSets.size();
}

int Document::addTable(const TableDef& def) {
    tables.push_back(def);
    return (int)tables.size();
}

int Document::newNote(const std::vector<Para>& text) {
    int id = nextNote++;
    notes[id] = text.empty() ? std::vector<Para>(1) : text;
    return id;
}

bool Document::tableRange(int p, int& first, int& last) const {
    if (p < 0 || p >= (int)paras.size() || !paras[p].table) return false;
    int t = paras[p].table;
    first = last = p;
    while (first > 0 && paras[first - 1].table == t) --first;
    while (last + 1 < (int)paras.size() && paras[last + 1].table == t) ++last;
    return true;
}

void Document::insertParas(int at, const std::vector<Para>& ps) {
    if (ps.empty()) return;
    at = std::clamp(at, 0, (int)paras.size());
    paras.insert(paras.begin() + at, ps.begin(), ps.end());
    int n = (int)ps.size();
    splice(at, 0, n);
    for (Pos* t : tracked_)
        if (t->p >= at) t->p += n;
    dirty = true;
    ++version;
}

void Document::eraseParas(int at, int n) {
    if (n <= 0 || at < 0 || at >= (int)paras.size()) return;
    n = std::min(n, (int)paras.size() - at);
    paras.erase(paras.begin() + at, paras.begin() + at + n);
    bool empty = paras.empty();
    if (empty) paras.resize(1);
    splice(at, n, empty ? 1 : 0);
    for (Pos* t : tracked_) {
        if (t->p >= at + n) t->p -= n;
        else if (t->p >= at) *t = Pos{std::min(at, (int)paras.size() - 1), 0};
    }
    clampTracked();
    dirty = true;
    ++version;
}

Frag Document::extract(Pos a, Pos b) const {
    a = clamp(a);
    b = clamp(b);
    if (b < a) std::swap(a, b);
    Frag f;
    if (a.p == b.p) {
        Para p = paras[a.p];
        p.t.assign(paras[a.p].t.begin() + a.o, paras[a.p].t.begin() + b.o);
        p.pageBefore = false;
        f.push_back(std::move(p));
        return f;
    }
    Para first = paras[a.p];
    first.t.assign(paras[a.p].t.begin() + a.o, paras[a.p].t.end());
    if (a.o != 0) first.pageBefore = false;
    f.push_back(std::move(first));
    for (int i = a.p + 1; i < b.p; ++i) f.push_back(paras[i]);
    Para last = paras[b.p];
    last.t.assign(paras[b.p].t.begin(), paras[b.p].t.begin() + b.o);
    f.push_back(std::move(last));
    return f;
}

void Document::splice(int at, int removed, int inserted) {
    if (at < synDirty) synDirty = at;
    if (journalOverflow) return;
    if (journal.size() > 4096) {
        journalAll();
        return;
    }
    journal.push_back(Splice{at, removed, inserted});
}

void Document::journalAll() {
    synDirty = 0;
    journal.clear();
    journalOverflow = true;  // layout must rebuild from scratch
}

static size_t snapChars(const Document::Snap& s) {
    size_t n = s.paras.size();
    for (const Para& p : s.paras) n += p.t.size();
    return n;
}

static Document::Snap takeSnap(const std::vector<Para>& paras, const DocSettings& set, Pos cur, int p0, int count) {
    Document::Snap s;
    s.p0 = p0;
    s.count = count;
    s.total = (int)paras.size();
    s.paras.assign(paras.begin() + p0, paras.begin() + p0 + count);
    s.set = set;
    s.cur = cur;
    return s;
}

void Document::pushUndo(Pos cur, int p0, int p1) {
    int n = (int)paras.size();
    if (p1 < 0 || p1 >= n || p0 < 0 || p0 > p1) {
        p0 = 0;
        p1 = n - 1;
    }
    undoStack.push_back(takeSnap(paras, set, cur, p0, p1 - p0 + 1));
    // keep at most 500 levels and roughly 16M characters of history
    size_t total = 0;
    for (const Snap& s : undoStack) total += snapChars(s);
    while (undoStack.size() > 1 && (undoStack.size() > 500 || total > 16u * 1024 * 1024)) {
        total -= snapChars(undoStack.front());
        undoStack.erase(undoStack.begin());
    }
    redoStack.clear();
}

void Document::pushNoteUndo(Pos cur, int id) {
    Pos c = clamp(cur);
    pushUndo(c, c.p, c.p);
    Snap& s = undoStack.back();
    s.noteId = id;
    if (id < 0) {  // -id: a comment
        auto ct = comments.find(-id);
        s.note = ct != comments.end() ? ct->second.text : std::vector<Para>(1);
        return;
    }
    auto it = notes.find(id);
    s.note = it != notes.end() ? it->second : std::vector<Para>(1);
}

// put snapshot s back; returns the snapshot of what it replaced (for the other stack)
static Document::Snap restore(Document& d, Document::Snap&& s, Pos cur) {
    int n1 = (int)d.paras.size();
    int newCount = s.count + (n1 - s.total);
    if (newCount < 0 || s.p0 + newCount > n1) {  // should not happen; fall back to the whole document
        newCount = n1 - s.p0;
        if (newCount < 0) newCount = 0;
    }
    Document::Snap other = takeSnap(d.paras, d.set, cur, s.p0, newCount);
    if (s.noteId < 0) {  // comment text
        other.noteId = s.noteId;
        Comment& c = d.comments[-s.noteId];
        other.note = c.text;
        c.text = std::move(s.note);
    } else if (s.noteId) {
        other.noteId = s.noteId;
        auto it = d.notes.find(s.noteId);
        other.note = it != d.notes.end() ? it->second : std::vector<Para>(1);
        d.notes[s.noteId] = std::move(s.note);
    }
    d.paras.erase(d.paras.begin() + s.p0, d.paras.begin() + s.p0 + newCount);
    d.paras.insert(d.paras.begin() + s.p0, std::make_move_iterator(s.paras.begin()), std::make_move_iterator(s.paras.end()));
    if (d.paras.empty()) d.paras.resize(1);
    bool settingsChanged = d.set.marginL != s.set.marginL || d.set.marginR != s.set.marginR || d.set.tab != s.set.tab ||
                           d.set.linesPerPage != s.set.linesPerPage;
    d.set = s.set;
    d.splice(s.p0, newCount, s.count);
    if (settingsChanged || other.noteId > 0) d.journalAll();  // footnote length moves page breaks
    return other;
}

bool Document::undo(Pos& cur) {
    if (undoStack.empty()) return false;
    Snap s = std::move(undoStack.back());
    undoStack.pop_back();
    Pos target = s.cur;
    redoStack.push_back(restore(*this, std::move(s), cur));
    cur = clamp(target);
    clampTracked();
    dirty = true;
    ++version;
    return true;
}

bool Document::redo(Pos& cur) {
    if (redoStack.empty()) return false;
    Snap s = std::move(redoStack.back());
    redoStack.pop_back();
    Snap back = restore(*this, std::move(s), cur);
    undoStack.push_back(std::move(back));
    cur = clamp(cur);
    clampTracked();
    dirty = true;
    ++version;
    return true;
}

Frag Document::fragFromText(const std::u32string& s, uint8_t attr) {
    Frag f(1);
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c == U'\r') {
            if (i + 1 < s.size() && s[i + 1] == U'\n') ++i;
            f.emplace_back();
        } else if (c == U'\n') {
            f.emplace_back();
        } else if (c == U'\f') {
            if (!f.back().t.empty()) f.emplace_back();
            f.back().pageBefore = true;
        } else if (c != 0 && c != 0x1A) {  // keep other control chars (shown as CP437 glyphs)
            f.back().t.push_back(Ch{c, attr});
        }
    }
    return f;
}

std::u32string Document::fragText(const Frag& f, const char32_t* nl) {
    std::u32string s;
    for (size_t i = 0; i < f.size(); ++i) {
        if (i) s += nl;
        for (const Ch& c : f[i].t) s += c.c;
    }
    return s;
}

void Document::adopt(const Document& from, std::vector<Para>& ps) {
    std::map<int, int> tabMap, tblMap, noteMap;
    for (Para& P : ps) {
        if (P.tabSet) {
            auto it = tabMap.find(P.tabSet);
            if (it == tabMap.end()) {
                const std::vector<TabStop>* ts = from.tabsOf(P);
                it = tabMap.emplace(P.tabSet, ts ? addTabSet(*ts) : 0).first;
            }
            P.tabSet = (uint16_t)it->second;
        }
        if (P.table) {
            auto it = tblMap.find(P.table);
            if (it == tblMap.end()) {
                const TableDef* td = from.tableOf(P);
                it = tblMap.emplace(P.table, td ? addTable(*td) : 0).first;
            }
            P.table = (uint16_t)it->second;
        }
        if (P.style >= STY_BUILTIN && P.style < from.styles.size()) P.style = (uint8_t)addStyle(from.styles[P.style]);
        else if (P.style >= from.styles.size()) P.style = 0;
        for (Ch& c : P.t) {
            if (isCommentRef(c.c)) {
                int id = (int)(c.c - COMMENT_BASE);
                auto src = from.comments.find(id);
                c.c = COMMENT_BASE + (char32_t)newComment(src != from.comments.end() ? src->second : Comment());
                continue;
            }
            if (!isNoteRef(c.c)) continue;
            int id = (int)(c.c - NOTE_BASE);
            auto it = noteMap.find(id);
            if (it == noteMap.end()) {
                auto src = from.notes.find(id);
                it = noteMap.emplace(id, newNote(src != from.notes.end() ? src->second : std::vector<Para>(1))).first;
            }
            c.c = NOTE_BASE + (char32_t)it->second;
        }
    }
}

void Document::takeContent(Document&& from) {
    paras = std::move(from.paras);
    if (paras.empty()) paras.resize(1);
    set = from.set;
    tabSets = std::move(from.tabSets);
    tables = std::move(from.tables);
    notes = std::move(from.notes);
    nextNote = from.nextNote;
    comments = std::move(from.comments);
    nextComment = from.nextComment;
    styles = std::move(from.styles);
    if (styles.size() < STY_BUILTIN) styles = builtinStyles();
    journalAll();
    clampTracked();
    ++version;
}
