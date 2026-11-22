// desqview.cpp - DESQview 2 (Quarterdeck, 1987-91): a multitasking window manager for DOS. Every
// window runs a program: a "Big DOS" command prompt or any of RetroWrite's DOS looks, each drawing
// on a virtual 80x25 screen of its own, of which the window shows a part (or all of it, zoomed).
// Tapping Alt brings up the DESQview menu: Switch Windows, Open Window (the programs by their
// two-letter keys), Close Window, Rearrange (move, size, scroll), Zoom, Mark and Transfer (copy a
// rectangle of one window's screen and type it into another), Help and Quit DESQview.
//
// The hosted looks are ordinary Themes. While one of them handles an event, App::quit closes its
// window instead of RetroWrite, and App::switchTheme opens the other program in a new window.
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <functional>
#include <memory>
#include "app.h"
#include "looks.h"
#include "os2cmd.h"
#include "util.h"
#include "winfs.h"

using os2cmd::ExtRun;
using os2cmd::fromOem;
using os2cmd::startExternal;
using os2cmd::winFs;

namespace {

const int BIGDOS = -1;  // the window id of a DOS prompt

std::string S8(const std::u32string& s) { return toUtf8(s); }
std::u32string U8(const std::string& s) { return fromUtf8(s); }

// ================================================================ Big DOS: COMMAND.COM in a window
class DosBox : public Theme {
public:
    App& A;
    os2cmd::Shell sh;
    std::vector<std::u32string> buf;
    std::u32string partial, input;
    int caret = 0;
    bool insertMode = true;
    std::vector<std::u32string> history;
    int histAt = -1, back = 0, rows = 25, cols = 80;
    bool ready = false;
    std::shared_ptr<ExtRun> ext;
    std::function<void(int)> openLook;   // START / EDIT: a program in a window of its own
    std::function<void()> exitWin;       // EXIT closes the window
    std::function<void(const std::u32string&)> say;

    explicit DosBox(App& a) : A(a), sh(winFs(), true) {
        sh.msdos = true;
        sh.env["COMSPEC"] = "C:\\COMMAND.COM";
        sh.env["PATH"] = "C:\\DOS;C:\\DV;C:\\";
        sh.out = [this](const std::string& t) { put(U8(t)); };
        sh.cls = [this] {
            buf.clear();
            partial.clear();
        };
        sh.clock = [](int& d, int& m, int& s) {
            SYSTEMTIME t;
            GetLocalTime(&t);
            d = t.wYear * 10000 + t.wMonth * 100 + t.wDay;
            m = t.wHour * 60 + t.wMinute;
            s = t.wSecond;
        };
        sh.external = [this](const std::string& line) {
            ext = startExternal(line, sh.cwd());
            return (bool)ext;
        };
        sh.launch = [this](const std::string& what, const std::string& args) { launch(what, args); };
        wchar_t prof[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
        if (n && n < MAX_PATH && prof[1] == L':') {
            std::string p = toUtf8(fromW(prof));
            sh.drive = (char)toupper((unsigned char)p[0]);
            sh.curDir[sh.drive] = p.substr(2);
        }
        put(U"\nMicrosoft(R) MS-DOS(R) Version 5.00\n             (C)Copyright Microsoft Corp 1981-1991.\n\n");
        prompt();
    }
    ~DosBox() override {
        if (ext && ext->proc) ext->kill();
    }
    const wchar_t* name() const override { return L"Big DOS"; }
    void put(const std::u32string& t) {
        for (char32_t ch : t) {
            if (ch == U'\r') continue;
            if (ch == U'\n') {
                buf.push_back(partial);
                partial.clear();
            } else if (ch == U'\t') {
                do partial += U' ';
                while (partial.size() % 8);
            } else if (ch >= 32) partial += ch;
        }
        if (buf.size() > 2000) buf.erase(buf.begin(), buf.begin() + 500);
        back = 0;
    }
    void prompt() {
        if (sh.exitRequested) {
            ready = false;
            if (exitWin) exitWin();
            return;
        }
        put(U8(sh.promptText()));
        ready = true;
    }
    void launch(const std::string& what, const std::string& args) {
        std::string a = args;
        while (!a.empty() && a.back() == ' ') a.pop_back();
        if (what == "START") {
            if (a.empty()) {
                openLook(BIGDOS);
                return;
            }
            std::string prog = a.substr(0, a.find(' '));
            std::string rest = a.find(' ') == std::string::npos ? "" : a.substr(a.find(' ') + 1);
            if (const LookInfo* l = lookByKey(utf8ToW(prog))) {  // START WP51: a RetroWrite look
                if (l->family != LF_DOS || l->id == TH_DESQVIEW) put(U"This program cannot run in a DESQview window\n");
                else openLook(l->id);
                return;
            }
            std::wstring dir = utf8ToW(sh.cwd());
            HINSTANCE h = ShellExecuteW(nullptr, L"open", utf8ToW(prog).c_str(), rest.empty() ? nullptr : utf8ToW(rest).c_str(),
                                        dir.c_str(), SW_SHOWNORMAL);
            if ((INT_PTR)h <= 32) put(U"File not found\n");
            return;
        }
        // EDIT, E: the MS-DOS Editor in a window, on the file
        if (!a.empty()) {
            std::string p = sh.resolve(a);
            os2cmd::FsEntry e;
            std::wstring err;
            if (!winFs().stat(p, e) && !winFs().write(p, "", false)) {
                put(U"Path not found\n");
                return;
            }
            if (!A.open(utf8ToW(p), 0, err)) {
                put(fromW(err) + U"\n");
                return;
            }
        }
        openLook(TH_DOSEDIT);
    }
    void poll() {
        if (!ext) return;
        std::string got;
        {
            std::lock_guard<std::mutex> g(ext->m);
            got.swap(ext->pending);
        }
        if (!got.empty()) put(fromOem(got));
        if (ext->done) {
            {
                std::lock_guard<std::mutex> g(ext->m);
                got.swap(ext->pending);
            }
            if (!got.empty()) put(fromOem(got));
            ext->close();
            ext.reset();
            if (!partial.empty()) put(U"\n");
            prompt();
        }
    }
    void run() {
        std::u32string line = input;
        put(line + U"\n");
        input.clear();
        caret = 0;
        ready = false;
        if (!line.empty() && (history.empty() || history.back() != line)) history.push_back(line);
        histAt = -1;
        sh.exec(S8(line));
        if (!sh.asking.empty() || ext) return;
        prompt();
    }
    void draw(Screen& s) override {
        poll();
        cols = s.w;
        rows = s.h;
        s.clear(AT(LIGHTGRAY, BLACK));
        std::vector<std::u32string> vis;
        auto addLine = [&](const std::u32string& l) {
            if (l.empty()) {
                vis.push_back(U"");
                return;
            }
            for (size_t a = 0; a < l.size(); a += cols) vis.push_back(l.substr(a, cols));
        };
        for (const auto& l : buf) addLine(l);
        std::u32string cur = partial + (ready ? input : U"");
        size_t curStart = vis.size();
        addLine(cur);
        int maxBack = std::max(0, (int)vis.size() - rows);
        back = std::clamp(back, 0, maxBack);
        int first = std::max(0, (int)vis.size() - rows - back);
        for (int r = 0; r < rows && first + r < (int)vis.size(); ++r) s.text(0, r, vis[first + r], AT(LIGHTGRAY, BLACK), cols);
        s.curOn = false;
        if (back == 0 && (ready || !sh.asking.empty())) {
            int pos = (int)partial.size() + (ready ? caret : 0);
            int vr = (int)curStart + pos / cols - first;
            if (vr >= 0 && vr < rows) {
                s.curOn = true;
                s.curBlock = !insertMode;
                s.curX = pos % cols;
                s.curY = vr;
            }
        }
    }
    void onKey(const Key& k) override {
        if (k.ctrl && !k.alt && (k.vk == 'C' || k.vk == VK_CANCEL)) {
            if (ext && ext->proc) {
                ext->kill();
                put(U"^C\n");
            } else if (!sh.asking.empty()) {
                sh.asking.clear();
                sh.answer = nullptr;
                put(U"^C\n");
                prompt();
            } else if (ready) {
                put(input + U"^C\n");
                input.clear();
                caret = 0;
                prompt();
            }
            return;
        }
        if (k.ctrl || k.alt) return;
        if (k.vk == VK_PRIOR) back += std::max(1, rows - 2);
        if (k.vk == VK_NEXT) back = std::max(0, back - std::max(1, rows - 2));
        if (!ready) return;
        switch (k.vk) {
            case VK_RETURN: run(); break;
            case VK_ESCAPE:
                put(input + U"\\\n");  // COMMAND.COM: a backslash, and a fresh line
                input.clear();
                caret = 0;
                break;
            case VK_LEFT: caret = std::max(0, caret - 1); break;
            case VK_RIGHT:
                if (caret < (int)input.size()) ++caret;
                else if (!history.empty() && caret < (int)history.back().size()) {
                    input += history.back()[caret];
                    ++caret;
                }
                break;
            case VK_HOME: caret = 0; break;
            case VK_END: caret = (int)input.size(); break;
            case VK_INSERT: insertMode = !insertMode; break;
            case VK_BACK:
                if (caret > 0) input.erase((size_t)--caret, 1);
                break;
            case VK_DELETE:
                if (caret < (int)input.size()) input.erase((size_t)caret, 1);
                break;
            case VK_F3:
                if (!history.empty() && history.back().size() > input.size()) {
                    input += history.back().substr(input.size());
                    caret = (int)input.size();
                }
                break;
            case VK_UP:
            case VK_DOWN: {  // DOSKEY
                if (history.empty()) break;
                int n = (int)history.size();
                if (k.vk == VK_UP) histAt = histAt < 0 ? n - 1 : std::max(0, histAt - 1);
                else histAt = histAt < 0 ? -1 : histAt + 1 >= n ? -1 : histAt + 1;
                input = histAt < 0 ? U"" : history[histAt];
                caret = (int)input.size();
                break;
            }
        }
    }
    void onChar(char32_t c) override {
        if (!sh.asking.empty()) {
            if (c == U'y' || c == U'Y' || c == U'n' || c == U'N') {
                partial.clear();
                buf.push_back(U8(sh.asking) + std::u32string(1, c >= U'a' ? c - 32 : c));
                auto f = sh.answer;
                sh.asking.clear();
                sh.answer = nullptr;
                if (f) f(c == U'y' || c == U'Y');
                prompt();
            }
            return;
        }
        if (!ready || c < 32) return;
        back = 0;
        if (insertMode || caret >= (int)input.size()) input.insert((size_t)caret, 1, c);
        else input[caret] = c;
        ++caret;
    }
    void onWheel(int n) override { back = std::max(0, back - n * 3); }
};

// ================================================================ the window manager
struct Win {
    int id = BIGDOS;              // the look, or BIGDOS
    int num = 1;                  // the window number DESQview shows
    std::u32string title;
    std::unique_ptr<Theme> look;
    Screen vs;                    // the program's own screen
    int x = 0, y = 0, w = 60, h = 16;
    bool zoomed = false;
    int sx = 0, sy = 0;           // the part of vs shown (top left)
    bool closing = false;
};

struct Prog {
    int id;
    std::u32string name;
    std::string code;             // the two letters that open it
};

const uint8_t kMenuFrame = AT(WHITE, BLUE), kMenuText = AT(WHITE, BLUE), kMenuKey = AT(YELLOW, BLUE),
              kMenuSel = AT(BLUE, LIGHTGRAY), kMenuSelKey = AT(RED, LIGHTGRAY), kMenuDim = AT(LIGHTBLUE, BLUE);
const uint8_t kFrameAct = AT(YELLOW, BLACK), kFrameOff = AT(LIGHTGRAY, BLACK), kTitleAct = AT(BLACK, CYAN),
              kTitleOff = AT(LIGHTGRAY, BLACK);

class Desqview : public Theme {
public:
    explicit Desqview(App& a) : A(a) {
        buildProgs();
        A.onQuit = [this] {
            if (!cur) return false;  // not from a window: RetroWrite itself quits
            cur->closing = true;
            return true;
        };
        A.onSwitch = [this](int id) {
            if (!cur) return false;  // Ctrl-Shift-L and the like leave DESQview
            if (id != TH_DESQVIEW) pendingOpen.push_back(id);
            return true;
        };
        openWindow(BIGDOS);
        mode = M_MAIN;  // DESQview starts with its menu up
        sel = 1;        // on Open Window
    }
    ~Desqview() override {
        A.onQuit = nullptr;
        A.onSwitch = nullptr;
        wins.clear();  // the programs go while the hooks are off
    }
    const wchar_t* name() const override { return L"DESQview"; }
    bool wantsAltTap() const override { return true; }

private:
    App& A;
    std::vector<std::unique_ptr<Win>> wins;   // back() is the front window, the one in use
    Win* cur = nullptr;                       // the window whose program is handling an event
    std::vector<int> pendingOpen;
    std::vector<Prog> progs;
    enum Mode { M_NONE, M_MAIN, M_OPEN, M_SWITCH, M_REARR, M_MOVE, M_SIZE, M_SCROLL, M_MARK, M_ASK };
    Mode mode = M_NONE;
    int sel = 0;
    std::string typed;                        // Open Window: the letters typed so far
    std::u32string msg;                       // a line at the bottom until the next key
    std::u32string askText;
    std::function<void()> askYes;
    int mx = 0, my = 0, ax = 0, ay = 0;       // Mark: the cursor and the anchor (program screen)
    bool anchored = false;
    std::u32string clip;                      // what Mark copied
    struct Hit {
        int x, y, w, idx;
    };
    std::vector<Hit> hits;                    // menu items as last drawn (mouse)
    int dragMode = 0, dragDx = 0, dragDy = 0; // 1 move, 2 size (mouse on the frame)
    int W = 80, H = 25;

    Win* active() { return wins.empty() ? nullptr : wins.back().get(); }

    template <class F>
    void in(Win* w, F f) {
        Win* p = cur;
        cur = w;
        f();
        cur = p;
    }

    // ---------------------------------------------------------------- programs
    void buildProgs() {
        progs.push_back({BIGDOS, U"Big DOS", "BD"});
        std::vector<const LookInfo*> v;
        for (const LookInfo& l : looks())
            if (l.family == LF_DOS && l.id != TH_DESQVIEW && l.make) v.push_back(&l);
        std::sort(v.begin(), v.end(), [](const LookInfo* a, const LookInfo* b) { return lstrcmpiA(a->name, b->name) < 0; });
        for (const LookInfo* l : v) {
            std::string k = l->key, nm = l->name, code;
            auto taken = [&](const std::string& c) {
                for (auto& p : progs)
                    if (p.code == c) return true;
                return false;
            };
            auto up = [](char c) { return (char)toupper((unsigned char)c); };
            for (size_t i = 1; i < k.size() && code.empty(); ++i) {
                std::string c = {up(k[0]), up(k[i])};
                if (!taken(c)) code = c;
            }
            for (size_t i = 1; i < nm.size() && code.empty(); ++i) {
                if (!isalnum((unsigned char)nm[i])) continue;
                std::string c = {up(nm[0]), up(nm[i])};
                if (!taken(c)) code = c;
            }
            if (code.empty()) code = "??";
            progs.push_back({l->id, U8(nm), code});
        }
    }
    std::u32string titleOf(int id) {
        if (id == BIGDOS) return U"Big DOS";
        const LookInfo* l = lookById(id);
        return l ? U8(l->name) : U"?";
    }
    void openWindow(int id) {
        if (id != BIGDOS) {
            const LookInfo* l = lookById(id);
            if (!l || !l->make) return;
            if (l->family != LF_DOS) {
                msg = U"This program cannot run in a DESQview window (it needs OS/2)";
                return;
            }
            for (size_t i = 0; i < wins.size(); ++i)
                if (wins[i]->id == id) {  // one of each: bring it to the front
                    toFront(wins[i].get());
                    return;
                }
        }
        if (wins.size() >= 9) {
            msg = U"Not enough memory to open another window";
            return;
        }
        auto w = std::make_unique<Win>();
        w->id = id;
        w->title = titleOf(id);
        for (int n = 1;; ++n) {
            bool used = false;
            for (auto& o : wins) used = used || o->num == n;
            if (!used) {
                w->num = n;
                break;
            }
        }
        int k = (int)wins.size();
        if (id == BIGDOS) {
            w->x = 2 + (k % 5) * 3;
            w->y = 1 + (k % 5) * 2;
            w->w = std::min(W - w->x, 62);
            w->h = std::min(H - w->y, 16);
        } else {
            if (W >= 2 * 82 + 2) {  // room for two side by side: left, right, left ...
                w->x = (k % 2) ? W - 82 : 0;
                w->y = 1 + (k / 2 % 4) * 2;
            } else {
                w->x = 4 + (k % 4) * 3;
                w->y = 2 + (k % 4) * 2;
            }
            w->w = std::min(W - w->x, 82);  // the program's 80 x 25 screen and the frame
            w->h = std::min(H - w->y, 27);
            w->zoomed = true;  // a program gets the whole screen; Zoom puts it in its window
        }
        w->vs.resize(std::min(W, 80), std::min(H, 25));
        Win* wp = w.get();
        if (id == BIGDOS) {
            DosBox* d = new DosBox(A);
            d->openLook = [this](int i) { pendingOpen.push_back(i); };
            d->exitWin = [wp] { wp->closing = true; };
            wp->look.reset(d);
        } else {
            in(wp, [&] { wp->look.reset(lookById(id)->make(A)); });
        }
        wins.push_back(std::move(w));
        in(wp, [&] { wp->look->onActivate(); });
    }
    void toFront(Win* w) {
        if (active() == w) return;
        for (size_t i = 0; i < wins.size(); ++i)
            if (wins[i].get() == w) {
                auto p = std::move(wins[i]);
                wins.erase(wins.begin() + i);
                wins.push_back(std::move(p));
                break;
            }
        in(w, [&] { w->look->onActivate(); });
    }
    void reap() {
        if (cur) return;
        bool front = false;
        for (size_t i = 0; i < wins.size();) {
            if (wins[i]->closing) {
                front = front || i + 1 == wins.size();
                std::unique_ptr<Win> dead = std::move(wins[i]);
                wins.erase(wins.begin() + i);
                in(dead.get(), [&] { dead->look.reset(); });
            } else ++i;
        }
        std::vector<int> p;
        p.swap(pendingOpen);
        for (int id : p) openWindow(id);
        if (front && p.empty())
            if (Win* a = active()) in(a, [&] { a->look->onActivate(); });
        if (wins.empty() && mode == M_NONE) {
            mode = M_MAIN;
            sel = 1;
        }
    }

    // ---------------------------------------------------------------- geometry
    void interior(const Win& w, int& ix, int& iy, int& iw, int& ih) const {
        if (w.zoomed) {
            ix = 0, iy = 0, iw = W, ih = H;
            return;
        }
        ix = w.x + 1, iy = w.y + 1, iw = std::max(1, w.w - 2), ih = std::max(1, w.h - 2);
    }
    void clampWin(Win& w) {
        w.w = std::clamp(w.w, 12, W);
        w.h = std::clamp(w.h, 3, H);
        w.x = std::clamp(w.x, 0, W - w.w);
        w.y = std::clamp(w.y, 0, H - w.h);
        int ix, iy, iw, ih;
        interior(w, ix, iy, iw, ih);
        w.sx = std::clamp(w.sx, 0, std::max(0, w.vs.w - iw));
        w.sy = std::clamp(w.sy, 0, std::max(0, w.vs.h - ih));
    }
    void follow(Win& w, int cx, int cy) {  // scroll so that (cx, cy) of the program's screen shows
        int ix, iy, iw, ih;
        interior(w, ix, iy, iw, ih);
        if (cx < w.sx) w.sx = cx;
        if (cx >= w.sx + iw) w.sx = cx - iw + 1;
        if (cy < w.sy) w.sy = cy;
        if (cy >= w.sy + ih) w.sy = cy - ih + 1;
        clampWin(w);
    }
    Win* winAt(int x, int y, bool* onFrame = nullptr) {
        for (size_t i = wins.size(); i-- > 0;) {
            Win& w = *wins[i];
            int x0 = w.zoomed ? 0 : w.x, y0 = w.zoomed ? 0 : w.y, ww = w.zoomed ? W : w.w, hh = w.zoomed ? H : w.h;
            if (x >= x0 && x < x0 + ww && y >= y0 && y < y0 + hh) {
                if (onFrame) *onFrame = !w.zoomed && (x == x0 || y == y0 || x == x0 + ww - 1 || y == y0 + hh - 1);
                return &w;
            }
        }
        return nullptr;
    }

    // ---------------------------------------------------------------- drawing
    void drawWin(Screen& s, Win& w, bool act) {
        // a program in a window has the 80 x 25 screen of a DOS PC; zoomed, it has the whole screen
        int vw = w.zoomed ? W : std::min(W, 80), vh = w.zoomed ? H : std::min(H, 25);
        if (w.vs.w != vw || w.vs.h != vh) w.vs.resize(vw, vh);
        in(&w, [&] { w.look->draw(w.vs); });
        if (act && mode == M_NONE && w.vs.curOn) follow(w, w.vs.curX, w.vs.curY);
        clampWin(w);
        int ix, iy, iw, ih;
        interior(w, ix, iy, iw, ih);
        for (int r = 0; r < ih; ++r)
            for (int c = 0; c < iw; ++c)
                if (const Cell* p = w.vs.at(w.sx + c, w.sy + r)) s.put(ix + c, iy + r, p->ch, p->at, p->fx);
                else s.put(ix + c, iy + r, U' ', AT(LIGHTGRAY, BLACK));
        if (act && mode == M_MARK) {  // the marked rectangle, inverted
            int x0 = anchored ? std::min(ax, mx) : mx, x1 = anchored ? std::max(ax, mx) : mx;
            int y0 = anchored ? std::min(ay, my) : my, y1 = anchored ? std::max(ay, my) : my;
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    if (Cell* p = s.at(ix + x - w.sx, iy + y - w.sy))
                        if (x - w.sx >= 0 && x - w.sx < iw && y - w.sy >= 0 && y - w.sy < ih)
                            p->at = (uint8_t)(((p->at & 0x0F) << 4) | ((p->at >> 4) & 0x0F));
        }
        if (w.zoomed) return;
        uint8_t fa = act ? kFrameAct : kFrameOff;
        s.box(w.x, w.y, w.w, w.h, fa, act);
        // the title strip: the window number and the program
        std::u32string t = U" " + itou(w.num) + U" " + w.title + U" ";
        s.text(w.x + 2, w.y, t, act ? kTitleAct : kTitleOff, std::max(0, w.w - 4));
        // what part of the program's screen shows: arrows on the frame where there is more
        if (w.sx > 0) s.put(w.x, w.y + w.h / 2, 0x25C4, fa);
        if (w.sx + iw < w.vs.w) s.put(w.x + w.w - 1, w.y + w.h / 2, 0x25BA, fa);
        if (w.sy > 0) s.put(w.x + w.w / 2, w.y, 0x25B2, fa);
        if (w.sy + ih < w.vs.h) s.put(w.x + w.w / 2, w.y + w.h - 1, 0x25BC, fa);
    }
    void menuBox(Screen& s, int x, int y, int w, int h, const std::u32string& title) {
        s.fill(x, y, w, h, U' ', kMenuText);
        s.box(x, y, w, h, kMenuFrame, true);
        if (!title.empty()) s.text(x + (w - (int)title.size() - 2) / 2, y, U" " + title + U" ", kMenuFrame);
        s.shadow(x, y, w, h);
    }
    struct Item {
        const char* text;
        char key;
    };
    static const std::vector<Item>& mainItems() {
        static const std::vector<Item> v = {{"Switch Windows", 'S'}, {"Open Window", 'O'},  {"Close Window", 'C'},
                                            {"Rearrange", 'R'},      {"Zoom", 'Z'},         {"Mark", 'M'},
                                            {"Transfer", 'T'},       {"Help for DESQview", '?'}, {"Quit DESQview", 'Q'}};
        return v;
    }
    static const std::vector<Item>& rearrItems() {
        static const std::vector<Item> v = {{"Move", 'M'}, {"Size", 'S'}, {"Scroll", 'C'}, {"Zoom", 'Z'}};
        return v;
    }
    void drawItems(Screen& s, int x, int y, int w, const std::vector<Item>& items, bool dimNoWin) {
        for (int i = 0; i < (int)items.size(); ++i) {
            bool on = i == sel;
            bool dim = dimNoWin && wins.empty() && items[i].key != 'O' && items[i].key != '?' && items[i].key != 'Q';
            uint8_t a = on ? kMenuSel : dim ? kMenuDim : kMenuText;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', a);
            s.text(x + 3, y + 1 + i, items[i].text, a);
            s.put(x + w - 4, y + 1 + i, (char32_t)items[i].key, on ? kMenuSelKey : dim ? kMenuDim : kMenuKey);
            hits.push_back({x + 1, y + 1 + i, w - 2, i});
        }
    }
    void bottom(Screen& s, const std::u32string& t) {
        s.fill(0, H - 1, W, 1, U' ', AT(BLACK, CYAN));
        s.text(1, H - 1, fitMsg(t, W - 2), AT(BLACK, CYAN), W - 2);
    }
    void openCols(int& ncol, int& nrow) const {
        int n = (int)progs.size();
        nrow = std::max(1, std::min(n, H - 6));
        ncol = (n + nrow - 1) / nrow;
        nrow = (n + ncol - 1) / ncol;
    }

public:
    void draw(Screen& s) override {
        reap();
        W = s.w;
        H = s.h;
        hits.clear();
        s.clear(AT(LIGHTGRAY, BLACK));
        s.curOn = false;
        for (size_t i = 0; i < wins.size(); ++i) drawWin(s, *wins[i], i + 1 == wins.size());
        Win* a = active();
        if (a && mode == M_NONE && a->vs.curOn) {
            int ix, iy, iw, ih;
            interior(*a, ix, iy, iw, ih);
            int cx = a->vs.curX - a->sx, cy = a->vs.curY - a->sy;
            if (cx >= 0 && cy >= 0 && cx < iw && cy < ih) {
                s.curOn = true;
                s.curBlock = a->vs.curBlock;
                s.curX = ix + cx;
                s.curY = iy + cy;
            }
        }
        if (mode == M_MAIN || mode == M_REARR || mode == M_OPEN || mode == M_SWITCH) {
            int mw = 26, mh = (int)mainItems().size() + 2;
            menuBox(s, 0, 0, mw, mh, U"DESQview");
            if (mode == M_MAIN) drawItems(s, 0, 0, mw, mainItems(), true);
            else {
                int keep = sel;
                sel = mode == M_REARR ? 3 : mode == M_OPEN ? 1 : 0;
                std::vector<Hit> save = hits;
                drawItems(s, 0, 0, mw, mainItems(), true);
                hits = save;
                sel = keep;
            }
            if (mode == M_MAIN) bottom(s, U"Alt: back to the window  \x2502  a letter, or \x2191\x2193 and Enter  \x2502  F1 Help");
        }
        if (mode == M_REARR) {
            int mw = 20, mh = (int)rearrItems().size() + 2;
            menuBox(s, 28, 4, mw, mh, U"Rearrange");
            drawItems(s, 28, 4, mw, rearrItems(), false);
        }
        if (mode == M_SWITCH) {
            int mw = 34, mh = (int)wins.size() + 2;
            menuBox(s, 28, 1, mw, mh, U"Switch Windows");
            // listed by number
            std::vector<Win*> v;
            for (auto& w : wins) v.push_back(w.get());
            std::sort(v.begin(), v.end(), [](Win* p, Win* q) { return p->num < q->num; });
            for (int i = 0; i < (int)v.size(); ++i) {
                bool on = i == sel;
                uint8_t at = on ? kMenuSel : kMenuText;
                s.fill(29, 2 + i, mw - 2, 1, U' ', at);
                s.put(31, 2 + i, U'0' + v[i]->num, on ? kMenuSelKey : kMenuKey);
                s.text(34, 2 + i, v[i]->title, at, mw - 8);
                if (v[i] == active()) s.put(29 + mw - 4, 2 + i, 0x25C4, at);
                hits.push_back({29, 2 + i, mw - 2, i});
            }
            bottom(s, U"Press the window's number, or \x2191\x2193 and Enter  \x2502  Esc returns to the menu");
        }
        if (mode == M_OPEN) {
            int ncol, nrow;
            openCols(ncol, nrow);
            int cw = std::min(26, (W - 4) / ncol), mw = ncol * cw + 2, mh = nrow + 2;
            int x0 = std::max(0, std::min(10, W - mw)), y0 = std::max(0, std::min(2, H - 1 - mh));
            menuBox(s, x0, y0, mw, mh, U"Open Window");
            for (int i = 0; i < (int)progs.size(); ++i) {
                int c = i / nrow, r = i % nrow;
                int x = x0 + 1 + c * cw, y = y0 + 1 + r;
                bool on = i == sel;
                bool open = false;
                for (auto& w : wins) open = open || (w->id == progs[i].id && w->id != BIGDOS);
                uint8_t at = on ? kMenuSel : kMenuText;
                s.fill(x, y, cw, 1, U' ', at);
                s.text(x + 1, y, progs[i].name, at, cw - 5);
                bool part = typed.size() == 1 && progs[i].code[0] == typed[0];
                s.text(x + cw - 3, y, U8(progs[i].code), on ? kMenuSelKey : part ? AT(WHITE, RED) : kMenuKey);
                if (open) s.put(x, y, 0x2022, at);
                hits.push_back({x, y, cw, i});
            }
            bottom(s, U"Type the program's two letters, or \x2191\x2193\x2190\x2192 and Enter  \x2502  \x2022 = already open  \x2502  Esc returns");
        }
        if (mode == M_MOVE || mode == M_SIZE || mode == M_SCROLL)
            bottom(s, mode == M_MOVE ? U"Move the window with \x2191\x2193\x2190\x2192 (Shift: faster), then press Enter"
                      : mode == M_SIZE ? U"Size the window with \x2191\x2193\x2190\x2192 (Shift: faster), then press Enter"
                                       : U"Scroll the program's screen in the window with \x2191\x2193\x2190\x2192, then press Enter");
        if (mode == M_MARK)
            bottom(s, anchored ? U"Mark: extend with \x2191\x2193\x2190\x2192, Enter copies the rectangle (Esc cancels)"
                               : U"Mark: move to a corner with \x2191\x2193\x2190\x2192 and press Enter (Esc cancels)");
        if (mode == M_ASK) {
            int mw = std::min(W - 2, (int)askText.size() + 6), mh = 5;
            int x = (W - mw) / 2, y = (H - mh) / 2;
            menuBox(s, x, y, mw, mh, U"DESQview");
            s.text(x + 3, y + 2, askText, kMenuText, mw - 6);
        }
        if (!msg.empty() && mode != M_MOVE && mode != M_SIZE && mode != M_SCROLL && mode != M_MARK) bottom(s, msg);
        if (mode != M_NONE) s.curOn = false;
    }

    // ---------------------------------------------------------------- the menu's commands
    void openMenu() {
        mode = M_MAIN;
        sel = 0;
        msg.clear();
    }
    void closeMenu() {
        if (wins.empty()) return;  // with nothing open, the menu stays
        mode = M_NONE;
    }
    void ask(const std::u32string& q, std::function<void()> yes) {
        askText = q;
        askYes = std::move(yes);
        mode = M_ASK;
    }
    void mainCmd(char k) {
        Win* a = active();
        if (!a && k != 'O' && k != '?' && k != 'Q') {
            msg = U"There are no windows open";
            return;
        }
        switch (k) {
            case 'S': mode = M_SWITCH; sel = 0; break;
            case 'O':
                mode = M_OPEN;
                sel = 0;
                typed.clear();
                break;
            case 'C':
                ask(U"Close window " + itou(a->num) + U" (" + a->title + U")?  Y/N", [this, a] { a->closing = true; });
                break;
            case 'R': mode = M_REARR; sel = 0; break;
            case 'Z':
                a->zoomed = !a->zoomed;
                closeMenu();
                break;
            case 'M':
                mode = M_MARK;
                anchored = false;
                mx = a->vs.curOn ? a->vs.curX : a->sx;
                my = a->vs.curOn ? a->vs.curY : a->sy;
                break;
            case 'T': transfer(); break;
            case '?':
                closeMenu();
                A.openHelp();
                break;
            case 'Q':
                ask(U"Quit DESQview and end every program?  Y/N", [this] {
                    A.onQuit = nullptr;
                    A.quit();
                });
                break;
        }
    }
    void rearrCmd(char k) {
        Win* a = active();
        if (!a) return;
        switch (k) {
            case 'M':
            case 'S':
                if (a->zoomed) {  // a zoomed window first becomes a window again
                    a->zoomed = false;
                    clampWin(*a);
                }
                mode = k == 'M' ? M_MOVE : M_SIZE;
                break;
            case 'C': mode = M_SCROLL; break;
            case 'Z':
                a->zoomed = !a->zoomed;
                closeMenu();
                break;
        }
    }
    void transfer() {
        Win* a = active();
        std::u32string t = clip.empty() ? A.clipboardText() : clip;
        if (t.empty()) {
            msg = U"Nothing has been marked";
            return;
        }
        closeMenu();
        in(a, [&] {
            for (char32_t c : t) {
                if (a->closing) break;
                if (c == U'\r') continue;
                if (c == U'\n') {
                    Key k;
                    k.vk = VK_RETURN;
                    a->look->onKey(k);
                } else a->look->onChar(c);
            }
        });
    }
    void copyMark() {
        Win* a = active();
        int x0 = std::min(ax, mx), x1 = std::max(ax, mx), y0 = std::min(ay, my), y1 = std::max(ay, my);
        std::u32string t;
        for (int y = y0; y <= y1; ++y) {
            std::u32string line;
            for (int x = x0; x <= x1; ++x)
                if (const Cell* p = a->vs.at(x, y)) line += p->ch;
            while (!line.empty() && line.back() == U' ') line.pop_back();
            t += line;
            if (y < y1) t += U'\n';
        }
        clip = t;
        // also on the Windows clipboard
        std::wstring wt;
        for (char32_t c : t) {
            if (c == U'\n') wt += L"\r\n";
            else wt += toW(std::u32string(1, c));
        }
        if (OpenClipboard((HWND)A.hwnd)) {
            EmptyClipboard();
            HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (wt.size() + 1) * sizeof(wchar_t));
            if (h) {
                memcpy(GlobalLock(h), wt.c_str(), (wt.size() + 1) * sizeof(wchar_t));
                GlobalUnlock(h);
                if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
            }
            CloseClipboard();
        }
        mode = M_NONE;
        msg = U"Marked: " + itou(y1 - y0 + 1) + U" line(s) of " + itou(x1 - x0 + 1) + U" column(s). Transfer (T) types them into a window.";
    }
    bool arrow(const Key& k, int& dx, int& dy) {
        int step = k.shift ? 8 : 1;
        dx = dy = 0;
        switch (k.vk) {
            case VK_LEFT: dx = -step; return true;
            case VK_RIGHT: dx = step; return true;
            case VK_UP: dy = -std::max(1, step / 2); return true;
            case VK_DOWN: dy = std::max(1, step / 2); return true;
        }
        return false;
    }
    int listSize() const {
        switch (mode) {
            case M_MAIN: return (int)mainItems().size();
            case M_REARR: return (int)rearrItems().size();
            case M_SWITCH: return (int)wins.size();
            case M_OPEN: return (int)progs.size();
            default: return 0;
        }
    }
    void choose(int i) {
        if (mode == M_MAIN) mainCmd(mainItems()[i].key);
        else if (mode == M_REARR) rearrCmd(rearrItems()[i].key);
        else if (mode == M_SWITCH) {
            std::vector<Win*> v;
            for (auto& w : wins) v.push_back(w.get());
            std::sort(v.begin(), v.end(), [](Win* p, Win* q) { return p->num < q->num; });
            if (i >= 0 && i < (int)v.size()) {
                mode = M_NONE;
                toFront(v[i]);
            }
        } else if (mode == M_OPEN) {
            mode = M_NONE;
            openWindow(progs[i].id);
            if (wins.empty()) mode = M_MAIN;
        }
    }

public:
    void onKey(const Key& k) override {
        bool tap = k.vk == VK_MENU && !k.ctrl && !k.shift;
        if (mode == M_NONE) {
            msg.clear();
            if (tap) {
                openMenu();
                return;
            }
            if (Win* a = active()) in(a, [&] { a->look->onKey(k); });
            reap();
            return;
        }
        if (tap && mode != M_ASK) {  // the DESQview key again: back to the window
            if (mode == M_MAIN || mode == M_OPEN || mode == M_SWITCH || mode == M_REARR) closeMenu();
            else mode = M_NONE;
            return;
        }
        if (k.vk == VK_F1 && !k.ctrl && !k.alt && (mode == M_MAIN || mode == M_OPEN || mode == M_SWITCH || mode == M_REARR)) {
            A.openHelp();
            return;
        }
        Win* a = active();
        int dx, dy;
        switch (mode) {
            case M_MOVE:
            case M_SIZE:
            case M_SCROLL:
                if (!a) {
                    mode = M_NONE;
                    return;
                }
                if (arrow(k, dx, dy)) {
                    if (mode == M_MOVE) a->x += dx, a->y += dy;
                    else if (mode == M_SIZE) a->w += dx, a->h += dy;
                    else a->sx += dx, a->sy += dy;
                    clampWin(*a);
                } else if (k.vk == VK_RETURN || k.vk == VK_ESCAPE) mode = M_NONE;
                return;
            case M_MARK:
                if (!a) {
                    mode = M_NONE;
                    return;
                }
                if (arrow(k, dx, dy)) {
                    mx = std::clamp(mx + dx, 0, a->vs.w - 1);
                    my = std::clamp(my + dy, 0, a->vs.h - 1);
                    follow(*a, mx, my);
                } else if (k.vk == VK_RETURN) {
                    if (!anchored) {
                        anchored = true;
                        ax = mx, ay = my;
                    } else copyMark();
                } else if (k.vk == VK_ESCAPE) mode = M_NONE;
                return;
            case M_ASK:
                if (k.vk == VK_ESCAPE) mode = wins.empty() ? M_MAIN : M_NONE;
                return;
            default: break;
        }
        // the menus
        int n = listSize();
        if (n == 0 && mode != M_OPEN) {
            if (k.vk == VK_ESCAPE) mode = M_MAIN, sel = 0;
            return;
        }
        int ncol = 1, nrow = n;
        if (mode == M_OPEN) openCols(ncol, nrow);
        switch (k.vk) {
            case VK_UP: sel = (sel + n - 1) % n; typed.clear(); break;
            case VK_DOWN: sel = (sel + 1) % n; typed.clear(); break;
            case VK_LEFT:
                if (mode == M_OPEN && sel - nrow >= 0) sel -= nrow;
                typed.clear();
                break;
            case VK_RIGHT:
                if (mode == M_OPEN && sel + nrow < n) sel += nrow;
                typed.clear();
                break;
            case VK_HOME: sel = 0; break;
            case VK_END: sel = n - 1; break;
            case VK_RETURN: choose(sel); break;
            case VK_ESCAPE:
                if (mode == M_MAIN) closeMenu();
                else {
                    sel = mode == M_OPEN ? 1 : mode == M_SWITCH ? 0 : 3;
                    mode = M_MAIN;
                }
                break;
        }
        reap();
    }
    void onChar(char32_t c) override {
        if (mode == M_NONE) {
            if (Win* a = active()) in(a, [&] { a->look->onChar(c); });
            reap();
            return;
        }
        char u = (c < 128) ? (char)toupper((int)c) : 0;
        if (!u) return;
        if (mode == M_ASK) {
            if (u == 'Y') {
                auto f = askYes;
                mode = M_NONE;
                if (f) f();
                reap();
                if (wins.empty()) mode = M_MAIN, sel = 1;
            } else if (u == 'N') mode = wins.empty() ? M_MAIN : M_NONE;
            return;
        }
        if (mode == M_MAIN) {
            for (int i = 0; i < (int)mainItems().size(); ++i)
                if (mainItems()[i].key == u) {
                    sel = i;
                    mainCmd(u);
                    break;
                }
        } else if (mode == M_REARR) {
            for (int i = 0; i < (int)rearrItems().size(); ++i)
                if (rearrItems()[i].key == u) {
                    sel = i;
                    rearrCmd(u);
                    break;
                }
        } else if (mode == M_SWITCH) {
            if (u >= '1' && u <= '9') {
                for (auto& w : wins)
                    if (w->num == u - '0') {
                        mode = M_NONE;
                        toFront(w.get());
                        break;
                    }
            }
        } else if (mode == M_OPEN) {
            if (!isalnum((unsigned char)u)) return;
            typed += u;
            if (typed.size() == 1) {
                for (int i = 0; i < (int)progs.size(); ++i)
                    if (progs[i].code[0] == u) {
                        sel = i;
                        return;
                    }
                typed.clear();
                A.beep();
                return;
            }
            for (int i = 0; i < (int)progs.size(); ++i)
                if (progs[i].code == typed) {
                    sel = i;
                    typed.clear();
                    choose(i);
                    reap();
                    return;
                }
            typed.clear();
            A.beep();
        }
        reap();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (mode == M_MAIN || mode == M_OPEN || mode == M_SWITCH || mode == M_REARR) {
            if (ev != ME_DOWN && ev != ME_DBL) return;
            for (const Hit& h : hits)
                if (y == h.y && x >= h.x && x < h.x + h.w) {
                    sel = h.idx;
                    choose(h.idx);
                    reap();
                    return;
                }
            if (ev == ME_DOWN) {
                if (mode == M_MAIN) closeMenu();
                else mode = M_MAIN;
            }
            return;
        }
        if (mode != M_NONE) return;
        Win* a = active();
        if (dragMode && a) {
            if (ev == ME_MOVE) {
                if (dragMode == 1) a->x = x - dragDx, a->y = y - dragDy;
                else a->w = x - a->x + 1, a->h = y - a->y + 1;
                clampWin(*a);
            } else if (ev == ME_UP) dragMode = 0;
            return;
        }
        if (ev == ME_DOWN || ev == ME_RDOWN || ev == ME_DBL) {
            bool frame = false;
            Win* w = winAt(x, y, &frame);
            if (!w) {
                if (ev == ME_RDOWN) openMenu();
                return;
            }
            if (w != a) {
                toFront(w);
                a = w;
                if (frame || ev != ME_DOWN) return;
            }
            if (frame) {
                if (ev == ME_RDOWN) openMenu();
                else if (ev == ME_DBL && y == a->y) a->zoomed = true;
                else if (x == a->x + a->w - 1 && y == a->y + a->h - 1) dragMode = 2;
                else if (y == a->y) {
                    dragMode = 1;
                    dragDx = x - a->x;
                    dragDy = y - a->y;
                }
                return;
            }
        }
        if (!a) return;
        int ix, iy, iw, ih;
        interior(*a, ix, iy, iw, ih);
        int vx = std::clamp(x - ix, 0, iw - 1) + a->sx, vy = std::clamp(y - iy, 0, ih - 1) + a->sy;
        in(a, [&] { a->look->onMouse(vx, vy, ev); });
        reap();
    }
    void onWheel(int lines) override {
        if (mode != M_NONE) return;
        if (Win* a = active()) in(a, [&] { a->look->onWheel(lines); });
        reap();
    }
    void onActivate() override {
        if (Win* a = active()) in(a, [&] { a->look->onActivate(); });
    }
    void onDiskChanged(int ed) override {
        if (Win* a = active()) in(a, [&] { a->look->onDiskChanged(ed); });
        reap();
    }
    bool idle() const override {
        if (mode != M_NONE) return false;
        if (wins.empty()) return true;
        return wins.back()->look->idle();
    }
    bool requestClose() override {
        // each program may want to ask first (unsaved work): the one that does comes to the front
        for (size_t i = wins.size(); i-- > 0;) {
            Win* w = wins[i].get();
            bool ok = true;
            in(w, [&] { ok = w->look->requestClose(); });
            if (!ok) {
                mode = M_NONE;
                toFront(w);
                reap();
                return false;
            }
        }
        return true;
    }
};

}  // namespace

Theme* makeDesqviewTheme(App& a) { return new Desqview(a); }
