// revise_ui.cpp - the Ctrl-Shift-D overlay: track changes, compare, comments (1.7)
#include <algorithm>
#include "revise.h"
#include "editor.h"
// ================================================================ Ctrl-Shift-D overlay
#include "app.h"
#include "util.h"

#ifndef VK_F1
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_DELETE 0x2E
#define VK_F1 0x70
#endif


namespace {
const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE);
const uint8_t cInput = AT(BLACK, CYAN), cHot = AT(YELLOW, BLUE), cOn = AT(LIGHTGREEN, BLUE), cMsg = AT(YELLOW, BLUE);

enum Mode { M_MAIN, M_PATH, M_EDIT };
bool gOpen = false;
Mode gMode = M_MAIN;
Editor* gEd = nullptr;
std::u32string gField, gPath, gMsg;
int gFieldCur = 0, gEditId = 0, gCSel = 0, gCTop = 0;

Editor& ed() {
    App& A = *gApp;
    for (auto& e : A.eds)
        if (e.get() == gEd) return *gEd;
    for (auto& e : A.views)
        if (e.get() == gEd) return *gEd;
    gEd = &A.ed();
    return *gEd;
}

// comment anchors in document order (cached per document version)
struct CRef {
    int id;
    Pos at;
};
std::vector<CRef> gRefs;
const Document* gRefsDoc = nullptr;
int gRefsVer = -1;
const std::vector<CRef>& refs() {
    const Document& d = *ed().doc;
    if (gRefsDoc != &d || gRefsVer != d.version) {
        gRefs.clear();
        for (int p = 0; p < (int)d.paras.size(); ++p) {
            const auto& t = d.paras[p].t;
            for (int o = 0; o < (int)t.size(); ++o)
                if (isCommentRef(t[o].c)) gRefs.push_back({(int)(t[o].c - COMMENT_BASE), Pos{p, o}});
        }
        gRefsDoc = &d;
        gRefsVer = d.version;
    }
    return gRefs;
}

std::u32string paraText(const std::vector<Para>& ps, const char32_t* sep) {
    std::u32string s;
    for (size_t i = 0; i < ps.size(); ++i) {
        if (i) s += sep;
        for (const Ch& c : ps[i].t)
            if (!isSpecialChar(c.c)) s += c.c;
    }
    return s;
}

std::u32string shortDate(const std::u32string& iso) {  // 2026-10-12T14:30:00Z -> 2026-10-12 14:30
    if (iso.size() >= 16 && iso[10] == U'T') return iso.substr(0, 10) + U" " + iso.substr(11, 5);
    return iso;
}

void syncAuthor() { gRevisionAuthor = fromW(gApp->set.userName); }

void frame(Screen& s, int x, int y, int w, int h, const char* title) {
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    std::u32string t = U(" ") + U(title) + U(" ");
    s.text(x + (w - (int)t.size()) / 2, y, t, cFrame);
    for (int j = y + 1; j <= y + h && j < s.h; ++j)
        for (int i = x + w; i < x + w + 2 && i < s.w; ++i) s.attr(i, j, AT(DARKGRAY, BLACK));
    for (int i = x + 2; i < x + w && i < s.w; ++i)
        if (y + h < s.h) s.attr(i, y + h, AT(DARKGRAY, BLACK));
}

void startField(Mode m, const std::u32string& v) {
    gMode = m;
    gField = v;
    gFieldCur = (int)v.size();
}

void openComment(int id) {  // edit a comment's text (paragraphs shown joined by a pilcrow)
    Document& d = *ed().doc;
    auto it = d.comments.find(id);
    if (it == d.comments.end()) return;
    gEditId = id;
    startField(M_EDIT, paraText(it->second.text, U" \u00B6 "));
}

void commitField() {
    Editor& e = ed();
    if (gMode == M_EDIT) {
        Frag f(1);
        std::u32string v = gField;
        for (size_t i = 0; i < v.size(); ++i) {
            if (v[i] == 0x00B6) {  // pilcrow: paragraph break (the blanks around it go)
                while (!f.back().t.empty() && f.back().t.back().c == U' ') f.back().t.pop_back();
                f.emplace_back();
                while (i + 1 < v.size() && v[i + 1] == U' ') ++i;
                continue;
            }
            f.back().t.push_back(Ch{v[i], 0});
        }
        e.setCommentText(gEditId, f);
        gMsg = U"Comment saved";
    } else if (gMode == M_PATH) {
        gPath = gField;
        if (gPath.empty()) {
            gMode = M_MAIN;
            return;
        }
        Document older;
        std::wstring err;
        if (!loadDocument(toW(gPath), older, err)) {
            gMsg = fromW(err);
            gMode = M_MAIN;
            return;
        }
        std::shared_ptr<Document> newer = e.doc;
        Document res;
        if (!compareDocuments(older, *newer, res)) {
            gMsg = U"No differences: the document matches " + gPath;
            gMode = M_MAIN;
            return;
        }
        Editor* ne = gApp->newDoc();
        if (!ne) {
            gMode = M_MAIN;
            return;
        }
        ne->doc->takeContent(std::move(res));
        ne->doc->dirty = true;
        ne->moveTo(Pos{0, 0}, false);
        gEd = ne;
        gMsg = U"Compared with " + gPath + U": " + itou(ne->revisionCount()) + U" revisions (new document)";
    }
    gMode = M_MAIN;
}

bool fieldKey(const Key& k, int& ret) {
    ret = 1;
    switch (k.vk) {
        case VK_RETURN: commitField(); return true;
        case VK_ESCAPE: gMode = M_MAIN; return true;
        case VK_LEFT: if (gFieldCur > 0) --gFieldCur; return true;
        case VK_RIGHT: if (gFieldCur < (int)gField.size()) ++gFieldCur; return true;
        case VK_HOME: gFieldCur = 0; return true;
        case VK_END: gFieldCur = (int)gField.size(); return true;
        case VK_BACK: if (gFieldCur > 0) gField.erase(--gFieldCur, 1); return true;
        case VK_DELETE: if (gFieldCur < (int)gField.size()) gField.erase(gFieldCur, 1); return true;
        default:
            if (k.ctrl && !k.alt && k.vk == 'V') {
                std::u32string t = gApp->clipboardText();
                size_t nl = t.find_first_of(U"\r\n");
                if (nl != std::u32string::npos) t.resize(nl);
                gField.insert(gFieldCur, t);
                gFieldCur += (int)t.size();
                return true;
            }
            ret = 2;  // the character arrives in ch()
            return true;
    }
}

bool active() { return gOpen; }

int key(const Key& k) {
    bool hot = k.ctrl && k.shift && !k.alt && k.vk == 'D';
    if (!gOpen) {
        if (!hot || !gApp) return 0;
        gApp->openRevisions(gApp->ed());
        return 1;
    }
    if (hot) {
        gOpen = false;
        return 1;
    }
    if (gMode != M_MAIN) {
        int r = 1;
        fieldKey(k, r);
        return r;
    }
    Editor& e = ed();
    const auto& rs = refs();
    int nc = (int)rs.size();
    gMsg.clear();
    switch (k.vk) {
        case VK_ESCAPE: gOpen = false; return 1;
        case VK_UP: if (gCSel > 0) --gCSel; return 1;
        case VK_DOWN: if (gCSel + 1 < nc) ++gCSel; return 1;
        case VK_PRIOR: gCSel = std::max(0, gCSel - 5); return 1;
        case VK_NEXT: gCSel = std::max(0, std::min(nc - 1, gCSel + 5)); return 1;
        case VK_HOME: gCSel = 0; return 1;
        case VK_END: gCSel = std::max(0, nc - 1); return 1;
        case VK_RETURN:
            if (gCSel < nc) {
                e.moveTo(Pos{rs[gCSel].at.p, rs[gCSel].at.o + 1}, false);
                gOpen = false;
            }
            return 1;
        default: break;
    }
    if (k.ctrl || k.alt) return 1;
    switch (k.vk) {
        case 'T':
            e.setTracking(!e.tracking());
            gMsg = e.tracking() ? U"Track changes on: your edits are marked as revisions" : U"Track changes off";
            break;
        case 'N':
        case 'P':
            if (!e.nextRevision(k.vk == 'N' ? 1 : -1)) gMsg = k.vk == 'N' ? U"No more revisions below" : U"No more revisions above";
            break;
        case 'A':
        case 'R': {
            bool all = k.shift, acc = k.vk == 'A';
            int n = acc ? e.acceptRevisions(all) : e.rejectRevisions(all);
            gMsg = n ? (acc ? U"Accepted " : U"Rejected ") + itou(n) + (n == 1 ? U" revision" : U" revisions")
                     : (all ? U"No revisions" : U"No revision at the cursor (N selects the next one)");
            break;
        }
        case 'C': startField(M_PATH, gPath); break;
        case 'I': {
            int id = e.insertComment(Frag(1), fromW(gApp->set.userName));
            gRefsVer = -1;
            const auto& r2 = refs();
            for (int i = 0; i < (int)r2.size(); ++i)
                if (r2[i].id == id) gCSel = i;
            openComment(id);
            break;
        }
        case 'E':
            if (gCSel < nc) openComment(rs[gCSel].id);
            break;
        case 'D':
            if (gCSel < nc) {
                e.deleteComment(rs[gCSel].id);
                gMsg = U"Comment deleted (undo brings it back)";
                if (gCSel > 0 && gCSel >= nc - 1) --gCSel;
            }
            break;
        default: break;
    }
    return 1;
}

bool ch(char32_t c) {
    if (!gOpen) return false;
    if (gMode != M_MAIN && c >= 32 && c != 127) {
        gField.insert(gField.begin() + gFieldCur, c);
        ++gFieldCur;
    }
    return true;
}

void draw(Screen& s) {
    Editor& e = ed();
    const auto& rs = refs();
    int nc = (int)rs.size();
    if (gCSel >= nc) gCSel = std::max(0, nc - 1);
    int listRows = std::max(1, std::min(nc, std::max(1, s.h - 18)));
    listRows = std::min(listRows, 8);
    int w = std::min(s.w - 2, 78), h = 12 + listRows;
    int x = std::max(0, (s.w - w) / 2);
    bool cursorHigh = s.curOn && s.curY < s.h / 2;
    int y = cursorHigh ? std::max(0, s.h - h - 1) : 1;  // stay clear of the document cursor
    if (y + h > s.h) y = std::max(0, s.h - h);
    frame(s, x, y, w, h, "Revisions and Comments");
    int ix = x + 2, iw = w - 4, row = y + 1;
    auto line = [&](const std::u32string& t, uint8_t at) { s.text(ix, row++, t, at, iw); };
    bool tr = e.tracking();
    s.text(ix, row, "T", cHot);
    s.text(ix + 3, row, "Track changes:", cText);
    s.text(ix + 18, row, tr ? "ON " : "Off", tr ? cOn : cText);
    s.text(ix + 23, row, tr ? "(your edits are marked)" : "", cDim);
    ++row;
    int nrev = e.revisionCount();
    line(U"   Revisions in this document: " + itou(nrev), cText);
    s.hot(ix, row++, "~N~  Next revision     ~P~  Previous revision", cText, cHot);
    s.hot(ix, row++, "~A~  Accept this       ~R~  Reject this       ~Shift-A~/~Shift-R~  all", cText, cHot);
    s.hot(ix, row, "~C~  Compare with file: ", cText, cHot);
    {
        int fx = ix + 23, fw = std::max(4, iw - 23);
        std::u32string v = gMode == M_PATH ? gField : gPath;
        int scroll = gMode == M_PATH ? std::max(0, gFieldCur - fw + 1) : 0;
        s.fill(fx, row, fw, 1, U' ', cInput);
        s.text(fx, row, v.substr(std::min((size_t)scroll, v.size())), cInput, fw);
        if (gMode == M_PATH) {
            s.curX = fx + gFieldCur - scroll;
            s.curY = row;
            s.curOn = true;
            s.curBlock = false;
        }
    }
    ++row;
    {
        std::u32string t = U"\u2500 Comments (" + itou(nc) + U") ";
        while ((int)t.size() < iw) t += 0x2500;
        line(t, cDim);
    }
    if (gCSel < gCTop) gCTop = gCSel;
    if (gCSel >= gCTop + listRows) gCTop = gCSel - listRows + 1;
    for (int r = 0; r < listRows; ++r) {
        int i = gCTop + r;
        if (i >= nc) {
            if (nc == 0 && r == 0) line(U"   (none)  I inserts one at the cursor", cDim);
            else ++row;
            continue;
        }
        auto it = e.doc->comments.find(rs[i].id);
        std::u32string t = U" ";
        if (it != e.doc->comments.end()) {
            const Comment& c = it->second;
            std::u32string ini = c.initials;
            while (ini.size() < 4) ini += U' ';
            t += ini + U" " + shortDate(c.date) + U"  " + c.author + U": " + paraText(c.text, U" / ");
        }
        while ((int)t.size() < iw) t += U' ';
        line(t, i == gCSel ? cHi : cText);
    }
    if (gMode == M_EDIT) {
        s.text(ix, row, "Comment:", cHot);
        int fx = ix + 9, fw = std::max(4, iw - 9);
        int scroll = std::max(0, gFieldCur - fw + 1);
        s.fill(fx, row, fw, 1, U' ', cInput);
        s.text(fx, row, gField.substr(std::min((size_t)scroll, gField.size())), cInput, fw);
        s.curX = fx + gFieldCur - scroll;
        s.curY = row;
        s.curOn = true;
        s.curBlock = false;
        ++row;
        line(U"Enter save  Esc cancel  \u00B6 (Alt+0182) starts a new paragraph", cDim);
    } else if (gMode == M_PATH) {
        ++row;
        line(U"Enter compare (the result opens as a new document)  Esc cancel", cDim);
    } else {
        s.hot(ix, row++, "~Up~/~Dn~ choose  ~Enter~ go to  ~E~ edit  ~D~ delete  ~I~ insert at cursor  ~Esc~", cText, cHot);
        line(U"", cText);
    }
    if (!gMsg.empty()) s.text(ix, y + h - 2, gMsg, cMsg, iw);
}

OverlayReg gReg({active, key, ch, draw});
}  // namespace

void App::openRevisions(Editor& e) {
    gEd = &e;
    gOpen = true;
    gMode = M_MAIN;
    gMsg.clear();
    gRefsVer = -1;
    syncAuthor();
}
