#include "layout.h"
#include <algorithm>

bool Layout::stale(const Document& d, const LayoutParams& lp) const {
    return doc_ != &d || version_ != d.version || nparas_ != d.paras.size() || lp.width != params.width ||
           lp.tab != params.tab || lp.wrap != params.wrap || lp.linesPerPage != params.linesPerPage ||
           lp.showPageLines != params.showPageLines;
}

// ---------------------------------------------------------------- widths and tabs

int Layout::widthFor(const Document& d, const Para& P) const {
    if (P.table) {
        const TableDef* t = d.tableOf(P);
        if (t && P.col < t->widths.size()) return std::max(2, (int)t->widths[P.col]);
        return 10;
    }
    if (P.ncols >= 2) return columnWidth(params.width, P.ncols);
    return params.width;
}

int Layout::tabAdvance(const Document& d, const Para& P, int i, int col) const {
    const int tab = std::max(1, params.tab);
    const std::vector<TabStop>* ts = d.tabsOf(P);
    if (!ts || ts->empty()) return (col / tab + 1) * tab;
    for (const TabStop& st : *ts) {
        if (st.pos <= col) continue;
        if (st.kind == TAB_LEFT) return st.pos;
        // width of the text after the tab, up to the next tab (or the decimal point)
        int n = (int)P.t.size(), w = 0, wdec = -1;
        for (int j = i + 1; j < n && P.t[j].c != U'\t'; ++j) {
            if (st.kind == TAB_DECIMAL && wdec < 0 && (P.t[j].c == U'.' || P.t[j].c == U',')) wdec = w;
            ++w;
        }
        int target = st.kind == TAB_RIGHT ? st.pos - w : st.kind == TAB_CENTER ? st.pos - w / 2 : st.pos - (wdec < 0 ? w : wdec);
        return std::max(col + 1, target);
    }
    return (col / tab + 1) * tab;  // past the last stop: the default interval
}

void Layout::wrapPara(const Document& d, const Para& P, std::vector<PLine>& out) const {
    out.clear();
    const LayoutParams& lp = params;
    const int n = (int)P.t.size();
    int indL = std::max(0, (int)P.indL), indR = std::max(0, (int)P.indR);
    int avail = widthFor(d, P) - indL - indR;
    if (avail < 4) avail = 4;
    if (n == 0) {
        out.push_back(PLine{0, 0, indL});
        return;
    }
    int s = 0;
    while (s < n) {
        int e = n;
        if (lp.wrap) {
            int col = indL, lastSpace = -1;
            int i = s;
            for (; i < n; ++i) {
                char32_t c = P.t[i].c;
                int nc = advanceAt(d, P, i, col);
                if (c == U' ' || c == U'\t') {
                    lastSpace = i;
                    col = nc;
                    continue;  // spaces may hang past the margin
                }
                if (nc - indL > avail && i > s) break;
                col = nc;
            }
            if (i < n) {
                e = (lastSpace >= s) ? lastSpace + 1 : i;
                if (e <= s) e = s + 1;
            }
        }
        // alignment
        int col = indL, w_end = indL;
        for (int k = s; k < e; ++k) {
            col = advanceAt(d, P, k, col);
            if (P.t[k].c != U' ' && P.t[k].c != U'\t') w_end = col;
        }
        int w = w_end - indL, col0 = indL;
        if (lp.wrap) {
            if (P.align == AL_CENTER) col0 = indL + std::max(0, (avail - w) / 2);
            else if (P.align == AL_RIGHT) col0 = indL + std::max(0, avail - w);
        }
        out.push_back(PLine{s, e, col0});
        s = e;
    }
}

// ---------------------------------------------------------------- build
void Layout::build(const Document& d, const LayoutParams& lp) {
    bool sameParams = lp.width == params.width && lp.tab == params.tab && lp.wrap == params.wrap &&
                      lp.linesPerPage == params.linesPerPage && lp.showPageLines == params.showPageLines;
    bool incremental = doc_ == &d && sameParams && !d.journalOverflow && journalBase_ == d.journalBase &&
                       journalSeen_ <= d.journal.size();
    params = lp;
    rebuiltParas = 0;
    std::vector<char> dirtyP;
    bool structural = !incremental;  // paragraphs inserted/removed since last build
    if (incremental) {
        for (size_t j = journalSeen_; j < d.journal.size(); ++j)
            if (d.journal[j].removed != d.journal[j].inserted) structural = true;
    }
    if (incremental) {
        dirtyP.assign(per_.size(), 0);
        for (size_t j = journalSeen_; j < d.journal.size(); ++j) {
            const Document::Splice& sp = d.journal[j];
            if (sp.at < 0 || sp.at + sp.removed > (int)per_.size()) {
                incremental = false;
                break;
            }
            per_.erase(per_.begin() + sp.at, per_.begin() + sp.at + sp.removed);
            per_.insert(per_.begin() + sp.at, sp.inserted, std::vector<PLine>());
            dirtyP.erase(dirtyP.begin() + sp.at, dirtyP.begin() + sp.at + sp.removed);
            dirtyP.insert(dirtyP.begin() + sp.at, sp.inserted, (char)1);
        }
        if (per_.size() != d.paras.size()) incremental = false;
        if (incremental) {
            for (size_t j = journalSeen_; j < d.journal.size(); ++j) {
                const Document::Splice& sp = d.journal[j];
                hasNote_.erase(hasNote_.begin() + sp.at, hasNote_.begin() + std::min((int)hasNote_.size(), sp.at + sp.removed));
                hasNote_.insert(hasNote_.begin() + std::min((int)hasNote_.size(), sp.at), sp.inserted, (char)0);
            }
            if (hasNote_.size() != d.paras.size()) incremental = false;
        }
    }
    if (!incremental) {
        per_.assign(d.paras.size(), std::vector<PLine>());
        dirtyP.assign(d.paras.size(), (char)1);
        hasNote_.assign(d.paras.size(), (char)0);
    }
    // fast path: same paragraphs, and every rewrapped paragraph kept its line count and
    // page-break flag - patch the flat line list in place instead of rebuilding it
    bool inPlace = incremental && !structural && !special_ && !lines.empty() && paraFirst_.size() == d.paras.size();
    if (inPlace) {
        for (size_t i = 0; i < d.paras.size() && inPlace; ++i) {
            if (!dirtyP[i]) continue;
            const Para& P = d.paras[i];
            if (i >= pageBefore_.size() || (bool)P.pageBefore != (bool)pageBefore_[i] || P.table || P.ncols >= 2)
                inPlace = false;
        }
    }
    for (size_t i = 0; i < d.paras.size(); ++i) {
        if (!dirtyP[i]) continue;
        wrapPara(d, d.paras[i], per_[i]);  // the old line count is read from the flat list below
        char hn = 0;
        for (const Ch& c : d.paras[i].t)
            if (isNoteRef(c.c)) {
                hn = 1;
                break;
            }
        hasNote_[i] = hn;
        if (hn) inPlace = false;
        ++rebuiltParas;
    }
    if (inPlace) {
        for (size_t i = 0; i < d.paras.size() && inPlace; ++i) {
            if (!dirtyP[i]) continue;
            int first = paraFirst_[i];
            int cnt = 0;
            for (int li = first; li < (int)lines.size() && lines[li].p == (int)i; ++li)
                if (lines[li].kind == LK_TEXT) ++cnt;
            if (cnt != (int)per_[i].size()) inPlace = false;
        }
    }
    const_cast<Document&>(d).journal.clear();
    const_cast<Document&>(d).journalOverflow = false;
    const_cast<Document&>(d).journalBase++;
    journalBase_ = d.journalBase;
    journalSeen_ = 0;
    if (inPlace) {
        for (size_t i = 0; i < d.paras.size(); ++i) {
            if (!dirtyP[i]) continue;
            int li = paraFirst_[i];
            for (size_t k = 0; k < per_[i].size(); ++li) {
                VLine& v = lines[li];
                if (v.kind != LK_TEXT) {
                    if (v.kind == LK_SOFTPAGE) v.s = v.e = per_[i][k].s;  // separator before line k
                    continue;
                }
                v.s = per_[i][k].s;
                v.e = per_[i][k].e;
                v.col0 = per_[i][k].col0;
                ++k;
            }
        }
        version_ = d.version;
        params = lp;
        return;
    }
    doc_ = &d;
    version_ = d.version;
    nparas_ = d.paras.size();
    flatten(d);
}

int Layout::noteNumber(int id) const {
    auto it = noteNum_.find(id);
    return it == noteNum_.end() ? 0 : it->second;
}

// lay the wrapped paragraphs out as display lines and pages
void Layout::flatten(const Document& d) {
    const LayoutParams& lp = params;
    const int np = (int)d.paras.size();
    lines.clear();
    extras.clear();
    noteNum_.clear();
    pageNotes.assign(1, std::vector<int>());
    paraFirst_.assign(np, -1);
    paraLast_.assign(np, -1);
    pageBefore_.assign(np, 0);
    special_ = false;
    for (int i = 0; i < np; ++i) pageBefore_[i] = d.paras[i].pageBefore;
    const int lpp = lp.linesPerPage;
    int page = 1, lip = 0, noteLines = 0;  // lines used on this page, lines reserved for its notes
    int noteCount = 0;

    auto newPage = [&]() {
        ++page;
        lip = 0;
        noteLines = 0;
        pageNotes.emplace_back();
    };
    auto notesHeight = [&](int id) {
        auto it = d.notes.find(id);
        int h = 0, w = std::max(10, lp.width);
        if (it != d.notes.end())
            for (const Para& P : it->second) h += std::max(1, ((int)P.t.size() + w - 1) / w);
        return std::max(1, h);
    };
    // note references in a piece of a paragraph
    std::vector<int> refs;
    auto collectRefs = [&](int p, int s, int e) {
        if (!hasNote_[p]) return;
        const auto& t = d.paras[p].t;
        for (int i = s; i < e && i < (int)t.size(); ++i)
            if (isNoteRef(t[i].c)) refs.push_back((int)(t[i].c - NOTE_BASE));
    };
    auto mark = [&](int p, int li) {
        if (paraFirst_[p] < 0) paraFirst_[p] = li;
        paraLast_[p] = li;
    };
    // place one display line, breaking the page first if it (and its notes) won't fit
    auto place = [&](VLine v, bool mayBreak) {
        refs.clear();
        if (v.kind == LK_TEXT) {
            collectRefs(v.p, v.s, v.e);
            if (v.extra >= 0)
                for (const LSeg& sg : extras[v.extra].segs) collectRefs(sg.p, sg.s, sg.e);
        }
        if (!refs.empty()) special_ = true;
        auto need = [&]() {
            int n = 0;
            bool first = pageNotes[page - 1].empty();
            for (int id : refs) {
                n += notesHeight(id) + (first ? 2 : 0);
                first = false;
            }
            return n;
        };
        if (lpp > 0 && mayBreak && lip > 0 && lip + 1 + noteLines + need() > lpp) {
            if (lp.showPageLines) {
                VLine sp;
                sp.kind = LK_SOFTPAGE;
                sp.p = v.p;
                sp.s = sp.e = v.s;
                sp.page = page;
                lines.push_back(sp);
            }
            newPage();
        }
        noteLines += need();
        for (int id : refs) {
            if (!noteNum_.count(id)) noteNum_[id] = ++noteCount;
            pageNotes[page - 1].push_back(id);
        }
        ++lip;
        v.page = page;
        v.lineInPage = lip;
        int li = (int)lines.size();
        lines.push_back(v);
        if (v.kind == LK_TEXT) {
            mark(v.p, li);
            if (v.extra >= 0)
                for (const LSeg& sg : extras[v.extra].segs) mark(sg.p, li);
        }
    };
    auto hardBreak = [&](int pi) {
        if (lp.showPageLines) {
            VLine v;
            v.kind = LK_HARDPAGE;
            v.p = pi;
            v.page = page;
            lines.push_back(v);
        }
        if (lpp > 0) newPage();
    };

    int pi = 0;
    while (pi < np) {
        const Para& P = d.paras[pi];
        if (P.pageBefore && pi > 0) hardBreak(pi);
        const TableDef* tdef = P.table ? d.tableOf(P) : nullptr;
        if (P.table && tdef) {
            // ------------------------------------------------ table
            special_ = true;
            int t1 = pi;
            while (t1 + 1 < np && d.paras[t1 + 1].table == P.table) ++t1;
            const std::vector<int16_t>& W = tdef->widths;
            int ncol = std::max(1, (int)W.size());
            for (int q = pi; q <= t1; ++q) ncol = std::max(ncol, (int)d.paras[q].col + 1);
            std::vector<int> cw(ncol), cx(ncol);
            int x = tdef->border ? 1 : 0;
            for (int c = 0; c < ncol; ++c) {
                cw[c] = c < (int)W.size() ? std::max(2, (int)W[c]) : 10;
                cx[c] = x;
                x += cw[c] + 1;
            }
            int totalW = x - (tdef->border ? 0 : 1);
            bool dbl = tdef->border == 2;
            auto border = [&](char32_t L, char32_t M, char32_t R, char32_t H, int p) {
                if (!tdef->border) return;
                LExtra ex;
                ex.deco.assign(totalW, H);
                ex.deco[0] = L;
                for (int c = 1; c < ncol; ++c) ex.deco[cx[c] - 1] = M;
                ex.deco[totalW - 1] = R;
                extras.push_back(std::move(ex));
                VLine v;
                v.kind = LK_BORDER;
                v.p = p;
                v.extra = (int)extras.size() - 1;
                place(v, true);
            };
            border(dbl ? 0x2554 : 0x250C, dbl ? 0x2566 : 0x252C, dbl ? 0x2557 : 0x2510, dbl ? 0x2550 : 0x2500, pi);
            int r0 = pi;
            while (r0 <= t1) {
                int r1 = r0;
                while (r1 + 1 <= t1 && d.paras[r1 + 1].row == d.paras[r0].row) ++r1;
                // lines of each cell: (paragraph, wrapped line)
                std::vector<std::vector<std::pair<int, int>>> cell(ncol);
                for (int q = r0; q <= r1; ++q)
                    for (int k = 0; k < (int)per_[q].size(); ++k) cell[d.paras[q].col].push_back({q, k});
                int h = 1;
                for (auto& c : cell) h = std::max(h, (int)c.size());
                for (int r = 0; r < h; ++r) {
                    LExtra ex;
                    if (tdef->border) {
                        ex.deco.assign(totalW, 0);
                        char32_t V = dbl ? 0x2551 : 0x2502;
                        ex.deco[0] = V;
                        for (int c = 1; c < ncol; ++c) ex.deco[cx[c] - 1] = V;
                        ex.deco[totalW - 1] = V;
                    }
                    std::vector<LSeg> segs;
                    for (int c = 0; c < ncol; ++c) {
                        if (r >= (int)cell[c].size()) continue;
                        int q = cell[c][r].first, k = cell[c][r].second;
                        const PLine& pl = per_[q][k];
                        LSeg sg;
                        sg.p = q;
                        sg.s = pl.s;
                        sg.e = pl.e;
                        sg.col0 = cx[c] + pl.col0;
                        sg.x0 = cx[c];
                        sg.lastOfPara = k + 1 == (int)per_[q].size();
                        segs.push_back(sg);
                    }
                    VLine v;
                    const LSeg& f = segs.front();
                    v.p = f.p;
                    v.s = f.s;
                    v.e = f.e;
                    v.col0 = f.col0;
                    v.x0 = f.x0;
                    v.lastOfPara = f.lastOfPara;
                    ex.segs.assign(segs.begin() + 1, segs.end());
                    extras.push_back(std::move(ex));
                    v.extra = (int)extras.size() - 1;
                    place(v, true);
                }
                r0 = r1 + 1;
                if (r0 <= t1)
                    border(dbl ? 0x2560 : 0x251C, dbl ? 0x256C : 0x253C, dbl ? 0x2563 : 0x2524, dbl ? 0x2550 : 0x2500, r0);
            }
            border(dbl ? 0x255A : 0x2514, dbl ? 0x2569 : 0x2534, dbl ? 0x255D : 0x2518, dbl ? 0x2550 : 0x2500, t1);
            pi = t1 + 1;
            continue;
        }
        if (P.ncols >= 2 && lp.wrap) {
            // ------------------------------------------------ newspaper columns
            special_ = true;
            int n = P.ncols, s1 = pi;
            while (s1 + 1 < np && d.paras[s1 + 1].ncols == n && !d.paras[s1 + 1].table && !d.paras[s1 + 1].pageBefore) ++s1;
            int colW = widthFor(d, P);
            struct Ent {
                int p, k;
            };
            std::vector<Ent> ents;
            for (int q = pi; q <= s1; ++q)
                for (int k = 0; k < (int)per_[q].size(); ++k) ents.push_back({q, k});
            size_t at = 0;
            while (at < ents.size()) {
                size_t left = ents.size() - at;
                int rows;
                if (lpp > 0) {
                    int avail = lpp - lip - noteLines;
                    if (avail < 1) {
                        if (lp.showPageLines) {
                            VLine sp;
                            sp.kind = LK_SOFTPAGE;
                            sp.p = ents[at].p;
                            sp.page = page;
                            lines.push_back(sp);
                        }
                        newPage();
                        avail = lpp;
                    }
                    rows = (int)std::min<size_t>(avail, (left + n - 1) / n);
                } else {
                    rows = (int)((left + n - 1) / n);
                }
                for (int r = 0; r < rows; ++r) {
                    std::vector<LSeg> segs;
                    for (int c = 0; c < n; ++c) {
                        size_t idx = at + (size_t)c * rows + r;
                        if (idx >= ents.size() || idx >= at + (size_t)(c + 1) * rows) continue;
                        const PLine& pl = per_[ents[idx].p][ents[idx].k];
                        LSeg sg;
                        sg.p = ents[idx].p;
                        sg.s = pl.s;
                        sg.e = pl.e;
                        sg.x0 = c * (colW + kColGap);
                        sg.col0 = sg.x0 + pl.col0;
                        sg.lastOfPara = ents[idx].k + 1 == (int)per_[ents[idx].p].size();
                        segs.push_back(sg);
                    }
                    if (segs.empty()) continue;
                    VLine v;
                    const LSeg& f = segs.front();
                    v.p = f.p;
                    v.s = f.s;
                    v.e = f.e;
                    v.col0 = f.col0;
                    v.x0 = f.x0;
                    v.lastOfPara = f.lastOfPara;
                    if (segs.size() > 1) {
                        LExtra ex;
                        ex.segs.assign(segs.begin() + 1, segs.end());
                        extras.push_back(std::move(ex));
                        v.extra = (int)extras.size() - 1;
                    }
                    place(v, false);
                }
                at += std::min(left, (size_t)rows * n);
            }
            pi = s1 + 1;
            continue;
        }
        // ---------------------------------------------------- ordinary paragraph
        const auto& pl = per_[pi];
        for (size_t k = 0; k < pl.size(); ++k) {
            VLine v;
            v.p = pi;
            v.s = pl[k].s;
            v.e = pl[k].e;
            v.col0 = pl[k].col0;
            v.lastOfPara = (k + 1 == pl.size());
            place(v, true);
        }
        ++pi;
    }
    for (int i = 0; i < np; ++i)  // paragraphs without lines (shouldn't happen)
        if (paraFirst_[i] < 0) paraFirst_[i] = paraLast_[i] = i > 0 ? paraLast_[i - 1] : 0;
    if (lines.empty()) lines.push_back(VLine{});
    for (int i = 0; i < np; ++i) {
        paraFirst_[i] = std::clamp(paraFirst_[i], 0, (int)lines.size() - 1);
        paraLast_[i] = std::clamp(paraLast_[i], paraFirst_[i], (int)lines.size() - 1);
    }
}

// ---------------------------------------------------------------- queries
void Layout::pieces(int line, std::vector<LSeg>& out) const {
    out.clear();
    if (line < 0 || line >= (int)lines.size()) return;
    const VLine& v = lines[line];
    if (v.kind != LK_TEXT) return;
    LSeg f;
    f.p = v.p;
    f.s = v.s;
    f.e = v.e;
    f.col0 = v.col0;
    f.x0 = v.x0;
    f.lastOfPara = v.lastOfPara;
    out.push_back(f);
    if (v.extra >= 0) out.insert(out.end(), extras[v.extra].segs.begin(), extras[v.extra].segs.end());
}

bool Layout::segOf(int line, Pos p, LSeg& out) const {
    std::vector<LSeg> ps;
    pieces(line, ps);
    for (const LSeg& s : ps) {
        if (s.p != p.p) continue;
        if (p.o >= s.s && (p.o < s.e || s.lastOfPara)) {
            out = s;
            return true;
        }
    }
    return false;
}

int Layout::lineOf(Pos p) const {
    if (p.p < 0 || p.p >= (int)paraFirst_.size()) return (int)lines.size() - 1;
    int a = paraFirst_[p.p], b = std::max(a, paraLast_[p.p]);
    int best = a;
    std::vector<LSeg> ps;
    for (int i = a; i <= b && i < (int)lines.size(); ++i) {
        if (lines[i].kind != LK_TEXT) continue;
        pieces(i, ps);
        for (const LSeg& s : ps) {
            if (s.p != p.p) continue;
            if (p.o >= s.s) best = i;
            if (p.o >= s.s && (p.o < s.e || s.lastOfPara)) return i;
        }
    }
    return best;
}

int Layout::colOf(const Document& d, Pos p) const {
    if (lines.empty()) return 0;  // not laid out yet
    int li = lineOf(p);
    const VLine& v = lines[li];
    if (v.kind != LK_TEXT) return 0;
    LSeg s;
    if (!segOf(li, p, s)) {
        s.p = v.p;
        s.s = v.s;
        s.e = v.e;
        s.col0 = v.col0;
        s.x0 = v.x0;
    }
    if (s.p < 0 || s.p >= (int)d.paras.size()) return 0;
    const Para& P = d.paras[s.p];
    int col = s.col0 - s.x0;
    for (int i = s.s; i < p.o && i < s.e && i < (int)P.t.size(); ++i) col = advanceAt(d, P, i, col);
    return col + s.x0;
}

Pos Layout::posAt(const Document& d, int line, int col) const {
    line = std::clamp(line, 0, (int)lines.size() - 1);
    if (lines[line].kind != LK_TEXT) {
        int n = nextText(line, 1);
        if (n < 0) n = nextText(line, -1);
        if (n < 0) return Pos{0, 0};
        line = n;
    }
    std::vector<LSeg> ps;
    pieces(line, ps);
    // the piece whose cell the column is in (or the nearest one to its left)
    const LSeg* v = &ps[0];
    for (const LSeg& s : ps)
        if (col >= s.x0) v = &s;
    const Para& P = d.paras[v->p];
    int c = v->col0 - v->x0, target = col - v->x0;
    int i = v->s;
    int lastAllowed = v->lastOfPara ? v->e : std::max(v->s, v->e - 1);
    while (i < lastAllowed) {
        int nc = advanceAt(d, P, i, c);
        if (nc > target) {
            // closer to the left or right edge of this char?
            if (target - c >= nc - target && P.t[i].c != U'\t') ++i;
            break;
        }
        c = nc;
        ++i;
    }
    return Pos{v->p, std::min(i, lastAllowed)};
}

int Layout::nextText(int line, int dir) const {
    for (int i = line + dir; i >= 0 && i < (int)lines.size(); i += dir)
        if (lines[i].kind == LK_TEXT) return i;
    return -1;
}

int Layout::firstLineOfPage(int page) const {
    for (int i = 0; i < (int)lines.size(); ++i)
        if (lines[i].kind == LK_TEXT && lines[i].page >= page) return i;
    return (int)lines.size() - 1;
}

void Layout::rowCells(const Document& d, int line, std::vector<RowCell>& out) const {
    out.clear();
    if (line < 0 || line >= (int)lines.size()) return;
    const VLine& v = lines[line];
    auto at = [&](int x) -> RowCell& {
        if (x >= (int)out.size()) out.resize(x + 1);
        return out[x];
    };
    if (const LExtra* ex = extraOf(v))
        for (int x = 0; x < (int)ex->deco.size(); ++x)
            if (ex->deco[x]) {
                RowCell& c = at(x);
                c.ch = ex->deco[x];
                c.kind = RC_BORDER;
            }
    if (v.kind != LK_TEXT) return;
    std::vector<LSeg> ps;
    pieces(line, ps);
    for (const LSeg& s : ps) {
        const Para& P = d.paras[s.p];
        const uint8_t sattr = d.styleOf(P).attr;  // a style's formatting (headings bold ...)
        int col = s.col0 - s.x0;
        for (int i = s.s; i < s.e && i < (int)P.t.size(); ++i) {
            const Ch& ch = P.t[i];
            int nc = advanceAt(d, P, i, col);
            for (int x = col; x < nc; ++x) {
                RowCell& c = at(s.x0 + x);
                if (c.kind == RC_BORDER) break;  // a wrapped cell line's trailing space never covers the border
                c.a = (uint8_t)(ch.a | sattr);
                c.p = s.p;
                c.o = i;
                if (ch.c == U'\t') {
                    c.kind = RC_TAB;
                    c.ch = U' ';
                } else if (isNoteRef(ch.c)) {
                    int n = noteNumber((int)(ch.c - NOTE_BASE));
                    c.kind = RC_NOTE;
                    c.ch = n >= 1 && n <= 9 ? (char32_t)(U'0' + n) : n >= 10 && n <= 99 ? NOTE_GLYPH + n : U'*';
                } else if (isCommentRef(ch.c)) {
                    c.kind = RC_COMMENT;
                    c.ch = COMMENT_GLYPH;
                } else {
                    c.kind = RC_TEXT;
                    c.ch = isField(ch.c) ? (char32_t)U'#' : (char32_t)ch.c;  // a page-number field in body text
                }
                if (ch.c != U'\t') break;
            }
            col = nc;
        }
    }
}
