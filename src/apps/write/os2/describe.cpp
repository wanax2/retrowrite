// describe.cpp - DeScribe Word Publisher 4 for OS/2 (DeScribe, Inc., 1993): a WYSIWYG word
// processor on the Presentation Manager desktop. The document is RetroWrite's own (any file the
// suite opens), shown as real pages set in proportional type by the typesetter of the Ventura look
// (apps/ventura/core): the menu bar, the style bar (paragraph style, font, size, bold / italic /
// underline, alignment), the ruler, the pages, the status line.
//
// Paragraph styles are the document's (Normal, Title, Heading 1-4, Quote and the file's own);
// alignment and indents are the paragraph's. The font and size of the text are a setting of the
// view (Text > Font), as RetroWrite's documents keep no fonts; headings scale from it.
//
// WordPerfect 5.2 for OS/2 (WordPerfect Corporation, 1992) is the same WYSIWYG view with
// WordPerfect's face (makeWPOS2Theme): its menus (File Edit View Layout Tools Font Window Help),
// the Button Bar, the ruler with its Font / Size / Styles / Justification buttons, the status line
// with the font and "Pg 1 Ln 1.00" Pos 1.00"", and WordPerfect's CUA keys (F2 search, F3 save as,
// F4 open, F5 print, F7 indent, F9 font, Shift+F3 save).
#include <windows.h>
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <map>
#include "app.h"
#include "canvas_gdi.h"
#include "doc.h"
#include "editor.h"
#include "pmui.h"
#include "util.h"
#include "vp.h"

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }

enum Cmd {
    C_NEW = 1, C_OPEN, C_SAVE, C_SAVEAS, C_PRINT, C_CLOSE, C_EXIT,
    C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_SELALL, C_FIND, C_REPLACE, C_FINDNEXT,
    C_Z75, C_Z100, C_Z125, C_Z150, C_Z200, C_RULER, C_STYLEBAR,
    C_FONT, C_BOLD, C_ITALIC, C_UNDER, C_NORMAL,
    C_LEFT, C_CENTER, C_RIGHT, C_JUSTIFY, C_INDENT, C_STYLE, C_PAGEBREAK,
    C_HEADER, C_FOOTER,
    C_WORDS, C_LOOK, C_SETTINGS,
    C_NEXTDOC, C_DOC0 = 200,   // Window menu: the open documents
    C_KEYS = 300, C_ABOUT,
    C_WPINDENT = 400, C_JUSTCYCLE, C_BUTTONBAR,
    C_GOTOPAGE = 500, C_SMALLER, C_BIGGER,
};

// widths in points from the canvas's fonts, measured large for precision
class CanvasMetrics : public vp::Metrics {
public:
    Canvas* c = nullptr;
    std::map<vp::FontKey, int> fonts;
    static constexpr double REF = 48;
    int font(const vp::FontKey& f) {
        auto it = fonts.find(f);
        if (it != fonts.end()) return it->second;
        int id = c->createFont(utf8ToW(f.face).c_str(), REF, f.bold, f.italic, false);
        fonts[f] = id;
        return id;
    }
    double pxPerPt() const { return c->scale * 96.0 / 72.0; }
    double width(const vp::FontKey& f, const std::u32string& s) override { return c->textWidth(s, font(f)) / pxPerPt() * (f.size / REF); }
    double ascent(const vp::FontKey& f) override { return c->fontAscent(font(f)) / pxPerPt() * (f.size / REF); }
};

const char* kFaces[] = {"Times New Roman", "Arial", "Courier New"};

class DescribeTheme : public Theme {
public:
    explicit DescribeTheme(App& a, bool wp_ = false, bool w31_ = false) : A(a), wp(wp_), w31(w31_) {
        faceIdx = std::clamp(A.opt(O("face").c_str(), 0), 0, 2);
        fontSize = std::clamp(A.opt(O("size").c_str(), 12), 6, 72);
        zoom = std::clamp(A.opt(O("zoom").c_str(), 100), 50, 300);
        ruler = A.opt(O("ruler").c_str(), w31 ? 0 : 1) != 0;
        styleBar = !w31 && A.opt(O("stylebar").c_str(), 1) != 0;
        buildMenus();
    }
    const wchar_t* name() const override { return w31 ? L"Write" : wp ? L"WordPerfect for OS/2" : L"DeScribe"; }
    bool idle() const override { return !dlg && !mb.isActive(); }
    bool requestClose() override {
        askSave([this] { A.quit(); });
        return false;
    }

private:
    App& A;
    bool wp = false;   // WordPerfect 5.2 for OS/2
    bool w31 = false;  // Write, from Windows 3.1
    std::string O(const char* k) const { return std::string(w31 ? "w31." : wp ? "wpo." : "dsc.") + k; }
    const char32_t* app() const { return w31 ? U"Write" : wp ? U"WordPerfect" : U"DeScribe"; }
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg, pending;
    CanvasMetrics cm;
    std::unique_ptr<vp::MeasureCache> mc;
    double mcScale = 0;
    vp::Chapter ch;
    vp::Layout L;
    const Document* builtDoc = nullptr;
    int builtVersion = -1, builtKey = -1;
    int faceIdx = 0, fontSize = 12, zoom = 100;
    bool ruler = true, styleBar = true;
    // screen geometry of the last paint
    PmFrame frame;
    PmRect barR, styleR, rulerR, viewR, statusR;
    PmScroll vs;
    double k = 1;               // device pixels per point
    int pageGap = 16, scrollY = 0, pagesX = 0, totalH = 0;
    bool follow = true;
    double goalX = -1;          // up / down keep this x
    bool dragging = false;
    std::u32string msg;
    struct Btn {
        PmRect r;
        int cmd;
    };
    std::vector<Btn> btns;

    // ---------------------------------------------------------------- the menus
    int winMenu = 7;   // the Window menu's index
    void buildMenus() {
        if (wp) {
            buildWpMenus();
            return;
        }
        if (w31) {
            buildW31Menus();
            return;
        }
        auto it = [](const char32_t* l, int id, const char32_t* acc = U"") {
            PmMenuItem m;
            m.label = l;
            m.id = id;
            m.accel = acc;
            return m;
        };
        PmMenuItem sep;
        sep.sep = true;
        mb.menus = {
            {U"~File", {it(U"~New", C_NEW, U"Ctrl+N"), it(U"~Open...", C_OPEN, U"Ctrl+O"), it(U"~Save", C_SAVE, U"Ctrl+S"),
                        it(U"Save ~as...", C_SAVEAS), sep, it(U"~Print...", C_PRINT, U"Ctrl+P"), sep, it(U"~Close", C_CLOSE),
                        it(U"E~xit", C_EXIT, U"F3")}},
            {U"~Edit", {it(U"~Undo", C_UNDO, U"Ctrl+Z"), it(U"~Redo", C_REDO, U"Ctrl+Y"), sep, it(U"Cu~t", C_CUT, U"Shift+Del"),
                        it(U"~Copy", C_COPY, U"Ctrl+Ins"), it(U"~Paste", C_PASTE, U"Shift+Ins"), sep, it(U"Select ~all", C_SELALL, U"Ctrl+A"),
                        sep, it(U"~Find...", C_FIND, U"Ctrl+F"), it(U"Find ~next", C_FINDNEXT, U"F7"), it(U"R~eplace...", C_REPLACE, U"Ctrl+H")}},
            {U"~View", {it(U"~75%", C_Z75), it(U"~100%", C_Z100), it(U"12~5%", C_Z125), it(U"~150%", C_Z150), it(U"~200%", C_Z200), sep,
                        it(U"~Ruler", C_RULER), it(U"~Style bar", C_STYLEBAR)}},
            {U"~Text", {it(U"~Font...", C_FONT), sep, it(U"~Bold", C_BOLD, U"Ctrl+B"), it(U"~Italic", C_ITALIC, U"Ctrl+I"),
                        it(U"~Underline", C_UNDER, U"Ctrl+U"), it(U"~Normal", C_NORMAL, U"Ctrl+Space")}},
            {U"~Paragraph", {it(U"~Left", C_LEFT, U"Ctrl+L"), it(U"~Center", C_CENTER, U"Ctrl+E"), it(U"~Right", C_RIGHT, U"Ctrl+R"),
                             it(U"~Justify", C_JUSTIFY, U"Ctrl+J"), sep, it(U"~Indents...", C_INDENT), it(U"~Style...", C_STYLE),
                             sep, it(U"~Page break", C_PAGEBREAK, U"Ctrl+Enter")}},
            {U"P~age", {it(U"~Header...", C_HEADER), it(U"~Footer...", C_FOOTER)}},
            {U"T~ools", {it(U"~Word count", C_WORDS), sep, it(U"~Look...", C_LOOK, U"Ctrl+Shift+T"), it(U"~Settings...", C_SETTINGS)}},
            {U"~Window", {}},
            {U"~Help", {it(U"~Keys", C_KEYS, U"F1"), it(U"~About DeScribe...", C_ABOUT)}},
        };
        buildChecks();
    }
    void buildChecks() {
        mb.onOpen = [this](int m) {
            Editor& e = A.ed();
            for (auto& mm : mb.menus)
                for (auto& i : mm.items) {
                    if (i.id == C_Z75) i.checked = zoom == 75;
                    if (i.id == C_Z100) i.checked = zoom == 100;
                    if (i.id == C_Z125) i.checked = zoom == 125;
                    if (i.id == C_Z150) i.checked = zoom == 150;
                    if (i.id == C_Z200) i.checked = zoom == 200;
                    if (i.id == C_RULER) i.checked = ruler;
                    if (i.id == C_STYLEBAR) i.checked = styleBar;
                    if (i.id == C_BOLD) i.checked = e.attrAtCursor() & A_BOLD;
                    if (i.id == C_ITALIC) i.checked = e.attrAtCursor() & A_ITALIC;
                    if (i.id == C_UNDER) i.checked = e.attrAtCursor() & A_UNDER;
                    uint8_t al = e.doc->paras[e.cur.p].align;
                    if (i.id == C_LEFT) i.checked = al == AL_LEFT;
                    if (i.id == C_CENTER) i.checked = al == AL_CENTER;
                    if (i.id == C_RIGHT) i.checked = al == AL_RIGHT;
                    if (i.id == C_JUSTIFY) i.checked = al == AL_JUSTIFY;
                }
            // the Window menu: the open documents
            if (winMenu < 0) return;
            PmMenu& w = mb.menus[winMenu];
            w.items.clear();
            PmMenuItem nx;
            nx.label = U"~Next document";
            nx.id = C_NEXTDOC;
            nx.accel = U"Ctrl+F6";
            w.items.push_back(nx);
            PmMenuItem sep;
            sep.sep = true;
            w.items.push_back(sep);
            for (int i = 0; i < (int)A.eds.size() && i < 9; ++i) {
                PmMenuItem d;
                d.label = U"~" + itou(i + 1) + U" " + docName(*A.eds[i]);
                d.id = C_DOC0 + i;
                d.checked = &A.ed() == A.eds[i].get();
                w.items.push_back(d);
            }
            (void)m;
        };
    }
    // Write 3.1: File Edit Find Character Paragraph Document Help, and no Window menu
    void buildW31Menus() {
        auto it = [](const char32_t* l, int id, const char32_t* acc = U"") {
            PmMenuItem m;
            m.label = l;
            m.id = id;
            m.accel = acc;
            return m;
        };
        PmMenuItem sep;
        sep.sep = true;
        mb.menus = {
            {U"~File", {it(U"~New", C_NEW), it(U"~Open...", C_OPEN), it(U"~Save", C_SAVE), it(U"Save ~As...", C_SAVEAS), sep,
                        it(U"~Print...", C_PRINT), sep, it(U"E~xit", C_EXIT)}},
            {U"~Edit", {it(U"~Undo", C_UNDO, U"Ctrl+Z"), sep, it(U"Cu~t", C_CUT, U"Ctrl+X"), it(U"~Copy", C_COPY, U"Ctrl+C"),
                        it(U"~Paste", C_PASTE, U"Ctrl+V"), sep, it(U"Select ~All", C_SELALL)}},
            {U"F~ind", {it(U"~Find...", C_FIND), it(U"~Repeat Last Find", C_FINDNEXT, U"F3"), it(U"R~eplace...", C_REPLACE), sep,
                        it(U"~Go To Page...", C_GOTOPAGE, U"F4")}},
            {U"~Character", {it(U"~Regular", C_NORMAL, U"F5"), sep, it(U"~Bold", C_BOLD, U"Ctrl+B"), it(U"~Italic", C_ITALIC, U"Ctrl+I"),
                             it(U"~Underline", C_UNDER, U"Ctrl+U"), sep, it(U"Reduce Fo~nt", C_SMALLER), it(U"~Enlarge Font", C_BIGGER), sep,
                             it(U"~Fonts...", C_FONT)}},
            {U"~Paragraph", {it(U"~Left", C_LEFT), it(U"~Centered", C_CENTER), it(U"~Right", C_RIGHT), it(U"~Justified", C_JUSTIFY), sep,
                             it(U"~Indents...", C_INDENT)}},
            {U"~Document", {it(U"~Header...", C_HEADER), it(U"~Footer...", C_FOOTER), it(U"~Ruler On", C_RULER), sep,
                            it(U"Insert ~Page Break", C_PAGEBREAK, U"Ctrl+Enter"), it(U"~Word Count", C_WORDS)}},
            {U"~Help", {it(U"~Contents", C_KEYS, U"F1"), sep, it(U"RetroWrite ~looks...", C_LOOK, U"Ctrl+Shift+L"),
                        it(U"RetroWrite ~settings...", C_SETTINGS), sep, it(U"~About Write...", C_ABOUT)}},
        };
        winMenu = -1;
        buildChecks();
    }
    void buildWpMenus() {
        auto it = [](const char32_t* l, int id, const char32_t* acc = U"") {
            PmMenuItem m;
            m.label = l;
            m.id = id;
            m.accel = acc;
            return m;
        };
        PmMenuItem sep;
        sep.sep = true;
        mb.menus = {
            {U"~File", {it(U"~New", C_NEW), it(U"~Open...", C_OPEN, U"F4"), it(U"~Close", C_CLOSE, U"Ctrl+F4"), sep,
                        it(U"~Save", C_SAVE, U"Shift+F3"), it(U"Save ~As...", C_SAVEAS, U"F3"), sep, it(U"~Print...", C_PRINT, U"F5"), sep,
                        it(U"E~xit", C_EXIT, U"Alt+F4")}},
            {U"~Edit", {it(U"~Undo", C_UNDO, U"Ctrl+Z"), it(U"~Redo", C_REDO), sep, it(U"Cu~t", C_CUT, U"Shift+Del"),
                        it(U"~Copy", C_COPY, U"Ctrl+Ins"), it(U"~Paste", C_PASTE, U"Shift+Ins"), sep, it(U"Select ~All", C_SELALL), sep,
                        it(U"~Search...", C_FIND, U"F2"), it(U"Search ~Next", C_FINDNEXT, U"Shift+F2"), it(U"R~eplace...", C_REPLACE, U"Ctrl+F2")}},
            {U"~View", {it(U"~Ruler", C_RULER, U"Alt+Shift+F3"), it(U"~Button Bar", C_STYLEBAR), sep, it(U"~75%", C_Z75), it(U"~100%", C_Z100),
                        it(U"12~5%", C_Z125), it(U"1~50%", C_Z150), it(U"~200%", C_Z200)}},
            {U"~Layout", {it(U"~Left", C_LEFT, U"Ctrl+L"), it(U"~Center", C_CENTER, U"Ctrl+E"), it(U"~Right", C_RIGHT, U"Ctrl+R"),
                          it(U"~Full", C_JUSTIFY, U"Ctrl+J"), sep, it(U"~Indent", C_WPINDENT, U"F7"), it(U"~Margins...", C_INDENT),
                          it(U"~Page Break", C_PAGEBREAK, U"Ctrl+Enter"), sep, it(U"~Header...", C_HEADER), it(U"Foo~ter...", C_FOOTER), sep,
                          it(U"~Styles...", C_STYLE, U"Alt+F8")}},
            {U"~Tools", {it(U"~Word Count", C_WORDS), sep, it(U"RetroWrite ~looks...", C_LOOK, U"Ctrl+Shift+L"),
                         it(U"RetroWrite ~settings...", C_SETTINGS)}},
            {U"F~ont", {it(U"~Font...", C_FONT, U"F9"), sep, it(U"~Bold", C_BOLD, U"Ctrl+B"), it(U"~Italic", C_ITALIC, U"Ctrl+I"),
                        it(U"~Underline", C_UNDER, U"Ctrl+U"), it(U"~Normal", C_NORMAL, U"Ctrl+N")}},
            {U"~Window", {}},
            {U"~Help", {it(U"~Keyboard", C_KEYS, U"F1"), it(U"~About WordPerfect...", C_ABOUT)}},
        };
        winMenu = 6;
        // the check marks, as for DeScribe
        buildChecks();
    }
    std::u32string docName(const Editor& e) const {
        return e.doc->path.empty() ? U"Untitled " + itou(e.doc->number) : fromW(fileNameOf(e.doc->path));
    }

    // ---------------------------------------------------------------- the document as a chapter
    static int styleSize(const StyleDef& s, int base) {
        if (s.name == U"Title") return base * 2;
        switch (s.level) {
            case 1: return base * 3 / 2;
            case 2: return base * 5 / 4;
            case 3: return base * 11 / 10 + (base * 11 % 10 ? 1 : 0);
        }
        return base;
    }
    void rebuild(const Document& d) {
        ch = vp::Chapter();
        vp::StyleSheet& s = ch.sty;
        s.pageW = 612;
        s.pageH = 792;
        s.marginL = std::clamp(d.set.marginL * 7.2, 18.0, 216.0);
        s.marginR = std::clamp(s.pageW - (d.set.marginR + 1) * 7.2, 18.0, 216.0);
        s.marginT = s.marginB = 72;
        s.columns = 1;
        s.tags.clear();
        std::map<std::string, int> keys;
        vp::Article& a = ch.addArticle("DOC", "");
        std::string face = kFaces[faceIdx];
        for (const Para& P : d.paras) {
            const StyleDef& sd = d.styleOf(P);
            char key[96];
            snprintf(key, sizeof key, "s%d a%d l%d r%d b%d", (int)P.style, (int)P.align, (int)P.indL, (int)P.indR, (int)P.pageBefore);
            auto kt = keys.find(key);
            if (kt == keys.end()) {
                vp::Tag t;
                t.name = key;
                bool heading = sd.level > 0 || sd.name == U"Title";
                t.face = heading && faceIdx == 0 ? "Arial" : face;
                t.size = styleSize(sd, fontSize);
                t.bold = (sd.attr & A_BOLD) != 0;
                t.italic = (sd.attr & A_ITALIC) != 0;
                t.align = P.align == AL_CENTER ? vp::VA_CENTER : P.align == AL_RIGHT ? vp::VA_RIGHT : P.align == AL_JUSTIFY ? vp::VA_JUSTIFY : vp::VA_LEFT;
                t.left = P.indL * 7.2;
                t.right = P.indR * 7.2;
                t.above = heading ? t.size * 0.6 : 0;
                t.below = heading ? t.size * 0.3 : fontSize * 0.5;
                t.pageBreak = P.pageBefore;
                keys[key] = (int)s.tags.size();
                s.tags.push_back(t);
            }
            vp::Para vpp;
            vpp.tag = key;
            vp::Run cur;
            bool first = true;
            for (const Ch& c : P.t) {
                char32_t chr = c.c;
                if (isSpecialChar(chr)) chr = isNoteRef(chr) ? U'*' : isField(chr) ? U'#' : U'¤';
                if (chr == U'\t') chr = U' ';
                bool b = c.a & A_BOLD, it = c.a & A_ITALIC, u = c.a & A_UNDER;
                if (first || b != cur.bold || it != cur.italic || u != cur.underline) {
                    if (!cur.text.empty()) vpp.runs.push_back(cur);
                    cur = vp::Run();
                    cur.bold = b;
                    cur.italic = it;
                    cur.underline = u;
                    first = false;
                }
                cur.text += chr;
            }
            if (!cur.text.empty()) vpp.runs.push_back(cur);
            a.paras.push_back(vpp);
        }
        ch.main = "DOC";
        // headers, footers and WordPerfect-style page numbers
        auto hfText = [](const std::vector<Para>& ps) {
            std::string out;
            if (ps.empty()) return out;
            for (const Ch& c : ps[0].t) {
                if (c.c == FIELD_PAGE) out += "[P#]";
                else if (!isSpecialChar(c.c)) out += toUtf8(std::u32string(1, (char32_t)c.c));
            }
            return out;
        };
        std::string h = hfText(d.set.header), f = hfText(d.set.footer);
        if (!h.empty()) ch.headers = true, ch.header[1] = h;
        if (!f.empty()) ch.footers = true, ch.footer[1] = f;
        int np = d.set.pageNumPos;
        if (np >= 1 && np <= 4) ch.headers = true, ch.header[np == 1 ? 0 : np == 2 ? 1 : 2] = "[P#]";
        if (np >= 5 && np <= 8) ch.footers = true, ch.footer[np == 5 ? 0 : np == 6 ? 1 : 2] = "[P#]";
        ch.firstPage = std::max(1, d.set.pageNumStart);
    }
    void ensureLayout(Canvas& c) {
        cm.c = &c;
        if (!mc || mcScale != c.scale) {
            mc = std::make_unique<vp::MeasureCache>(cm);
            cm.fonts.clear();
            mcScale = c.scale;
            builtVersion = -1;
        }
        Editor& e = A.ed();
        int key = faceIdx * 1000 + fontSize;
        if (builtDoc != e.doc.get() || builtVersion != e.doc->version || builtKey != key) {
            rebuild(*e.doc);
            L = vp::layout(ch, *mc);
            builtDoc = e.doc.get();
            builtVersion = e.doc->version;
            builtKey = key;
        }
    }
    int pageCount() const { return std::max(1, (int)L.pages.size()); }
    // the line holding the cursor (and its page)
    const vp::Line* lineOf(Pos p, int& page) {
        const vp::Line* best = nullptr;
        for (int pg = 0; pg < (int)L.pages.size(); ++pg)
            for (const vp::Line& l : L.pages[pg].lines) {
                if (l.para != p.p) continue;
                if (p.o >= l.a && (p.o < l.b || l.last || l.a == l.b)) {
                    page = pg;
                    return &l;
                }
                if (p.o >= l.a) best = &l, page = pg;
            }
        return best;
    }
    // the reading order of lines
    std::vector<std::pair<int, const vp::Line*>> allLines() {
        std::vector<std::pair<int, const vp::Line*>> v;
        for (int pg = 0; pg < (int)L.pages.size(); ++pg)
            for (const vp::Line& l : L.pages[pg].lines) v.push_back({pg, &l});
        return v;
    }
    int pageTop(int pg) const { return viewR.y + pageGap - scrollY + pg * ((int)(ch.sty.pageH * k) + pageGap); }

    // ---------------------------------------------------------------- painting
    int drawFont(Canvas& c, const vp::FontKey& f, double kk) {
        double pts = f.size * kk * 72.0 / (96.0 * c.scale);
        pts = std::round(pts * 4) / 4;
        return c.createFont(utf8ToW(f.face).c_str(), std::max(1.0, pts), f.bold, f.italic, false);
    }

public:
    void paint(Canvas& c) override {
        if (pending) {
            dlg = std::move(pending);
        }
        if (dlg && dlg->done) dlg.reset();
        Editor& e = A.ed();
        ensureLayout(c);
        btns.clear();
        if (w31) pmStyle = PMS_WIN31;
        c.fill(0, 0, c.w, c.h, w31 ? 0x008080 : PM_DESKTOP);
        std::u32string title = U"DeScribe Word Publisher - " + docName(e) + (e.doc->dirty ? U" *" : U"");
        if (wp) title = U"WordPerfect - [" + (e.doc->path.empty() ? docName(e) : fromW(e.doc->path)) + (e.doc->dirty ? U"" : U" - unmodified") + U"]";
        if (w31) {
            std::u32string nm = e.doc->path.empty() ? U"(Untitled)" : fromW(fileNameOf(e.doc->path));
            for (auto& q : nm) q = (q >= U'a' && q <= U'z') ? q - 32 : q;
            title = U"Write - " + nm;
        }
        frame = pmDrawFrame(c, {0, 0, c.w, c.h}, title, true);
        PmRect cl = frame.client;
        int mh = mb.height(c);
        barR = {cl.x, cl.y, cl.w, mh};
        int y = cl.y + mh;
        if (styleBar) {
            styleR = {cl.x, y, cl.w, c.S(wp ? 36 : 30)};
            if (wp) drawButtonBar(c);
            else drawStyleBar(c);
            y += styleR.h;
        } else styleR = {0, 0, 0, 0};
        k = zoom / 100.0 * c.scale * 96.0 / 72.0;
        int sb = c.S(16);
        int stH = c.fontHeight(PMF_SYSTEM) + c.S(8);
        if (ruler) {
            rulerR = {cl.x, y, cl.w - sb, c.S(wp ? 52 : 26)};
            y += rulerR.h;
        } else rulerR = {0, 0, 0, 0};
        viewR = {cl.x, y, cl.w - sb, cl.y + cl.h - stH - y};
        statusR = {cl.x, cl.y + cl.h - stH, cl.w, stH};
        pageGap = c.S(16);
        int pw = (int)(ch.sty.pageW * k), ph = (int)(ch.sty.pageH * k);
        totalH = pageCount() * (ph + pageGap) + pageGap;
        pagesX = viewR.x + std::max(c.S(8), (viewR.w - pw) / 2);
        if (follow) keepCaretVisible();
        follow = false;
        scrollY = std::clamp(scrollY, 0, std::max(0, totalH - viewR.h));
        c.fill(viewR.x, viewR.y, viewR.w, viewR.h, w31 ? PM_WHITE : 0x808080);
        c.clip(viewR.x, viewR.y, viewR.w, viewR.h);
        for (int pg = 0; pg < pageCount(); ++pg) {
            int py = pageTop(pg);
            if (py > viewR.y + viewR.h || py + ph < viewR.y) continue;
            drawPage(c, pg, pagesX, py, k, false);
        }
        c.unclip();
        if (ruler) drawRuler(c);
        // the scroll bar
        vs.vertical = true;
        vs.r = {cl.x + cl.w - sb, viewR.y - (ruler ? rulerR.h : 0), sb, viewR.h + (ruler ? rulerR.h : 0)};
        int step = std::max(1, c.S(16));
        vs.range = std::max(1, (totalH - viewR.h) / step + 1);
        vs.page = std::max(1, viewR.h / step);
        vs.pos = scrollY / step;
        pmDrawScroll(c, vs);
        drawStatus(c);
        mb.draw(c, barR);
        if (dlg) dlg->draw(c);
    }

private:
    // WordPerfect's Button Bar (text only)
    void drawButtonBar(Canvas& c) {
        PmRect r = styleR;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
        struct B {
            const char32_t* t;
            int cmd;
        };
        static const B bs[] = {{U"Close", C_CLOSE}, {U"Open", C_OPEN},   {U"Save", C_SAVE},     {U"Print", C_PRINT},
                               {U"Cut", C_CUT},     {U"Copy", C_COPY},   {U"Paste", C_PASTE},   {U"Search", C_FIND},
                               {U"Font", C_FONT},   {U"Bold", C_BOLD},   {U"Italic", C_ITALIC}, {U"Indent", C_WPINDENT},
                               {U"Styles", C_STYLE}, {U"Center", C_CENTER}, {U"Count", C_WORDS}};
        int x = r.x + c.S(4), y = r.y + c.S(3), h = r.h - c.S(6), w = c.S(52);
        for (const B& b : bs) {
            if (x + w > r.x + r.w - c.S(4)) break;
            c.fill(x, y, w, h, PM_PALEGRAY);
            c.bevel(x, y, w, h, true, 2);
            c.textCentered(x, y + (h - c.fontHeight(PMF_SYSTEM)) / 2, w, b.t, PMF_SYSTEM, PM_BLACK);
            btns.push_back({{x, y, w, h}, b.cmd});
            x += w + c.S(1);
        }
    }
    void drawStyleBar(Canvas& c) {
        Editor& e = A.ed();
        PmRect r = styleR;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
        int x = r.x + c.S(6), y = r.y + c.S(4), h = r.h - c.S(8);
        auto combo = [&](int w, const std::u32string& t, int cmd) {
            c.fill(x, y, w, h, PM_WHITE);
            c.bevel(x, y, w, h, false, 1);
            c.text(x + c.S(4), y + (h - c.fontHeight(PMF_SYSTEM)) / 2, t, PMF_SYSTEM, PM_BLACK, w - c.S(22));
            int bx = x + w - c.S(16);
            c.fill(bx, y + 1, c.S(15), h - 2, PM_PALEGRAY);
            c.bevel(bx, y + 1, c.S(15), h - 2, true, 1);
            for (int i = 0; i < c.S(4); ++i) c.fill(bx + c.S(4) + i, y + h / 2 - c.S(2) + i, c.S(8) - 2 * i, 1, PM_BLACK);
            btns.push_back({{x, y, w, h}, cmd});
            x += w + c.S(6);
        };
        const Para& P = e.doc->paras[e.cur.p];
        combo(c.S(130), e.doc->styleOf(P).name, C_STYLE);
        combo(c.S(150), U8(kFaces[faceIdx]), C_FONT);
        combo(c.S(48), itou(fontSize), C_FONT);
        x += c.S(6);
        uint8_t at = e.attrAtCursor();
        auto btn = [&](const std::u32string& t, int font, bool on, int cmd) {
            int w = c.S(24);
            c.fill(x, y, w, h, on ? 0xB0B0B0 : PM_PALEGRAY);
            c.bevel(x, y, w, h, !on, 1);
            c.textCentered(x, y + (h - c.fontHeight(font)) / 2, w, t, font, PM_BLACK);
            btns.push_back({{x, y, w, h}, cmd});
            x += w + c.S(2);
        };
        static int fB = -1, fI = -1, fU = -1;
        fB = c.createFont(L"Times New Roman", 11, true, false, false);
        fI = c.createFont(L"Times New Roman", 11, false, true, false);
        fU = c.createFont(L"Times New Roman", 11, false, false, true);
        btn(U"B", fB, at & A_BOLD, C_BOLD);
        btn(U"I", fI, at & A_ITALIC, C_ITALIC);
        btn(U"U", fU, at & A_UNDER, C_UNDER);
        x += c.S(8);
        // the alignment buttons: lines drawn like the icons
        for (int a = 0; a < 4; ++a) {
            int w = c.S(24);
            bool on = P.align == a;
            c.fill(x, y, w, h, on ? 0xB0B0B0 : PM_PALEGRAY);
            c.bevel(x, y, w, h, !on, 1);
            for (int i = 0; i < 4; ++i) {
                int lw = (i % 2 == 1 && a != AL_JUSTIFY) ? c.S(10) : c.S(14);
                int lx = a == AL_LEFT || a == AL_JUSTIFY ? x + c.S(5) : a == AL_CENTER ? x + (w - lw) / 2 : x + w - c.S(5) - lw;
                c.fill(lx, y + c.S(4) + i * c.S(4), lw, std::max(1, c.S(1)), PM_BLACK);
            }
            static const int cmds[] = {C_LEFT, C_CENTER, C_RIGHT, C_JUSTIFY};
            btns.push_back({{x, y, w, h}, cmds[a]});
            x += w + c.S(2);
        }
    }
    void drawRuler(Canvas& c) {
        Editor& e = A.ed();
        PmRect r = rulerR;
        if (wp) {
            // WordPerfect's ruler: the scale on top, its buttons under it
            PmRect lower{r.x, r.y + r.h / 2, r.w, r.h - r.h / 2};
            r.h /= 2;
            c.fill(lower.x, lower.y, lower.w, lower.h, PM_PALEGRAY);
            c.fill(lower.x, lower.y + lower.h - 1, lower.w, 1, PM_GRAY);
            int x = pagesX, y = lower.y + c.S(3), h = lower.h - c.S(6);
            const Para& P = e.doc->paras[e.cur.p];
            static const char32_t* just[] = {U"Left", U"Center", U"Right", U"Full"};
            std::u32string items[] = {U"Font", U8(kFaces[faceIdx]), itou(fontSize) + U" pt", U"Styles", e.doc->styleOf(P).name, U"Justification",
                                      just[std::clamp((int)P.align, 0, 3)]};
            int cmds[] = {C_FONT, C_FONT, C_FONT, C_STYLE, C_STYLE, C_JUSTCYCLE, C_JUSTCYCLE};
            for (int i = 0; i < 7; ++i) {
                bool label = i == 0 || i == 3 || i == 5;
                int w = c.textWidth(items[i], PMF_SMALL) + c.S(12);
                if (x + w > lower.x + lower.w) break;
                if (label) {
                    c.fill(x, y, w, h, PM_PALEGRAY);
                    c.bevel(x, y, w, h, true);
                } else {
                    c.fill(x, y, w, h, PM_WHITE);
                    c.bevel(x, y, w, h, false);
                }
                c.textCentered(x, y + (h - c.fontHeight(PMF_SMALL)) / 2, w, items[i], PMF_SMALL, PM_BLACK);
                btns.push_back({{x, y, w, h}, cmds[i]});
                x += w + c.S(label ? 2 : 10);
            }
        }
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        int pw = (int)(ch.sty.pageW * k);
        c.fill(pagesX, r.y + c.S(4), pw, r.h - c.S(8), PM_WHITE);
        c.frame(pagesX, r.y + c.S(4), pw, r.h - c.S(8), PM_GRAY);
        double inch = 72 * k;
        for (int i = 0; i * inch / 8 <= pw; ++i) {
            int x = pagesX + (int)(i * inch / 8), hgt = i % 8 == 0 ? c.S(8) : i % 4 == 0 ? c.S(5) : c.S(3);
            c.fill(x, r.y + r.h - c.S(4) - hgt, 1, hgt, PM_BLACK);
            if (i % 8 == 0 && i) c.text(x + c.S(2), r.y + c.S(4), itou(i / 8), PMF_SMALL, PM_BLACK);
        }
        // the margins and this paragraph's indents
        const Para& P = e.doc->paras[e.cur.p];
        double l = ch.sty.marginL + P.indL * 7.2, rr = ch.sty.pageW - ch.sty.marginR - P.indR * 7.2;
        for (double xx : {l, rr}) {
            int x = pagesX + (int)(xx * k);
            for (int q = 0; q < c.S(5); ++q) c.fill(x - q, r.y + r.h - c.S(4) - c.S(5) + q, 2 * q + 1, 1, 0x000080);
        }
        c.fill(r.x, r.y + r.h - 1, r.w, 1, PM_GRAY);
    }
    void drawStatus(Canvas& c) {
        Editor& e = A.ed();
        PmRect r = statusR;
        c.fill(r.x, r.y, r.w, r.h, PM_PALEGRAY);
        c.fill(r.x, r.y, r.w, 1, PM_WHITE);
        int pg = 0;
        lineOf(e.cur, pg);
        std::u32string s;
        if (w31) {
            // Write's page box at the left, the rest of the line white
            c.fill(r.x, r.y, r.w, r.h, PM_WHITE);
            c.fill(r.x, r.y, r.w, 1, PM_BLACK);
            std::u32string pgs = msg.empty() ? U"Page " + itou(ch.firstPage + pg) : msg;
            int bw = msg.empty() ? c.textWidth(U"Page 0000", PMF_SYSTEM) + c.S(8) : r.w - c.S(4);
            c.fill(r.x, r.y + 1, bw, r.h - 1, PM_PALEGRAY);
            c.fill(r.x + bw, r.y, 1, r.h, PM_BLACK);
            c.text(r.x + c.S(4), r.y + (r.h - c.fontHeight(PMF_SYSTEM)) / 2, pgs, PMF_SYSTEM, PM_BLACK, bw - c.S(6));
            return;
        }
        if (!msg.empty()) s = msg;
        else if (wp) {
            const vp::Line* cl = lineOf(e.cur, pg);
            double ln = cl ? cl->y / 72.0 : 1.0, ps = cl ? vp::xOf(*cl, e.cur.o, *mc) / 72.0 : 1.0;
            char b[96];
            std::snprintf(b, sizeof b, "Pg %d Ln %.2f\" Pos %.2f\"", ch.firstPage + pg, ln, ps);
            uint8_t at = e.attrAtCursor();
            std::u32string st = (at & A_BOLD) && (at & A_ITALIC) ? U"Bold Italic" : (at & A_BOLD) ? U"Bold" : (at & A_ITALIC) ? U"Italic" : U"Regular";
            s = U8(kFaces[faceIdx]) + U" " + st + U" " + itou(fontSize) + U" pt";
            int ty = r.y + (r.h - c.fontHeight(PMF_SYSTEM)) / 2;
            c.fill(r.x + c.S(4), r.y + c.S(3), r.w - c.S(8), r.h - c.S(6), PM_PALEGRAY);
            c.bevel(r.x + c.S(4), r.y + c.S(3), r.w - c.S(8), r.h - c.S(6), false, 1);
            c.text(r.x + c.S(10), ty, s, PMF_SYSTEM, PM_BLACK, r.w / 2);
            std::u32string right = U8(b);
            c.text(r.x + r.w - c.S(14) - c.textWidth(right, PMF_SYSTEM), ty, right, PMF_SYSTEM, PM_BLACK);
            return;
        } else {
            s = U"Page " + itou(ch.firstPage + pg) + U" of " + itou(ch.firstPage + pageCount() - 1) + U"     Paragraph " + itou(e.cur.p + 1) +
                U"     " + (e.overwrite ? U"Overtype" : U"Insert") + U"     " + U8(kFaces[faceIdx]) + U" " + itou(fontSize) + U" pt     " +
                itou(zoom) + U"%" + (e.doc->dirty ? U"     Modified" : U"");
        }
        int ty = r.y + (r.h - c.fontHeight(PMF_SYSTEM)) / 2;
        c.fill(r.x + c.S(4), r.y + c.S(3), r.w - c.S(8), r.h - c.S(6), PM_PALEGRAY);
        c.bevel(r.x + c.S(4), r.y + c.S(3), r.w - c.S(8), r.h - c.S(6), false, 1);
        c.text(r.x + c.S(10), ty, s, PMF_SYSTEM, PM_BLACK, r.w - c.S(20));
    }
    void drawPage(Canvas& c, int pg, int ox, int oy, double kk, bool print) {
        Editor& e = A.ed();
        const vp::StyleSheet& s = ch.sty;
        int pw = (int)std::lround(s.pageW * kk), ph = (int)std::lround(s.pageH * kk);
        auto X = [&](double v) { return ox + (int)std::lround(v * kk); };
        auto Y = [&](double v) { return oy + (int)std::lround(v * kk); };
        if (!print && !w31) c.fill(ox + 4, oy + 4, pw, ph, 0x404040);
        c.fill(ox, oy, pw, ph, PM_WHITE);
        if (!print && w31 && pg > 0) {
            // Write marks where a page starts with >> in the left margin
            vp::FontKey fk;
            fk.face = kFaces[faceIdx];
            fk.size = 10;
            int f = drawFont(c, fk, kk);
            c.text(ox + std::max(2, (int)(10 * kk)), Y(s.marginT), U">>", f, PM_BLACK);
        }
        if (!print && !w31) {
            c.frame(ox, oy, pw, ph, PM_BLACK);
            // the text area's corners, as DeScribe marked them
            int l = X(s.marginL), r = X(s.pageW - s.marginR), t = Y(s.marginT), b = Y(s.pageH - s.marginB), m = std::max(4, (int)(6 * kk));
            for (int x : {l, r})
                for (int y : {t, b}) {
                    c.fill(x - (x == l ? m : 0), y, m, 1, 0xA0A0A0);
                    c.fill(x, y - (y == t ? m : 0), 1, m, 0xA0A0A0);
                }
        }
        if (pg >= (int)L.pages.size()) return;
        Pos sa, sb;
        bool sel = !print && e.hasSel();
        if (sel) e.selRange(sa, sb);
        const vp::PageLayout& P = L.pages[pg];
        int t1 = std::max(1, (int)std::lround(kk * 0.6));
        for (const vp::Line& l : P.lines) {
            int baseY = Y(l.y + l.baseline);
            // the selection behind the text
            int ls = -1, le = -1;
            if (sel && l.para >= sa.p && l.para <= sb.p) {
                int a0 = l.para == sa.p ? sa.o : 0, b0 = l.para == sb.p ? sb.o : 1 << 30;
                ls = std::max(l.a, a0);
                le = std::min(l.b + (l.last ? 1 : 0), b0);
                if (ls < le) {
                    int xa = X(vp::xOf(l, ls, *mc)), xb = X(vp::xOf(l, std::min(le, l.b), *mc));
                    if (le > l.b) xb += std::max(4, (int)(4 * kk));
                    c.fill(xa, Y(l.y), std::max(2, xb - xa), std::max(1, Y(l.y + l.height) - Y(l.y)), PM_SELECTION);
                }
            }
            for (const vp::Piece& pc : l.pieces) {
                int f = drawFont(c, pc.font, kk);
                int tx = X(pc.x), ty = baseY - c.fontAscent(f);
                int ia = ls < le ? std::max(ls, pc.a) : 0, ib = ls < le ? std::min(le, pc.b) : 0;
                if (ia < ib && pc.a != pc.b) {
                    // draw the piece in up to three parts: before, selected, after
                    std::u32string pre = pc.text.substr(0, ia - pc.a), mid = pc.text.substr(ia - pc.a, ib - ia), post = pc.text.substr(ib - pc.a);
                    double x0 = pc.x, x1 = x0 + mc->width(pc.font, pre), x2 = x1 + mc->width(pc.font, mid);
                    if (!pre.empty()) c.text(X(x0), ty, pre, f, PM_BLACK);
                    c.text(X(x1), ty, mid, f, PM_SELECTIONTEXT);
                    if (!post.empty()) c.text(X(x2), ty, post, f, PM_BLACK);
                } else c.text(tx, ty, pc.text, f, PM_BLACK);
                if (pc.underline) {
                    double w = mc->width(pc.font, pc.text);
                    c.fill(tx, baseY + std::max(1, (int)(kk * pc.font.size * 0.1)), std::max(1, (int)(w * kk)), t1, PM_BLACK);
                }
            }
        }
        // headers and footers
        vp::FontKey hf;
        hf.face = kFaces[faceIdx];
        hf.size = std::max(8, fontSize - 2);
        int f = drawFont(c, hf, kk);
        for (int i = 0; i < 3; ++i)
            for (int hdr = 0; hdr < 2; ++hdr) {
                const std::u32string& t = hdr ? P.header[i] : P.footer[i];
                if (t.empty()) continue;
                double yy = hdr ? s.marginT / 2 - 6 : s.pageH - s.marginB / 2;
                double tw = mc->width(hf, t);
                double xx = i == 0 ? s.marginL : i == 1 ? (s.pageW - tw) / 2 : s.pageW - s.marginR - tw;
                c.text(X(xx), Y(yy), t, f, PM_BLACK);
            }
        // the cursor
        if (!print && c.caretOn && !dlg && !mb.isActive()) {
            int cp = 0;
            const vp::Line* cl = lineOf(e.cur, cp);
            if (cl && cp == pg) {
                int x = X(vp::xOf(*cl, e.cur.o, *mc));
                c.fill(x, Y(cl->y), std::max(2, c.S(2)), std::max(1, Y(cl->y + cl->height) - Y(cl->y)), PM_BLACK);
            }
        }
    }
    void keepCaretVisible() {
        int pg = 0;
        const vp::Line* cl = lineOf(A.ed().cur, pg);
        if (!cl) return;
        int ph = (int)(ch.sty.pageH * k);
        int top = pageGap + pg * (ph + pageGap) + (int)(cl->y * k), bot = top + (int)(cl->height * k);
        if (top - scrollY < 0) scrollY = std::max(0, top - viewR.h / 4);
        else if (bot - scrollY > viewR.h) scrollY = bot - viewR.h * 3 / 4;
    }

    // ---------------------------------------------------------------- hit testing
    bool posAt(int x, int y, Pos& out) {
        int ph = (int)(ch.sty.pageH * k);
        int rel = y - viewR.y + scrollY - pageGap;
        int pg = std::clamp(rel / std::max(1, ph + pageGap), 0, pageCount() - 1);
        double px = (x - pagesX) / k, py = (y - pageTop(pg)) / k;
        if (pg >= (int)L.pages.size() || L.pages[pg].lines.empty()) return false;
        const vp::Line* best = nullptr;
        double bestD = 1e18;
        for (const vp::Line& l : L.pages[pg].lines) {
            double dy = py < l.y ? l.y - py : py > l.y + l.height ? py - l.y - l.height : 0;
            double dx = px < l.x ? l.x - px : px > l.x + l.w ? px - l.x - l.w : 0;
            double d = dy * 4 + dx;
            if (d < bestD) bestD = d, best = &l;
        }
        if (!best) return false;
        out = Pos{best->para, vp::offsetAt(*best, px, *mc)};
        return true;
    }
    void vertical(int dir, bool sh, int lines = 1) {
        Editor& e = A.ed();
        auto v = allLines();
        int pg = 0;
        const vp::Line* cl = lineOf(e.cur, pg);
        if (!cl) return;
        int i = 0;
        for (; i < (int)v.size(); ++i)
            if (v[i].second == cl) break;
        if (goalX < 0) goalX = vp::xOf(*cl, e.cur.o, *mc);
        int j = std::clamp(i + dir * lines, 0, (int)v.size() - 1);
        if (j == i) return;
        const vp::Line* nl = v[j].second;
        double gx = goalX;
        e.moveTo(Pos{nl->para, vp::offsetAt(*nl, gx, *mc)}, sh, true);
        goalX = gx;
    }

    // ---------------------------------------------------------------- dialogs
    void show(std::unique_ptr<PmDialog> d) {
        if (d && d->focus < 0) d->focusFirst();
        pending = std::move(d);
    }
    void settle() {
        if (dlg && dlg->done) dlg.reset();
        if (pending) dlg = std::move(pending);
    }
    void message(const std::u32string& t) { show(pmMessageBox(app(), t, {U"OK"}, nullptr)); }
    void askSave(std::function<void()> then) {
        Editor& e = A.ed();
        if (!e.doc->dirty) {
            then();
            return;
        }
        show(pmMessageBox(app(), U"The document " + docName(e) + U" has changed.\nSave the changes?", {U"~Yes", U"~No", U"Cancel"},
                          [this, then](int b) {
                              if (b == 0) {
                                  if (A.ed().doc->path.empty()) saveAs(then);
                                  else if (saveTo(A.ed().doc->path)) then();
                              } else if (b == 1) then();
                          }));
    }
    bool saveTo(const std::wstring& path) {
        std::wstring err;
        if (!A.save(A.ed(), path, err)) {
            message(U"The document could not be saved.\n" + fromW(err));
            return false;
        }
        msg = U"Saved " + fromW(fileNameOf(path));
        return true;
    }
    void saveAs(std::function<void()> then = nullptr) {
        fileDialog(true, [this, then](const std::wstring& p) {
            std::wstring path = p;
            if (extOf(path).empty()) path += L".docx";
            if (saveTo(path) && then) then();
        });
    }
    std::wstring dir;
    PmCtl ctl(PmCtl::Kind kind, int id, PmRect r, const std::u32string& t = U"") {
        PmCtl c;
        c.kind = kind;
        c.id = id;
        c.r = r;
        c.text = t;
        c.cur = (int)t.size();
        return c;
    }
    void okCancel(PmDialog& d, int y) {
        PmCtl ok = ctl(PmCtl::BUTTON, 10, {12, y, 80, 28}, U"OK");
        ok.isDefault = true;
        d.add(ok);
        PmCtl ca = ctl(PmCtl::BUTTON, 11, {102, y, 80, 28}, U"Cancel");
        ca.isCancel = true;
        d.add(ca);
    }
    void fileDialog(bool saving, std::function<void(const std::wstring&)> done) {
        if (dir.empty()) dir = A.ed().doc->path.empty() ? A.cwd() : dirOf(A.ed().doc->path);
        auto d = std::make_unique<PmDialog>();
        d->title = saving ? U"Save as" : U"Open";
        d->w = 460;
        d->h = 300;
        d->add(ctl(PmCtl::STATIC, 0, {12, 10, 300, 16}, saving ? U"Save as filename:" : U"Open filename:"));
        d->add(ctl(PmCtl::ENTRY, 1, {12, 28, 436, 22}, saving && !A.ed().doc->path.empty() ? fromW(fileNameOf(A.ed().doc->path)) : U""));
        d->add(ctl(PmCtl::STATIC, 9, {12, 58, 436, 16}));
        d->add(ctl(PmCtl::STATIC, 0, {12, 80, 200, 16}, U"Directory:"));
        d->add(ctl(PmCtl::STATIC, 0, {236, 80, 200, 16}, U"File:"));
        d->add(ctl(PmCtl::LIST, 2, {12, 98, 212, 150}));
        d->add(ctl(PmCtl::LIST, 3, {236, 98, 212, 150}));
        okCancel(*d, 262);
        auto fill = [this](PmDialog& dd) {
            dd.byId(9)->text = fromW(dir);
            PmCtl* ds = dd.byId(2);
            PmCtl* fs = dd.byId(3);
            ds->items.clear();
            fs->items.clear();
            ds->items.push_back(U"..");
            for (const std::wstring& dr : listDrives()) ds->items.push_back(U"[" + fromW(dr) + U"]");
            for (const DirEntry& de : listDir(dir, L"*")) {
                if (de.name == L"." || de.name == L"..") continue;
                (de.dir ? ds : fs)->items.push_back(fromW(de.name));
            }
            ds->sel = ds->top = fs->sel = fs->top = 0;
        };
        fill(*d);
        d->onChange = [](PmDialog& dd, int id) {
            if (id == 3 && !dd.byId(3)->items.empty()) {
                PmCtl* e = dd.byId(1);
                e->text = dd.byId(3)->items[dd.byId(3)->sel];
                e->cur = (int)e->text.size();
            }
        };
        d->onCommand = [this, fill, done](PmDialog& dd, int id) {
            if (id == 11) {
                dd.done = true;
                return;
            }
            if (id == 2) {
                PmCtl* ds = dd.byId(2);
                if (ds->items.empty()) return;
                std::u32string it = ds->items[ds->sel];
                if (it == U"..") dir = dirOf(dir).empty() ? dir : dirOf(dir);
                else if (it.size() > 2 && it[0] == U'[') dir = toW(it.substr(1, it.size() - 2));
                else dir = dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + toW(it);
                fill(dd);
                return;
            }
            std::u32string nm = dd.byId(1)->text;
            if (id == 3 && !dd.byId(3)->items.empty()) nm = dd.byId(3)->items[dd.byId(3)->sel];
            if (nm.empty()) return;
            std::wstring p = toW(nm);
            if (!(p.size() > 1 && (p[1] == L':' || p[0] == L'\\'))) p = dir + (dir.empty() || dir.back() == L'\\' ? L"" : L"\\") + p;
            dd.done = true;
            done(p);
        };
        show(std::move(d));
    }
    void goToPageDialog() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"Go To";
        d->w = 220;
        d->add(ctl(PmCtl::STATIC, 0, {12, 16, 60, 16}, U"Page:"));
        d->add(ctl(PmCtl::ENTRY, 1, {70, 12, 60, 22}, U"1"));
        okCancel(*d, 46);
        d->h = 86;
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            int pg = std::atoi(toUtf8(dd.byId(1)->text).c_str()) - ch.firstPage;
            pg = std::clamp(pg, 0, std::max(0, pageCount() - 1));
            if (pg < (int)L.pages.size() && !L.pages[pg].lines.empty()) {
                Editor& e = A.ed();
                e.selOn = false;
                e.cur = Pos{L.pages[pg].lines.front().para, L.pages[pg].lines.front().a};
            }
            follow = true;
        };
        show(std::move(d));
    }
    void fontDialog() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"Font";
        d->w = 340;
        d->add(ctl(PmCtl::STATIC, 0, {12, 12, 120, 16}, U"Name:"));
        PmCtl l = ctl(PmCtl::LIST, 1, {12, 30, 200, 64});
        for (const char* f : kFaces) l.items.push_back(U8(f));
        l.sel = faceIdx;
        d->add(l);
        d->add(ctl(PmCtl::STATIC, 0, {228, 12, 100, 16}, U"Size:"));
        d->add(ctl(PmCtl::ENTRY, 2, {228, 30, 60, 22}, itou(fontSize)));
        d->add(ctl(PmCtl::STATIC, 0, {12, 104, 316, 32}, U"The text of the document is set in this font; headings and the title scale from it."));
        okCancel(*d, 146);
        d->h = 186;
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            faceIdx = std::clamp(dd.byId(1)->sel, 0, 2);
            int sz = std::atoi(toUtf8(dd.byId(2)->text).c_str());
            if (sz >= 6 && sz <= 72) fontSize = sz;
            A.setOpt(O("face").c_str(), faceIdx);
            A.setOpt(O("size").c_str(), fontSize);
            follow = true;
        };
        show(std::move(d));
    }
    void styleDialog() {
        Editor& e = A.ed();
        auto d = std::make_unique<PmDialog>();
        d->title = U"Paragraph Style";
        d->w = 300;
        PmCtl l = ctl(PmCtl::LIST, 1, {12, 12, 276, 150});
        for (auto& s : e.doc->styles) l.items.push_back(s.name);
        l.sel = e.doc->paras[e.cur.p].style;
        d->add(l);
        okCancel(*d, 172);
        d->h = 212;
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            A.ed().setStyle(dd.byId(1)->sel);
            follow = true;
        };
        show(std::move(d));
    }
    void indentDialog() {
        Editor& e = A.ed();
        const Para& P = e.doc->paras[e.cur.p];
        auto d = std::make_unique<PmDialog>();
        d->title = U"Indents";
        d->w = 300;
        d->add(ctl(PmCtl::STATIC, 0, {12, 14, 150, 16}, U"Left indent (inches):"));
        d->add(ctl(PmCtl::ENTRY, 1, {180, 12, 80, 22}, U8(std::to_string(P.indL / 10.0).substr(0, 4))));
        d->add(ctl(PmCtl::STATIC, 0, {12, 44, 150, 16}, U"Right indent (inches):"));
        d->add(ctl(PmCtl::ENTRY, 2, {180, 42, 80, 22}, U8(std::to_string(P.indR / 10.0).substr(0, 4))));
        okCancel(*d, 80);
        d->h = 120;
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10) return;
            Editor& e = A.ed();
            const Para& P = e.doc->paras[e.cur.p];
            int l = (int)std::lround(std::atof(toUtf8(dd.byId(1)->text).c_str()) * 10), r = (int)std::lround(std::atof(toUtf8(dd.byId(2)->text).c_str()) * 10);
            e.indent(std::clamp(l, 0, 40) - P.indL, std::clamp(r, 0, 40) - P.indR);
            follow = true;
        };
        show(std::move(d));
    }
    void findDialog(bool replace) {
        Editor& e = A.ed();
        auto d = std::make_unique<PmDialog>();
        d->title = replace ? U"Replace" : wp ? U"Search" : U"Find";
        d->w = 400;
        d->add(ctl(PmCtl::STATIC, 0, {12, 14, 100, 16}, U"Find:"));
        d->add(ctl(PmCtl::ENTRY, 1, {120, 12, 268, 22}, e.find.text));
        int y = 44;
        if (replace) {
            d->add(ctl(PmCtl::STATIC, 0, {12, 46, 100, 16}, U"Replace with:"));
            d->add(ctl(PmCtl::ENTRY, 2, {120, 44, 268, 22}, e.find.repl));
            y = 76;
        }
        PmCtl mcase = ctl(PmCtl::CHECK, 3, {120, y, 268, 20}, U"Match upper and lower case");
        mcase.checked = e.find.matchCase;
        d->add(mcase);
        PmCtl ww = ctl(PmCtl::CHECK, 4, {120, y + 24, 268, 20}, U"Whole words only");
        ww.checked = e.find.wholeWord;
        d->add(ww);
        if (replace) {
            PmCtl all = ctl(PmCtl::CHECK, 5, {120, y + 48, 268, 20}, U"Replace all");
            all.checked = true;
            d->add(all);
            y += 24;
        }
        okCancel(*d, y + 56);
        d->h = y + 96;
        d->onCommand = [this, replace](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1 && id != 2) return;
            Editor& e = A.ed();
            e.find.text = dd.byId(1)->text;
            if (replace) e.find.repl = dd.byId(2)->text;
            e.find.matchCase = dd.byId(3)->checked;
            e.find.wholeWord = dd.byId(4)->checked;
            e.find.backward = false;
            if (e.find.text.empty()) return;
            if (replace && dd.byId(5)->checked) {
                e.docHome(false);
                int n = e.replaceAll();
                e.selOn = false;
                msg = itou(n) + U" replacement(s)";
            } else if (replace) {
                if (e.findNext()) e.replaceCurrent();
                else msg = U"Not found: " + e.find.text;
            } else if (!e.findNext()) msg = U"Not found: " + e.find.text;
            follow = true;
        };
        show(std::move(d));
    }
    void hfDialog(bool header) {
        Editor& e = A.ed();
        std::vector<Para>& ps = header ? e.doc->set.header : e.doc->set.footer;
        std::u32string cur;
        if (!ps.empty())
            for (const Ch& c : ps[0].t) cur += c.c == FIELD_PAGE ? std::u32string(U"[P#]") : isSpecialChar(c.c) ? std::u32string() : std::u32string(1, (char32_t)c.c);
        auto d = std::make_unique<PmDialog>();
        d->title = header ? U"Header" : U"Footer";
        d->w = 420;
        d->add(ctl(PmCtl::STATIC, 0, {12, 12, 396, 16}, U"Text (centred on every page; [P#] is the page number):"));
        d->add(ctl(PmCtl::ENTRY, 1, {12, 32, 396, 22}, cur));
        okCancel(*d, 68);
        d->h = 108;
        d->onCommand = [this, header](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10 && id != 1) return;
            Editor& e = A.ed();
            std::vector<Para>& ps = header ? e.doc->set.header : e.doc->set.footer;
            std::u32string t = dd.byId(1)->text;
            ps.clear();
            if (!t.empty()) {
                Para P;
                P.align = AL_CENTER;
                for (size_t i = 0; i < t.size();) {
                    if (t.compare(i, 4, U"[P#]") == 0) {
                        P.t.push_back(Ch(FIELD_PAGE, 0));
                        i += 4;
                    } else P.t.push_back(Ch(t[i++], 0));
                }
                ps.push_back(P);
            }
            e.doc->dirty = true;
            ++e.doc->version;
        };
        show(std::move(d));
    }

    // ---------------------------------------------------------------- commands
    void command(int cmd) {
        Editor& e = A.ed();
        msg.clear();
        if (cmd >= C_DOC0 && cmd < C_DOC0 + 100) {
            A.selectDoc(cmd - C_DOC0);
            follow = true;
            return;
        }
        switch (cmd) {
            case C_NEW: A.newDoc(); follow = true; return;
            case C_OPEN:
                fileDialog(false, [this](const std::wstring& p) {
                    std::wstring err;
                    if (!A.open(p, 0, err)) message(U"The file could not be opened.\n" + fromW(err));
                    follow = true;
                });
                return;
            case C_SAVE:
                if (e.doc->path.empty()) saveAs();
                else saveTo(e.doc->path);
                return;
            case C_SAVEAS: saveAs(); return;
            case C_PRINT: printPages(); return;
            case C_CLOSE:
                askSave([this] {
                    A.closeDoc(A.curEd);
                    follow = true;
                });
                return;
            case C_EXIT:
                if (A.extFinish()) return;
                askSave([this] { A.quit(); });
                return;
            case C_UNDO: e.undo(); break;
            case C_REDO: e.redo(); break;
            case C_CUT: if (e.hasSel()) A.cut(e); break;
            case C_COPY: if (e.hasSel()) A.copy(e); break;
            case C_PASTE: A.paste(e); break;
            case C_SELALL:
                e.docHome(false);
                e.docEnd(true);
                break;
            case C_FIND: findDialog(false); return;
            case C_REPLACE: findDialog(true); return;
            case C_FINDNEXT:
                if (e.find.text.empty()) findDialog(false);
                else if (!e.findNext()) msg = U"Not found: " + e.find.text;
                break;
            case C_Z75: case C_Z100: case C_Z125: case C_Z150: case C_Z200: {
                static const int z[] = {75, 100, 125, 150, 200};
                zoom = z[cmd - C_Z75];
                A.setOpt(O("zoom").c_str(), zoom);
                break;
            }
            case C_RULER: ruler = !ruler; A.setOpt(O("ruler").c_str(), ruler); return;
            case C_STYLEBAR: styleBar = !styleBar; A.setOpt(O("stylebar").c_str(), styleBar); return;
            case C_FONT: fontDialog(); return;
            case C_BOLD: e.toggleAttr(A_BOLD); break;
            case C_ITALIC: e.toggleAttr(A_ITALIC); break;
            case C_UNDER: e.toggleAttr(A_UNDER); break;
            case C_NORMAL: e.setAttr(A_FORMAT, false); break;
            case C_LEFT: e.setAlign(AL_LEFT); break;
            case C_CENTER: e.setAlign(AL_CENTER); break;
            case C_RIGHT: e.setAlign(AL_RIGHT); break;
            case C_JUSTIFY: e.setAlign(AL_JUSTIFY); break;
            case C_INDENT: indentDialog(); return;
            case C_WPINDENT: e.indent(5, 0); break;   // WordPerfect's Indent: the paragraph in by a tab (half an inch)
            case C_JUSTCYCLE: {
                static const uint8_t next[] = {AL_CENTER, AL_RIGHT, AL_JUSTIFY, AL_LEFT};
                e.setAlign(next[std::clamp((int)e.doc->paras[e.cur.p].align, 0, 3)]);
                break;
            }
            case C_STYLE: styleDialog(); return;
            case C_PAGEBREAK: e.hardPage(); break;
            case C_HEADER: hfDialog(true); return;
            case C_GOTOPAGE: goToPageDialog(); return;
            case C_SMALLER:
            case C_BIGGER: {
                static const int sizes[] = {8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72};
                int i = 0;
                while (i < 13 && sizes[i] < fontSize) ++i;
                if (cmd == C_BIGGER) fontSize = sizes[std::min(13, sizes[i] == fontSize ? i + 1 : i)];
                else fontSize = sizes[std::max(0, i - 1)];
                A.setOpt(O("size").c_str(), fontSize);
                msg = U"Font size " + itou(fontSize) + U" pt";
                break;
            }
            case C_FOOTER: hfDialog(false); return;
            case C_WORDS: {
                long long words = 0, chars = 0;
                for (const Para& P : e.doc->paras) {
                    bool in = false;
                    for (const Ch& c : P.t) {
                        if (isSpecialChar(c.c)) continue;
                        ++chars;
                        bool sp = c.c == U' ' || c.c == U'\t';
                        if (!sp && !in) ++words;
                        in = !sp;
                    }
                }
                message(U"Words: " + itou(words) + U"\nCharacters: " + itou(chars) + U"\nParagraphs: " + itou((long long)e.doc->paras.size()) +
                        U"\nPages: " + itou(pageCount()));
                return;
            }
            case C_LOOK: A.openLookPicker(); return;
            case C_SETTINGS: A.openSettings(); return;
            case C_NEXTDOC:
                if (A.eds.size() > 1) A.selectDoc((A.curEd + 1) % (int)A.eds.size());
                follow = true;
                return;
            case C_KEYS:
                if (w31) {
                    message(U"Ctrl+B / I / U   bold, italic, underline    F5  regular\n"
                            U"F3   repeat last find      F4   go to page\n"
                            U"Ctrl+Enter   page break     Ctrl+Z  undo\n"
                            U"Ctrl+X / C / V   cut, copy, paste      Alt+letter  the menus\n"
                            U"Alt+F4  exit       Ctrl+Shift+L  other RetroWrite looks");
                    return;
                }
                if (wp) {
                    message(U"F2 search   Shift+F2 search next   Ctrl+F2 replace\n"
                            U"F3 save as   Shift+F3 save   F4 open   Ctrl+F4 close   F5 print\n"
                            U"F7 indent   F9 font   Alt+F8 styles   Alt+Shift+F3 ruler\n"
                            U"Ctrl+B / I / U   bold, italic, underline   Ctrl+N  normal\n"
                            U"Ctrl+L / E / R / J   left, center, right, full   Ctrl+Enter  page break\n"
                            U"Ctrl+Z undo   Shift+Del / Ctrl+Ins / Shift+Ins  the clipboard   Alt+F4 exit");
                    return;
                }
                message(U"Ctrl+B / I / U   bold, italic, underline    Ctrl+Space  normal\n"
                        U"Ctrl+L / E / R / J   left, centre, right, justify\n"
                        U"Ctrl+Enter   page break      Ctrl+F / H / F7   find, replace, again\n"
                        U"Ctrl+Z / Y   undo, redo     Shift+Del / Ctrl+Ins / Shift+Ins   clipboard\n"
                        U"Ctrl+N / O / S / P   new, open, save, print      F3  exit");
                return;
            case C_ABOUT:
                if (w31) {
                    message(U"Write\n\nA RetroWrite look after Write from Windows 3.1 (1992).\n"
                            U"The document is the one every other look edits.\nNot affiliated with Microsoft.");
                    return;
                }
                if (wp) {
                    message(U"WordPerfect 5.2 for OS/2\n\nA RetroWrite look: the document is the one every other look\nedits, "
                            U"shown on real pages in proportional type.");
                    return;
                }
                message(U"DeScribe Word Publisher 4 for OS/2\n\nA RetroWrite look: the document is the one every other look\nedits, "
                        U"set on real pages in proportional type.");
                return;
        }
        goalX = -1;
        follow = true;
    }

    // ---------------------------------------------------------------- printing: pages set at 200 dpi
    void printPages() {
        PRINTDLGW pd{};
        pd.lStructSize = sizeof pd;
        pd.hwndOwner = (HWND)A.hwnd;
        pd.Flags = PD_RETURNDC | PD_NOSELECTION;
        pd.nMinPage = 1;
        pd.nMaxPage = (WORD)pageCount();
        pd.nFromPage = 1;
        pd.nToPage = (WORD)pageCount();
        pd.nCopies = 1;
        if (!PrintDlgW(&pd)) {
            if (CommDlgExtendedError()) message(U"There's no printer to print on.");
            return;
        }
        HDC dc = pd.hDC;
        int from = 0, to = pageCount() - 1;
        if (pd.Flags & PD_PAGENUMS) {
            from = std::max(0, (int)pd.nFromPage - 1);
            to = std::min(pageCount() - 1, (int)pd.nToPage - 1);
        }
        int dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
        int offX = GetDeviceCaps(dc, PHYSICALOFFSETX), offY = GetDeviceCaps(dc, PHYSICALOFFSETY);
        DOCINFOW di{};
        di.cbSize = sizeof di;
        std::wstring nm = toW(docName(A.ed()));
        di.lpszDocName = nm.c_str();
        bool ok = StartDocW(dc, &di) > 0;
        for (int pg = from; ok && pg <= to; ++pg) {
            if (StartPage(dc) <= 0) {
                ok = false;
                break;
            }
            GdiCanvas gc;
            double kk = 200 / 72.0;
            int pw = (int)(ch.sty.pageW * kk), ph = (int)(ch.sty.pageH * kk);
            gc.resize(pw, ph, 1.0);
            drawPage(gc, pg, 0, 0, kk, true);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = pw;
            bi.bmiHeader.biHeight = -ph;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            StretchDIBits(dc, -offX, -offY, (int)(ch.sty.pageW / 72.0 * dpiX), (int)(ch.sty.pageH / 72.0 * dpiY), 0, 0, pw, ph, gc.bits(), &bi,
                          DIB_RGB_COLORS, SRCCOPY);
            if (EndPage(dc) <= 0) ok = false;
        }
        if (ok) EndDoc(dc);
        else AbortDoc(dc);
        DeleteDC(dc);
        if (pd.hDevMode) GlobalFree(pd.hDevMode);
        if (pd.hDevNames) GlobalFree(pd.hDevNames);
        msg = ok ? U"Printed " + itou(to - from + 1) + U" page(s)" : U"Printing failed";
    }

public:
    // ---------------------------------------------------------------- keys
    void onKey(const Key& k0) override {
        Key kk = k0;
        if (kk.vk == VK_SHIFT || kk.vk == VK_CONTROL || kk.vk == VK_MENU) return;
        eat = false;
        if (dlg) {
            dlg->key(kk);   // its characters come through onChar
            settle();
            return;
        }
        int r = mb.key(kk);
        if (r > 0) {
            eat = true;
            command(r);
            settle();
            return;
        }
        if (r < 0) {
            eat = true;
            return;
        }
        if (wp && kk.alt && !kk.ctrl && kk.vk == VK_F8) {
            command(C_STYLE);
            settle();
            return;
        }
        if (wp && kk.alt && kk.shift && kk.vk == VK_F3) {
            command(C_RULER);
            return;
        }
        if (kk.alt && !kk.ctrl) {
            int m = mb.altLetter(kk.vk);
            if (m > 0) command(m);
            eat = true;
            settle();
            return;
        }
        Editor& e = A.ed();
        bool sh = kk.shift;
        msg.clear();
        if (w31 && !kk.alt && !kk.ctrl) {
            int cmd = kk.vk == VK_F3 ? C_FINDNEXT : kk.vk == VK_F4 ? C_GOTOPAGE : kk.vk == VK_F5 ? C_NORMAL : 0;
            if (cmd) {
                eat = true;
                command(cmd);
                settle();
                return;
            }
        }
        if (w31 && kk.alt && kk.vk == VK_F4) {
            command(C_EXIT);
            return;
        }
        if (wp && !kk.alt) {
            int cmd = 0;
            switch (kk.vk) {
                case VK_F2: cmd = kk.ctrl ? C_REPLACE : sh ? C_FINDNEXT : C_FIND; break;
                case VK_F3: cmd = kk.ctrl ? 0 : sh ? C_SAVE : C_SAVEAS; break;
                case VK_F4: cmd = kk.ctrl ? C_CLOSE : C_OPEN; break;
                case VK_F5: cmd = C_PRINT; break;
                case VK_F7: cmd = C_WPINDENT; break;
                case VK_F9: cmd = C_FONT; break;
                case 'N': cmd = kk.ctrl ? C_NORMAL : 0; break;
                default: break;
            }
            if (cmd) {
                eat = true;
                command(cmd);
                settle();
                return;
            }
        }
        if (kk.ctrl) {
            int cmd = 0;
            switch (kk.vk) {
                case 'B': cmd = C_BOLD; break;
                case 'I': cmd = C_ITALIC; break;
                case 'U': cmd = C_UNDER; break;
                case VK_SPACE: cmd = C_NORMAL; break;
                case 'L': cmd = C_LEFT; break;
                case 'E': cmd = C_CENTER; break;
                case 'R': cmd = C_RIGHT; break;
                case 'J': cmd = C_JUSTIFY; break;
                case 'Z': cmd = C_UNDO; break;
                case 'Y': cmd = C_REDO; break;
                case 'X': cmd = C_CUT; break;
                case 'C':
                case VK_INSERT: cmd = C_COPY; break;
                case 'V': cmd = C_PASTE; break;
                case 'A': cmd = C_SELALL; break;
                case 'F': cmd = C_FIND; break;
                case 'H': cmd = C_REPLACE; break;
                case 'S': cmd = C_SAVE; break;
                case 'O': cmd = C_OPEN; break;
                case 'N': cmd = C_NEW; break;
                case 'P': cmd = C_PRINT; break;
                case VK_RETURN: cmd = C_PAGEBREAK; break;
                case VK_F6: cmd = C_NEXTDOC; break;
                case VK_LEFT: e.wordLeft(sh); goalX = -1; follow = true; return;
                case VK_RIGHT: e.wordRight(sh); goalX = -1; follow = true; return;
                case VK_HOME: e.docHome(sh); goalX = -1; follow = true; return;
                case VK_END: e.docEnd(sh); goalX = -1; follow = true; return;
            }
            if (cmd) {
                eat = true;
                command(cmd);
                settle();
            }
            return;
        }
        follow = true;
        switch (kk.vk) {
            case VK_LEFT: e.left(sh); goalX = -1; return;
            case VK_RIGHT: e.right(sh); goalX = -1; return;
            case VK_UP: vertical(-1, sh); return;
            case VK_DOWN: vertical(1, sh); return;
            case VK_PRIOR: vertical(-1, sh, std::max(1, (int)(viewR.h / std::max(1.0, fontSize * 1.2 * k)) - 1)); return;
            case VK_NEXT: vertical(1, sh, std::max(1, (int)(viewR.h / std::max(1.0, fontSize * 1.2 * k)) - 1)); return;
            case VK_HOME: {
                int pg = 0;
                if (const vp::Line* l = lineOf(e.cur, pg)) e.moveTo(Pos{l->para, l->a}, sh);
                goalX = -1;
                return;
            }
            case VK_END: {
                int pg = 0;
                if (const vp::Line* l = lineOf(e.cur, pg)) e.moveTo(Pos{l->para, l->last ? l->b : std::max(l->a, l->b - 1)}, sh);
                goalX = -1;
                return;
            }
            case VK_RETURN:
                eat = true;
                if (e.hasSel()) e.deleteSel();
                e.selOn = false;
                e.newline();
                goalX = -1;
                return;
            case VK_TAB:
                eat = true;
                if (e.hasSel()) e.deleteSel();
                e.selOn = false;
                e.typeChar(U'\t');
                return;
            case VK_BACK:
                eat = true;
                if (e.hasSel()) e.deleteSel();
                else e.backspace();
                e.selOn = false;
                goalX = -1;
                return;
            case VK_DELETE:
                if (sh) command(C_CUT);
                else if (e.hasSel()) e.deleteSel();
                else e.del();
                e.selOn = false;
                goalX = -1;
                return;
            case VK_INSERT:
                if (sh) command(C_PASTE);
                else e.overwrite = !e.overwrite;
                return;
            case VK_F1: command(C_KEYS); settle(); return;
            case VK_F3: command(C_EXIT); settle(); return;
            case VK_F7: command(C_FINDNEXT); settle(); return;
            case VK_ESCAPE: eat = true; e.selOn = false; return;
        }
    }
    void onChar(char32_t c) override {
        if (eat) {
            eat = false;
            return;
        }
        if (dlg) {
            dlg->ch(c);
            settle();
            return;
        }
        if (mb.isActive() || c < 32) return;
        Editor& e = A.ed();
        if (e.hasSel()) e.deleteSel();
        e.selOn = false;
        e.typeChar(c);
        goalX = -1;
        follow = true;
        msg.clear();
    }
    void onWheel(int lines) override {
        if (dlg) return;
        scrollY = std::max(0, scrollY - lines * 48);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (dlg) {
            dlg->mouse(x, y, ev);
            settle();
            return;
        }
        int r = mb.mouse(x, y, ev);
        if (r > 0) {
            command(r);
            settle();
            return;
        }
        if (r < 0 || mb.isActive()) return;
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (frame.minBtn.in(x, y)) {
                A.minimize();
                return;
            }
            if (frame.maxBtn.in(x, y)) {
                A.toggleFullscreen();
                return;
            }
            if (frame.sysMenu.in(x, y) && ev == ME_DBL) {
                command(C_EXIT);
                settle();
                return;
            }
            for (const Btn& b : btns)
                if (b.r.in(x, y)) {
                    command(b.cmd);
                    settle();
                    return;
                }
            if (vs.r.in(x, y)) {
                int step = 16;
                if (y < vs.r.y + vs.r.w) scrollY -= 3 * step;
                else if (y > vs.r.y + vs.r.h - vs.r.w) scrollY += 3 * step;
                else scrollY = (int)((double)(y - vs.r.y - vs.r.w) / std::max(1, vs.r.h - 2 * vs.r.w) * std::max(0, totalH - viewR.h));
                scrollY = std::max(0, scrollY);
                return;
            }
        }
        if (!viewR.in(x, y) && !(dragging && ev == ME_MOVE)) {
            if (ev == ME_UP) dragging = false;
            return;
        }
        Editor& e = A.ed();
        Pos p;
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (!posAt(x, y, p)) return;
            e.moveTo(p, false);
            goalX = -1;
            msg.clear();
            if (ev == ME_DBL) {
                Pos a, b;
                if (e.wordAt(a, b)) {
                    e.moveTo(a, false);
                    e.moveTo(b, true);
                }
                return;
            }
            dragging = true;
            return;
        }
        if (ev == ME_MOVE && dragging) {
            if (y < viewR.y) scrollY = std::max(0, scrollY - 16);
            if (y > viewR.y + viewR.h) scrollY += 16;
            if (posAt(x, std::clamp(y, viewR.y, viewR.y + viewR.h - 1), p)) e.moveTo(p, true);
            return;
        }
        if (ev == ME_UP) dragging = false;
    }

private:
    bool eat = false;
};

}  // namespace

Theme* makeDescribeTheme(App& a) { return new DescribeTheme(a); }
Theme* makeWPOS2Theme(App& a) { return new DescribeTheme(a, true); }
Theme* makeWrite31Theme(App& a) { return new DescribeTheme(a, false, true); }
