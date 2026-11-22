// quicken.cpp - Quicken 4 for DOS (Intuit, 1990): the checkbook on the screen.
//
// From the Main Menu: Use Register (two lines per transaction - date, number, payee, payment,
// cleared, deposit, running balance; memo and category below), Write/Print Checks (a check
// on the screen, the amount written out in words), Create Reports (cash flow, itemized
// categories, tax summary, net worth, missing checks, transactions), Select Account (bank,
// credit card, cash, other asset and liability accounts) and Set Preferences.
//
// In the register: Enter or Tab moves through the fields and records at the end, Ctrl-Enter
// or F10 records at once; QuickFill completes payees and categories as you type and fills in
// the rest of a memorized payee's transaction; + and - change the date and the check number.
// Ctrl-S splits, Ctrl-C the category list, Ctrl-M / Ctrl-T memorize and recall, Ctrl-D delete,
// Ctrl-V void, Ctrl-F find, Ctrl-G go to a date, Ctrl-X go to the other side of a transfer.
// Alt+letter pulls down the menus.  [Savings] in the category field is a transfer: the
// matching transaction appears in the Savings register.
//
// Everything is kept as it is recorded in %APPDATA%\RetroWrite\Quicken\QDATA.QIF (QIF, the
// Quicken Interchange Format); a .QIF opened from the command line becomes the file.
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include "look.h"
#include "qk.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring qkDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\Quicken";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
int todayDate() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return qk::ymd(t.wYear, t.wMonth, t.wDay);
}
std::string padR(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s.resize(w);
    return s + std::string(w - s.size(), ' ');
}
std::string padL(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s = s.substr(s.size() - w);
    return std::string(w - s.size(), ' ') + s;
}

struct State {
    bool init = false;
    qk::File F;
    int acct = 0;
    int scheme = 0;
};
State& ST() {
    static State s;
    return s;
}

// ---------------------------------------------------------------- small widgets
struct Menu {
    std::string title;
    std::vector<std::string> items, hints;
    std::vector<std::function<void()>> acts;
    int sel = 0;
    int pull = -1;   // a pull-down from the register's menu bar (its index), -1 a box menu
};

struct FormField {
    std::string label;
    std::u32string val;
    int width = 20;
};
struct Form {
    bool on = false;
    std::string title;
    std::vector<FormField> f;
    std::vector<std::string> notes;   // lines under the fields
    int cur = 0, caret = 0;
    bool fresh = true;
    std::function<bool(std::vector<std::u32string>&)> done;   // false keeps the form open
};

struct Pick {
    bool on = false;
    std::string title, head, keys;
    std::vector<std::string> items;
    int sel = 0, top = 0, width = 60;
    std::function<void(int)> pick;
    std::function<bool(const Key&, int)> extra;   // Ctrl-E, Ctrl-D ...
};

// typing into a one-line field: first key replaces the whole field (fresh)
bool fieldKey(std::u32string& s, int& caret, bool& fresh, const Key& k) {
    caret = std::clamp(caret, 0, (int)s.size());
    switch (k.vk) {
        case VK_LEFT: if (caret > 0) --caret; fresh = false; return true;
        case VK_RIGHT: if (caret < (int)s.size()) ++caret; fresh = false; return true;
        case VK_HOME: caret = 0; fresh = false; return true;
        case VK_END: caret = (int)s.size(); fresh = false; return true;
        case VK_BACK:
            if (k.ctrl || fresh) { s.clear(); caret = 0; }
            else if (caret > 0) s.erase(--caret, 1);
            fresh = false;
            return true;
        case VK_DELETE:
            if (fresh) { s.clear(); caret = 0; }
            else if (caret < (int)s.size()) s.erase(caret, 1);
            fresh = false;
            return true;
    }
    return false;
}
void fieldChar(std::u32string& s, int& caret, bool& fresh, char32_t c, int maxLen) {
    if (c < 32) return;
    if (fresh) { s.clear(); caret = 0; fresh = false; }
    caret = std::clamp(caret, 0, (int)s.size());
    if ((int)s.size() >= maxLen) return;
    s.insert(s.begin() + caret, c);
    ++caret;
}

// ================================================================ the look
class QuickenTheme : public LookBase {
public:
    explicit QuickenTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            std::wstring p = qkDir() + L"\\QDATA.QIF";
            std::string err;
            if (!fileExists(p) || !S.F.load(wToUtf8(p), err)) {
                S.F.sample(todayDate());
                S.F.path = wToUtf8(p);
                S.F.save(err);
            }
        }
        if (S.F.acc.empty()) S.F.addAccount("Checking", qk::AC_BANK, 0, todayDate());
        S.acct = std::clamp(S.acct, 0, (int)S.F.acc.size() - 1);
        reg.sel = -1;
    }
    const wchar_t* name() const override { return L"Quicken"; }
    bool idle() const override {
        return pr.type == Prompt::NONE && !form.on && !pick.on && menus.empty() && !split.on && scr == SC_MAIN;
    }
    bool requestClose() override {
        exitQuicken();
        return false;
    }

private:
    State& S;
    qk::File& F() { return S.F; }
    qk::Account& AC() { return S.F.acc[S.acct]; }
    enum Scr { SC_MAIN, SC_REG, SC_CHECKS, SC_REPORT, SC_RECON, SC_HELP };
    int scr = SC_MAIN, helpFrom = SC_MAIN;
    int mainSel = 0;
    std::vector<Menu> menus;   // box menus over the screen, or one pull-down
    Form form;
    Pick pick;

    // colours
    struct Scheme {
        uint8_t bg, bar, barHot, head, line, cur, fld, box, boxHi, boxTitle, keys, dim, warn, check, checkLine;
    };
    const Scheme& C() const {
        static const Scheme sc[] = {
            // Navy (the default)
            {AT(WHITE, BLUE), AT(BLACK, LIGHTGRAY), AT(RED, LIGHTGRAY), AT(YELLOW, BLUE), AT(LIGHTCYAN, BLUE),
             AT(BLACK, CYAN), AT(WHITE, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLUE), AT(BLUE, LIGHTGRAY),
             AT(BLACK, CYAN), AT(LIGHTGRAY, BLUE), AT(YELLOW, RED), AT(BLACK, GREEN), AT(DARKGRAY, GREEN)},
            // Gray
            {AT(BLACK, LIGHTGRAY), AT(WHITE, BLUE), AT(YELLOW, BLUE), AT(BLUE, LIGHTGRAY), AT(DARKGRAY, LIGHTGRAY),
             AT(WHITE, CYAN), AT(YELLOW, BLACK), AT(WHITE, BLUE), AT(BLACK, CYAN), AT(YELLOW, BLUE),
             AT(WHITE, BLUE), AT(DARKGRAY, LIGHTGRAY), AT(WHITE, RED), AT(BLACK, CYAN), AT(BLUE, CYAN)},
            // Monochrome
            {AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, LIGHTGRAY), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK),
             AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK), AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, BLACK),
             AT(BLACK, LIGHTGRAY), AT(DARKGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK), AT(DARKGRAY, BLACK)},
        };
        return sc[std::clamp(S.scheme, 0, 2)];
    }

    void save() {
        std::string err;
        if (F().dirty && !F().save(err)) error(err.c_str());
    }
    void errS(const std::string& s) { error(s.c_str()); }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        adoptDocument();
        s.clear(C().bg);
        s.curOn = false;
        switch (scr) {
            case SC_MAIN: drawMain(s); break;
            case SC_REG: drawRegister(s); break;
            case SC_CHECKS: drawChecks(s); break;
            case SC_REPORT: drawReport(s); break;
            case SC_RECON: drawRecon(s); break;
            case SC_HELP: drawHelp(s); break;
        }
        if (split.on) drawSplit(s);
        for (size_t i = 0; i < menus.size(); ++i) drawMenu(s, menus[i], i + 1 == menus.size());
        if (pick.on) drawPick(s);
        if (form.on) drawForm(s);
        if (pr.type != Prompt::NONE) {
            int w = std::min(W - 4, std::max(50, (int)pr.label.size() + 24)), x = (W - w) / 2, y = H / 2 - 1;
            s.fill(x, y, w, 3, U' ', C().box);
            s.box(x, y, w, 3, C().box, true);
            s.shadow(x, y, w, 3);
            drawPrompt(s, x + 2, y + 1, C().box, C().fld, w - 4);
        }
        if (!msg.empty()) {
            int w = std::min(W - 4, (int)msg.size() + 6), x = (W - w) / 2, y = H - 5;
            s.fill(x, y, w, 3, U' ', C().warn);
            s.box(x, y, w, 3, C().warn, false);
            s.text(x + 3, y + 1, fitMsg(msg, w - 6), C().warn, w - 6);
        }
    }

private:
    void titleBar(Screen& s, const std::string& left) {
        s.fill(0, 0, W, 1, U' ', C().bar);
        s.text(1, 0, U8(left), C().bar);
        std::string r = qk::dateStr(todayDate()) + "  " + AC().name;
        s.text(W - (int)r.size() - 2, 0, U8(r), C().bar);
    }
    void keyLine(Screen& s, const std::string& k) {
        s.fill(0, H - 1, W, 1, U' ', C().keys);
        s.text(1, H - 1, U8(k), C().keys, W - 2);
    }

    // ------------------------------------------------------------ main menu
    struct MainItem { const char* label; const char* hint; };
    static const std::vector<MainItem>& mainItems() {
        static const std::vector<MainItem> v = {
            {"Use Register", "Ctrl-R"}, {"Write/Print Checks", "Ctrl-W"}, {"Create Reports", ""},
            {"Select Account", "Ctrl-A"}, {"Set Preferences", ""}, {"Exit", ""}};
        return v;
    }
    void drawMain(Screen& s) {
        titleBar(s, "Quicken 4");
        const auto& it = mainItems();
        int w = 40, h = (int)it.size() + 4, x = (W - w) / 2, y = std::max(3, (H - h) / 2 - 2);
        s.fill(x, y, w, h, U' ', C().box);
        s.box(x, y, w, h, C().box, true);
        s.shadow(x, y, w, h);
        s.text(x + (w - 11) / 2, y, " Main Menu ", C().boxTitle);
        for (int i = 0; i < (int)it.size(); ++i) {
            bool on = i == mainSel && menus.empty();
            uint8_t at = on ? C().boxHi : C().box;
            s.fill(x + 2, y + 2 + i, w - 4, 1, U' ', at);
            s.text(x + 4, y + 2 + i, it[i].label, at);
            s.text(x + w - 4 - (int)std::strlen(it[i].hint), y + 2 + i, it[i].hint, at);
        }
        // the Billminder line
        int n = 0;
        int ck = -1;
        for (int a = 0; a < (int)F().acc.size(); ++a)
            if (F().acc[a].type == qk::AC_BANK) {
                int k;
                F().checksToPrint(a, &k);
                if (k && ck < 0) ck = a;
                n += k;
            }
        if (n) {
            std::string r = "Reminder: you have " + std::to_string(n) + " check" + (n > 1 ? "s" : "") + " to print";
            s.text((W - (int)r.size()) / 2, y + h + 2, U8(r), C().head);
        }
        const char* tag = "Personal finance - the checkbook on your screen";
        s.text((W - (int)std::strlen(tag)) / 2, H - 3, tag, C().dim);
        keyLine(s, "Esc-Exit          \u2191\u2193 or first letter, Enter selects          F1-Help");
    }
    void mainAct(int i) {
        switch (i) {
            case 0: openRegister(); break;
            case 1: openChecks(); break;
            case 2: reportsMenu(); break;
            case 3: selectAccount(); break;
            case 4: prefsMenu(); break;
            case 5: exitQuicken(); break;
        }
    }
    void mainKey(const Key& k) {
        int n = (int)mainItems().size();
        switch (k.vk) {
            case VK_UP: mainSel = (mainSel + n - 1) % n; return;
            case VK_DOWN: mainSel = (mainSel + 1) % n; return;
            case VK_HOME: mainSel = 0; return;
            case VK_END: mainSel = n - 1; return;
            case VK_RETURN: eatChar = true; mainAct(mainSel); return;
            case VK_ESCAPE: eatChar = true; exitQuicken(); return;
        }
    }
    void mainChar(char32_t c) {
        c = upc(c);
        const auto& it = mainItems();
        for (int i = 0; i < (int)it.size(); ++i)
            if ((char32_t)it[i].label[0] == c) {
                mainSel = i;
                mainAct(i);
                return;
            }
    }
    void exitQuicken() {
        save();
        exitCheck();
    }

    // ------------------------------------------------------------ box menus and pull-downs
    static const char* pullName(int i) {
        static const char* n[] = {"Print/Acct", "Edit", "Shortcuts", "Reports", "Activities"};
        return n[i];
    }
    int pullX(int i) const {
        int x = 2;
        for (int j = 0; j < i; ++j) x += (int)std::strlen(pullName(j)) + 3;
        return x;
    }
    void drawMenuBar(Screen& s) {
        s.fill(0, 0, W, 1, U' ', C().bar);
        int open = !menus.empty() && menus.back().pull >= 0 ? menus.back().pull : -1;
        for (int i = 0; i < 5; ++i) {
            int x = pullX(i);
            uint8_t at = i == open ? C().boxHi : C().bar;
            if (i == open) s.fill(x - 1, 0, (int)std::strlen(pullName(i)) + 2, 1, U' ', at);
            s.text(x, 0, pullName(i), at);
            s.put(x, 0, (char32_t)pullName(i)[0], i == open ? at : C().barHot);
        }
        s.text(W - 9, 0, "F1-Help", C().bar);
    }
    void drawMenu(Screen& s, const Menu& m, bool top) {
        int w = (int)m.title.size() + 6;
        for (size_t i = 0; i < m.items.size(); ++i) w = std::max(w, (int)(m.items[i].size() + m.hints[i].size()) + 8);
        int h = (int)m.items.size() + 2;
        int x, y;
        if (m.pull >= 0) {
            x = std::min(pullX(m.pull) - 1, W - w - 2);
            y = 1;
        } else {
            h += 2;
            x = (W - w) / 2 + 4;
            y = std::max(2, (H - h) / 2 - 1);
        }
        s.fill(x, y, w, h, U' ', C().box);
        s.box(x, y, w, h, C().box, m.pull < 0);
        s.shadow(x, y, w, h);
        if (m.pull < 0) s.text(x + (w - (int)m.title.size() - 2) / 2, y, U8(" " + m.title + " "), C().boxTitle);
        int y0 = y + (m.pull < 0 ? 2 : 1);
        for (int i = 0; i < (int)m.items.size(); ++i) {
            uint8_t at = top && i == m.sel ? C().boxHi : C().box;
            s.fill(x + 1, y0 + i, w - 2, 1, U' ', at);
            s.text(x + 2, y0 + i, U8(m.items[i]), at);
            s.text(x + w - 2 - (int)m.hints[i].size(), y0 + i, U8(m.hints[i]), at);
        }
    }
    void pushMenu(const std::string& title, std::vector<std::string> items, std::vector<std::function<void()>> acts,
                  std::vector<std::string> hints = {}, int pull = -1) {
        Menu m;
        m.title = title;
        m.items = std::move(items);
        m.acts = std::move(acts);
        m.hints = std::move(hints);
        m.hints.resize(m.items.size());
        m.pull = pull;
        menus.push_back(std::move(m));
    }
    void runMenuItem(int i) {
        auto f = menus.back().acts[i];
        if (menus.back().pull >= 0) menus.clear();
        else menus.pop_back();
        if (f) f();
    }
    bool menuKey(const Key& k) {
        if (menus.empty()) return false;
        Menu& m = menus.back();
        int n = (int)m.items.size();
        switch (k.vk) {
            case VK_UP: m.sel = (m.sel + n - 1) % n; break;
            case VK_DOWN: m.sel = (m.sel + 1) % n; break;
            case VK_HOME: m.sel = 0; break;
            case VK_END: m.sel = n - 1; break;
            case VK_LEFT:
            case VK_RIGHT:
                if (m.pull >= 0) {
                    int p = (m.pull + (k.vk == VK_LEFT ? 4 : 1)) % 5;
                    menus.clear();
                    openPull(p);
                }
                break;
            case VK_RETURN: eatChar = true; runMenuItem(m.sel); break;
            case VK_ESCAPE: eatChar = true; menus.pop_back(); break;
            default:
                if (k.alt && k.vk >= 'A' && k.vk <= 'Z' && m.pull >= 0) {
                    menus.clear();
                    altMenu(k.vk);
                }
                break;
        }
        return true;
    }
    bool menuChar(char32_t c) {
        if (menus.empty()) return false;
        Menu& m = menus.back();
        c = upc(c);
        for (int i = 0; i < (int)m.items.size(); ++i)
            if (upc((char32_t)m.items[i][0]) == c) {
                m.sel = i;
                runMenuItem(i);
                break;
            }
        return true;
    }
    bool altMenu(int vk) {
        for (int i = 0; i < 5; ++i)
            if (pullName(i)[0] == vk) {
                openPull(i);
                return true;
            }
        return false;
    }
    void openPull(int i) {
        if (scr != SC_REG && scr != SC_CHECKS) return;
        switch (i) {
            case 0:
                pushMenu("", {"Print Register", "Back Up File", "Select/Set Up Account", "Update Account Balance",
                              "Export (QIF)", "Import (QIF)"},
                         {[this] { printRegister(); }, [this] { backUp(); }, [this] { selectAccount(); },
                          [this] { updateBalance(); }, [this] { exportQif(); }, [this] { importQif(); }},
                         {"Ctrl-P", "", "Ctrl-A", "", "", ""}, 0);
                break;
            case 1:
                pushMenu("", {"Record Transaction", "Delete Transaction", "Void Transaction", "Splits", "Find",
                              "Repeat Find (next)", "Repeat Find (backwards)", "Go to Date", "Go to Transfer"},
                         {[this] { recordKey(); }, [this] { deleteTxn(); }, [this] { voidTxn(); }, [this] { openSplit(); },
                          [this] { findAsk(); }, [this] { findNext(1); }, [this] { findNext(-1); }, [this] { gotoDate(); },
                          [this] { gotoTransfer(); }},
                         {"Ctrl-Enter", "Ctrl-D", "Ctrl-V", "Ctrl-S", "Ctrl-F", "Ctrl-N", "Ctrl-B", "Ctrl-G", "Ctrl-X"}, 1);
                break;
            case 2:
                pushMenu("", {"Memorize Transaction", "Recall Transaction", "Categorize/Transfer", "Select Account",
                              "Write Checks"},
                         {[this] { memorizeTxn(); }, [this] { recallList(); }, [this] { categoryList(); },
                          [this] { selectAccount(); }, [this] { openChecks(); }},
                         {"Ctrl-M", "Ctrl-T", "Ctrl-C", "Ctrl-A", "Ctrl-W"}, 2);
                break;
            case 3: {
                std::vector<std::string> it;
                std::vector<std::function<void()>> acts;
                for (int r = 0; r < 6; ++r) {
                    it.push_back(reportName(r));
                    acts.push_back([this, r] { reportAsk(r); });
                }
                pushMenu("", it, acts, {}, 3);
                break;
            }
            case 4:
                pushMenu("", {"Write/Print Checks", "Reconcile", "Calculator", "Use Register"},
                         {[this] { openChecks(); }, [this] { reconcileAsk(); }, [this] { calculator(); },
                          [this] { openRegister(); }},
                         {"Ctrl-W", "", "Ctrl-O", "Ctrl-R"}, 4);
                break;
        }
    }
    void reportsMenu() {
        std::vector<std::string> it;
        std::vector<std::function<void()>> acts;
        for (int r = 0; r < 6; ++r) {
            it.push_back(reportName(r));
            acts.push_back([this, r] { reportAsk(r); });
        }
        pushMenu("Create Reports", it, acts);
    }
    void prefsMenu() {
        pushMenu("Set Preferences", {"File Activities", "Screen Settings", "Transaction Settings"},
                 {[this] {
                      pushMenu("File Activities", {"Select/Set Up File", "Back Up File", "Export Account (QIF)",
                                                   "Import into Account (QIF)"},
                               {[this] { selectFile(); }, [this] { backUp(); }, [this] { exportQif(); },
                                [this] { importQif(); }});
                  },
                  [this] {
                      pushMenu("Screen Colors", {"Navy", "Gray", "Monochrome"},
                               {[this] { S.scheme = 0; }, [this] { S.scheme = 1; }, [this] { S.scheme = 2; }});
                      menus.back().sel = S.scheme;
                  },
                  [this] {
                      say(U("QuickFill is on; Enter records at the end of a transaction; transactions are saved as they are recorded"));
                  }});
    }

    // ------------------------------------------------------------ forms (dialog boxes of fields)
    void openForm(const std::string& title, std::vector<FormField> fields, std::function<bool(std::vector<std::u32string>&)> done,
                  std::vector<std::string> notes = {}) {
        form = Form{};
        form.on = true;
        form.title = title;
        form.f = std::move(fields);
        form.notes = std::move(notes);
        form.done = std::move(done);
        form.caret = form.f.empty() ? 0 : (int)form.f[0].val.size();
    }
    void drawForm(Screen& s) {
        int lw = 0, fw = 0;
        for (auto& f : form.f) {
            lw = std::max(lw, (int)f.label.size());
            fw = std::max(fw, f.width);
        }
        int w = std::max({(int)form.title.size() + 8, lw + fw + 8, 54}), nn = (int)form.notes.size();
        for (auto& n : form.notes) w = std::max(w, (int)n.size() + 6);
        w = std::min(w, W - 2);
        int h = (int)form.f.size() + nn + (nn ? 1 : 0) + 5;
        int x = (W - w) / 2, y = std::max(1, (H - h) / 2);
        s.fill(x, y, w, h, U' ', C().box);
        s.box(x, y, w, h, C().box, true);
        s.shadow(x, y, w, h);
        s.text(x + (w - (int)form.title.size() - 2) / 2, y, U8(" " + form.title + " "), C().boxTitle);
        for (int i = 0; i < (int)form.f.size(); ++i) {
            FormField& f = form.f[i];
            int fy = y + 2 + i, fx = x + 3 + lw + 1;
            s.text(x + 3, fy, U8(f.label), C().box);
            int fwid = std::min(f.width, x + w - 2 - fx);
            bool on = i == form.cur;
            s.fill(fx, fy, fwid, 1, U'.', on ? C().fld : C().box);
            int sc = on ? std::max(0, form.caret - fwid + 1) : 0;
            s.text(fx, fy, f.val.substr(std::min((size_t)sc, f.val.size())), on ? C().fld : C().box, fwid);
            if (on && pr.type == Prompt::NONE) {
                s.curX = fx + form.caret - sc;
                s.curY = fy;
                s.curOn = true;
            }
        }
        for (int i = 0; i < nn; ++i) s.text(x + 3, y + 3 + (int)form.f.size() + i, U8(form.notes[i]), C().box, w - 6);
        s.text(x + 3, y + h - 2, "Esc-Cancel   Enter-Next   F10/Ctrl-Enter-Continue", C().box, w - 6);
    }
    void formFinish() {
        std::vector<std::u32string> v;
        for (auto& f : form.f) v.push_back(f.val);
        auto d = form.done;
        form.on = false;
        if (d && !d(v)) {
            form.on = true;   // keep it open: the callback found a problem (and said so)
        }
    }
    bool formKey(const Key& k) {
        if (!form.on) return false;
        int n = (int)form.f.size();
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            form.on = false;
            return true;
        }
        if (k.vk == FK(10) || (k.vk == VK_RETURN && (k.ctrl || form.cur == n - 1))) {
            eatChar = true;
            formFinish();
            return true;
        }
        auto go = [&](int d) {
            form.cur = (form.cur + d + n) % n;
            form.caret = (int)form.f[form.cur].val.size();
            form.fresh = true;
        };
        if (k.vk == VK_RETURN || (k.vk == VK_TAB && !k.shift) || k.vk == VK_DOWN) {
            eatChar = true;
            go(1);
            return true;
        }
        if ((k.vk == VK_TAB && k.shift) || k.vk == VK_UP) {
            eatChar = true;
            go(-1);
            return true;
        }
        FormField& f = form.f[form.cur];
        // dates take + and -
        fieldKey(f.val, form.caret, form.fresh, k);
        return true;
    }
    bool formChar(char32_t c) {
        if (!form.on) return false;
        FormField& f = form.f[form.cur];
        if ((c == U'+' || c == U'-') && f.label.find("ate") != std::string::npos) {
            int d;
            if (qk::parseDate(S8(f.val), todayDate(), d)) {
                f.val = U8(qk::dateStr(qk::addDays(d, c == U'+' ? 1 : -1)));
                form.caret = (int)f.val.size();
                form.fresh = false;
            }
            return true;
        }
        fieldChar(f.val, form.caret, form.fresh, c, f.width);
        return true;
    }

    // ------------------------------------------------------------ pick lists
    void openPick(const std::string& title, const std::string& head, std::vector<std::string> items, std::function<void(int)> f,
                  const std::string& keys = "Esc-Cancel   Enter-Select", int sel = 0) {
        pick = Pick{};
        pick.on = true;
        pick.title = title;
        pick.head = head;
        pick.items = std::move(items);
        pick.pick = std::move(f);
        pick.keys = keys;
        pick.sel = std::clamp(sel, 0, std::max(0, (int)pick.items.size() - 1));
        pick.width = (int)head.size() + 4;
        for (auto& i : pick.items) pick.width = std::max(pick.width, (int)i.size() + 4);
        pick.width = std::max(pick.width, (int)keys.size() + 4);
    }
    int pickRows() const { return std::max(3, H - 10); }
    void drawPick(Screen& s) {
        int w = std::min(W - 2, pick.width), rows = std::min(pickRows(), std::max(1, (int)pick.items.size()));
        int h = rows + 4 + (pick.head.empty() ? 0 : 1), x = (W - w) / 2, y = std::max(1, (H - h) / 2);
        if (pick.sel < pick.top) pick.top = pick.sel;
        if (pick.sel >= pick.top + rows) pick.top = pick.sel - rows + 1;
        s.fill(x, y, w, h, U' ', C().box);
        s.box(x, y, w, h, C().box, true);
        s.shadow(x, y, w, h);
        s.text(x + (w - (int)pick.title.size() - 2) / 2, y, U8(" " + pick.title + " "), C().boxTitle);
        int ry = y + 1;
        if (!pick.head.empty()) s.text(x + 2, ry++, U8(pick.head), C().boxTitle, w - 4);
        for (int i = 0; i < rows && pick.top + i < (int)pick.items.size(); ++i) {
            bool on = pick.top + i == pick.sel;
            uint8_t at = on ? C().boxHi : C().box;
            s.fill(x + 1, ry + i, w - 2, 1, U' ', at);
            s.text(x + 2, ry + i, U8(pick.items[pick.top + i]), at, w - 4);
        }
        s.text(x + 2, y + h - 2, U8(pick.keys), C().box, w - 4);
    }
    bool pickKey(const Key& k) {
        if (!pick.on) return false;
        int n = (int)pick.items.size();
        if (pick.extra && pick.extra(k, pick.sel)) return true;
        switch (k.vk) {
            case VK_UP: if (pick.sel > 0) --pick.sel; break;
            case VK_DOWN: if (pick.sel < n - 1) ++pick.sel; break;
            case VK_PRIOR: pick.sel = std::max(0, pick.sel - pickRows()); break;
            case VK_NEXT: pick.sel = std::min(n - 1, pick.sel + pickRows()); break;
            case VK_HOME: pick.sel = 0; break;
            case VK_END: pick.sel = n - 1; break;
            case VK_ESCAPE: eatChar = true; pick.on = false; break;
            case VK_RETURN: {
                eatChar = true;
                if (n == 0) break;
                auto f = pick.pick;
                int sel = pick.sel;
                pick.on = false;
                if (f) f(sel);
                break;
            }
        }
        return true;
    }
    bool pickChar(char32_t c) {
        if (!pick.on) return false;
        c = upc(c);
        int n = (int)pick.items.size();
        for (int d = 1; d <= n; ++d) {
            int i = (pick.sel + d) % n;
            std::string it = qk::trim(pick.items[i]);
            if (!it.empty() && it[0] == '<' && it.size() > 1) it = it.substr(1);
            if (!it.empty() && upc((char32_t)(unsigned char)it[0]) == c) {
                pick.sel = i;
                break;
            }
        }
        return true;
    }

    // ============================================================ the register
    enum { F_DATE, F_NUM, F_PAYEE, F_PAY, F_CLR, F_DEP, F_MEMO, F_CAT, F_N };
    struct RegEdit {
        std::u32string f[F_N];
        std::vector<qk::Split> splits;
        std::vector<std::string> addr;
        bool dirty = false;
        bool isNew = true;
    };
    struct Reg {
        int sel = -1;          // transaction index; size() = the empty new one
        int top = 0;           // first transaction shown
        int field = F_DATE;
        int caret = 0;
        bool fresh = true;
        RegEdit ed;
        std::u32string complete; // QuickFill's suggestion for the field being typed
    } reg;
    int lastDate = 0;
    std::u32string findText;

    int nTx() { return (int)AC().tx.size(); }
    bool liab() { return qk::isLiability(AC().type); }
    std::string colName(int which) {
        static const char* n[][2] = {{"PAYMENT", "DEPOSIT"}, {"CHARGE", "PAYMENT"}, {"SPEND", "RECEIVE"},
                                     {"DECREASE", "INCREASE"}, {"INCREASE", "DECREASE"}};
        return n[std::clamp(AC().type, 0, 4)][which];
    }
    void loadEdit() {
        RegEdit e;
        if (reg.sel < 0) reg.sel = nTx();
        reg.sel = std::clamp(reg.sel, 0, nTx());
        if (reg.sel < nTx()) {
            const qk::Txn& t = AC().tx[reg.sel];
            e.f[F_DATE] = U8(qk::dateStr(t.date));
            e.f[F_NUM] = U8(t.num);
            e.f[F_PAYEE] = U8(t.payee);
            if (t.amt < 0) e.f[F_PAY] = U8(qk::money(-t.amt));
            if (t.amt > 0) e.f[F_DEP] = U8(qk::money(t.amt));
            e.f[F_CLR] = t.clr == ' ' ? U"" : std::u32string(1, (char32_t)t.clr);
            e.f[F_MEMO] = U8(t.memo);
            e.f[F_CAT] = U8(t.cat);
            e.splits = t.splits;
            e.addr = t.addr;
            e.isNew = false;
        } else {
            int d = lastDate ? lastDate : todayDate();
            e.f[F_DATE] = U8(qk::dateStr(d));
        }
        reg.ed = e;
        reg.caret = 0;
        reg.fresh = true;
        reg.complete.clear();
    }
    void openRegister() {
        menus.clear();
        scr = SC_REG;
        if (reg.sel < 0 || reg.sel > nTx()) reg.sel = nTx();
        reg.field = F_DATE;
        loadEdit();
    }
    void switchAccount(int a, int sel = -1) {
        S.acct = std::clamp(a, 0, (int)F().acc.size() - 1);
        reg.sel = sel < 0 ? nTx() : sel;
        reg.top = 0;
        reg.field = F_DATE;
        loadEdit();
        chk.sel = -1;
    }
    // leave the current transaction: ask first if it was changed
    void leaveTxn(std::function<void()> then) {
        if (!reg.ed.dirty) {
            then();
            return;
        }
        askKey(U("Leave transaction: R Record changes, C Cancel changes, Esc stay? "), [this, then](char32_t c) {
            if (c == U'R') {
                if (recordTxn(false)) then();
            } else if (c == U'C') {
                reg.ed.dirty = false;
                then();
            }
        });
    }
    void moveSel(int to) {
        to = std::clamp(to, 0, nTx());
        if (to == reg.sel) return;
        leaveTxn([this, to] {
            reg.sel = std::clamp(to, 0, nTx());
            loadEdit();
        });
    }
    void setField(int f) {
        acceptCompletion();
        // leaving the payee of a new transaction: QuickFill brings the memorized one
        if (reg.field == F_PAYEE && f != F_PAYEE && reg.ed.isNew) fillFromMemorized(false);
        reg.field = (f + F_N) % F_N;
        reg.caret = 0;
        reg.fresh = true;
    }
    void acceptCompletion() {
        if (reg.complete.empty()) return;
        reg.ed.f[reg.field] = reg.complete;
        reg.complete.clear();
        reg.ed.dirty = true;
    }
    void fillFromMemorized(bool force) {
        const qk::Memorized* m = F().recall(qk::trim(S8(reg.ed.f[F_PAYEE])));
        if (!m) {
            if (force) error("No memorized transaction for this payee");
            return;
        }
        RegEdit& e = reg.ed;
        if (!force && (!e.f[F_PAY].empty() || !e.f[F_DEP].empty() || !e.f[F_CAT].empty())) return;
        e.f[F_PAYEE] = U8(m->payee);
        e.f[F_MEMO] = U8(m->memo);
        e.f[F_CAT] = U8(m->cat);
        e.splits = m->splits;
        e.f[F_PAY].clear();
        e.f[F_DEP].clear();
        if (m->amt < 0) e.f[F_PAY] = U8(qk::money(-m->amt));
        if (m->amt > 0) e.f[F_DEP] = U8(qk::money(m->amt));
        e.dirty = true;
    }
    void updateCompletion() {
        reg.complete.clear();
        std::string typed = S8(reg.ed.f[reg.field]);
        if (typed.empty() || reg.caret != (int)reg.ed.f[reg.field].size()) return;
        std::string c;
        if (reg.field == F_PAYEE) c = F().completePayee(typed);
        else if (reg.field == F_CAT) {
            // after a slash comes a class: no completion
            if (typed.find('/') == std::string::npos) c = F().completeCat(typed);
        }
        if (c.size() > typed.size()) reg.complete = U8(typed + c.substr(typed.size()));
    }
    // build a transaction from the edit fields; false (with a message) if something is wrong
    bool buildTxn(qk::Txn& t, const RegEdit& e) {
        if (!qk::parseDate(S8(e.f[F_DATE]), todayDate(), t.date)) {
            error("Invalid date");
            return false;
        }
        qk::Money pay = 0, dep = 0;
        if (!qk::trim(S8(e.f[F_PAY])).empty() && !qk::parseMoney(S8(e.f[F_PAY]), pay)) {
            error("Invalid amount");
            return false;
        }
        if (!qk::trim(S8(e.f[F_DEP])).empty() && !qk::parseMoney(S8(e.f[F_DEP]), dep)) {
            error("Invalid amount");
            return false;
        }
        t.amt = dep - pay;
        t.num = qk::trim(S8(e.f[F_NUM]));
        t.payee = qk::trim(S8(e.f[F_PAYEE]));
        t.memo = qk::trim(S8(e.f[F_MEMO]));
        t.cat = e.splits.empty() ? qk::trim(S8(e.f[F_CAT])) : "";
        t.splits = e.splits;
        t.addr = e.addr;
        t.clr = e.f[F_CLR].empty() ? ' ' : (char)e.f[F_CLR][0];
        return true;
    }
    bool recordTxn(bool advance = true) {
        acceptCompletion();
        qk::Txn t;
        if (!buildTxn(t, reg.ed)) return false;
        if (reg.ed.isNew && t.amt == 0 && t.payee.empty() && t.cat.empty() && t.splits.empty()) {
            error("Nothing to record");
            return false;
        }
        // categories that aren't in the list
        std::vector<std::string> unknown;
        if (!F().catKnown(t.cat)) unknown.push_back(t.cat);
        for (auto& s : t.splits)
            if (!F().catKnown(s.cat)) unknown.push_back(s.cat);
        if (!unknown.empty()) {
            std::string c = unknown[0];
            std::string acct;
            if (qk::File::isTransfer(c, &acct)) {
                errS("No account named " + acct + " (Ctrl-A sets one up)");
                return false;
            }
            size_t sl = c.find('/');
            std::string name = sl == std::string::npos ? c : c.substr(0, sl);
            askKey(U8("Category not found: " + name + ".  A Add to Category List, S Select from list? "),
                   [this, name, t](char32_t k) {
                       if (k == U'A') {
                           F().addCategory(name, t.amt > 0);
                           recordTxn();
                       } else if (k == U'S') categoryList();
                   });
            return false;
        }
        int idx;
        if (reg.ed.isNew) {
            idx = F().add(S.acct, t);
            if (!F().recall(t.payee)) F().memorize(t);
        } else {
            idx = F().update(S.acct, reg.sel, t);
        }
        lastDate = t.date;
        save();
        reg.ed.dirty = false;
        reg.field = F_DATE;
        if (advance) reg.sel = reg.ed.isNew ? nTx() : std::min(idx + 1, nTx());
        else reg.sel = idx;
        loadEdit();
        return true;
    }
    void recordKey() {
        if (scr == SC_CHECKS) recordCheck();
        else if (scr == SC_REG) recordTxn();
    }

    // ------------------------------------------------------------ register drawing
    struct Cols { int date, num, payee, pay, clr, dep, bal, pw, memoW; };
    Cols cols() const {
        Cols c;
        int pw = std::max(16, W - 52);
        c.date = 0;
        c.num = 9;
        c.payee = 16;
        c.pw = pw;
        c.pay = c.payee + pw + 1;
        c.clr = c.pay + 11;
        c.dep = c.clr + 2;
        c.bal = c.dep + 11;
        c.memoW = pw / 2;
        return c;
    }
    int regRows() const { return std::max(2, (H - 7) / 2); }   // transactions shown
    void drawRegister(Screen& s) {
        drawMenuBar(s);
        Cols c = cols();
        const Scheme& K = C();
        // headings
        int hy = 1;
        s.fill(0, hy, W, 1, U' ', K.head);
        s.text(c.date + 2, hy, "DATE", K.head);
        s.text(c.num + 1, hy, "NUM", K.head);
        s.text(c.payee + (c.pw - 27) / 2, hy, U"PAYEE \u00B7 MEMO \u00B7 CATEGORY", K.head);
        s.text(c.pay + (10 - (int)colName(0).size()) / 2, hy, U8(colName(0)), K.head);
        s.text(c.clr, hy, "C", K.head);
        s.text(c.dep + (10 - (int)colName(1).size()) / 2, hy, U8(colName(1)), K.head);
        s.text(c.bal + 2, hy, "BALANCE", K.head);
        auto vbars = [&](int y, char32_t ch, uint8_t at) {
            for (int x : {c.num - 1, c.payee - 1, c.pay - 1, c.clr - 1, c.dep - 1, c.bal - 1}) s.put(x, y, ch, at);
        };
        vbars(hy, 0x2502, K.line);
        s.fill(0, hy + 1, W, 1, 0x2500, K.line);
        vbars(hy + 1, 0x253C, K.line);
        // rows
        int rows = regRows(), y0 = hy + 2;
        int n = nTx();
        if (reg.sel < 0) reg.sel = n;
        if (reg.sel < reg.top) reg.top = reg.sel;
        if (reg.sel >= reg.top + rows) reg.top = reg.sel - rows + 1;
        qk::Money run = F().balanceThrough(S.acct, reg.top - 1);
        for (int r = 0; r < rows; ++r) {
            int i = reg.top + r, y = y0 + r * 2;
            bool cur = i == reg.sel;
            uint8_t at = cur ? K.cur : K.bg;
            if (cur) s.fill(0, y, W, 2, U' ', at);
            vbars(y, 0x2502, cur ? at : K.line);
            vbars(y + 1, 0x2502, cur ? at : K.line);
            if (i > n) {
                continue;
            }
            if (i == n && !cur) continue;
            const RegEdit* ed = nullptr;
            RegEdit tmp;
            if (cur) ed = &reg.ed;
            else {
                const qk::Txn& t = AC().tx[i];
                tmp.f[F_DATE] = U8(qk::dateStr(t.date));
                tmp.f[F_NUM] = U8(t.num);
                tmp.f[F_PAYEE] = U8(t.payee);
                if (t.amt < 0) tmp.f[F_PAY] = U8(qk::regMoney(-t.amt));
                if (t.amt > 0) tmp.f[F_DEP] = U8(qk::regMoney(t.amt));
                tmp.f[F_CLR] = t.clr == ' ' ? U"" : std::u32string(1, (char32_t)t.clr);
                tmp.f[F_MEMO] = U8(t.memo);
                tmp.f[F_CAT] = U8(t.cat);
                tmp.splits = t.splits;
                ed = &tmp;
            }
            if (i < n) run += AC().tx[i].amt;
            auto put = [&](int fld, int x, int yy, int w, bool right) {
                std::u32string v = ed->f[fld];
                if (fld == F_CAT && !ed->splits.empty()) v = U"--Splits--";
                if (cur && (fld == F_PAY || fld == F_DEP) && reg.field != fld && !v.empty()) {
                    qk::Money m;
                    if (qk::parseMoney(S8(v), m)) v = U8(qk::regMoney(m));
                }
                bool editing = cur && reg.field == fld && pr.type == Prompt::NONE && !form.on && !pick.on && menus.empty() && !split.on;
                if (editing) {
                    s.fill(x, yy, w, 1, U' ', K.fld);
                    std::u32string shown = reg.complete.empty() ? v : reg.complete;
                    int sc = std::max(0, reg.caret - w + 1);
                    s.text(x, yy, shown.substr(std::min((size_t)sc, shown.size())), K.fld, w);
                    if (!reg.complete.empty())
                        for (int k = (int)v.size() - sc; k < (int)reg.complete.size() - sc && k < w; ++k)
                            if (k >= 0) s.attr(x + k, yy, AT(BLACK, LIGHTGRAY));
                    s.curX = x + reg.caret - sc;
                    s.curY = yy;
                    s.curOn = true;
                    return;
                }
                if (right && (int)v.size() < w) v = std::u32string(w - v.size(), U' ') + v;
                s.text(x, yy, v, at, w);
            };
            put(F_DATE, c.date, y, 8, false);
            put(F_NUM, c.num, y, 6, false);
            put(F_PAYEE, c.payee, y, c.pw, false);
            put(F_PAY, c.pay, y, 10, true);
            put(F_CLR, c.clr, y, 1, false);
            put(F_DEP, c.dep, y, 10, true);
            if (i < n) {
                qk::Money b = liab() ? -run : run;
                std::string bs = qk::regMoney(b);
                s.text(c.bal, y, U8(padL(bs, 11)), b < 0 && !cur ? AT(LIGHTRED, (at >> 4) & 7) : at, 11);
            }
            put(F_MEMO, c.payee, y + 1, c.memoW - 1, false);
            s.put(c.payee + c.memoW - 1, y + 1, 0x2502, cur ? at : K.line);
            put(F_CAT, c.payee + c.memoW, y + 1, c.pw - c.memoW, false);
            if (i < n && AC().tx[i].date > todayDate() && !cur) s.text(c.date, y + 1, "(future)", K.dim);
        }
        // the 'END' marker under the new transaction
        int ey = y0 + rows * 2;
        s.fill(0, ey, W, 1, 0x2500, K.line);
        vbars(ey, 0x2534, K.line);
        // status
        int sy = H - 2;
        s.fill(0, sy, W, 1, U' ', K.bg);
        std::string acct = AC().name + (reg.ed.dirty ? "   (changed - Ctrl-Enter records)" : "");
        s.text(1, sy, U8(acct), K.head);
        qk::Money end = F().balance(S.acct);
        if (liab()) end = -end;
        qk::Money curB = F().balanceAt(S.acct, todayDate());
        if (liab()) curB = -curB;
        std::string bal = "Ending Balance: $" + padL(qk::money(end), 12);
        s.text(W - (int)bal.size() - 1, sy, U8(bal), K.head);
        if (curB != end) {
            std::string cb = "Current Balance: $" + padL(qk::money(curB), 12);
            s.text(W - (int)cb.size() - 1, sy - 1, U8(cb), K.bg);
        }
        keyLine(s, "Esc-Main Menu  Ctrl\u25C4\u2518 Record  Ctrl-S Splits  Ctrl-C Categories  Ctrl-T Recall  F1-Help");
    }

    // ------------------------------------------------------------ register keys
    void regKey(const Key& k) {
        RegEdit& e = reg.ed;
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            if (!reg.complete.empty()) {
                reg.complete.clear();
                return;
            }
            leaveTxn([this] {
                scr = SC_MAIN;
                loadEdit();
            });
            return;
        }
        if ((k.vk == VK_RETURN && k.ctrl) || k.vk == FK(10)) {
            eatChar = true;
            recordTxn();
            return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'D': deleteTxn(); return;
                case 'V': voidTxn(); return;
                case 'S': openSplit(); return;
                case 'C': categoryList(); return;
                case 'M': memorizeTxn(); return;
                case 'T': recallList(); return;
                case 'F': findAsk(); return;
                case 'N': findNext(1); return;
                case 'B': findNext(-1); return;
                case 'G': gotoDate(); return;
                case 'X': gotoTransfer(); return;
                case 'A': selectAccount(); return;
                case 'W': leaveTxn([this] { openChecks(); }); return;
                case 'P': printRegister(); return;
                case 'O': calculator(); return;
                case 'R': return;
                case VK_HOME: moveSel(0); return;
                case VK_END: moveSel(nTx()); return;
            }
        }
        switch (k.vk) {
            case VK_UP: moveSel(reg.sel - 1); return;
            case VK_DOWN: moveSel(reg.sel + 1); return;
            case VK_PRIOR: moveSel(reg.sel - regRows()); return;
            case VK_NEXT: moveSel(reg.sel + regRows()); return;
            case VK_TAB:
                setField(reg.field + (k.shift ? -1 : 1));
                return;
            case VK_RETURN:
                eatChar = true;
                if (reg.field == F_CAT) recordTxn();
                else setField(reg.field + 1);
                return;
        }
        if (reg.field == F_CAT && !e.splits.empty()) {
            if (k.vk == VK_LEFT || k.vk == VK_RIGHT || k.vk == VK_HOME || k.vk == VK_END) return;
            if (k.vk == VK_BACK || k.vk == VK_DELETE) say(U("The category is split - Ctrl-S changes the splits"));
            return;
        }
        if (reg.field == F_CLR) return;
        // Right at the end of a QuickFill suggestion takes it
        if (k.vk == VK_RIGHT && !reg.complete.empty()) {
            acceptCompletion();
            reg.caret = (int)e.f[reg.field].size();
            return;
        }
        std::u32string before = e.f[reg.field];
        if (fieldKey(e.f[reg.field], reg.caret, reg.fresh, k)) {
            if (e.f[reg.field] != before) {
                e.dirty = true;
                reg.complete.clear();
            }
        }
    }
    void regChar(char32_t c) {
        if (c < 32) return;
        RegEdit& e = reg.ed;
        int f = reg.field;
        if (f == F_CLR) {
            if (c == U'*' || c == U' ' || upc(c) == U'X') {
                e.f[F_CLR] = e.f[F_CLR].empty() ? U"*" : U"";
                if (upc(c) == U'X') e.f[F_CLR] = U"X";
                e.dirty = true;
            }
            return;
        }
        if (f == F_DATE && (c == U'+' || c == U'-' || c == U'=')) {
            int d;
            if (!qk::parseDate(S8(e.f[F_DATE]), todayDate(), d)) d = todayDate();
            d = qk::addDays(d, c == U'-' ? -1 : 1);
            e.f[F_DATE] = U8(qk::dateStr(d));
            reg.caret = (int)e.f[F_DATE].size();
            reg.fresh = false;
            e.dirty = true;
            return;
        }
        if (f == F_NUM && (c == U'+' || c == U'-')) {
            std::string n = qk::trim(S8(e.f[F_NUM]));
            long long v = 0;
            bool num = !n.empty() && n.find_first_not_of("0123456789") == std::string::npos;
            if (num) v = std::stoll(n) + (c == U'+' ? 1 : -1);
            else {
                // the next check number after the highest one in the register
                for (auto& t : AC().tx)
                    if (!t.num.empty() && t.num.find_first_not_of("0123456789") == std::string::npos && t.num.size() < 10)
                        v = std::max(v, std::stoll(t.num));
                v += 1;
            }
            e.f[F_NUM] = U8(std::to_string(std::max(0LL, v)));
            reg.caret = (int)e.f[F_NUM].size();
            reg.fresh = false;
            e.dirty = true;
            return;
        }
        if (f == F_CAT && !e.splits.empty()) {
            say(U("The category is split - Ctrl-S changes the splits"));
            return;
        }
        int maxLen = f == F_DATE ? 10 : f == F_NUM ? 6 : (f == F_PAY || f == F_DEP) ? 12 : f == F_PAYEE ? 31 : f == F_MEMO ? 31 : 40;
        if ((f == F_PAY || f == F_DEP) && !((c >= U'0' && c <= U'9') || c == U'.' || c == U',' || c == U'+' || c == U'-' ||
                                             c == U'*' || c == U'/' || c == U'$'))
            return;
        fieldChar(e.f[f], reg.caret, reg.fresh, c, maxLen);
        e.dirty = true;
        if (f == F_PAY) e.f[F_DEP].clear();
        if (f == F_DEP) e.f[F_PAY].clear();
        if (f == F_PAYEE || f == F_CAT) updateCompletion();
    }

    // ------------------------------------------------------------ register commands
    void deleteTxn() {
        if (scr == SC_CHECKS) {
            deleteCheck();
            return;
        }
        if (reg.sel >= nTx()) {
            reg.ed = RegEdit{};
            loadEdit();
            return;
        }
        askYN(U("OK to Delete Transaction? (Y/N) "), [this](bool y) {
            if (!y) return;
            F().remove(S.acct, reg.sel);
            save();
            reg.ed.dirty = false;
            loadEdit();
        });
    }
    void voidTxn() {
        if (scr != SC_REG || reg.sel >= nTx()) return;
        askYN(U("OK to Void Transaction? (Y/N) "), [this](bool y) {
            if (!y) return;
            qk::Txn t = AC().tx[reg.sel];
            if (t.payee.compare(0, 8, "**VOID**") != 0) t.payee = "**VOID**" + t.payee;
            t.amt = 0;
            t.splits.clear();
            t.cat.clear();
            t.clr = 'X';
            F().update(S.acct, reg.sel, t);
            save();
            loadEdit();
        });
    }
    void memorizeTxn() {
        qk::Txn t;
        if (scr == SC_CHECKS) {
            if (!buildCheck(t)) return;
        } else if (!buildTxn(t, reg.ed)) return;
        if (t.payee.empty()) {
            error("A memorized transaction needs a payee");
            return;
        }
        F().memorize(t);
        save();
        say(U("Transaction memorized"));
    }
    void recallList() {
        std::vector<std::string> it;
        for (auto& m : F().mem)
            it.push_back(padR(m.payee, 22) + " " + padR(m.memo, 12) + " " + padR(m.splits.empty() ? m.cat : "--Splits--", 14) +
                         padL(qk::money(m.amt), 11));
        if (it.empty()) {
            error("There are no memorized transactions");
            return;
        }
        openPick("Memorized Transactions List", padR("Description", 22) + " " + padR("Memo", 12) + " " + padR("Category", 14) + padL("Amount", 11),
                 it, [this](int i) {
                     const qk::Memorized& m = F().mem[i];
                     if (scr == SC_CHECKS) {
                         chk.f[CK_PAYEE] = U8(m.payee);
                         chk.f[CK_MEMO] = U8(m.memo);
                         chk.f[CK_CAT] = U8(m.cat);
                         chk.f[CK_AMT] = U8(qk::money(m.amt < 0 ? -m.amt : m.amt));
                         chk.dirty = true;
                         return;
                     }
                     reg.ed.f[F_PAYEE] = U8(m.payee);
                     fillFromMemorized(true);
                 },
                 "Esc-Cancel  Enter-Use  Ctrl-D Delete");
        pick.extra = [this](const Key& k, int sel) {
            if (k.ctrl && k.vk == 'D' && sel < (int)F().mem.size()) {
                F().mem.erase(F().mem.begin() + sel);
                F().dirty = true;
                save();
                pick.items.erase(pick.items.begin() + sel);
                if (pick.items.empty()) pick.on = false;
                pick.sel = std::min(pick.sel, (int)pick.items.size() - 1);
                return true;
            }
            return false;
        };
    }

    // the Category and Transfer List
    std::function<void(const std::string&)> catTarget() {
        if (split.on) return [this](const std::string& c) {
            split.lines[split.row].cat = U8(c);
            split.col = 1;
            split.caret = (int)split.lines[split.row].memo.size();
        };
        if (scr == SC_CHECKS) return [this](const std::string& c) {
            chk.f[CK_CAT] = U8(c);
            chk.dirty = true;
        };
        return [this](const std::string& c) {
            reg.ed.f[F_CAT] = U8(c);
            reg.ed.splits.clear();
            reg.ed.dirty = true;
            reg.field = F_CAT;
            reg.caret = (int)reg.ed.f[F_CAT].size();
            reg.complete.clear();
        };
    }
    void categoryList(int sel = -1) {
        std::vector<std::string> it;
        it.push_back("<New Category>");
        for (auto& c : F().cats) {
            size_t col = c.name.rfind(':');
            std::string shown = col == std::string::npos ? c.name : "  " + c.name.substr(col + 1);
            it.push_back(padR(shown, 18) + padR(col != std::string::npos ? "Sub" : c.income ? "Inc" : "Expns", 6) +
                         padR(c.desc, 24) + (c.tax ? "Tax" : ""));
        }
        for (auto& a : F().acc) it.push_back(padR("[" + a.name + "]", 18) + padR(qk::typeName(a.type), 12) + padR(a.desc, 18));
        auto put = catTarget();
        int ncat = (int)F().cats.size();
        if (sel < 0) {
            // start on the category in the field
            std::string cur;
            if (split.on) cur = S8(split.lines[split.row].cat);
            else if (scr == SC_CHECKS) cur = S8(chk.f[CK_CAT]);
            else cur = S8(reg.ed.f[F_CAT]);
            int ci = F().findCat(cur);
            std::string acct;
            sel = ci >= 0 ? ci + 1 : qk::File::isTransfer(cur, &acct) && F().findAcct(acct) >= 0 ? 1 + ncat + F().findAcct(acct) : 0;
        }
        openPick("Category and Transfer List", padR("Category", 18) + padR("Type", 6) + "Description", it,
                 [this, put, ncat](int i) {
                     if (i == 0) {
                         newCategory(put);
                         return;
                     }
                     if (i <= ncat) put(F().cats[i - 1].name);
                     else put("[" + F().acc[i - 1 - ncat].name + "]");
                 },
                 "Esc-Cancel  Enter-Select  Ctrl-E Edit  Ctrl-D Delete", sel);
        pick.extra = [this, ncat](const Key& k, int sel) {
            if (!k.ctrl || sel < 1 || sel > ncat) return false;
            if (k.vk == 'D') {
                std::string n = F().cats[sel - 1].name;
                pick.on = false;
                askYN(U8("OK to delete category " + n + "? (Y/N) "), [this, sel](bool y) {
                    if (y) {
                        F().cats.erase(F().cats.begin() + sel - 1);
                        F().dirty = true;
                        save();
                    }
                    categoryList(sel - 1);
                });
                return true;
            }
            if (k.vk == 'E') {
                pick.on = false;
                editCategory(sel - 1);
                return true;
            }
            return false;
        };
    }
    void editCategory(int ci) {
        qk::Category c = F().cats[ci];
        openForm("Edit Category",
                 {{"Name:", U8(c.name), 24}, {"Income or expense (I/E):", c.income ? U"I" : U"E", 1},
                  {"Tax-related (Y/N):", c.tax ? U"Y" : U"N", 1}, {"Description:", U8(c.desc), 24}},
                 [this, ci](std::vector<std::u32string>& v) {
                     std::string n = qk::trim(S8(v[0]));
                     if (n.empty()) {
                         error("A category needs a name");
                         return false;
                     }
                     qk::Category& c = F().cats[ci];
                     std::string old = c.name;
                     c.name = n;
                     c.income = upc(v[1].empty() ? U'E' : v[1][0]) == U'I';
                     c.tax = upc(v[2].empty() ? U'N' : v[2][0]) == U'Y';
                     c.desc = S8(v[3]);
                     if (old != n)
                         for (auto& a : F().acc)
                             for (auto& t : a.tx) {
                                 if (t.cat == old) t.cat = n;
                                 for (auto& sp : t.splits)
                                     if (sp.cat == old) sp.cat = n;
                             }
                     F().sortCats();
                     F().dirty = true;
                     save();
                     categoryList(F().findCat(n) + 1);
                     return true;
                 });
    }
    void newCategory(std::function<void(const std::string&)> put) {
        std::u32string typed;
        if (!split.on && scr == SC_REG) typed = reg.ed.f[F_CAT];
        if (typed.size() && typed[0] == U'[') typed.clear();
        openForm("Set Up Category",
                 {{"Name:", typed, 24}, {"Income or expense (I/E):", U"E", 1}, {"Tax-related (Y/N):", U"N", 1},
                  {"Description:", U"", 24}},
                 [this, put](std::vector<std::u32string>& v) {
                     std::string n = qk::trim(S8(v[0]));
                     if (n.empty()) {
                         error("A category needs a name");
                         return false;
                     }
                     if (F().findCat(n) >= 0) {
                         error("That category is already in the list");
                         return false;
                     }
                     F().addCategory(n, upc(v[1].empty() ? U'E' : v[1][0]) == U'I', upc(v[2].empty() ? U'N' : v[2][0]) == U'Y',
                                     S8(v[3]));
                     save();
                     put(n);
                     return true;
                 },
                 {"Subcategories: Parent:Sub (Auto:Fuel)"});
    }

    // find / go to
    bool txnMatches(const qk::Txn& t, const std::string& q) {
        std::string u = qk::upper(q);
        auto has = [&](const std::string& s) { return qk::upper(s).find(u) != std::string::npos; };
        if (has(t.payee) || has(t.memo) || has(t.cat) || has(t.num)) return true;
        for (auto& sp : t.splits)
            if (has(sp.cat) || has(sp.memo)) return true;
        qk::Money m;
        if (qk::parseMoney(q, m) && (m == t.amt || m == -t.amt)) return true;
        return false;
    }
    void findAsk() {
        ask(U("Find (payee, memo, category, number or amount): "), findText, [this](const std::u32string& v) {
            findText = v;
            findNext(1);
        });
    }
    void findNext(int dir) {
        if (findText.empty()) {
            findAsk();
            return;
        }
        std::string q = S8(findText);
        int n = nTx();
        for (int d = 1; d <= n; ++d) {
            int i = ((reg.sel + dir * d) % (n + 1) + (n + 1)) % (n + 1);
            if (i < n && txnMatches(AC().tx[i], q)) {
                moveSel(i);
                return;
            }
        }
        error("No matching transactions were found");
    }
    void gotoDate() {
        ask(U("Go to date: "), U8(qk::dateStr(todayDate())), [this](const std::u32string& v) {
            int d;
            if (!qk::parseDate(S8(v), todayDate(), d)) {
                error("Invalid date");
                return;
            }
            int i = 0;
            while (i < nTx() && AC().tx[i].date < d) ++i;
            moveSel(i);
        });
    }
    void gotoTransfer() {
        if (reg.sel >= nTx()) return;
        int link = AC().tx[reg.sel].link;
        int a, i;
        if (!link || !F().findLinked(link, a, i)) {
            error("This is not a transfer transaction");
            return;
        }
        leaveTxn([this, a, i] { switchAccount(a, i); });
    }
    void calculator() {
        ask(U("Calculator (12.50+3*4): "), U"", [this](const std::u32string& v) {
            qk::Money m;
            if (!qk::parseMoney(S8(v), m)) {
                error("Can't calculate that");
                return;
            }
            std::u32string r = U8(qk::money(m, false));
            // into the amount field being edited (F9 Paste in Quicken)
            if (scr == SC_REG && (reg.field == F_PAY || reg.field == F_DEP)) {
                reg.ed.f[reg.field] = r;
                reg.ed.dirty = true;
                reg.caret = (int)r.size();
                say(U("= ") + U8(qk::money(m)) + U(" (pasted into the amount)"));
            } else say(U("= ") + U8(qk::money(m)));
        });
    }
    void updateBalance() {
        qk::Money cur = F().balance(S.acct);
        if (liab()) cur = -cur;
        ask(U("Update balance to: "), U8(qk::money(cur, false)), [this, cur](const std::u32string& v) {
            qk::Money m;
            if (!qk::parseMoney(S8(v), m)) {
                error("Invalid amount");
                return;
            }
            if (m == cur) return;
            qk::Txn t;
            t.date = todayDate();
            t.payee = "Balance Adjustment";
            t.amt = liab() ? -(m - cur) : m - cur;
            F().add(S.acct, t);
            save();
            if (scr == SC_REG) {
                reg.sel = nTx();
                loadEdit();
            }
            say(U("Balance adjustment entered"));
        });
    }

    // ============================================================ splits
    struct SplitLine {
        std::u32string cat, memo, amt;
    };
    struct SplitWin {
        bool on = false;
        std::vector<SplitLine> lines;
        int row = 0, col = 0, top = 0, caret = 0;
        bool fresh = true;
        int sign = -1;      // payments are negative
        bool checks = false;
    } split;
    void openSplit() {
        if (scr == SC_CHECKS) {
            openSplitFor(true);
            return;
        }
        if (scr != SC_REG) return;
        openSplitFor(false);
    }
    void openSplitFor(bool checks) {
        split = SplitWin{};
        split.on = true;
        split.checks = checks;
        std::vector<qk::Split> sp;
        qk::Money total = 0;
        std::string cat, memo;
        if (checks) {
            parseMoneyQuiet(chk.f[CK_AMT], total);
            sp = chk.splits;
            cat = S8(chk.f[CK_CAT]);
            memo = S8(chk.f[CK_MEMO]);
            split.sign = -1;
            total = -total;
        } else {
            qk::Money p = 0, d = 0;
            parseMoneyQuiet(reg.ed.f[F_PAY], p);
            parseMoneyQuiet(reg.ed.f[F_DEP], d);
            total = d - p;
            split.sign = d > 0 ? 1 : -1;
            sp = reg.ed.splits;
            cat = S8(reg.ed.f[F_CAT]);
            memo = S8(reg.ed.f[F_MEMO]);
        }
        for (auto& s : sp) split.lines.push_back({U8(s.cat), U8(s.memo), U8(qk::money(s.amt * split.sign, false))});
        if (split.lines.empty() && (total || !cat.empty()))
            split.lines.push_back({U8(cat), U"", total ? U8(qk::money(total * split.sign, false)) : U""});
        split.lines.resize(std::max<size_t>(split.lines.size() + 1, 30));
        split.caret = (int)split.lines[0].cat.size();
        (void)memo;
    }
    static bool parseMoneyQuiet(const std::u32string& v, qk::Money& m) {
        m = 0;
        std::string s = qk::trim(toUtf8(v));
        return !s.empty() && qk::parseMoney(s, m);
    }
    std::u32string& splitCell() {
        SplitLine& l = split.lines[split.row];
        return split.col == 0 ? l.cat : split.col == 1 ? l.memo : l.amt;
    }
    qk::Money splitSum() {
        qk::Money t = 0;
        for (auto& l : split.lines) {
            qk::Money m;
            if (parseMoneyQuiet(l.amt, m)) t += m;
        }
        return t;
    }
    void drawSplit(Screen& s) {
        int w = std::min(W - 2, 76), rows = std::max(4, std::min(10, H - 12)), h = rows + 6;
        int x = (W - w) / 2, y = H - h - 2;
        s.fill(x, y, w, h, U' ', C().box);
        s.box(x, y, w, h, C().box, true);
        s.shadow(x, y, w, h);
        s.text(x + (w - 19) / 2, y, " Split Transaction ", C().boxTitle);
        int cw = 22, mw = w - cw - 18;
        s.text(x + 5, y + 1, "Category", C().boxTitle);
        s.text(x + 5 + cw + 1, y + 1, "Memo", C().boxTitle);
        s.text(x + w - 12, y + 1, "Amount", C().boxTitle);
        if (split.row < split.top) split.top = split.row;
        if (split.row >= split.top + rows) split.top = split.row - rows + 1;
        for (int r = 0; r < rows; ++r) {
            int i = split.top + r, yy = y + 2 + r;
            if (i >= (int)split.lines.size()) break;
            SplitLine& l = split.lines[i];
            s.text(x + 1, yy, U8(padL(std::to_string(i + 1), 2) + ":"), C().box);
            std::u32string* cell[3] = {&l.cat, &l.memo, &l.amt};
            int cx[3] = {x + 5, x + 5 + cw + 1, x + w - 14}, cwid[3] = {cw, mw, 12};
            for (int c = 0; c < 3; ++c) {
                bool on = i == split.row && c == split.col;
                uint8_t at = on ? C().fld : C().box;
                s.fill(cx[c], yy, cwid[c], 1, on ? U' ' : U'.', at);
                std::u32string v = *cell[c];
                if (c == 2 && !on && !v.empty()) {
                    qk::Money m;
                    if (parseMoneyQuiet(v, m)) v = U8(qk::money(m));
                    if ((int)v.size() < cwid[c]) v = std::u32string(cwid[c] - v.size(), U' ') + v;
                }
                s.text(cx[c], yy, v, at, cwid[c]);
                if (on && !form.on && !pick.on && pr.type == Prompt::NONE) {
                    s.curX = cx[c] + std::min(split.caret, cwid[c] - 1);
                    s.curY = yy;
                    s.curOn = true;
                }
            }
        }
        std::string tot = "Total: " + qk::money(splitSum());
        s.text(x + w - 2 - (int)tot.size(), y + h - 3, U8(tot), C().box);
        s.text(x + 2, y + h - 2, U"Esc-Cancel  Ctrl-D Delete line  Ctrl-C Categories  F9-Total  Ctrl\u25C4\u2518 Done", C().box, w - 4);
    }
    void splitMove(int row, int col) {
        split.row = std::clamp(row, 0, (int)split.lines.size() - 1);
        split.col = std::clamp(col, 0, 2);
        split.caret = (int)splitCell().size();
        split.fresh = true;
    }
    void splitDone() {
        std::vector<qk::Split> out;
        for (auto& l : split.lines) {
            std::string c = qk::trim(S8(l.cat)), m = qk::trim(S8(l.memo));
            qk::Money a = 0;
            parseMoneyQuiet(l.amt, a);
            if (c.empty() && m.empty() && a == 0) continue;
            for (auto& ch : c) (void)ch;
            if (!F().catKnown(c)) {
                errS("Category not found: " + c + " (Ctrl-C shows the list)");
                return;
            }
            out.push_back({c, m, a * split.sign});
        }
        qk::Money sum = 0;
        for (auto& s : out) sum += s.amt;
        bool one = out.size() == 1 && out[0].memo.empty();
        if (split.checks) {
            chk.splits = one ? std::vector<qk::Split>{} : out;
            if (one) chk.f[CK_CAT] = U8(out[0].cat);
            if (!out.empty()) chk.f[CK_AMT] = U8(qk::money(-sum, false));
            chk.dirty = true;
        } else {
            RegEdit& e = reg.ed;
            e.splits = one ? std::vector<qk::Split>{} : out;
            if (one) e.f[F_CAT] = U8(out[0].cat);
            if (out.empty()) e.f[F_CAT].clear();
            if (!out.empty()) {
                e.f[F_PAY].clear();
                e.f[F_DEP].clear();
                if (sum < 0) e.f[F_PAY] = U8(qk::money(-sum, false));
                else e.f[F_DEP] = U8(qk::money(sum, false));
            }
            e.dirty = true;
        }
        split.on = false;
    }
    bool splitKey(const Key& k) {
        if (!split.on) return false;
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            split.on = false;
            return true;
        }
        if ((k.vk == VK_RETURN && k.ctrl) || k.vk == FK(10)) {
            eatChar = true;
            splitDone();
            return true;
        }
        if (k.ctrl && k.vk == 'C') {
            categoryList();
            return true;
        }
        if (k.ctrl && k.vk == 'D') {
            split.lines.erase(split.lines.begin() + split.row);
            split.lines.push_back({});
            splitMove(split.row, split.col);
            return true;
        }
        if (k.vk == FK(9)) {
            say(U8("Splits total " + qk::money(splitSum())));
            return true;
        }
        switch (k.vk) {
            case VK_UP: splitMove(split.row - 1, split.col); return true;
            case VK_DOWN: splitMove(split.row + 1, split.col); return true;
            case VK_PRIOR: splitMove(split.row - 8, split.col); return true;
            case VK_NEXT: splitMove(split.row + 8, split.col); return true;
            case VK_TAB:
            case VK_RETURN: {
                eatChar = true;
                // QuickFill the category
                if (split.col == 0) {
                    std::string c = F().completeCat(S8(split.lines[split.row].cat));
                    if (!c.empty()) split.lines[split.row].cat = U8(c);
                }
                int idx = split.row * 3 + split.col + (k.shift ? -1 : 1);
                idx = std::clamp(idx, 0, (int)split.lines.size() * 3 - 1);
                splitMove(idx / 3, idx % 3);
                return true;
            }
        }
        fieldKey(splitCell(), split.caret, split.fresh, k);
        return true;
    }
    bool splitChar(char32_t c) {
        if (!split.on) return false;
        fieldChar(splitCell(), split.caret, split.fresh, c, split.col == 2 ? 12 : 30);
        return true;
    }

    // ============================================================ write checks
    enum { CK_DATE, CK_PAYEE, CK_AMT, CK_A1, CK_A2, CK_A3, CK_A4, CK_A5, CK_MEMO, CK_CAT, CK_N };
    struct Chk {
        int sel = -1;    // index among the unprinted checks; == count for a new one
        int field = CK_PAYEE;
        int caret = 0;
        bool fresh = true;
        std::u32string f[CK_N];
        std::vector<qk::Split> splits;
        bool dirty = false;
    } chk;
    std::vector<int> unprinted() {
        std::vector<int> v;
        for (int i = 0; i < nTx(); ++i)
            if (AC().tx[i].num == "****") v.push_back(i);
        return v;
    }
    void loadCheck() {
        std::vector<int> u = unprinted();
        chk.sel = std::clamp(chk.sel, 0, (int)u.size());
        int keepField = chk.field;
        chk = Chk{chk.sel};
        chk.field = keepField;
        if (chk.sel < (int)u.size()) {
            const qk::Txn& t = AC().tx[u[chk.sel]];
            chk.f[CK_DATE] = U8(qk::dateStr(t.date));
            chk.f[CK_PAYEE] = U8(t.payee);
            chk.f[CK_AMT] = U8(qk::money(-t.amt, false));
            for (int i = 0; i < 5 && i < (int)t.addr.size(); ++i) chk.f[CK_A1 + i] = U8(t.addr[i]);
            chk.f[CK_MEMO] = U8(t.memo);
            chk.f[CK_CAT] = U8(t.cat);
            chk.splits = t.splits;
        } else chk.f[CK_DATE] = U8(qk::dateStr(todayDate()));
        chk.caret = (int)chk.f[chk.field].size();
        chk.fresh = true;
    }
    void openChecks() {
        menus.clear();
        if (AC().type != qk::AC_BANK) {
            // checks come from a bank account: the first one
            int b = -1;
            for (int a = 0; a < (int)F().acc.size() && b < 0; ++a)
                if (F().acc[a].type == qk::AC_BANK) b = a;
            if (b < 0) {
                error("Checks are written from a bank account - set one up first (Ctrl-A)");
                return;
            }
            switchAccount(b);
        }
        scr = SC_CHECKS;
        chk.sel = (int)unprinted().size();
        chk.field = CK_PAYEE;
        loadCheck();
    }
    bool buildCheck(qk::Txn& t) {
        if (!qk::parseDate(S8(chk.f[CK_DATE]), todayDate(), t.date)) {
            error("Invalid date");
            return false;
        }
        qk::Money m = 0;
        if (!parseMoneyQuiet(chk.f[CK_AMT], m) || m <= 0) {
            error("Enter the amount of the check");
            return false;
        }
        t.amt = -m;
        t.num = "****";
        t.payee = qk::trim(S8(chk.f[CK_PAYEE]));
        t.memo = qk::trim(S8(chk.f[CK_MEMO]));
        t.cat = chk.splits.empty() ? qk::trim(S8(chk.f[CK_CAT])) : "";
        t.splits = chk.splits;
        for (int i = 0; i < 5; ++i)
            if (!qk::trim(S8(chk.f[CK_A1 + i])).empty() || i < 4) t.addr.push_back(S8(chk.f[CK_A1 + i]));
        while (!t.addr.empty() && qk::trim(t.addr.back()).empty()) t.addr.pop_back();
        if (t.payee.empty()) {
            error("Enter the payee");
            return false;
        }
        return true;
    }
    void recordCheck() {
        qk::Txn t;
        if (!buildCheck(t)) return;
        if (!F().catKnown(t.cat)) {
            std::string name = t.cat;
            askKey(U8("Category not found: " + name + ".  A Add to Category List, S Select from list? "), [this, name](char32_t k) {
                if (k == U'A') {
                    F().addCategory(name, false);
                    recordCheck();
                } else if (k == U'S') categoryList();
            });
            return;
        }
        std::vector<int> u = unprinted();
        if (chk.sel < (int)u.size()) F().update(S.acct, u[chk.sel], t);
        else {
            F().add(S.acct, t);
            if (!F().recall(t.payee)) F().memorize(t);
        }
        save();
        chk.sel = (int)unprinted().size();
        chk.field = CK_PAYEE;
        loadCheck();
        say(U("Check recorded"));
    }
    void deleteCheck() {
        std::vector<int> u = unprinted();
        if (chk.sel >= (int)u.size()) {
            loadCheck();
            return;
        }
        askYN(U("OK to Delete Check? (Y/N) "), [this, u](bool y) {
            if (!y) return;
            F().remove(S.acct, u[chk.sel]);
            save();
            loadCheck();
        });
    }
    void drawChecks(Screen& s) {
        drawMenuBar(s);
        const Scheme& K = C();
        int w = std::min(W - 4, 76), x = (W - w) / 2, y = 2, h = 15;
        s.fill(x, y, w, h, U' ', K.check);
        s.box(x, y, w, h, K.check, false);
        std::vector<int> u = unprinted();
        bool editing = pr.type == Prompt::NONE && !form.on && !pick.on && menus.empty() && !split.on;
        auto fld = [&](int f, int fx, int fy, int fw, bool right = false) {
            bool on = editing && chk.field == f;
            bool out = f == CK_CAT;   // below the check
            uint8_t at = on ? K.fld : out ? K.bg : K.check;
            std::u32string v = chk.f[f];
            if (f == CK_CAT && !chk.splits.empty()) v = U"--Splits--";
            if (f == CK_AMT && !on && !v.empty()) {
                qk::Money m;
                if (parseMoneyQuiet(v, m)) v = U8(qk::money(m));
            }
            s.fill(fx, fy, fw, 1, on ? U' ' : U'_', on ? at : out ? K.line : K.checkLine);
            if (right && !on && (int)v.size() < fw) v = std::u32string(fw - v.size(), U' ') + v;
            s.text(fx, fy, v, at, fw);
            if (on) {
                s.curX = fx + std::min(chk.caret, fw - 1);
                s.curY = fy;
                s.curOn = true;
            }
        };
        s.text(x + w - 22, y + 1, "Date", K.check);
        fld(CK_DATE, x + w - 17, y + 1, 10);
        s.text(x + 2, y + 3, "Pay to the", K.check);
        s.text(x + 2, y + 4, "Order of", K.check);
        fld(CK_PAYEE, x + 12, y + 4, w - 32);
        s.text(x + w - 18, y + 4, "$", K.check);
        fld(CK_AMT, x + w - 16, y + 4, 13, true);
        // the amount in words
        qk::Money m;
        std::string words;
        if (parseMoneyQuiet(chk.f[CK_AMT], m) && m > 0) words = qk::checkWords(m);
        std::string line = words + std::string(std::max(0, w - 12 - (int)words.size()), '*');
        s.text(x + 2, y + 6, U8(line.substr(0, w - 12)), K.check);
        s.text(x + w - 9, y + 6, "Dollars", K.check);
        s.text(x + 2, y + 8, "Address", K.check);
        for (int i = 0; i < 5; ++i) fld(CK_A1 + i, x + 12, y + 8 + i, 30);
        s.text(x + 2, y + 13, "Memo", K.check);
        fld(CK_MEMO, x + 12, y + 13, 30);
        s.text(x + 2, y + h, "Category", K.bg);
        fld(CK_CAT, x + 12, y + h, 30);
        std::string where = chk.sel < (int)u.size() ? "Check " + std::to_string(chk.sel + 1) + " of " + std::to_string(u.size()) + " to print"
                                                    : "New check";
        s.text(x + w - (int)where.size(), y + h, U8(where), K.dim);
        int n;
        qk::Money toPrint = F().checksToPrint(S.acct, &n);
        int sy = H - 2;
        s.text(1, sy, U8(AC().name), K.head);
        std::string a = "Checks to Print: $" + qk::money(toPrint);
        s.text((W - (int)a.size()) / 2, sy, U8(a), K.head);
        std::string b = "Ending Balance: $" + qk::money(F().balance(S.acct));
        s.text(W - (int)b.size() - 1, sy, U8(b), K.head);
        keyLine(s, "Esc-Main Menu  Ctrl\u25C4\u2518 Record  PgUp/PgDn Checks  Ctrl-P Print  Ctrl-S Splits");
    }
    void checkKey(const Key& k) {
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            if (chk.dirty) {
                askKey(U("Leave check: R Record it, C Cancel changes, Esc stay? "), [this](char32_t c) {
                    if (c == U'R') recordCheck();
                    if (c == U'C') {
                        chk.dirty = false;
                        scr = SC_MAIN;
                    }
                });
                return;
            }
            scr = SC_MAIN;
            return;
        }
        if ((k.vk == VK_RETURN && k.ctrl) || k.vk == FK(10)) {
            eatChar = true;
            recordCheck();
            return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'P': printChecks(); return;
                case 'D': deleteCheck(); return;
                case 'S': openSplit(); return;
                case 'C': categoryList(); return;
                case 'T': recallList(); return;
                case 'M': memorizeTxn(); return;
                case 'R': openRegister(); return;
                case 'A': selectAccount(); return;
                case 'O': calculator(); return;
            }
            return;
        }
        auto moveCheck = [&](int to) {
            int n = (int)unprinted().size();
            to = std::clamp(to, 0, n);
            if (to == chk.sel) return;
            auto go = [this, to] {
                chk.sel = to;
                loadCheck();
            };
            if (chk.dirty) askKey(U("Leave check: R Record it, C Cancel changes, Esc stay? "), [this, go](char32_t c) {
                if (c == U'R') recordCheck();
                if (c == U'C') go();
            });
            else go();
        };
        switch (k.vk) {
            case VK_PRIOR: moveCheck(chk.sel - 1); return;
            case VK_NEXT: moveCheck(chk.sel + 1); return;
            case VK_UP:
            case VK_DOWN:
            case VK_TAB:
            case VK_RETURN: {
                eatChar = true;
                // QuickFill on leaving the payee of a new check
                if (chk.field == CK_PAYEE) {
                    std::string p = F().completePayee(S8(chk.f[CK_PAYEE]));
                    if (!p.empty()) chk.f[CK_PAYEE] = U8(p);
                    const qk::Memorized* m = F().recall(S8(chk.f[CK_PAYEE]));
                    if (m && chk.f[CK_AMT].empty()) {
                        chk.f[CK_AMT] = U8(qk::money(m->amt < 0 ? -m->amt : m->amt, false));
                        chk.f[CK_MEMO] = U8(m->memo);
                        chk.f[CK_CAT] = U8(m->cat);
                        chk.splits = m->splits;
                    }
                }
                if (chk.field == CK_CAT) {
                    std::string c = F().completeCat(S8(chk.f[CK_CAT]));
                    if (!c.empty()) chk.f[CK_CAT] = U8(c);
                    if (k.vk == VK_RETURN) {
                        recordCheck();
                        return;
                    }
                }
                bool back = k.vk == VK_UP || (k.vk == VK_TAB && k.shift);
                chk.field = (chk.field + (back ? CK_N - 1 : 1)) % CK_N;
                chk.caret = (int)chk.f[chk.field].size();
                chk.fresh = true;
                return;
            }
        }
        if (chk.field == CK_CAT && !chk.splits.empty()) return;
        std::u32string before = chk.f[chk.field];
        fieldKey(chk.f[chk.field], chk.caret, chk.fresh, k);
        if (before != chk.f[chk.field]) chk.dirty = true;
    }
    void checkChar(char32_t c) {
        if (c < 32) return;
        int f = chk.field;
        if (f == CK_DATE && (c == U'+' || c == U'-')) {
            int d;
            if (!qk::parseDate(S8(chk.f[f]), todayDate(), d)) d = todayDate();
            chk.f[f] = U8(qk::dateStr(qk::addDays(d, c == U'+' ? 1 : -1)));
            chk.caret = (int)chk.f[f].size();
            chk.dirty = true;
            return;
        }
        // " in the first address line copies the payee
        if (f == CK_A1 && c == U'"' && (chk.fresh || chk.f[f].empty())) {
            chk.f[f] = chk.f[CK_PAYEE];
            chk.caret = (int)chk.f[f].size();
            chk.fresh = false;
            chk.dirty = true;
            return;
        }
        if (f == CK_CAT && !chk.splits.empty()) return;
        if (f == CK_AMT && !((c >= U'0' && c <= U'9') || c == U'.' || c == U',' || c == U'+' || c == U'-' || c == U'*' || c == U'/'))
            return;
        fieldChar(chk.f[f], chk.caret, chk.fresh, c, f == CK_AMT ? 12 : f == CK_DATE ? 10 : 40);
        chk.dirty = true;
    }
    void printChecks() {
        int n;
        F().checksToPrint(S.acct, &n);
        if (!n) {
            error("There are no checks to print in this account");
            return;
        }
        long long next = 1001;
        for (auto& t : AC().tx)
            if (!t.num.empty() && t.num.find_first_not_of("0123456789") == std::string::npos && t.num.size() < 10)
                next = std::max(next, std::stoll(t.num) + 1);
        ask(U8("Print " + std::to_string(n) + " check" + (n > 1 ? "s" : "") + ". Type the number of the first check: "),
            U8(std::to_string(next)), [this](const std::u32string& v) {
                std::string sv = qk::trim(S8(v));
                if (sv.empty() || sv.find_first_not_of("0123456789") != std::string::npos || sv.size() > 9) {
                    error("Invalid check number");
                    return;
                }
                int first = std::stoi(sv);
                // the checks, as they come out of the printer
                std::string out;
                std::vector<int> u = unprinted();
                for (size_t i = 0; i < u.size(); ++i) {
                    const qk::Txn& t = AC().tx[u[i]];
                    std::string amt = "**" + qk::money(-t.amt);
                    out += padL(std::to_string(first + (int)i), 70) + "\n\n";
                    out += padL(qk::dateStr(t.date, true), 70) + "\n\n";
                    out += "          " + padR(t.payee, 46) + padL(amt, 14) + "\n\n";
                    std::string w = qk::checkWords(-t.amt);
                    out += "    " + w + std::string(std::max(0, 62 - (int)w.size()), '*') + "\n\n";
                    for (auto& a : t.addr) out += "          " + a + "\n";
                    for (size_t k = t.addr.size(); k < 5; ++k) out += "\n";
                    out += "    " + t.memo + "\n";
                    out += "\f\n";
                }
                F().numberChecks(S.acct, first);
                save();
                outputText(U8(out), "checks");
                loadCheck();
            });
    }

    // ============================================================ select account
    void selectAccount() {
        menus.clear();
        auto build = [this]() {
            std::vector<std::string> it;
            it.push_back("<New Account>");
            for (int a = 0; a < (int)F().acc.size(); ++a) {
                const qk::Account& ac = F().acc[a];
                qk::Money b = F().balance(a);
                if (qk::isLiability(ac.type)) b = -b;
                int ck;
                F().checksToPrint(a, &ck);
                it.push_back(padR(ac.name, 16) + padR(qk::typeName(ac.type), 12) + padR(ac.desc, 22) +
                             padL(std::to_string(ac.tx.size()), 5) + padL(qk::money(b), 13) + (ck ? "  *" : ""));
            }
            return it;
        };
        openPick("Select Account to Use", padR("Account", 16) + padR("Type", 12) + padR("Description", 22) + padL("Num", 5) +
                                              padL("Ending Bal", 13) + " Chk",
                 build(), [this](int i) {
                     if (i == 0) {
                         newAccount();
                         return;
                     }
                     leaveTxn([this, i] {
                         switchAccount(i - 1);
                         openRegister();
                     });
                 },
                 "Esc-Cancel  Enter-Select  Ctrl-E Edit  Ctrl-D Delete", S.acct + 1);
        pick.extra = [this](const Key& k, int sel) {
            if (!k.ctrl || sel < 1) return false;
            int a = sel - 1;
            if (k.vk == 'E') {
                pick.on = false;
                qk::Account ac = F().acc[a];
                openForm("Edit Account Information", {{"Name for this account:", U8(ac.name), 15}, {"Description (optional):", U8(ac.desc), 21}},
                         [this, a](std::vector<std::u32string>& v) {
                             std::string n = qk::trim(S8(v[0]));
                             if (n.empty() || n.find_first_of("[]/:") != std::string::npos) {
                                 error("An account name can't be empty or contain [ ] / :");
                                 return false;
                             }
                             int other = F().findAcct(n);
                             if (other >= 0 && other != a) {
                                 error("There is already an account with that name");
                                 return false;
                             }
                             F().renameAccount(a, n);
                             F().acc[a].desc = S8(v[1]);
                             save();
                             selectAccount();
                             return true;
                         });
                return true;
            }
            if (k.vk == 'D') {
                if (F().acc.size() <= 1) {
                    error("The last account can't be deleted");
                    return true;
                }
                pick.on = false;
                std::string n = F().acc[a].name;
                ask(U8("Deleting " + n + " erases its transactions. Type YES to confirm: "), U"", [this, a](const std::u32string& v) {
                    if (qk::upper(S8(v)) != "YES") return;
                    F().deleteAccount(a);
                    S.acct = 0;
                    reg.sel = -1;
                    save();
                    selectAccount();
                });
                return true;
            }
            return false;
        };
    }
    void newAccount() {
        openForm("Set Up New Account",
                 {{"Account Type (1-5):", U"1", 1}, {"Name for this account:", U"", 15}, {"Balance:", U"0.00", 12},
                  {"as of date:", U8(qk::dateStr(todayDate())), 10}, {"Description (optional):", U"", 21}},
                 [this](std::vector<std::u32string>& v) {
                     int type = v[0].empty() ? 0 : (int)v[0][0] - '1';
                     if (type < 0 || type >= qk::AC_COUNT) {
                         error("Account type must be 1 to 5");
                         return false;
                     }
                     std::string n = qk::trim(S8(v[1]));
                     if (n.empty() || n.find_first_of("[]/:") != std::string::npos) {
                         error("Enter a name (no [ ] / or :)");
                         return false;
                     }
                     if (F().findAcct(n) >= 0) {
                         error("There is already an account with that name");
                         return false;
                     }
                     qk::Money bal = 0;
                     if (!qk::trim(S8(v[2])).empty() && !qk::parseMoney(S8(v[2]), bal)) {
                         error("Invalid balance");
                         return false;
                     }
                     int d;
                     if (!qk::parseDate(S8(v[3]), todayDate(), d)) {
                         error("Invalid date");
                         return false;
                     }
                     int a = F().addAccount(n, type, bal, d, S8(v[4]));
                     save();
                     switchAccount(a);
                     openRegister();
                     return true;
                 },
                 {"1. Bank account          4. Other asset", "2. Credit card           5. Other liability", "3. Cash"});
    }

    // ============================================================ files
    void selectFile() {
        ask(U("Select/Set Up File (a .QIF; a new name starts a new file): "), U8(S.F.path), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            if (extOf(p).empty()) p += L".qif";
            save();
            if (fileExists(p)) {
                qk::File f;
                std::string err;
                if (!f.load(wToUtf8(p), err)) {
                    errS(err);
                    return;
                }
                S.F = std::move(f);
            } else {
                S.F.clear();
                S.F.defaultCategories();
                S.F.path = wToUtf8(p);
                S.F.addAccount("Checking", qk::AC_BANK, 0, todayDate());
                save();
            }
            S.acct = 0;
            reg.sel = -1;
            loadEdit();
            say(U("Using file ") + fromW(fileNameOf(p)));
        });
    }
    void backUp() {
        std::wstring def = utf8ToW(S.F.path);
        size_t dot = def.find_last_of(L'.');
        if (dot != std::wstring::npos) def = def.substr(0, dot);
        def += L".BAK";
        ask(U("Back up file to: "), fromW(def), [this](const std::u32string& v) {
            qk::File copy = S.F;
            copy.path = wToUtf8(A.fullPath(toW(v)));
            std::string err;
            if (!copy.save(err)) errS(err);
            else say(U("File backed up successfully"));
        });
    }
    void exportQif() {
        ask(U("Export ") + U8(AC().name) + U(" to QIF file: "), U8(AC().name + ".QIF"), [this](const std::u32string& v) {
            qk::File one;
            one.cats = S.F.cats;
            one.acc.push_back(AC());
            one.path = wToUtf8(A.fullPath(toW(v)));
            std::string err;
            if (!one.save(err)) errS(err);
            else say(U8("Exported " + std::to_string(AC().tx.size()) + " transactions"));
        });
    }
    void importQif() {
        ask(U("Import QIF file into ") + U8(AC().name) + U(": "), U"", [this](const std::u32string& v) {
            qk::File in;
            std::string err;
            if (!in.load(wToUtf8(A.fullPath(toW(v))), err)) {
                errS(err);
                return;
            }
            int n = 0;
            for (auto& c : in.cats) F().addCategory(c.name, c.income, c.tax, c.desc);
            for (auto& a : in.acc)
                for (auto t : a.tx) {
                    if (t.payee == "Opening Balance") continue;
                    std::string other;
                    if (qk::File::isTransfer(t.cat, &other) && F().findAcct(other) < 0) t.cat.clear();
                    F().add(S.acct, t);
                    ++n;
                }
            save();
            reg.sel = -1;
            loadEdit();
            say(U8("Imported " + std::to_string(n) + " transactions"));
        });
    }
    // a .QIF opened from Explorer / the command line becomes the file
    const Document* lastDoc = nullptr;
    std::wstring lastPath;
    void adoptDocument() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastPath) return;
        lastDoc = e.doc.get();
        lastPath = e.doc->path;
        std::wstring ext = extOf(e.doc->path);
        for (auto& c : ext) c = (wchar_t)towlower(c);
        if (ext != L".qif") return;
        qk::File f;
        std::string err;
        if (!f.load(wToUtf8(e.doc->path), err)) {
            errS(err);
            return;
        }
        save();
        S.F = std::move(f);
        if (S.F.acc.empty()) S.F.addAccount("Checking", qk::AC_BANK, 0, todayDate());
        S.acct = 0;
        reg.sel = -1;
        scr = SC_REG;
        loadEdit();
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }

    // ============================================================ printing
    // where a report goes: the printer, a disk file, or a RetroWrite document
    void outputText(const std::u32string& text, const std::string& what) {
        askKey(U8("Print " + what + " to: 1 Printer, 2 Disk (ASCII file), 3 RetroWrite document? "), [this, text](char32_t c) {
            if (c == U'1') {
                Editor* e = A.newDoc();
                e->insertText(text);
                e->doc->dirty = false;
                std::wstring err;
                if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
                A.closeDoc(A.curEd);
            } else if (c == U'2') {
                ask(U("Print to file: "), U"QREPORT.PRN", [this, text](const std::u32string& v) {
                    std::wstring p = A.fullPath(toW(v));
                    FILE* f = _wfopen(p.c_str(), L"wb");
                    if (!f) {
                        error("Can't write the file");
                        return;
                    }
                    std::string s;
                    for (char32_t ch : text) {
                        if (ch == U'\n') s += "\r\n";
                        else s += toUtf8(std::u32string(1, ch));
                    }
                    std::fwrite(s.data(), 1, s.size(), f);
                    std::fclose(f);
                    say(U("Printed to ") + fromW(fileNameOf(p)));
                });
            } else if (c == U'3') {
                Editor* e = A.newDoc();
                e->insertText(text);
                e->docHome(false);
                e->doc->dirty = true;
                say(U("Sent to a new RetroWrite document - a word processor look shows it"));
            }
        });
    }
    void printRegister() {
        std::string o = "Register: " + AC().name + "   " + qk::dateStr(todayDate()) + "\n\n";
        o += "  Date    Num    Payee / Memo / Category              Payment C  Deposit   Balance\n";
        o += std::string(84, '-') + "\n";
        qk::Money run = 0;
        for (auto& t : AC().tx) {
            run += t.amt;
            o += padR(qk::dateStr(t.date), 9) + padR(t.num, 6) + " " + padR(t.payee, 34) + padL(t.amt < 0 ? qk::money(-t.amt) : "", 10) +
                 " " + std::string(1, t.clr) + padL(t.amt > 0 ? qk::money(t.amt) : "", 10) +
                 padL(qk::money(liab() ? -run : run), 11) + "\n";
            std::string cat = t.isSplit() ? "--Splits--" : t.cat;
            o += std::string(16, ' ') + padR(t.memo, 16) + " " + cat + "\n";
            for (auto& s : t.splits) o += std::string(20, ' ') + padR(s.cat, 18) + padR(s.memo, 16) + padL(qk::money(s.amt), 10) + "\n";
        }
        outputText(U8(o), "register");
    }

    // ============================================================ reports
    static const char* reportName(int r) {
        static const char* n[] = {"Cash Flow", "Itemized Categories", "Tax Summary", "Net Worth", "Missing Checks", "Transaction"};
        return n[r];
    }
    qk::Report rep;
    int repTop = 0, repLeft = 0, repKind = 0;
    void reportAsk(int kind) {
        menus.clear();
        int t = todayDate();
        int from = qk::ymd(qk::yearOf(t), 1, 1);
        bool nw = kind == qk::RP_NETWORTH;
        bool one = kind == qk::RP_MISSING || kind == qk::RP_TRANSACTION;
        std::vector<FormField> f = {{"Report title (optional):", U"", 30}};
        if (nw) f.push_back({"Report balance on date:", U8(qk::dateStr(t)), 10});
        else {
            f.push_back({"Restrict to transactions from:", U8(qk::dateStr(from)), 10});
            f.push_back({"through:", U8(qk::dateStr(t)), 10});
        }
        f.push_back({"Accounts (C current, A all):", one ? U"C" : U"A", 1});
        openForm(std::string(reportName(kind)) + " Report", f, [this, kind, nw](std::vector<std::u32string>& v) {
            int from = 0, to;
            if (nw) {
                if (!qk::parseDate(S8(v[1]), todayDate(), to)) {
                    error("Invalid date");
                    return false;
                }
            } else if (!qk::parseDate(S8(v[1]), todayDate(), from) || !qk::parseDate(S8(v[2]), todayDate(), to)) {
                error("Invalid date");
                return false;
            }
            bool all = upc(v.back().empty() ? U'A' : v.back()[0]) != U'C';
            std::wstring fp = utf8ToW(S.F.path);
            std::string fname = wToUtf8(fileNameOf(fp));
            size_t dot = fname.find('.');
            if (dot != std::string::npos) fname.resize(dot);
            rep = F().report(kind, from, to, all ? -1 : S.acct, todayDate(), qk::upper(fname));
            std::string title = qk::trim(S8(v[0]));
            if (!title.empty() && !rep.lines.empty()) {
                rep.lines[0] = std::string(std::max(0, (78 - (int)title.size()) / 2), ' ') + qk::upper(title);
                rep.title = title;
            }
            repTop = repLeft = 0;
            repKind = kind;
            reportFrom = scr == SC_REPORT ? reportFrom : scr;
            scr = SC_REPORT;
            return true;
        });
    }
    int reportFrom = SC_MAIN;
    void drawReport(Screen& s) {
        titleBar(s, "Quicken 4 - " + rep.title);
        int rows = H - 3;
        int maxTop = std::max(0, (int)rep.lines.size() - rows);
        repTop = std::clamp(repTop, 0, maxTop);
        for (int r = 0; r < rows && repTop + r < (int)rep.lines.size(); ++r) {
            const std::string& l = rep.lines[repTop + r];
            std::string v = repLeft < (int)l.size() ? l.substr(repLeft) : "";
            uint8_t at = C().bg;
            if (repTop + r < 2) at = C().head;
            else if (l.find("TOTAL") != std::string::npos || l.find("Total") != std::string::npos) at = C().head;
            else if (l.find("***") != std::string::npos) at = C().head;
            s.text(1, 1 + r, U8(v), at, W - 2);
        }
        keyLine(s, "Esc-Leave report  \u2191\u2193 PgUp PgDn \u2190\u2192 scroll  Ctrl-P Print  F7-Settings");
    }
    void reportKey(const Key& k) {
        int rows = H - 3;
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; scr = reportFrom == SC_REPORT ? SC_MAIN : reportFrom; return;
            case VK_UP: --repTop; return;
            case VK_DOWN: ++repTop; return;
            case VK_PRIOR: repTop -= rows; return;
            case VK_NEXT: repTop += rows; return;
            case VK_HOME: repTop = 0; repLeft = 0; return;
            case VK_END: repTop = (int)rep.lines.size(); return;
            case VK_LEFT: repLeft = std::max(0, repLeft - 8); return;
            case VK_RIGHT: repLeft = std::min(60, repLeft + 8); return;
            case FK(7): reportAsk(repKind); return;
        }
        if (k.ctrl && k.vk == 'P') {
            std::string o;
            for (auto& l : rep.lines) o += l + "\n";
            outputText(U8(o), "report");
        }
    }

    // ============================================================ reconcile
    struct Recon {
        qk::Money opening = 0, ending = 0;
        int date = 0;
        int sel = 0, top = 0;
        std::vector<int> items;   // ids of the uncleared transactions
    } rc;
    void reconcileAsk() {
        menus.clear();
        if (AC().type != qk::AC_BANK && AC().type != qk::AC_CCARD) {
            error("Reconcile works with bank and credit card accounts");
            return;
        }
        qk::Money open = F().cleared(S.acct, true);
        if (liab()) open = -open;
        openForm("Reconcile Register with Bank Statement",
                 {{"Bank Statement Opening Balance:", U8(qk::money(open, false)), 12},
                  {"Bank Statement Ending Balance:", U"", 12},
                  {"Statement Date:", U8(qk::dateStr(todayDate())), 10},
                  {"Service Charge:", U"", 10},
                  {"Category (optional):", U"Bank Chrg", 15},
                  {"Interest Earned:", U"", 10},
                  {"Category (optional) ", U"Int Inc", 15}},
                 [this](std::vector<std::u32string>& v) {
                     qk::Money o, e, sc = 0, ie = 0;
                     int d;
                     if (!parseMoneyQuiet(v[0], o) && !v[0].empty()) {
                         error("Invalid opening balance");
                         return false;
                     }
                     if (!parseMoneyQuiet(v[1], e)) {
                         error("Enter the ending balance from your statement");
                         return false;
                     }
                     if (!qk::parseDate(S8(v[2]), todayDate(), d)) {
                         error("Invalid date");
                         return false;
                     }
                     parseMoneyQuiet(v[3], sc);
                     parseMoneyQuiet(v[5], ie);
                     auto addCharge = [&](qk::Money m, const std::u32string& cat, const char* payee) {
                         if (!m) return;
                         qk::Txn t;
                         t.date = d;
                         t.payee = payee;
                         t.cat = qk::trim(S8(cat));
                         if (!t.cat.empty() && !F().catKnown(t.cat)) F().addCategory(t.cat, m > 0);
                         t.amt = m;
                         t.clr = '*';
                         F().add(S.acct, t);
                     };
                     addCharge(-sc, v[4], "Service Charge");
                     addCharge(ie, v[6], "Interest Earned");
                     save();
                     rc = Recon{};
                     rc.opening = liab() ? -o : o;
                     rc.ending = liab() ? -e : e;
                     rc.date = d;
                     for (auto& t : AC().tx)
                         if (t.clr != 'X') rc.items.push_back(t.id);
                     scr = SC_RECON;
                     return true;
                 });
    }
    qk::Money markedSum(int* nDeb, int* nCred, qk::Money* deb, qk::Money* cred) {
        qk::Money s = 0;
        *nDeb = *nCred = 0;
        *deb = *cred = 0;
        for (auto& t : AC().tx)
            if (t.clr == '*') {
                s += t.amt;
                if (t.amt < 0) {
                    ++*nDeb;
                    *deb += t.amt;
                } else {
                    ++*nCred;
                    *cred += t.amt;
                }
            }
        return s;
    }
    void drawRecon(Screen& s) {
        titleBar(s, "Quicken 4 - Reconcile " + AC().name);
        const Scheme& K = C();
        int listH = H - 11;
        s.text(1, 1, "NUM    C    AMOUNT   DATE      PAYEE                     MEMO", K.head);
        s.fill(0, 2, W, 1, 0x2500, K.line);
        int n = (int)rc.items.size();
        rc.sel = std::clamp(rc.sel, 0, std::max(0, n - 1));
        if (rc.sel < rc.top) rc.top = rc.sel;
        if (rc.sel >= rc.top + listH) rc.top = rc.sel - listH + 1;
        for (int r = 0; r < listH && rc.top + r < n; ++r) {
            int i = F().indexOf(S.acct, rc.items[rc.top + r]);
            if (i < 0) continue;
            const qk::Txn& t = AC().tx[i];
            bool on = rc.top + r == rc.sel;
            uint8_t at = on ? K.cur : K.bg;
            if (on) s.fill(0, 3 + r, W, 1, U' ', at);
            std::string ln = padR(t.num, 6) + " " + std::string(1, t.clr) + " " + padL(qk::money(liab() ? -t.amt : t.amt), 10) +
                             "  " + padR(qk::dateStr(t.date), 9) + " " + padR(t.payee, 25) + " " + padR(t.memo, 16);
            s.text(1, 3 + r, U8(ln), at, W - 2);
        }
        if (!n) s.text(3, 4, "There are no uncleared transactions.", K.dim);
        // the summary
        int y = H - 8;
        s.fill(0, y - 1, W, 1, 0x2500, K.line);
        s.text((W - 24) / 2, y - 1, " RECONCILIATION SUMMARY ", K.head);
        int nd, nc;
        qk::Money deb, cred;
        qk::Money marked = markedSum(&nd, &nc, &deb, &cred);
        qk::Money clearedBal = rc.opening + marked;
        qk::Money diff = clearedBal - rc.ending;
        auto sh = [&](qk::Money m) { return qk::money(liab() ? -m : m); };
        s.text(2, y, "BANK STATEMENT -- CLEARED TRANSACTIONS:", K.bg);
        s.text(2, y + 1, U8("  Previous Balance:" + padL(sh(rc.opening), 22)), K.bg);
        s.text(2, y + 2, U8("  Checks, Debits:  " + padL(std::to_string(nd) + " Items", 9) + padL(sh(deb), 13)), K.bg);
        s.text(2, y + 3, U8("  Deposits, Credits:" + padL(std::to_string(nc) + " Items", 8) + padL(sh(cred), 13)), K.bg);
        s.text(2, y + 4, U8("  Ending Balance:  " + padL(sh(clearedBal), 22)), K.bg);
        int x2 = std::max(48, W - 32);
        s.text(x2, y, "YOUR RECORDS --", K.bg);
        s.text(x2, y + 1, U8("Cleared (X,*) Balance " + padL(sh(clearedBal), 10)), K.bg);
        s.text(x2, y + 2, U8("Bank Ending Balance   " + padL(sh(rc.ending), 10)), K.bg);
        s.text(x2, y + 3, U8("Difference            " + padL(sh(diff), 10)), diff ? K.head : K.bg);
        keyLine(s, "Esc-Leave  Space/Enter-Mark cleared  Ctrl-Enter or F10-Done  \u2191\u2193 PgUp PgDn");
    }
    void reconKey(const Key& k) {
        int n = (int)rc.items.size(), page = std::max(1, H - 11);
        auto toggle = [&]() {
            if (!n) return;
            int i = F().indexOf(S.acct, rc.items[rc.sel]);
            if (i < 0) return;
            char& c = AC().tx[i].clr;
            c = c == '*' ? ' ' : '*';
            F().dirty = true;
            if (rc.sel < n - 1) ++rc.sel;
        };
        if ((k.vk == VK_RETURN && k.ctrl) || k.vk == FK(10)) {
            eatChar = true;
            finishRecon();
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                save();
                scr = SC_REG;
                loadEdit();
                say(U("Reconciliation not complete - marked transactions stay marked (*)"));
                return;
            case VK_UP: if (rc.sel > 0) --rc.sel; return;
            case VK_DOWN: if (rc.sel < n - 1) ++rc.sel; return;
            case VK_PRIOR: rc.sel = std::max(0, rc.sel - page); return;
            case VK_NEXT: rc.sel = std::min(std::max(0, n - 1), rc.sel + page); return;
            case VK_HOME: rc.sel = 0; return;
            case VK_END: rc.sel = std::max(0, n - 1); return;
            case VK_RETURN:
            case VK_SPACE: eatChar = true; toggle(); return;
        }
    }
    void finishRecon() {
        int nd, nc;
        qk::Money deb, cred;
        qk::Money diff = rc.opening + markedSum(&nd, &nc, &deb, &cred) - rc.ending;
        auto done = [this](qk::Money adjust) {
            F().finishReconcile(S.acct, adjust, rc.date);
            save();
            scr = SC_REG;
            reg.sel = -1;
            loadEdit();
            say(U("Reconciliation complete. Congratulations - your account balances!"));
        };
        if (diff == 0) {
            done(0);
            return;
        }
        askKey(U8("Difference of " + qk::money(liab() ? -diff : diff) + ".  A Adjust the balance, C Continue reconciling? "),
               [this, diff, done](char32_t c) {
                   if (c == U'A') done(-diff);
               });
    }

    // ============================================================ help
    void drawHelp(Screen& s) {
        titleBar(s, "Quicken 4 - Help");
        static const char* reg[] = {
            "THE REGISTER",
            "",
            "  Tab / Enter      next field (Enter in Category records)     Shift-Tab previous",
            "  Ctrl-Enter, F10  record the transaction",
            "  Up, Down, PgUp, PgDn, Ctrl-Home, Ctrl-End   other transactions",
            "  + / -            next/previous day in Date; next check number in Num",
            "  * or Space       mark cleared in the C column",
            "  Ctrl-S  Splits             Ctrl-C  Category and Transfer list",
            "  Ctrl-M  Memorize           Ctrl-T  Recall a memorized transaction",
            "  Ctrl-D  Delete             Ctrl-V  Void",
            "  Ctrl-F  Find               Ctrl-N / Ctrl-B  repeat find forward / back",
            "  Ctrl-G  Go to date         Ctrl-X  Go to the other side of a transfer",
            "  Ctrl-A  Select account     Ctrl-W  Write checks     Ctrl-O  Calculator",
            "  Alt+P, E, S, R, A          pull down the menus",
            "",
            "QUICKFILL: start typing a payee or category and Quicken finishes it; leave the",
            "payee field and a memorized payee fills in the memo, category and amount.",
            "",
            "TRANSFERS: put an account name in brackets in the category - [Savings] - and the",
            "other side of the transaction appears in that register.",
            "",
            "CATEGORIES: Auto:Fuel is the Fuel subcategory of Auto; Dining/Business adds a class.",
            "",
            "WRITE CHECKS: \" in the first address line copies the payee; Ctrl-P prints",
            "the checks waiting to be printed and numbers them in the register.",
            "",
            "Press any key to return.",
        };
        for (int i = 0; i < (int)(sizeof reg / sizeof *reg) && 2 + i < H - 1; ++i)
            s.text(2, 2 + i, reg[i], i == 0 ? C().head : C().bg, W - 4);
        keyLine(s, "Press any key to return");
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        if (promptKey(k)) return;
        if (!msg.empty()) {
            msg.clear();
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                return;
            }
        }
        if (scr == SC_HELP) {
            eatChar = true;
            scr = helpFrom;
            return;
        }
        if (k.vk == FK(1)) {
            helpFrom = scr;
            scr = SC_HELP;
            return;
        }
        if (formKey(k)) return;
        if (pickKey(k)) return;
        if (menuKey(k)) return;
        if (splitKey(k)) return;
        if (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z' && (scr == SC_REG || scr == SC_CHECKS)) {
            eatChar = true;
            altMenu(k.vk);
            return;
        }
        // the main-menu shortcuts work everywhere
        if (k.ctrl && !k.alt && scr == SC_MAIN) {
            if (k.vk == 'R') { openRegister(); return; }
            if (k.vk == 'W') { openChecks(); return; }
            if (k.vk == 'A') { selectAccount(); return; }
        }
        switch (scr) {
            case SC_MAIN: mainKey(k); return;
            case SC_REG: regKey(k); return;
            case SC_CHECKS: checkKey(k); return;
            case SC_REPORT: reportKey(k); return;
            case SC_RECON: reconKey(k); return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        if (formChar(c)) return;
        if (pickChar(c)) return;
        if (menuChar(c)) return;
        if (splitChar(c)) return;
        switch (scr) {
            case SC_MAIN: mainChar(c); return;
            case SC_REG: regChar(c); return;
            case SC_CHECKS: checkChar(c); return;
            case SC_RECON: if (c == U' ') return; return;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (pr.type != Prompt::NONE || form.on || pick.on || split.on) return;
        if (!menus.empty()) return;
        if (scr == SC_MAIN) {
            const auto& it = mainItems();
            int w = 40, h = (int)it.size() + 4, mx = (W - w) / 2, my = std::max(3, (H - h) / 2 - 2);
            int i = y - my - 2;
            if (x >= mx && x < mx + w && i >= 0 && i < (int)it.size()) {
                mainSel = i;
                if (ev == ME_DBL) mainAct(i);
            }
        } else if (scr == SC_REG) {
            if (y == 0) {
                for (int i = 0; i < 5; ++i)
                    if (x >= pullX(i) && x < pullX(i) + (int)std::strlen(pullName(i))) openPull(i);
                return;
            }
            int r = (y - 3) / 2;
            if (y >= 3 && r < regRows()) moveSel(reg.top + r);
        }
    }
    void onWheel(int lines) override {
        if (scr == SC_REG && !form.on && !pick.on && menus.empty() && !split.on && pr.type == Prompt::NONE)
            moveSel(reg.sel + (lines > 0 ? -1 : 1));
        else if (scr == SC_REPORT) repTop -= lines * 3;
    }
};

}  // namespace

Theme* makeQuickenTheme(App& a) { return new QuickenTheme(a); }
