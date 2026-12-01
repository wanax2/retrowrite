// os2edit.cpp - the OS/2 System Editor (E.EXE, OS/2 2.x) look: the first graphical (LF_OS2) look.
// A frame window with the File / Edit / Options / Help menus, a white client area in System
// Monospaced text, scroll bars, and PM dialogs. It edits the same documents as every other look
// (plain text view: no character formatting is shown, as in the original).
#include <windows.h>
#include <algorithm>
#include <memory>
#include "app.h"
#include "canvas.h"
#include "layout.h"
#include "pmui.h"
#include "util.h"

namespace {

enum Cmd {
    C_NEW = 1, C_OPEN, C_SAVE, C_SAVEAS, C_PRINT, C_EXIT,
    C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_CLEAR, C_FIND, C_FINDNEXT, C_SELALL,
    C_WRAP, C_FONT, C_LOOK, C_SETTINGS,
    C_HELPKEYS, C_ABOUT,
    C_TIMEDATE, C_DELETE,
};

class OS2Edit : public Theme {
public:
    explicit OS2Edit(App& a, bool notepad = false) : A(a), np(notepad) {
        wrap = A.opt(np ? "np.wrap" : "os2e.wrap", 0) != 0;
        fontPts = A.opt(np ? "np.font" : "os2e.font", 10);
        if (np) {  // Windows 3.1 Notepad: File Edit Search Help
            mb.menus = {
                {U"~File",
                 {{U"~New", C_NEW}, {U"~Open...", C_OPEN}, {U"~Save", C_SAVE}, {U"Save ~As...", C_SAVEAS}, {U"", 0, U"", true},
                  {U"~Print", C_PRINT}, {U"", 0, U"", true}, {U"E~xit", C_EXIT}}},
                {U"~Edit",
                 {{U"~Undo", C_UNDO, U"Ctrl+Z"}, {U"", 0, U"", true}, {U"Cu~t", C_CUT, U"Ctrl+X"}, {U"~Copy", C_COPY, U"Ctrl+C"},
                  {U"~Paste", C_PASTE, U"Ctrl+V"}, {U"De~lete", C_DELETE, U"Del"}, {U"", 0, U"", true},
                  {U"Select ~All", C_SELALL}, {U"Time/~Date", C_TIMEDATE, U"F5"}, {U"", 0, U"", true}, {U"~Word Wrap", C_WRAP}}},
                {U"~Search", {{U"~Find...", C_FIND}, {U"Find ~Next", C_FINDNEXT, U"F3"}}},
                {U"~Help",
                 {{U"~Contents", C_HELPKEYS}, {U"", 0, U"", true}, {U"RetroWrite ~looks...", C_LOOK, U"Ctrl+Shift+L"},
                  {U"RetroWrite ~settings...", C_SETTINGS, U"Ctrl+Shift+O"}, {U"", 0, U"", true}, {U"~About Notepad...", C_ABOUT}}},
            };
            mb.onOpen = [this](int m) {
                if (m == 1) {
                    Editor& e = A.ed();
                    mb.menus[1].items[10].checked = wrap;
                    for (int i : {2, 3, 5}) mb.menus[1].items[i].disabled = !e.hasSel();
                }
            };
            return;
        }
        mb.menus = {
            {U"~File",
             {{U"~New", C_NEW}, {U"~Open...", C_OPEN}, {U"~Save", C_SAVE}, {U"Save ~as...", C_SAVEAS}, {U"", 0, U"", true},
              {U"~Print", C_PRINT}, {U"", 0, U"", true}, {U"E~xit", C_EXIT, U"F3"}}},
            {U"~Edit",
             {{U"~Undo", C_UNDO, U"Alt+Backspace"}, {U"~Redo", C_REDO}, {U"", 0, U"", true},
              {U"Cu~t", C_CUT, U"Shift+Delete"}, {U"~Copy", C_COPY, U"Ctrl+Insert"}, {U"~Paste", C_PASTE, U"Shift+Insert"},
              {U"Cl~ear", C_CLEAR, U"Delete"}, {U"", 0, U"", true}, {U"~Find...", C_FIND, U"Ctrl+F"},
              {U"Find ~next", C_FINDNEXT, U"F7"}, {U"Select ~all", C_SELALL, U"Ctrl+/"}}},
            {U"~Options",
             {{U"~Word wrap", C_WRAP}, {U"Set ~font...", C_FONT}, {U"", 0, U"", true},
              {U"RetroWrite ~looks...", C_LOOK, U"Ctrl+Shift+L"}, {U"RetroWrite ~settings...", C_SETTINGS, U"Ctrl+Shift+O"}}},
            {U"~Help", {{U"~Keys help", C_HELPKEYS, U"F1"}, {U"", 0, U"", true}, {U"~Product information", C_ABOUT}}},
        };
        mb.onOpen = [this](int m) {
            if (m == 2) mb.menus[2].items[0].checked = wrap;
            if (m == 1) {
                Editor& e = A.ed();
                for (int i : {3, 4, 6}) mb.menus[1].items[i].disabled = !e.hasSel();
            }
        };
    }

    const wchar_t* name() const override { return np ? L"Notepad" : L"OS/2 System Editor"; }

    void onActivate() override {
        mb.close();
        dlg.reset();
    }

    bool idle() const override { return !dlg && !mb.isActive(); }

    // ---------------------------------------------------------------- drawing
    void paint(Canvas& c) override {
        Editor& e = A.ed();
        pmStyle = np ? PMS_WIN31 : PMS_OS2;
        mono = fontPts == 10 ? (int)PMF_MONO : c.createFont(L"Courier New", fontPts, true, false, false);
        c.fill(0, 0, c.w, c.h, np ? 0x008080 : PM_DESKTOP);
        std::u32string nm = e.doc->path.empty() ? U"Untitled" : fromW(fileNameOf(e.doc->path));
        if (np) {
            std::u32string up = nm;
            for (auto& ch : up) ch = (ch >= U'a' && ch <= U'z') ? ch - 32 : ch;
            frame = pmDrawFrame(c, {0, 0, c.w, c.h}, U"Notepad - " + (e.doc->path.empty() ? U"(Untitled)" : up));
        } else
        frame = pmDrawFrame(c, {0, 0, c.w, c.h}, nm + (e.doc->dirty ? U" (modified)" : U"") + U" - System Editor");
        PmRect cl = frame.client;
        int mh = mb.height(c);
        menuBar = {cl.x, cl.y, cl.w, mh};
        int sb = c.S(16);
        text = {cl.x, cl.y + mh, cl.w - sb, cl.h - mh - sb};
        vs.vertical = true;
        vs.r = {cl.x + cl.w - sb, text.y, sb, text.h};
        hs.vertical = false;
        hs.r = {cl.x, text.y + text.h, cl.w - sb, sb};
        c.fill(vs.r.x, hs.r.y, sb, sb, PM_PALEGRAY);

        // text metrics and layout: one System Monospaced cell per layout column
        charW = std::max(1, c.textWidth(U"M", mono));
        lineH = std::max(1, c.fontHeight(mono));
        pad = c.S(4);
        rows = std::max(1, (text.h - pad) / lineH);
        cols = std::max(10, (text.w - 2 * pad) / charW);
        e.lp.wrap = wrap || e.forceWrap;
        e.lp.width = e.lp.wrap ? std::max(10, cols - 1) : 4000;
        e.lp.linesPerPage = 0;
        e.lp.tab = 8;
        e.ensureLayout();
        if (follow) e.scrollToCursor(rows, cols - 1);
        follow = true;

        c.fill(text.x, text.y, text.w, text.h, PM_WINDOW);
        c.clip(text.x, text.y, text.w, text.h);
        Pos sa, sb2;
        bool sel = e.hasSel();
        if (sel) e.selRange(sa, sb2);
        std::vector<RowCell> cells;
        const Layout& L = e.lay;
        int curLine = e.curLine(), curCol = e.curCol();
        for (int r = 0; r < rows + 1; ++r) {
            int li = e.top + r;
            if (li >= (int)L.lines.size()) break;
            const VLine& v = L.lines[li];
            int y = text.y + pad / 2 + r * lineH;
            if (v.kind != LK_TEXT && v.kind != LK_BORDER) continue;
            L.rowCells(*e.doc, li, cells);
            // runs of cells with the same selected state, drawn as text
            int x0 = -1;
            std::u32string run;
            bool runSel = false;
            uint8_t runRev = 0;  // A_INS / A_DEL: tracked changes show underlined / struck through
            auto flush = [&](int endCol) {
                if (x0 < 0) return;
                int px = text.x + pad + (x0 - e.leftCol) * charW, pw = (endCol - x0) * charW;
                if (runSel) c.fill(px, y, pw, lineH, PM_SELECTION);
                uint32_t col = runSel ? PM_SELECTIONTEXT : runRev & A_DEL ? 0xC00000 : runRev & A_INS ? 0x008000 : PM_WINDOWTEXT;
                c.text(px, y, run, mono, col);
                if (runRev & A_DEL) c.fill(px, y + lineH / 2, pw, std::max(1, c.S(1)), col);
                else if (runRev & A_INS) c.fill(px, y + c.fontAscent(mono) + 1, pw, std::max(1, c.S(1)), col);
                run.clear();
                x0 = -1;
            };
            int last = std::min((int)cells.size(), e.leftCol + cols + 1);
            for (int x = e.leftCol; x < last; ++x) {
                const RowCell& rc = cells[x];
                char32_t ch = rc.kind == RC_EMPTY ? U' ' : rc.ch;
                if (rc.kind == RC_TAB) ch = U' ';
                bool s = sel && rc.p >= 0 && (rc.kind == RC_TEXT || rc.kind == RC_TAB) && !(Pos{rc.p, rc.o} < sa) && Pos{rc.p, rc.o} < sb2;
                uint8_t rv = rc.kind == RC_TEXT ? (uint8_t)(rc.a & (A_INS | A_DEL)) : 0;
                if (x0 >= 0 && (s != runSel || rv != runRev)) flush(x);
                if (x0 < 0) {
                    x0 = x;
                    runSel = s;
                    runRev = rv;
                }
                run += ch;
            }
            flush(last);
            // a selected paragraph end shows as one selected cell, as PM's MLE did
            if (sel && v.lastOfPara && v.p >= sa.p && v.p < sb2.p) {
                int ex = std::max(0, (int)cells.size());
                int px = text.x + pad + (ex - e.leftCol) * charW;
                if (ex >= e.leftCol) c.fill(px, y, charW / 2, lineH, PM_SELECTION);
            }
        }
        // the cursor: a thin bar (insert) or a box (overtype), blinking
        if (c.caretOn && !dlg && !mb.isActive()) {
            int cy = text.y + pad / 2 + (curLine - e.top) * lineH, cx = text.x + pad + (curCol - e.leftCol) * charW;
            if (cy >= text.y && cy < text.y + text.h) {
                if (e.overwrite) {
                    c.fill(cx, cy + lineH - c.S(3), charW, c.S(3), PM_BLACK);
                } else c.fill(cx, cy, std::max(2, c.S(2)), lineH, PM_BLACK);
            }
        }
        c.unclip();

        // scroll bars
        vs.range = std::max(1, (int)L.lines.size());
        vs.page = rows;
        vs.pos = e.top;
        int widest = cols;
        for (int r = 0; r < rows && e.top + r < (int)L.lines.size(); ++r) {
            const VLine& v = L.lines[e.top + r];
            widest = std::max(widest, v.e - v.s + 1);
        }
        hs.range = wrap ? cols : std::max(widest, e.leftCol + cols);
        hs.page = cols;
        hs.pos = e.leftCol;
        pmDrawScroll(c, vs);
        pmDrawScroll(c, hs);

        mb.draw(c, menuBar);  // last: an open pull-down covers the text
        if (dlg) dlg->draw(c);
        canvas = &c;
    }

    // ---------------------------------------------------------------- keyboard
    void onKey(const Key& k) override {
        if (dlg) {
            dlg->key(k);
            if (dlg && dlg->done) dlg.reset();
            return;
        }
        if (int r = mb.key(k)) {
            if (r > 0) command(r);
            return;
        }
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z' && mb.altLetter(k.vk)) return;
        Editor& e = A.ed();
        bool sh = k.shift;
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: e.docHome(sh); return;
                case VK_END: e.docEnd(sh); return;
                case VK_INSERT: command(C_COPY); return;
                case 'C': command(C_COPY); return;
                case 'X': command(C_CUT); return;
                case 'V': command(C_PASTE); return;
                case 'Z': command(C_UNDO); return;
                case 'Y': command(C_REDO); return;
                case 'F': command(C_FIND); return;
                case 'S': command(C_SAVE); return;
                case 'O': command(C_OPEN); return;
                case 'N': command(C_NEW); return;
                case 'P': command(C_PRINT); return;
                case 'A': case VK_OEM_2: command(C_SELALL); return;
                default: return;
            }
        }
        if (k.alt && k.vk == VK_BACK) {
            command(C_UNDO);
            return;
        }
        if (k.alt) return;
        switch (k.vk) {
            case VK_LEFT: e.left(sh); break;
            case VK_RIGHT: e.right(sh); break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_PRIOR: e.pageUp(rows, sh); break;
            case VK_NEXT: e.pageDown(rows, sh); break;
            case VK_RETURN: e.newline(); break;
            case VK_TAB: e.typeChar(U'\t'); break;
            case VK_BACK: e.backspace(); break;
            case VK_DELETE:
                if (sh) command(C_CUT);
                else if (e.hasSel()) e.deleteSel();
                else e.del();
                break;
            case VK_INSERT:
                if (sh) command(C_PASTE);
                else e.overwrite = !e.overwrite;
                break;
            case VK_F1: command(C_HELPKEYS); break;
            case VK_F3: command(np ? C_FINDNEXT : C_EXIT); break;
            case VK_F5: if (np) command(C_TIMEDATE); else return; break;
            case VK_F7: if (!np) command(C_FINDNEXT); else return; break;
            default: return;
        }
        if (!sh && k.vk != VK_DELETE && k.vk != VK_BACK && k.vk != VK_RETURN && k.vk != VK_TAB && k.vk != VK_INSERT) {
            // moving without Shift drops the selection
        }
    }

    void onChar(char32_t ch) override {
        if (dlg) {
            dlg->ch(ch);
            return;
        }
        if (mb.isActive()) return;
        Editor& e = A.ed();
        if (e.hasSel()) e.deleteSel();
        e.selOn = false;
        e.typeChar(ch);
    }

    // ---------------------------------------------------------------- mouse
    void onMouse(int x, int y, MouseEv ev) override {
        if (dlg) {
            dlg->mouse(x, y, ev);
            if (dlg && dlg->done) dlg.reset();
            return;
        }
        if (int r = mb.mouse(x, y, ev)) {
            if (r > 0) command(r);
            return;
        }
        if (ev == ME_UP) dragging = false;
        if (!canvas) return;
        Editor& e = A.ed();
        if (ev == ME_DOWN || ev == ME_DBL) {
            for (PmScroll* s : {&vs, &hs}) {
                int h = pmScrollHit(*canvas, *s, x, y);
                if (!h) continue;
                if (s->vertical) {
                    int d = h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -rows : h == 1 ? rows : 0;
                    scrollLines(d);
                } else {
                    int d = h == -2 ? -1 : h == 2 ? 1 : h == -1 ? -cols : h == 1 ? cols : 0;
                    e.leftCol = std::max(0, e.leftCol + d);
                    follow = false;
                }
                return;
            }
            if (frame.maxBtn.in(x, y) || frame.minBtn.in(x, y)) {
                if (frame.minBtn.in(x, y)) A.minimize();
                else A.toggleFullscreen();
                return;
            }
            if (frame.sysMenu.in(x, y) && ev == ME_DBL) {  // double-click the system menu: close
                command(C_EXIT);
                return;
            }
        }
        if (!text.in(x, y) && !(dragging && ev == ME_MOVE)) return;
        int line = e.top + std::max(0, (y - text.y - pad / 2) / std::max(1, lineH));
        int col = e.leftCol + std::max(0, (x - text.x - pad + charW / 2) / std::max(1, charW));
        line = std::clamp(line, 0, std::max(0, (int)e.lay.lines.size() - 1));
        Pos p = e.lay.posAt(*e.doc, line, col);
        if (ev == ME_DOWN) {
            e.moveTo(p, false);
            e.startSel(false);
            dragging = true;
        } else if (ev == ME_MOVE && dragging) {
            e.moveTo(p, true);
        } else if (ev == ME_DBL) {
            Pos a, b;
            e.moveTo(p, false);
            if (e.wordAt(a, b)) {
                e.moveTo(a, false);
                e.startSel(false);
                e.moveTo(b, true);
            }
        }
    }

    void onWheel(int lines) override { scrollLines(lines); }

    bool requestClose() override {
        command(C_EXIT);
        return false;  // closes after the "save changes?" question, if any
    }

private:
    App& A;
    PmMenuBar mb;
    std::unique_ptr<PmDialog> dlg;
    PmFrame frame;
    PmRect menuBar, text;
    PmScroll vs, hs;
    Canvas* canvas = nullptr;
    bool np = false;  // the Windows 3.1 Notepad variant
    bool wrap = false, follow = true, dragging = false;
    int fontPts = 10, mono = PMF_MONO;
    int charW = 8, lineH = 16, pad = 4, rows = 20, cols = 80;
    std::wstring dir;  // folder shown by the Open dialog

    void scrollLines(int d) {
        Editor& e = A.ed();
        int maxTop = std::max(0, (int)e.lay.lines.size() - rows);
        e.top = std::clamp(e.top + d, 0, maxTop);
        follow = false;
    }

    void message(const std::u32string& title, const std::u32string& text) {
        dlg = pmMessageBox(title, text, {U"OK"}, nullptr);
    }

    // run `then` once the document is saved or the user says not to; Cancel stops
    void askSave(std::function<void()> then) {
        Editor& e = A.ed();
        if (!e.doc->dirty) {
            then();
            return;
        }
        std::u32string nm = e.doc->path.empty() ? U"Untitled" : fromW(fileNameOf(e.doc->path));
        dlg = pmMessageBox(np ? U"Notepad" : U"System Editor", np ? U"The text in the " + nm + U" file has changed.\n\nDo you want to save the changes?" : U"The text in " + nm + U" has changed.\nDo you want to save the changes?",
                           {U"~Yes", U"~No", U"Cancel"}, [this, then](int b) {
                               if (b == 0) {
                                   if (A.ed().doc->path.empty()) saveAsDialog(then);
                                   else if (saveTo(A.ed().doc->path)) then();
                               } else if (b == 1) then();
                           });
    }

    bool saveTo(const std::wstring& path) {
        std::wstring err;
        if (!A.save(A.ed(), path, err)) {
            message(np ? U"Notepad" : U"System Editor", U"The file could not be saved.\n" + fromW(err));
            return false;
        }
        return true;
    }

    // a file dialog in the OS/2 2.x style: file name entry, directory list, file list
    void fileDialog(bool saving, std::function<void(const std::wstring&)> done) {
        if (dir.empty()) dir = A.ed().doc->path.empty() ? A.cwd() : dirOf(A.ed().doc->path);
        auto d = std::make_unique<PmDialog>();
        d->title = saving ? U"Save as" : U"Open";
        d->w = 460;
        d->h = 300;
        auto st = [&](int x, int y, int w, const char32_t* t) {
            PmCtl c;
            c.kind = PmCtl::STATIC;
            c.text = t;
            c.r = {x, y, w, 16};
            d->add(c);
        };
        st(12, 10, 300, U"Open filename:");
        if (saving) d->ctls.back().text = U"Save as filename:";
        PmCtl en;
        en.kind = PmCtl::ENTRY;
        en.id = 1;
        en.r = {12, 28, 436, 22};
        en.text = saving && !A.ed().doc->path.empty() ? fromW(fileNameOf(A.ed().doc->path)) : U"";
        d->add(en);
        PmCtl dl;
        dl.kind = PmCtl::STATIC;
        dl.id = 9;
        dl.r = {12, 58, 436, 16};
        d->add(dl);
        st(12, 80, 200, U"Directory:");
        st(236, 80, 200, U"File:");
        PmCtl dirs;
        dirs.kind = PmCtl::LIST;
        dirs.id = 2;
        dirs.r = {12, 98, 212, 150};
        d->add(dirs);
        PmCtl files = dirs;
        files.id = 3;
        files.r = {236, 98, 212, 150};
        d->add(files);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"OK";
        ok.isDefault = true;
        ok.r = {12, 262, 80, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {102, 262, 80, 28};
        d->add(ca);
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
            if (id == 2) {  // into a directory or drive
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
        d->focusFirst();
        dlg = std::move(d);
    }

    void saveAsDialog(std::function<void()> then = nullptr) {
        fileDialog(true, [this, then](const std::wstring& p) {
            dlg.reset();
            if (saveTo(p) && then) then();
        });
    }

    void findDialog() {
        Editor& e = A.ed();
        auto d = std::make_unique<PmDialog>();
        d->title = U"Find";
        d->w = 380;
        d->h = 120;
        PmCtl l;
        l.kind = PmCtl::STATIC;
        l.text = U"~Find:";
        l.r = {12, 14, 60, 16};
        d->add(l);
        PmCtl en;
        en.kind = PmCtl::ENTRY;
        en.id = 1;
        en.r = {70, 10, 298, 22};
        en.text = e.find.text;
        d->add(en);
        PmCtl cs;
        cs.kind = PmCtl::CHECK;
        cs.id = 2;
        cs.text = U"~Case sensitive";
        cs.checked = e.find.matchCase;
        cs.r = {70, 42, 200, 20};
        d->add(cs);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"Find";
        ok.isDefault = true;
        ok.r = {70, 80, 80, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {160, 80, 80, 28};
        d->add(ca);
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id != 10) return;
            Editor& ee = A.ed();
            ee.find.text = dd.byId(1)->text;
            ee.find.matchCase = dd.byId(2)->checked;
            ee.find.backward = false;
            if (!ee.find.text.empty() && !ee.findNext()) message(U"Find", U"The text was not found.");
        };
        d->focusFirst();
        dlg = std::move(d);
    }

    void fontDialog() {
        auto d = std::make_unique<PmDialog>();
        d->title = U"Set font";
        d->w = 260;
        d->h = 190;
        PmCtl l;
        l.kind = PmCtl::STATIC;
        l.text = U"System Monospaced, size:";
        l.r = {12, 12, 236, 16};
        d->add(l);
        PmCtl ls;
        ls.kind = PmCtl::LIST;
        ls.id = 1;
        ls.r = {12, 32, 236, 110};
        static const int sizes[] = {8, 9, 10, 12, 14, 16, 18};
        for (int i = 0; i < 7; ++i) {
            ls.items.push_back(itou(sizes[i]) + U" point");
            if (sizes[i] == fontPts) ls.sel = i;
        }
        d->add(ls);
        PmCtl ok;
        ok.kind = PmCtl::BUTTON;
        ok.id = 10;
        ok.text = U"OK";
        ok.isDefault = true;
        ok.r = {12, 152, 80, 28};
        d->add(ok);
        PmCtl ca = ok;
        ca.id = 11;
        ca.text = U"Cancel";
        ca.isDefault = false;
        ca.isCancel = true;
        ca.r = {102, 152, 80, 28};
        d->add(ca);
        d->onCommand = [this](PmDialog& dd, int id) {
            dd.done = true;
            if (id == 11) return;
            fontPts = sizes[std::clamp(dd.byId(1)->sel, 0, 6)];
            A.setOpt(np ? "np.font" : "os2e.font", fontPts);
        };
        d->focusFirst();
        dlg = std::move(d);
    }

    void command(int id) {
        Editor& e = A.ed();
        mb.close();
        std::wstring err;
        switch (id) {
            case C_NEW:
                askSave([this]() {
                    A.newDoc();
                    dlg.reset();
                });
                break;
            case C_OPEN:
                askSave([this]() {
                    fileDialog(false, [this](const std::wstring& p) {
                        std::wstring er;
                        dlg.reset();
                        if (!A.open(p, 0, er)) message(U"Open", U"The file could not be opened.\n" + fromW(er));
                    });
                });
                break;
            case C_SAVE:
                if (e.doc->path.empty()) saveAsDialog();
                else saveTo(e.doc->path);
                break;
            case C_SAVEAS: saveAsDialog(); break;
            case C_PRINT:
                if (!A.print(e, 0, 0, true, err) && !err.empty()) message(U"Print", fromW(err));
                break;
            case C_EXIT:
                if (A.extFinish()) break;
                askSave([this]() { A.quit(); });
                break;
            case C_UNDO: e.undo(); break;
            case C_REDO: e.redo(); break;
            case C_CUT: if (e.hasSel()) A.cut(e); break;
            case C_COPY: if (e.hasSel()) A.copy(e); break;
            case C_PASTE: A.paste(e); break;
            case C_CLEAR: if (e.hasSel()) e.deleteSel(); break;
            case C_FIND: findDialog(); break;
            case C_FINDNEXT:
                if (e.find.text.empty()) findDialog();
                else if (!e.findNext()) message(np ? U"Notepad" : U"Find", np ? U"Cannot find \"" + e.find.text + U"\"" : U"The text was not found.");
                break;
            case C_DELETE:
                if (e.hasSel()) e.deleteSel();
                else e.del();
                break;
            case C_TIMEDATE: {
                SYSTEMTIME st;
                GetLocalTime(&st);
                int h = st.wHour % 12 == 0 ? 12 : st.wHour % 12;
                char buf[64];
                snprintf(buf, sizeof buf, "%d:%02d %s %d/%d/%d", h, st.wMinute, st.wHour < 12 ? "AM" : "PM", st.wMonth, st.wDay,
                         st.wYear);
                if (e.hasSel()) e.deleteSel();
                for (const char* q = buf; *q; ++q) e.typeChar((char32_t)*q);
                break;
            }
            case C_SELALL:
                e.docHome(false);
                e.startSel(false);
                e.docEnd(true);
                break;
            case C_WRAP:
                wrap = !wrap;
                A.setOpt(np ? "np.wrap" : "os2e.wrap", wrap);
                e.leftCol = 0;
                break;
            case C_FONT: fontDialog(); break;
            case C_LOOK: A.openLookPicker(); break;
            case C_SETTINGS: A.openSettings(); break;
            case C_HELPKEYS:
                if (np) {
                    message(U"Notepad Help",
                            U"Shift+arrows select text          Ctrl+Left/Right  word left/right\n"
                            U"Ctrl+Home/End  start/end of file   F5  insert the time and date\n"
                            U"Ctrl+X  cut   Ctrl+C  copy   Ctrl+V  paste   Ctrl+Z  undo\n"
                            U"F3  find next   Alt+letter  menus   Ctrl+Shift+L  other looks");
                    break;
                }
                message(U"System Editor - Keys help",
                        U"Shift+arrows select text          Ctrl+Left/Right  word left/right\n"
                        U"Ctrl+Home/End  start/end of file   Insert  insert/overtype\n"
                        U"Shift+Delete  cut   Ctrl+Insert  copy   Shift+Insert  paste\n"
                        U"Alt+Backspace  undo   Ctrl+F  find   F7  find next   F3  exit\n"
                        U"F10 or Alt+letter  menus          Ctrl+Shift+L  other looks");
                break;
            case C_ABOUT:
                if (np) {
                    message(U"About Notepad", U"Notepad look for RetroWrite\nModelled on Notepad from Windows 3.1 (1992).\n"
                                              U"Not affiliated with Microsoft.");
                    break;
                }
                message(U"Product information",
                        U"System Editor look for RetroWrite\nModelled on the OS/2 2.x System Editor (E.EXE).\n"
                        U"RetroWrite 1.8");
                break;
            default: break;
        }
    }
};

}  // namespace

Theme* makeOS2EditTheme(App& a) { return new OS2Edit(a); }
Theme* makeNotepadTheme(App& a) { return new OS2Edit(a, true); }
