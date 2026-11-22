// look.h - shared plumbing for the simpler looks (PC-Write, DisplayWrite, MultiMate, XyWrite,
// Brief, QEdit, vi): a one-line prompt engine, text drawing into a rectangle, file helpers,
// find/replace, spelling and thesaurus lookups, and the standard "file changed" / "save
// changes?" questions.  Each look derives from LookBase and only does its own screens and keys.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include "app.h"
#include "syntax.h"
#include "thesaurus.h"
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
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_F1 0x70
#endif
#ifndef FK
#define FK(n) (VK_F1 + (n) - 1)
#endif

namespace look {

inline std::u32string upper(std::u32string s) {
    for (auto& c : s)
        if (c >= U'a' && c <= U'z') c -= 32;
    return s;
}
inline char32_t upc(char32_t c) { return (c >= U'a' && c <= U'z') ? c - 32 : c; }

// colours for drawText
struct TextStyle {
    uint8_t text = AT(LIGHTGRAY, BLACK);
    uint8_t bold = AT(WHITE, BLACK);
    uint8_t under = AT(LIGHTGRAY, BLACK);
    uint8_t ital = AT(LIGHTGRAY, BLACK);
    uint8_t boldUnder = AT(WHITE, BLACK);
    uint8_t sel = AT(BLACK, LIGHTGRAY);
    bool realUnder = true;          // FX_UNDER on underlined characters
    char32_t softPage = 0;          // fill char for soft page break rows (0 = skip those rows)
    char32_t hardPage = 0x2550;     // fill char for hard page break rows
    uint8_t pageAttr = AT(DARKGRAY, BLACK);
    char32_t tabGlyph = U' ';       // what a tab's first cell shows
    bool blockCursor = false;       // cursor shape
    // code features (used when the look opts in and the RetroWrite settings allow)
    bool syntax = false;            // colour code files (Settings: syntax colouring)
    int synStyle = 0;               // 0 Borland, 1 Brief/QEdit, 2 monochrome (see syntax.h)
    bool lineNumbers = false;       // gutter with line numbers (Settings: line numbers)
    uint8_t gutter = AT(DARKGRAY, BLACK);
    bool brackets = false;          // highlight the matching bracket (Settings: bracket matching)
    uint8_t bracket = AT(BLACK, CYAN);
    uint8_t border = 0;             // table border colour (0 = the text colour)
    uint8_t note = 0;               // footnote number colour (0 = bold)
    // 1.7: revisions, comments, live spelling (0 = a default derived from the colours above)
    uint8_t ins = 0;                // inserted text (also underlined)
    uint8_t del = 0;                // deleted text (also struck through)
    uint8_t comment = 0;            // comment anchor
    uint8_t misspell = 0;           // misspelled word (spell as you type)
    char32_t commentGlyph = 0x00A4; // what a comment anchor shows
};

struct Prompt {
    enum Type { NONE, TEXT, YESNO, KEY } type = NONE;
    std::u32string label, input;
    int icur = 0;
    bool fresh = true;  // first typed character replaces the default
    std::function<void(const std::u32string&)> onText;
    std::function<void(bool)> onYes;
    std::function<void(char32_t)> onKey;     // KEY: the (upper-cased) character, or '\r'
    std::function<void(int)> onArrow;        // TEXT: Up/Down
    std::function<void()> onCancel;          // Esc (after the prompt is gone)
};

class LookBase : public Theme {
public:
    explicit LookBase(App& a) : A(a) {}

    bool idle() const override { return pr.type == Prompt::NONE && !busy(); }
    bool requestClose() override {
        pr = Prompt{};
        exitCheck();
        return false;
    }
    void onDiskChanged(int i) override {
        Editor& e = *A.eds[i];
        A.ignoreDiskChange(e);
        askKey(U("File ") + fromW(fileNameOf(e.doc->path)) + U(" changed on disk") +
                   (e.doc->dirty ? U(" (your edits would be lost)") : U("")) + U(": R reload, F follow, K keep? "),
               [this, i](char32_t c) {
                   if (i >= (int)A.eds.size()) return;
                   Editor& e = *A.eds[i];
                   std::wstring err;
                   if (c == U'R' && !A.reload(e, ENC_AUTO, err)) error(err);
                   if (c == U'F') {
                       e.doc->dirty = false;
                       A.setFollow(e, true);
                       say(U("Following the file (it reloads as it grows)"));
                   }
               });
    }

protected:
    App& A;
    int W = 80, H = 25;
    Prompt pr;
    std::u32string msg;   // one-line message; cleared on the next key
    bool eatChar = false; // swallow the WM_CHAR of a key already handled in onKey
    bool noScroll = false;

    Editor& E() { return A.ed(); }
    virtual bool busy() const { return false; }  // the look's own modal screens

    // ---------------------------------------------------------------- messages
    void say(const std::u32string& m) { msg = m; }
    void error(const std::wstring& m) {
        msg = fromW(m);
        A.beep();
    }
    void error(const char* m) {
        msg = U(m);
        A.beep();
    }
    // call at the top of draw(): picks up App notices (save warnings, follow mode)
    void takeNotice() {
        if (!A.notice.empty()) {
            msg = A.notice;
            A.notice.clear();
        }
    }

    // ---------------------------------------------------------------- prompts
    void ask(const std::u32string& label, const std::u32string& def, std::function<void(const std::u32string&)> done) {
        pr = Prompt{};
        pr.type = Prompt::TEXT;
        pr.label = label;
        pr.input = def;
        pr.icur = (int)def.size();
        pr.onText = std::move(done);
    }
    void askYN(const std::u32string& label, std::function<void(bool)> done) {
        pr = Prompt{};
        pr.type = Prompt::YESNO;
        pr.label = label;
        pr.onYes = std::move(done);
    }
    void askKey(const std::u32string& label, std::function<void(char32_t)> done) {
        pr = Prompt{};
        pr.type = Prompt::KEY;
        pr.label = label;
        pr.onKey = std::move(done);
    }
    // file name prompt; Up/Down walk the recently used files
    void askFile(const std::u32string& label, std::function<void(const std::wstring&)> done, const std::u32string& def = U"") {
        ask(label, def, [this, done](const std::u32string& v) {
            if (!v.empty()) done(A.fullPath(toW(v)));
        });
        auto idx = std::make_shared<int>(-1);
        pr.onArrow = [this, idx](int d) {
            int n = (int)A.set.recent.size();
            if (!n) return;
            *idx = std::clamp(*idx + (d < 0 ? 1 : -1), -1, n - 1);
            pr.input = *idx < 0 ? std::u32string() : fromW(A.set.recent[*idx]);
            pr.icur = (int)pr.input.size();
            pr.fresh = false;
        };
    }

    // feed keys to an active prompt: true if the prompt took the key
    bool promptKey(const Key& k) {
        if (pr.type == Prompt::NONE) return false;
        eatChar = false;
        if (k.vk == VK_ESCAPE || (k.vk == FK(1) && pr.type != Prompt::TEXT)) {
            auto c = pr.onCancel;
            pr = Prompt{};
            eatChar = true;
            if (c) c();
            return true;
        }
        if (pr.type == Prompt::KEY) {
            if (k.vk == VK_RETURN) {
                auto f = pr.onKey;
                pr = Prompt{};
                eatChar = true;
                if (f) f(U'\r');
            } else if (k.ctrl && !k.alt && k.vk >= 'A' && k.vk <= 'Z') {
                auto f = pr.onKey;
                pr = Prompt{};
                eatChar = true;
                if (f) f((char32_t)k.vk);
            }
            return true;
        }
        if (pr.type == Prompt::YESNO) {
            if (k.vk == VK_RETURN) {  // Enter = No, like most of these programs
                auto f = pr.onYes;
                pr = Prompt{};
                eatChar = true;
                if (f) f(false);
            }
            return true;
        }
        std::u32string& in = pr.input;
        switch (k.vk) {
            case VK_RETURN: {
                auto f = pr.onText;
                std::u32string v = in;
                pr = Prompt{};
                eatChar = true;
                if (f) f(v);
                return true;
            }
            case VK_LEFT: if (pr.icur > 0) --pr.icur; pr.fresh = false; break;
            case VK_RIGHT: if (pr.icur < (int)in.size()) ++pr.icur; pr.fresh = false; break;
            case VK_HOME: pr.icur = 0; pr.fresh = false; break;
            case VK_END: pr.icur = (int)in.size(); pr.fresh = false; break;
            case VK_BACK:
                if (pr.fresh) { in.clear(); pr.icur = 0; }
                else if (pr.icur > 0) in.erase(--pr.icur, 1);
                pr.fresh = false;
                break;
            case VK_DELETE:
                if (pr.fresh) { in.clear(); pr.icur = 0; }
                else if (pr.icur < (int)in.size()) in.erase(pr.icur, 1);
                pr.fresh = false;
                break;
            case VK_UP:
            case VK_DOWN:
                if (pr.onArrow) pr.onArrow(k.vk == VK_UP ? -1 : 1);
                break;
            default:
                if ((k.shift && k.vk == VK_INSERT) || (k.ctrl && k.vk == 'V')) {
                    std::u32string t = A.clipboardText();
                    size_t nl = t.find_first_of(U"\r\n");
                    if (nl != std::u32string::npos) t.resize(nl);
                    if (pr.fresh) { in.clear(); pr.icur = 0; pr.fresh = false; }
                    in.insert(pr.icur, t);
                    pr.icur += (int)t.size();
                    eatChar = true;
                }
                break;
        }
        return true;
    }

    bool promptChar(char32_t c) {
        if (pr.type == Prompt::NONE) return false;
        if (c < 32) return true;
        switch (pr.type) {
            case Prompt::YESNO: {
                char32_t u = upc(c);
                if (u == U'Y' || u == U'N') {
                    auto f = pr.onYes;
                    pr = Prompt{};
                    if (f) f(u == U'Y');
                }
                return true;
            }
            case Prompt::KEY: {
                auto f = pr.onKey;
                pr = Prompt{};
                if (f) f(upc(c));
                return true;
            }
            case Prompt::TEXT:
                if (pr.fresh) { pr.input.clear(); pr.icur = 0; pr.fresh = false; }
                pr.input.insert(pr.input.begin() + pr.icur, c);
                ++pr.icur;
                return true;
            default: return true;
        }
    }

    // draws the prompt at (x,y) and puts the cursor in it; returns the column after it
    int drawPrompt(Screen& s, int x, int y, uint8_t labelAt, uint8_t inputAt, int maxw = -1) {
        if (pr.type == Prompt::NONE) return x;
        if (maxw < 0) maxw = s.w - x;
        int lx = s.text(x, y, pr.label, labelAt, maxw);
        int ix = x + lx;
        if (pr.type == Prompt::TEXT) {
            int room = std::max(1, x + maxw - ix - 1);
            int scroll = std::max(0, pr.icur - room + 1);
            s.text(ix, y, pr.input.substr(std::min((size_t)scroll, pr.input.size())), inputAt, room);
            s.curX = ix + pr.icur - scroll;
        } else {
            s.curX = ix;
        }
        s.curY = y;
        s.curOn = true;
        s.curBlock = false;
        return ix + (pr.type == Prompt::TEXT ? (int)pr.input.size() : 0);
    }

    // ---------------------------------------------------------------- layout + text
    static void setLayout(Editor& e, bool wrap, int width, int tab, int linesPerPage, bool pageLines) {
        if (e.forceWrap && !wrap) {  // e-mail: wrapped on the screen, whatever the look's setting
            wrap = true;
            if (width < 20) width = 76;
        }
        e.lp.wrap = wrap;
        e.lp.width = wrap ? std::max(10, width) : 100000;
        e.lp.tab = std::max(1, tab);
        e.lp.linesPerPage = linesPerPage;
        e.lp.showPageLines = pageLines;
        e.autoIndent = false;
        e.enterEndsFormat = false;
    }
    static bool isCodeFile(const Editor& e) {
        std::wstring ext = extOf(e.doc->path);
        static const wchar_t* code[] = {L".c", L".h", L".cpp", L".hpp", L".cc", L".cxx", L".asm", L".s", L".bat",
                                        L".cmd", L".ps1", L".pas", L".bas", L".py", L".js", L".ts", L".java",
                                        L".cs", L".ini", L".cfg", L".conf", L".mak", L".json", L".xml", L".html",
                                        L".css", L".sh", L".log", L".md", L".csv", L".txt", nullptr};
        for (int i = 0; code[i]; ++i)
            if (ext == code[i]) return true;
        return false;
    }

    uint8_t charAttr(const TextStyle& st, uint8_t a) const {
        if ((a & A_BOLD) && (a & A_UNDER)) return st.boldUnder;
        if (a & A_BOLD) return st.bold;
        if (a & A_UNDER) return st.under;
        if (a & A_ITALIC) return st.ital;
        return st.text;
    }

    // width of the line-number gutter drawText will use (0 if none)
    int gutterWidth(const Editor& e, const TextStyle& st) const {
        if (!st.lineNumbers) return 0;  // looks pass their own switch (default: the RetroWrite setting)
        int n = (int)e.doc->paras.size(), w = 1;
        while (n >= 10) {
            n /= 10;
            ++w;
        }
        return std::max(4, w) + 1;
    }

    // Draw the editor's text into the rectangle (x0,y0,w,h): scrolls to the cursor (unless
    // noScroll), shows the selection, Ctrl-K style block and column block, tables, newspaper
    // columns, footnote numbers, syntax colours, line numbers and bracket matching, and places
    // the cursor if wanted.  perRow(row, lineIndex or -1) runs after each row is drawn.
    void drawText(Screen& s, Editor& e, int x0, int y0, int w, int h, const TextStyle& st, bool showCursor,
                  const std::function<void(int, int)>& perRow = nullptr) {
        int gw = gutterWidth(e, st);
        int tx = x0 + gw, tw = std::max(1, w - gw);
        e.ensureLayout();
        if (!noScroll) e.scrollToCursor(h, tw);
        noScroll = false;
        Pos a, b;
        bool blk = !e.colSel && e.getBlock(a, b);
        bool colBlk = e.colSel && e.hasSel();
        int lang = st.syntax ? synLangFor(e.doc->path) : SL_NONE;
        Pos bA{-1, -1}, bB{-1, -1};
        bool brk = st.brackets && A.set.bracketMatch && matchBracket(*e.doc, e.cur, bA, bB);
        std::vector<RowCell> cells;
        std::vector<uint8_t> cls;
        int clsPara = -1;
        std::vector<SpellErr> spErr;
        int spPara = -1;
        int row = 0, curRow = -1, curX = 0;
        int li = e.top;
        int curLine = e.lay.lineOf(e.cur);
        for (; row < h; ++li) {
            if (li >= (int)e.lay.lines.size()) {
                if (perRow) perRow(row, -1);
                ++row;
                continue;
            }
            const VLine& v = e.lay.lines[li];
            int y = y0 + row;
            if (v.kind == LK_SOFTPAGE || v.kind == LK_HARDPAGE) {
                char32_t f = v.kind == LK_HARDPAGE ? st.hardPage : st.softPage;
                if (!f) continue;  // soft page rows not shown
                s.fill(tx, y, tw, 1, f, st.pageAttr);
                if (perRow) perRow(row, li);
                ++row;
                continue;
            }
            if (gw && v.kind == LK_TEXT) {
                bool first = v.s == 0 || (v.p == 0 && v.s == 0);
                if (first) {
                    std::u32string num = itou(v.p + 1);
                    while ((int)num.size() < gw - 1) num = U" " + num;
                    s.text(x0, y, num, st.gutter, gw - 1);
                }
            }
            e.lay.rowCells(*e.doc, li, cells);
            for (int c = 0; c < (int)cells.size(); ++c) {
                int x = c - e.leftCol;
                if (x < 0 || x >= tw) continue;
                const RowCell& rc = cells[c];
                if (rc.kind == RC_EMPTY) continue;
                if (rc.kind == RC_BORDER) {
                    s.put(tx + x, y, rc.ch, st.border ? st.border : st.text);
                    continue;
                }
                bool in = blk && Pos{rc.p, rc.o} >= a && Pos{rc.p, rc.o} < b;
                if (colBlk && e.inColRect(rc.p, c)) in = true;
                uint8_t at = charAttr(st, rc.a);
                if (rc.kind == RC_NOTE) at = st.note ? st.note : st.bold;
                else if (lang != SL_NONE && rc.kind == RC_TEXT) {
                    if (clsPara != rc.p) {
                        synLine(*e.doc, lang, rc.p, cls);
                        clsPara = rc.p;
                    }
                    if (rc.o < (int)cls.size() && cls[rc.o] != SY_TEXT) at = synAttr(cls[rc.o], at, st.synStyle);
                }
                // 1.7: revisions, comment anchors, spell-as-you-type
                uint8_t fx = 0;
                char32_t ch = rc.ch;
                if (rc.kind == RC_COMMENT) {
                    at = commentAttr(st.text, st.comment);
                    ch = st.commentGlyph ? st.commentGlyph : COMMENT_GLYPH;
                } else if (rc.a & (A_INS | A_DEL)) {
                    at = revisionAttr(rc.a, at, st.ins, st.del);
                    fx |= revisionFx(rc.a);
                }
                if (rc.kind == RC_TEXT) {
                    if (spPara != rc.p) {
                        spPara = rc.p;
                        const std::vector<SpellErr>* se = A.spellLive(*e.doc, rc.p);
                        if (se) spErr = *se;
                        else spErr.clear();
                    }
                    for (const SpellErr& er : spErr)
                        if (rc.o >= er.start && rc.o < er.start + er.len) {
                            fx |= FX_WAVY;
                            if (st.misspell) at = st.misspell;
                            break;
                        }
                }
                if (brk && ((rc.p == bA.p && rc.o == bA.o) || (rc.p == bB.p && rc.o == bB.o))) at = st.bracket;
                if (e.lockFrom >= 0 && rc.p >= e.lockFrom) at = quoteDim(at);  // the quoted thread of a reply (read-only)
                if (in) at = st.sel;
                if (!in && st.realUnder && (rc.a & A_UNDER) && rc.ch != U' ') fx |= FX_UNDER;
                if (rc.kind == RC_TAB && (c == 0 || cells[c - 1].kind != RC_TAB || cells[c - 1].o != rc.o)) ch = st.tabGlyph;
                s.put(tx + x, y, ch, at, fx);
            }
            if (li == curLine) {
                curRow = row;
                curX = e.lay.colOf(*e.doc, e.cur) - e.leftCol;
            }
            if (perRow) perRow(row, li);
            ++row;
        }
        if (showCursor && curRow >= 0 && curX >= 0 && curX < tw) {
            s.curX = tx + curX;
            s.curY = y0 + curRow;
            s.curOn = true;
            s.curBlock = st.blockCursor;
        }
    }

    // screen position -> document position inside a text rectangle drawn by drawText
    // (only correct when soft page rows are shown, or when there are none)
    Pos posAt(Editor& e, int x0, int y0, int x, int y, const TextStyle* st = nullptr) {
        e.ensureLayout();
        int gw = st ? gutterWidth(e, *st) : 0;
        return e.lay.posAt(*e.doc, e.top + (y - y0), x - x0 - gw + e.leftCol);
    }

    // ---------------------------------------------------------------- files
    // open (or switch to) a file; a missing file becomes a new document of that name
    bool openPath(const std::wstring& path) {
        std::wstring err;
        if (!A.open(path, 0, err)) {
            error(err);
            return false;
        }
        return true;
    }
    // save the current document to path (empty = its own); fmt FMT_NONE = by extension
    bool saveTo(const std::wstring& path0, FileFmt fmt = FMT_NONE) {
        Editor& e = E();
        std::wstring path = path0.empty() ? e.doc->path : path0;
        if (path.empty()) return false;
        std::wstring err;
        if (!A.save(e, path, err, fmt)) {
            error(err);
            return false;
        }
        return true;
    }
    // save, asking for a name if there is none, then call then()
    void saveCurrent(std::function<void()> then = nullptr, const char* label = "Save as: ") {
        Editor& e = E();
        if (e.doc->path.empty()) {
            askFile(U(label), [this, then](const std::wstring& p) {
                std::wstring path = p;
                if (extOf(path).empty()) path += L".txt";
                if (saveTo(path) && then) then();
            });
            return;
        }
        if (saveTo(L"") && then) then();
    }
    // question used by exitCheck; looks override for their own wording
    virtual std::u32string saveQuestion(Editor& e) {
        return U("Save changes to ") + (e.doc->path.empty() ? U("(untitled)") : fromW(fileNameOf(e.doc->path))) +
               U("? (Y/N, Esc cancels) ");
    }
    // quit: ask about every changed document, then leave
    void exitCheck() {
        if (A.extFinish()) return;  // editing for another program: save and close in one step
        for (int i = 0; i < (int)A.eds.size(); ++i) {
            if (!A.eds[i]->doc->dirty) continue;
            A.selectDoc(i);
            askKey(saveQuestion(E()), [this](char32_t c) {
                if (c == U'Y') saveCurrent([this]() { exitCheck(); });
                else if (c == U'N') {
                    E().doc->dirty = false;
                    exitCheck();
                }
            });
            return;
        }
        A.quit();
    }
    // close the current document (asking first if changed)
    void closeCurrent(std::function<void()> then = nullptr) {
        Editor& e = E();
        auto go = [this, then]() {
            A.closeDoc(A.curEd);
            if (then) then();
        };
        if (!e.doc->dirty) {
            go();
            return;
        }
        askKey(saveQuestion(e), [this, go](char32_t c) {
            if (c == U'Y') saveCurrent(go);
            else if (c == U'N') {
                E().doc->dirty = false;
                go();
            }
        });
    }
    void printDoc(bool dialog = true) {
        std::wstring err;
        if (!A.print(E(), 0, 0, dialog, err) && !err.empty()) error(err);
    }
    bool pdfTo(const std::wstring& path) {
        std::wstring err;
        if (!A.pdf(E(), path, err)) {
            error(err);
            return false;
        }
        return true;
    }
    void preview() {
        wchar_t* t = _wgetenv(L"TEMP");
        std::wstring path = std::wstring(t ? t : L".") + L"\\RetroWrite-preview.pdf";
        if (pdfTo(path)) A.openWithShell(path);
    }

    // ---------------------------------------------------------------- search
    // sets the editor's find options and searches once; false (and a beep) if not found
    bool findText(const std::u32string& text, bool matchCase, bool wholeWord, bool backward) {
        Editor& e = E();
        e.find.text = text;
        e.find.matchCase = matchCase;
        e.find.wholeWord = wholeWord;
        e.find.backward = backward;
        if (text.empty()) return false;
        if (!e.findNext()) {
            A.beep();
            return false;
        }
        return true;
    }
    // replace with y/n/a questions; then() gets the number of replacements
    void replaceLoop(std::function<void(int)> then = nullptr, const char* question = "Replace? (Y)es (N)o (A)ll (Esc) ") {
        auto count = std::make_shared<int>(0);
        auto step = std::make_shared<std::function<void()>>();
        *step = [this, count, step, then, question]() {
            Editor& e = E();
            if (!e.findNext()) {
                if (then) then(*count);
                return;
            }
            askKey(U(question), [this, count, step, then](char32_t c) {
                Editor& e = E();
                if (c == U'Y') {
                    e.replaceCurrent();
                    ++*count;
                    (*step)();
                } else if (c == U'N') {
                    e.endSel();
                    (*step)();
                } else if (c == U'A') {
                    e.replaceCurrent();
                    ++*count;
                    while (e.findNext()) {
                        e.replaceCurrent();
                        ++*count;
                    }
                    if (then) then(*count);
                }
            });
            pr.onCancel = [then, count]() {
                if (then) then(*count);
            };
        };
        (*step)();
    }

    // ---------------------------------------------------------------- spelling / thesaurus
    // next misspelled word at or after from; fills a,b,word and up to 9 suggestions
    bool nextMisspelling(Pos from, Pos& a, Pos& b, std::u32string& word, std::vector<std::u32string>& sugg) {
        Editor& e = E();
        if (!spellAvailable()) return false;
        for (int p = from.p; p < (int)e.doc->paras.size(); ++p) {
            const Para& P = e.doc->paras[p];
            if (P.t.empty()) continue;
            std::u32string t;
            t.reserve(P.t.size());
            for (const Ch& c : P.t) t += c.c;
            for (const SpellErr& er : spellCheck(t)) {
                if (p == from.p && er.start < from.o) continue;
                a = Pos{p, er.start};
                b = Pos{p, er.start + er.len};
                word = t.substr(er.start, er.len);
                sugg = spellSuggest(word);
                if (sugg.size() > 9) sugg.resize(9);
                return true;
            }
        }
        return false;
    }
    // synonyms for the word at the cursor, flattened: "(noun) a, b, c" lines and a word list
    bool synonyms(Pos& a, Pos& b, std::u32string& head, std::vector<std::u32string>& words,
                  std::vector<std::u32string>* lines = nullptr) {
        Editor& e = E();
        if (!thesAvailable() || !e.wordAt(a, b)) return false;
        ThesEntry te;
        if (!thesLookup(e.doc->text(a, b), te)) return false;
        head = te.head;
        words.clear();
        for (const ThesGroup& g : te.groups) {
            const char* pos = g.pos == 'n' ? "noun" : g.pos == 'v' ? "verb" : g.pos == 'a' ? "adjective" : "adverb";
            for (const auto& sense : g.senses) {
                std::u32string line = U("(") + U(pos) + U(") ");
                bool first = true;
                for (const auto& w : sense) {
                    if (w == te.head) continue;
                    if (std::find(words.begin(), words.end(), w) == words.end()) words.push_back(w);
                    line += (first ? U("") : U(", ")) + w;
                    first = false;
                }
                if (lines && !first) lines->push_back(line);
            }
            if (!g.antonyms.empty() && lines) {
                std::u32string line = U("(") + U(pos) + U(", opposite) ");
                for (size_t i = 0; i < g.antonyms.size(); ++i) line += (i ? U(", ") : U("")) + g.antonyms[i];
                lines->push_back(line);
            }
        }
        return !words.empty();
    }

    // ---------------------------------------------------------------- misc
    std::u32string docName(const Editor& e, bool full = false) const {
        if (e.doc->path.empty()) return U("NONAME");
        return fromW(full ? e.doc->path : fileNameOf(e.doc->path));
    }
    void nextLook() { A.switchTheme((A.set.theme + 1) % TH_COUNT); }
};

}  // namespace look
