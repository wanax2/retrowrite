// menulook.h - the shared base of the simpler full-screen editor looks (QModem, QModemPro,
// PC-Talk III, ProComm, the MS-DOS Editor, PFS:Write): an editor with Alt-key commands listed
// in a command box, pop-up prompt boxes, a directory box, spelling, thesaurus, options, and
// optionally a pull-down menu bar with a framed window. Each look supplies a Brand (its key
// table, titles, menus) and draws its own chrome and status line.
#pragma once
#include <windows.h>
#include <cstring>
#include <ctime>
#include "look.h"

namespace menulook {
using namespace look;


enum Cmd {
    C_NONE = 0, C_HELP, C_OPEN, C_DIR, C_SAVE, C_SAVEAS, C_NEW, C_CLOSE, C_NEXTFILE, C_FILES,
    C_FIND, C_AGAIN, C_REPLACE, C_GOTO, C_PRINT, C_SPELL, C_THES, C_WORDS, C_SHELL, C_INFO,
    C_OPTIONS, C_UNDO, C_REDO, C_MARK, C_CUT, C_COPY, C_PASTE, C_DELLINE, C_SELALL, C_EXIT,
    C_STATUSFMT, C_INSERTFILE, C_WRAP, C_INDENT, C_COLORS, C_TABS, C_MENU,
    C_TERMINAL,  // the communications looks: back to the terminal screen
};

// colours
struct Pal {
    uint8_t text, bold, under, sel;
    uint8_t status, statusHi, statusSep;      // QModem 4.5 status line
    uint8_t box, boxTitle, boxHi, boxKey, boxDim, input, shadowOn;
    uint8_t desk, menu, menuHot, menuSel, menuSelHot, menuDis;  // QModemPro
    uint8_t frame, frameAct, title, scroll, bar, barKey;
    bool dbl;
};

inline const char* kSchemes[] = {"QModem", "Blue", "Monochrome"};

inline Pal palette(int scheme, int kind) {
    bool pro = kind == 1;
    Pal p{};
    switch (scheme) {
        case 1:  // white on blue
            p.text = AT(WHITE, BLUE); p.bold = AT(YELLOW, BLUE); p.under = AT(LIGHTCYAN, BLUE); p.sel = AT(BLUE, LIGHTGRAY);
            break;
        case 2:  // monochrome
            p.text = AT(LIGHTGRAY, BLACK); p.bold = AT(WHITE, BLACK); p.under = AT(LIGHTGRAY, BLACK); p.sel = AT(BLACK, LIGHTGRAY);
            break;
        default:
            if (pro) { p.text = AT(WHITE, BLUE); p.bold = AT(YELLOW, BLUE); p.under = AT(LIGHTCYAN, BLUE); p.sel = AT(BLACK, CYAN); }
            else { p.text = AT(LIGHTGRAY, BLACK); p.bold = AT(WHITE, BLACK); p.under = AT(LIGHTCYAN, BLACK); p.sel = AT(BLACK, LIGHTGRAY); }
            break;
    }
    bool mono = scheme == 2;
    p.status = mono ? AT(BLACK, LIGHTGRAY) : AT(BLACK, CYAN);
    p.statusHi = mono ? AT(WHITE, LIGHTGRAY) : AT(WHITE, CYAN);
    p.statusSep = mono ? AT(BLACK, LIGHTGRAY) : AT(BLUE, CYAN);
    p.box = mono ? AT(LIGHTGRAY, BLACK) : AT(WHITE, BLUE);
    p.boxTitle = mono ? AT(WHITE, BLACK) : AT(YELLOW, BLUE);
    p.boxHi = mono ? AT(BLACK, LIGHTGRAY) : AT(BLACK, CYAN);
    p.boxKey = mono ? AT(WHITE, BLACK) : AT(LIGHTCYAN, BLUE);
    p.boxDim = mono ? AT(DARKGRAY, BLACK) : AT(LIGHTGRAY, BLUE);
    p.input = mono ? AT(BLACK, LIGHTGRAY) : AT(BLACK, CYAN);
    p.shadowOn = !mono;
    p.desk = mono ? AT(DARKGRAY, BLACK) : AT(CYAN, BLUE);
    p.menu = mono ? AT(BLACK, LIGHTGRAY) : AT(BLACK, CYAN);
    p.menuHot = mono ? AT(WHITE, LIGHTGRAY) : AT(YELLOW, CYAN);
    p.menuSel = mono ? AT(LIGHTGRAY, BLACK) : AT(WHITE, BLACK);
    p.menuSelHot = mono ? AT(WHITE, BLACK) : AT(YELLOW, BLACK);
    p.menuDis = mono ? AT(DARKGRAY, LIGHTGRAY) : AT(DARKGRAY, CYAN);
    p.frame = (uint8_t)((p.text & 0xF0) | (mono ? LIGHTGRAY : LIGHTCYAN));
    p.frameAct = (uint8_t)((p.text & 0xF0) | WHITE);
    p.title = (uint8_t)((p.text & 0xF0) | (mono ? WHITE : YELLOW));
    p.scroll = mono ? AT(LIGHTGRAY, BLACK) : AT(BLUE, CYAN);
    p.bar = mono ? AT(BLACK, LIGHTGRAY) : AT(BLACK, CYAN);
    p.barKey = mono ? AT(WHITE, LIGHTGRAY) : AT(RED, CYAN);
    p.dbl = true;
    if (kind == 2 || kind == 5 || kind == 13) {  // PC-Talk, PFS:Write, Volkswriter: plain, monochrome-friendly
        p.box = AT(LIGHTGRAY, BLACK);
        p.boxTitle = AT(WHITE, BLACK);
        p.boxKey = AT(WHITE, BLACK);
        p.boxDim = AT(LIGHTGRAY, BLACK);
        p.boxHi = AT(BLACK, LIGHTGRAY);
        p.input = AT(BLACK, LIGHTGRAY);
        p.status = AT(BLACK, LIGHTGRAY);
        p.statusHi = AT(BLACK, LIGHTGRAY);
        p.statusSep = AT(BLACK, LIGHTGRAY);
        p.shadowOn = false;
        p.dbl = false;
    } else if (kind == 4 || kind == 7 || kind == 9 || kind == 10 || kind == 12 || kind == 15 || kind == 16 || kind == 17) {  // MS-DOS Editor, PC Tools Notepads, QBasic, Professional Write: blue window, grey menus and dialogs
        if (scheme == 0) {
            p.text = AT(LIGHTGRAY, BLUE);
            p.bold = AT(WHITE, BLUE);
            p.under = AT(LIGHTCYAN, BLUE);
            p.sel = AT(BLUE, LIGHTGRAY);
        }
        if (!mono) {
            p.menu = AT(BLACK, LIGHTGRAY);
            p.menuHot = AT(WHITE, LIGHTGRAY);
            p.menuSel = AT(LIGHTGRAY, BLACK);
            p.menuSelHot = AT(WHITE, BLACK);
            p.menuDis = AT(DARKGRAY, LIGHTGRAY);
            p.box = AT(BLACK, LIGHTGRAY);
            p.boxTitle = AT(BLACK, LIGHTGRAY);
            p.boxKey = AT(WHITE, LIGHTGRAY);
            p.boxDim = AT(DARKGRAY, LIGHTGRAY);
            p.boxHi = AT(LIGHTGRAY, BLACK);
            p.input = AT(BLACK, CYAN);
            p.bar = AT(BLACK, CYAN);
            p.barKey = AT(BLACK, CYAN);
            p.scroll = AT(BLACK, LIGHTGRAY);
        }
        p.frame = p.frameAct = (uint8_t)((p.text & 0xF0) | LIGHTGRAY);
        p.title = (uint8_t)(((p.text & 0x0F) << 4) | ((p.text >> 4) & 0x0F));  // reversed
        p.dbl = false;
    } else if (kind == 14 && !mono) {  // Leading Edge: white on blue, a cyan status line, the key template reversed
        if (scheme == 0) {
            p.text = AT(WHITE, BLUE);
            p.bold = AT(YELLOW, BLUE);
            p.under = AT(LIGHTCYAN, BLUE);
            p.sel = AT(BLUE, LIGHTGRAY);
        }
        p.status = AT(BLACK, CYAN);
        p.box = AT(BLACK, CYAN);
        p.boxTitle = AT(WHITE, CYAN);
        p.boxKey = AT(YELLOW, CYAN);
        p.boxDim = AT(BLUE, CYAN);
        p.boxHi = AT(WHITE, BLUE);
        p.input = AT(WHITE, BLUE);
    } else if (kind == 11 && !mono) {  // Telemate: grey menu bar and status line, cyan dialogs, the editor in blue
        if (scheme == 0) {
            p.text = AT(WHITE, BLUE);
            p.bold = AT(YELLOW, BLUE);
            p.under = AT(LIGHTCYAN, BLUE);
            p.sel = AT(BLUE, LIGHTGRAY);
        }
        p.menu = AT(BLACK, LIGHTGRAY);
        p.menuHot = AT(RED, LIGHTGRAY);
        p.menuSel = AT(WHITE, BLACK);
        p.menuSelHot = AT(LIGHTRED, BLACK);
        p.menuDis = AT(DARKGRAY, LIGHTGRAY);
        p.box = AT(BLACK, CYAN);
        p.boxTitle = AT(WHITE, CYAN);
        p.boxKey = AT(YELLOW, CYAN);
        p.boxDim = AT(BLUE, CYAN);
        p.boxHi = AT(WHITE, BLUE);
        p.input = AT(WHITE, BLUE);
        p.status = p.bar = AT(BLACK, LIGHTGRAY);
        p.statusHi = p.barKey = AT(RED, LIGHTGRAY);
        p.statusSep = AT(DARKGRAY, LIGHTGRAY);
        p.frame = AT(LIGHTCYAN, BLUE);
        p.frameAct = AT(WHITE, BLUE);
        p.title = AT(YELLOW, BLUE);
        p.scroll = AT(CYAN, BLUE);
    } else if (kind == 6 && !mono) {  // Telix: grey dialogs, a grey status line, white on black terminal
        if (scheme == 0) {
            p.text = AT(LIGHTGRAY, BLACK);
            p.bold = AT(WHITE, BLACK);
            p.under = AT(LIGHTCYAN, BLACK);
            p.sel = AT(BLACK, LIGHTGRAY);
        }
        p.box = AT(BLACK, LIGHTGRAY);
        p.boxTitle = AT(BLUE, LIGHTGRAY);
        p.boxKey = AT(RED, LIGHTGRAY);
        p.boxDim = AT(DARKGRAY, LIGHTGRAY);
        p.boxHi = AT(WHITE, BLUE);
        p.input = AT(WHITE, BLUE);
        p.status = AT(BLACK, LIGHTGRAY);
        p.statusHi = AT(BLUE, LIGHTGRAY);
        p.statusSep = AT(DARKGRAY, LIGHTGRAY);
    } else if ((kind == 3 || kind == 8) && !mono) {  // ProComm, ProComm Plus: blue boxes and a blue status line
        p.box = AT(WHITE, BLUE);
        p.boxTitle = AT(YELLOW, BLUE);
        p.boxKey = AT(LIGHTGREEN, BLUE);
        p.boxDim = AT(LIGHTCYAN, BLUE);
        p.boxHi = AT(BLUE, LIGHTGRAY);
        p.input = AT(BLACK, LIGHTGRAY);
        p.status = AT(WHITE, BLUE);
        p.statusHi = AT(YELLOW, BLUE);
        p.statusSep = AT(LIGHTCYAN, BLUE);
    }
    return p;
}

// one line of the Alt-Z command summary
struct HelpItem {
    const char* key;   // "Alt-V"
    const char* text;  // "View/edit a file"
    int cmd;
    int vk;            // the letter that runs it from the box (0 = none)
};

struct MItem {
    const char* label;  // "~S~ave"
    const char* key;    // "F2"
    int cmd;
};
struct MMenu {
    const char* label;
    std::vector<MItem> items;  // label nullptr = separator
};

enum Kind { K_QMODEM = 0, K_QMPRO, K_PCTALK, K_PROCOMM, K_DOSEDIT, K_PFS, K_TELIX, K_PCTOOLS, K_PCPLUS, K_QBASIC, K_NE, K_TELEMATE,
           K_PROWRITE, K_VOLKS, K_LEADING, K_MULTIEDIT, K_WORD55, K_SPRINT, K_WS2000 };
struct Brand {
    int kind;
    const char* opt;         // per-look option prefix
    const HelpItem* help;
    int nHelp;
    const char *helpTitle, *boxTitle, *welcome, *about1, *about2, *aboutTitle;
    const std::vector<MMenu>* menus;  // nullptr: no menu bar
};

enum Modal { MD_NONE, MD_HELP, MD_DIR, MD_OPTIONS, MD_SPELL, MD_INFO, MD_FILES, MD_THES, MD_MENU };

inline std::u32string pad(std::u32string s, int w) {
    if ((int)s.size() > w) s.resize(std::max(0, w));
    while ((int)s.size() < w) s += U' ';
    return s;
}
inline std::u32string rpad(std::u32string s, int w) {
    while ((int)s.size() < w) s = U" " + s;
    return s;
}

inline std::u32string sizeText(unsigned long long n) { return itou((long long)n); }

class MenuLook : public LookBase {
public:
    const std::vector<MMenu>& menus() const { return *B->menus; }
    MenuLook(App& a, const Brand& b) : LookBase(a), pro(b.menus != nullptr), kind(b.kind), B(&b) {
        loadOpts();
        msg = U(B->welcome);
    }

    bool requestClose() override {
        pr = Prompt{};
        modal = MD_NONE;
        exitCheck();
        return false;
    }

    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        P = palette(scheme, kind);
        s.curOn = false;
        Editor& e = E();
        textRect(tx, ty, tw, th);
        bool code = isCodeFile(e) && extOf(e.doc->path) != L".txt" && extOf(e.doc->path) != L".md";
        setLayout(e, wrap && !code, std::max(10, tw - 1), tabs, 0, false);
        e.autoIndent = autoIndent;
        drawChrome(s);
        TextStyle st;
        st.text = P.text;
        st.bold = P.bold;
        st.under = P.under;
        st.ital = P.under;
        st.boldUnder = P.bold;
        st.sel = P.sel;
        st.realUnder = true;
        st.hardPage = 0x2500;
        st.pageAttr = (uint8_t)((P.text & 0xF0) | DARKGRAY);
        st.blockCursor = e.overwrite;
        bool cursor = modal == MD_NONE && pr.type == Prompt::NONE;
        drawText(s, e, tx, ty, tw, th, st, cursor);
        drawFrameExtras(s);
        drawStatus(s);
        switch (modal) {
            case MD_HELP: drawHelp(s); break;
            case MD_DIR: drawDir(s); break;
            case MD_OPTIONS: drawOptions(s); break;
            case MD_SPELL: drawSpell(s); break;
            case MD_INFO: drawInfo(s); break;
            case MD_FILES: drawFiles(s); break;
            case MD_THES: drawThes(s); break;
            case MD_MENU: drawMenu(s); break;
            default: break;
        }
        if (pr.type != Prompt::NONE) drawPromptBox(s);
    }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (modal != MD_NONE) {
            modalKey(k);
            return;
        }
        if (promptKey(k)) return;
        msg.clear();
        Editor& e = E();
        if (foundHit) {
            foundHit = false;
            e.selOn = false;
        }
        // Alt commands (QModem's command set; Alt-Z lists them)
        if (k.alt && !k.ctrl) {
            eatChar = true;
            if (k.vk == VK_BACK) {
                e.undo();
                return;
            }
            if (altLetter(k.vk)) return;
            for (int i = 0; i < B->nHelp; ++i)
                if (B->help[i].vk && B->help[i].vk == k.vk) {
                    run(B->help[i].cmd);
                    return;
                }
            if (k.vk == 'Z') {
                run(C_HELP);
                return;
            }
            if (k.vk == 'D' || k.vk == 'H') {
                say(U("This look is an editor: there is no modem connection (Alt-Z lists the commands)."));
                return;
            }
            if (pro && k.vk == FK(4)) run(C_EXIT);
            return;
        }
        if (k.ctrl && !k.alt) {
            ctrlKey(k);
            return;
        }
        if (k.alt) return;
        plainKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (modal == MD_MENU) {
            menuChar(c);
            return;
        }
        if (modal != MD_NONE) {
            modalChar(c);
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        Editor& e = E();
        if (e.selSticky) e.endSel();
        e.typeChar(c);
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (pr.type != Prompt::NONE) return;
        if (modal == MD_MENU) {
            menuMouse(x, y, ev);
            return;
        }
        if (modal == MD_HELP && ev == ME_DOWN) {
            for (const auto& r : helpRects)
                if (y == r.y && x >= r.x && x < r.x + r.w) {
                    modal = MD_NONE;
                    run(r.cmd);
                    return;
                }
            modal = MD_NONE;
            return;
        }
        if (modal == MD_DIR || modal == MD_FILES || modal == MD_OPTIONS) {
            listMouse(x, y, ev);
            return;
        }
        if (modal != MD_NONE) {
            if (ev == ME_DOWN) modal = MD_NONE;
            return;
        }
        if (pro && ev == ME_DOWN && y == 0) {
            int m = menuAt(x);
            if (m >= 0) openMenu(m);
            return;
        }
        if (ev == ME_DOWN && chromeClick(x, y)) return;
        Editor& e = E();
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (x < tx || x >= tx + tw || y < ty || y >= ty + th) return;
            e.moveTo(posAt(e, tx, ty, x, y), false);
            if (ev == ME_DBL) {
                Pos a, b;
                if (e.wordAt(a, b)) {
                    e.moveTo(a, false);
                    e.moveTo(b, true);
                }
            }
            noScroll = true;
            dragging = true;
        } else if (ev == ME_MOVE && dragging) {
            int cy = std::clamp(y, ty, ty + th - 1);
            if (y < ty) e.up(true);
            if (y >= ty + th) e.down(true);
            e.moveTo(posAt(e, tx, ty, std::clamp(x, tx, tx + tw - 1), cy), true);
            noScroll = y >= ty && y < ty + th;
        } else if (ev == ME_UP) {
            dragging = false;
        }
    }

    void onWheel(int lines) override {
        if (modal == MD_DIR || modal == MD_FILES) {
            listSel = std::clamp(listSel + lines, 0, std::max(0, listCount() - 1));
            return;
        }
        if (modal != MD_NONE) return;
        Editor& e = E();
        e.ensureLayout();
        int maxTop = std::max(0, (int)e.lay.lines.size() - 1);
        e.top = std::clamp(e.top + lines, 0, maxTop);
        noScroll = true;
    }

protected:
    bool pro;
    int kind;
    const Brand* B;
    Pal P{};
    int tx = 0, ty = 0, tw = 80, th = 24;
    int modal = MD_NONE;
    bool wrap = true, autoIndent = false, dragging = false, foundHit = false;
    int tabs = 8, scheme = 0, statusFmt = 0;
    // lists (directory, open files, options, thesaurus)
    int listSel = 0, listTop = 0;
    struct LRect {
        int x, y, w, cmd;
    };
    std::vector<LRect> helpRects;
    int boxX = 0, boxY = 0, boxW = 0, boxH = 0, listY0 = 0, listRows = 0;
    std::wstring dirPath, dirMask = L"*.*";
    std::vector<DirEntry> dirList;
    // spelling
    Pos spA, spB;
    std::u32string spWord;
    std::vector<std::u32string> spSugg;
    // thesaurus
    Pos thA, thB;
    std::u32string thHead;
    std::vector<std::u32string> thWords, thLines;
    // menus (QModemPro)
    int menuSel = 0, itemSel = 0;
    bool menuDrop = true;

    bool busy() const override { return modal != MD_NONE; }
    std::u32string saveQuestion(Editor& e) override {
        return docName(e) + U(" has been modified.  Save it (Y/N)? ");
    }

    // ---- the look-specific parts
    virtual void textRect(int& x, int& y, int& w, int& h) = 0;
    virtual void drawChrome(Screen& s) = 0;        // before the text
    virtual void drawFrameExtras(Screen& s) {}     // after the text (scroll bar)
    virtual void drawStatus(Screen& s) = 0;
    virtual bool chromeClick(int x, int y) { return false; }
    virtual bool altLetter(int vk) { return false; }
    virtual void toTerminal() {}                   // C_TERMINAL (communications looks)
    virtual bool fkey(int n, const Key& k) { return false; }  // a look's own function keys  // a look's own Alt keys (menus by mnemonic)
    // open the menu whose mnemonic is vk (Alt+F = File ...)
    bool menuByLetter(int vk) {
        if (!B->menus) return false;
        const auto& m = menus();
        for (int i = 0; i < (int)m.size(); ++i) {
            const char* t = std::strchr(m[i].label, '~');
            if (t && upc((char32_t)t[1]) == (char32_t)vk) {
                openMenu(i);
                return true;
            }
        }
        return false;
    }

    void loadOpts() {
        const char* p = B->opt;
        auto o = [&](const char* k, int d) { return A.opt((std::string(p) + k).c_str(), d); };
        wrap = o("wrap", (B->kind == K_DOSEDIT || B->kind == K_QBASIC) ? 0 : 1) != 0;
        autoIndent = o("indent", 0) != 0;
        tabs = std::clamp(o("tabs", 8), 1, 16);
        scheme = std::clamp(o("colors", 0), 0, 2);
        statusFmt = std::clamp(o("status", 0), 0, 1);
    }
    void saveOpts() {
        const char* p = B->opt;
        auto o = [&](const char* k, int v) { A.setOpt((std::string(p) + k).c_str(), v); };
        o("wrap", wrap);
        o("indent", autoIndent);
        o("tabs", tabs);
        o("colors", scheme);
        o("status", statusFmt);
    }

    std::u32string clock() const {
        std::time_t t = std::time(nullptr);
        std::tm* lt = std::localtime(&t);
        char b[16];
        std::snprintf(b, sizeof b, "%02d:%02d", lt ? lt->tm_hour : 0, lt ? lt->tm_min : 0);
        return U(b);
    }

    // ---------------------------------------------------------------- commands
    virtual bool lookCmd(int cmd) { return false; }  // a look's own menu commands (ids from 200)
    void run(int cmd) {
        if (lookCmd(cmd)) return;
        Editor& e = E();
        switch (cmd) {
            case C_HELP: modal = MD_HELP; break;
            case C_TERMINAL: toTerminal(); break;
            case C_OPEN:
                askFile(U("File to view/edit: "), [this](const std::wstring& p) { openPath(p); });
                break;
            case C_DIR: openDir(A.cwd()); break;
            case C_SAVE:
                saveCurrent([this]() { say(U("Saved ") + docName(E())); }, "Save to file: ");
                break;
            case C_SAVEAS:
                askFile(U("Save to file: "), [this](const std::wstring& p) {
                    std::wstring path = p;
                    if (extOf(path).empty()) path += L".txt";
                    if (fileExists(path) && path != E().doc->path) {
                        askYN(fromW(fileNameOf(path)) + U(" exists.  Overwrite (Y/N)? "), [this, path](bool y) {
                            if (y && saveTo(path)) say(U("Saved ") + docName(E()));
                        });
                        return;
                    }
                    if (saveTo(path)) say(U("Saved ") + docName(E()));
                }, docName(e) == U"NONAME" ? U"" : fromW(e.doc->path));
                break;
            case C_NEW: A.newDoc(); break;
            case C_CLOSE: closeCurrent(); break;
            case C_NEXTFILE:
                if (A.eds.size() > 1) A.selectDoc((A.curEd + 1) % (int)A.eds.size());
                else say(U("Only one file is open."));
                break;
            case C_FILES:
                modal = MD_FILES;
                listSel = A.curEd;
                listTop = 0;
                break;
            case C_FIND:
                ask(U("Find: "), e.find.text, [this](const std::u32string& t) {
                    if (t.empty()) return;
                    E().find.text = t;
                    ask(U("Options (I = ignore case, W = whole words, B = backwards): "), U("I"),
                        [this](const std::u32string& o) {
                            Editor& e = E();
                            std::u32string u = upper(o);
                            e.find.matchCase = u.find(U'I') == std::u32string::npos;
                            e.find.wholeWord = u.find(U'W') != std::u32string::npos;
                            e.find.backward = u.find(U'B') != std::u32string::npos;
                            findAgain();
                        });
                });
                break;
            case C_AGAIN: findAgain(); break;
            case C_REPLACE:
                ask(U("Find: "), e.find.text, [this](const std::u32string& t) {
                    if (t.empty()) return;
                    E().find.text = t;
                    ask(U("Replace with: "), E().find.repl, [this](const std::u32string& r) {
                        Editor& e = E();
                        e.find.repl = r;
                        e.find.backward = false;
                        replaceLoop([this](int n) { say(itou(n) + U(" replacement(s) made.")); },
                                    "Replace this one?  (Y)es  (N)o  (A)ll  (Esc) stop ");
                    });
                });
                break;
            case C_GOTO:
                ask(U("Go to line: "), U(""), [this](const std::u32string& t) {
                    int n = std::atoi(toUtf8(t).c_str());
                    Editor& e = E();
                    if (n < 1) return;
                    e.moveTo(Pos{std::min(n, (int)e.doc->paras.size()) - 1, 0}, false);
                });
                break;
            case C_PRINT:
                askYN(U("Print ") + docName(e) + U(" (Y/N)? "), [this](bool y) {
                    if (y) printDoc(true);
                });
                break;
            case C_SPELL: spellFrom(Pos{0, 0}, true); break;
            case C_THES: openThes(); break;
            case C_WORDS: A.openWordCount(); break;
            case C_SHELL:
                A.runCommand(L"echo Type EXIT to return to QModem");
                say(U("A command prompt was opened in its own window."));
                break;
            case C_INFO: modal = MD_INFO; break;
            case C_OPTIONS:
                modal = MD_OPTIONS;
                listSel = 0;
                break;
            case C_UNDO: e.undo(); break;
            case C_REDO: e.redo(); break;
            case C_MARK:
                if (e.selOn && e.selSticky) {
                    say(U("Block marked: Ctrl-Ins copies, Shift-Del cuts, Del deletes."));
                    e.selSticky = false;
                } else {
                    e.startSel(true);
                    say(U("Marking a block: move the cursor, then Alt-B again."));
                }
                break;
            case C_CUT: A.cut(e); break;
            case C_COPY:
                A.copy(e);
                e.endSel();
                break;
            case C_PASTE: A.paste(e); break;
            case C_DELLINE: e.delLine(); break;
            case C_SELALL:
                e.docHome(false);
                e.startSel(false);
                e.docEnd(true);
                break;
            case C_EXIT: exitCheck(); break;
            case C_STATUSFMT:
                statusFmt = 1 - statusFmt;
                saveOpts();
                break;
            case C_INSERTFILE:
                askFile(U("Insert file: "), [this](const std::wstring& p) {
                    std::wstring err;
                    if (!A.insertFile(E(), p, err)) error(err);
                });
                break;
            case C_WRAP:
                wrap = !wrap;
                saveOpts();
                say(wrap ? U("Word wrap on") : U("Word wrap off"));
                break;
            case C_INDENT:
                autoIndent = !autoIndent;
                saveOpts();
                say(autoIndent ? U("Auto indent on") : U("Auto indent off"));
                break;
            case C_COLORS:
                scheme = (scheme + 1) % 3;
                saveOpts();
                say(U("Colours: ") + U(kSchemes[scheme]));
                break;
            case C_TABS:
                ask(U("Tab size: "), itou(tabs), [this](const std::u32string& t) {
                    int n = std::atoi(toUtf8(t).c_str());
                    if (n >= 1 && n <= 16) {
                        tabs = n;
                        saveOpts();
                    }
                });
                break;
            case C_MENU:
                if (pro) openMenu(menuSel);
                break;
            default: break;
        }
    }

    void findAgain() {
        Editor& e = E();
        if (e.find.text.empty()) {
            run(C_FIND);
            return;
        }
        e.find.regex = false;
        if (e.findNext()) {
            foundHit = true;
            return;
        }
        // wrap around: from the other end of the file
        Pos keep = e.cur;
        bool back = e.find.backward;
        if (back) e.docEnd(false);
        else e.docHome(false);
        if (e.findNext(true)) {
            foundHit = true;
            say(back ? U("Search wrapped to the end of the file.") : U("Search wrapped to the top of the file."));
            return;
        }
        e.moveTo(keep, false);
        A.beep();
        say(U("\"") + e.find.text + U("\" not found."));
    }

    // ---------------------------------------------------------------- keys
    void plainKey(const Key& k) {
        Editor& e = E();
        bool sh = k.shift;
        if (e.selSticky) sh = true;  // Alt-B marking: movement extends
        switch (k.vk) {
            case VK_LEFT: e.left(sh); return;
            case VK_RIGHT: e.right(sh); return;
            case VK_UP: e.up(sh); return;
            case VK_DOWN: e.down(sh); return;
            case VK_PRIOR: e.pageUp(std::max(1, th - 1), sh); return;
            case VK_NEXT: e.pageDown(std::max(1, th - 1), sh); return;
            case VK_HOME: e.lineHome(sh); return;
            case VK_END: e.lineEnd(sh); return;
            case VK_RETURN:
                eatChar = true;
                e.endSel();
                e.newline();
                return;
            case VK_BACK:
                eatChar = true;
                e.backspace();
                return;
            case VK_DELETE:
                if (k.shift) A.cut(e);
                else if (e.hasSel()) e.deleteSel();
                else e.del();
                return;
            case VK_INSERT:
                if (k.shift) A.paste(e);
                else e.overwrite = !e.overwrite;
                return;
            case VK_TAB: {
                eatChar = true;
                if (k.shift) return;
                int col = e.curCol();
                for (int n = tabs - col % tabs; n > 0; --n) e.typeChar(U' ');
                return;
            }
            case VK_ESCAPE:
                eatChar = true;
                if (e.selOn) e.endSel();
                else if (pro) openMenu(menuSel);
                return;
            default: break;
        }
        if (k.vk >= FK(1) && k.vk <= FK(12)) {
            if (fkey(k.vk - FK(1) + 1, k)) return;
            switch (k.vk - FK(1) + 1) {
                case 1: run(C_HELP); break;
                case 2: run(C_SAVE); break;
                case 3: run(C_OPEN); break;
                case 5: run(C_AGAIN); break;
                case 6: run(C_NEXTFILE); break;
                case 7: run(C_FIND); break;
                case 10:
                    if (pro) openMenu(menuSel);
                    else run(C_HELP);
                    break;
                default: break;
            }
        }
    }

    void ctrlKey(const Key& k) {
        Editor& e = E();
        bool sh = k.shift || e.selSticky;
        switch (k.vk) {
            case VK_LEFT: e.wordLeft(sh); return;
            case VK_RIGHT: e.wordRight(sh); return;
            case VK_HOME: e.docHome(sh); return;
            case VK_END: e.docEnd(sh); return;
            case VK_PRIOR: e.docHome(sh); return;
            case VK_NEXT: e.docEnd(sh); return;
            case VK_UP: onWheel(-1); return;
            case VK_DOWN: onWheel(1); return;
            case VK_INSERT: run(C_COPY); return;
            case VK_BACK: e.wordLeft(true); e.deleteSel(); return;
            case VK_DELETE: e.delWordRight(); return;
            case 'A': run(C_SELALL); return;
            case 'C': run(C_COPY); return;
            case 'X': run(C_CUT); return;
            case 'V': run(C_PASTE); return;
            case 'Z': run(C_UNDO); return;
            case 'Y': run(C_DELLINE); return;
            case 'F': run(C_FIND); return;
            case 'L': run(C_AGAIN); return;
            case 'S': run(C_SAVE); return;
            case 'O': run(C_OPEN); return;
            case 'P': run(C_PRINT); return;
            case 'N': run(C_NEW); return;
            case 'G': run(C_GOTO); return;
            case 'T': e.delWordRight(); return;
            default: break;
        }
    }

    // ---------------------------------------------------------------- boxes
    void shadowBox(Screen& s, int x, int y, int w, int h) {
        if (P.shadowOn) s.shadow(x, y, w, h);
    }
    // a framed box with a centred title; returns nothing, sets boxX..boxH
    void box(Screen& s, int w, int h, const std::u32string& title, int x = -1, int y = -1) {
        w = std::min(w, W);
        h = std::min(h, H);
        if (x < 0) x = std::max(0, (W - w) / 2);
        if (y < 0) y = std::max(0, (H - h) / 2);
        s.fill(x, y, w, h, U' ', P.box);
        s.box(x, y, w, h, P.box, P.dbl);
        if (!title.empty()) {
            std::u32string t = U" " + title + U" ";
            s.text(x + std::max(1, (w - (int)t.size()) / 2), y, t, P.boxTitle, w - 2);
        }
        shadowBox(s, x, y, w, h);
        boxX = x;
        boxY = y;
        boxW = w;
        boxH = h;
    }

    void drawPromptBox(Screen& s) {
        int w = std::clamp((int)pr.label.size() + 34, 40, W - 4);
        if (pr.type != Prompt::TEXT) w = std::clamp((int)pr.label.size() + 6, 30, W - 4);
        box(s, w, 5, U(B->boxTitle));
        if (pr.type == Prompt::TEXT) {
            s.text(boxX + 2, boxY + 1, pr.label, P.box, w - 4);
            s.fill(boxX + 2, boxY + 2, w - 4, 1, U' ', P.input);
            int room = w - 5;
            int scroll = std::max(0, pr.icur - room + 1);
            s.text(boxX + 2, boxY + 2, pr.input.substr(std::min((size_t)scroll, pr.input.size())), P.input, room);
            s.text(boxX + 2, boxY + 3, "Enter accepts, Esc cancels", P.boxDim, w - 4);
            s.curX = boxX + 2 + pr.icur - scroll;
            s.curY = boxY + 2;
        } else {
            s.text(boxX + 2, boxY + 2, pr.label, P.box, w - 4);
            s.curX = std::min(boxX + 2 + (int)pr.label.size(), boxX + w - 2);
            s.curY = boxY + 2;
        }
        s.curOn = true;
        s.curBlock = false;
    }

    void drawHelp(Screen& s) {
        int n = B->nHelp;
        int split = (n + 1) / 2;
        if (split > 0 && !B->help[split - 1].key) --split;  // a heading starts the second column
        int rows = std::max(split, n - split);
        int w = 68, h = rows + 6;
        box(s, w, h, U(B->helpTitle));
        helpRects.clear();
        int kw = 7;
        for (int i = 0; i < n; ++i)
            if (B->help[i].key) kw = std::max(kw, (int)std::strlen(B->help[i].key) + 2);
        for (int i = 0; i < n; ++i) {
            const HelpItem& it = B->help[i];
            int col = i < split ? 0 : 1;
            int r = i < split ? i : i - split;
            int x = boxX + 3 + col * 33, y = boxY + 2 + r;
            if (!it.key) {  // heading
                s.text(x, y, it.text, P.boxTitle);
                continue;
            }
            s.text(x, y, it.key, P.boxKey);
            s.text(x + kw, y, it.text, P.box, 32 - kw);
            helpRects.push_back({x, y, 32, it.cmd});
        }
        s.text(boxX + 3, boxY + h - 3, "Ctrl-Y delete line   Ctrl-Ins/Shift-Del/Shift-Ins clipboard   Ins", P.boxDim, w - 6);
        s.text(boxX + 3, boxY + h - 2, "Press a command letter, or Esc to return", P.boxTitle, w - 6);
    }

    void drawInfo(Screen& s) {
        box(s, 58, 11, U(B->aboutTitle));
        int x = boxX + 3, y = boxY + 2;
        s.text(x, y++, B->about1, P.boxTitle);
        s.text(x, y++, B->about2, P.box, 52);
        ++y;
        s.text(x, y++, "Part of RetroWrite.  Editor: ", P.box);
        Editor& e = E();
        s.text(x, y++, U("File: ") + docName(e, true), P.box, 48);
        s.text(x, y++, U("Lines: ") + itou((long long)e.doc->paras.size()) + U("   Open files: ") + itou((long long)A.eds.size()), P.box);
        s.text(x, boxY + boxH - 2, "Press any key", P.boxDim);
    }

    // options box rows
    int optCount() const { return 5; }
    std::u32string optText(int i) const {
        switch (i) {
            case 0: return U("Word wrap .............. ") + (wrap ? U("On") : U("Off"));
            case 1: return U("Auto indent ............ ") + (autoIndent ? U("On") : U("Off"));
            case 2: return U("Tab size ............... ") + itou(tabs);
            case 3: return U("Colours ................ ") + U(kSchemes[scheme]);
            case 4: return U("Status line format ..... ") + itou(statusFmt + 1);
            default: return U("");
        }
    }
    void optToggle(int i, int dir) {
        switch (i) {
            case 0: wrap = !wrap; break;
            case 1: autoIndent = !autoIndent; break;
            case 2: tabs = std::clamp(tabs + (dir < 0 ? -1 : 1) * (tabs >= 4 && dir > 0 ? (tabs == 4 ? 4 : 1) : 1), 1, 16); break;
            case 3: scheme = (scheme + (dir < 0 ? 2 : 1)) % 3; break;
            case 4: statusFmt = 1 - statusFmt; break;
            default: break;
        }
        saveOpts();
    }
    void drawOptions(Screen& s) {
        box(s, 44, optCount() + 5, U"Editor Options");
        listY0 = boxY + 2;
        listRows = optCount();
        for (int i = 0; i < optCount(); ++i)
            s.text(boxX + 2, listY0 + i, pad(U(" ") + optText(i), boxW - 4), i == listSel ? P.boxHi : P.box);
        s.text(boxX + 2, boxY + boxH - 2, "Space/Enter changes, Esc returns", P.boxDim, boxW - 4);
    }

    // directory (Alt-W)
    void openDir(const std::wstring& dir) {
        dirPath = dir;
        dirList.clear();
        std::vector<DirEntry> all = listDir(dir, L"*");
        std::vector<DirEntry> files = listDir(dir, dirMask);
        if (dir.size() > 3) {
            DirEntry up;
            up.name = L"..";
            up.dir = true;
            dirList.push_back(up);
        }
        for (const DirEntry& d : all)
            if (d.dir && d.name != L"." && d.name != L"..") dirList.push_back(d);
        for (const DirEntry& d : files)
            if (!d.dir) dirList.push_back(d);
        modal = MD_DIR;
        listSel = 0;
        listTop = 0;
    }
    int listCount() const {
        if (modal == MD_DIR) return (int)dirList.size();
        if (modal == MD_FILES) return (int)A.eds.size();
        if (modal == MD_OPTIONS) return optCount();
        if (modal == MD_THES) return (int)thWords.size();
        return 0;
    }
    void drawDir(Screen& s) {
        int w = std::min(66, W - 2), h = std::min(H - 2, 20);
        box(s, w, h, U"Directory");
        s.text(boxX + 2, boxY + 1, fromW(dirPath) + (dirPath.empty() || dirPath.back() == L'\\' ? U"" : U"\\") + fromW(dirMask), P.boxTitle, w - 4);
        listY0 = boxY + 2;
        listRows = h - 4;
        if (listSel < listTop) listTop = listSel;
        if (listSel >= listTop + listRows) listTop = listSel - listRows + 1;
        for (int r = 0; r < listRows; ++r) {
            int i = listTop + r;
            if (i >= (int)dirList.size()) break;
            const DirEntry& d = dirList[i];
            std::u32string line = pad(U(" ") + fromW(d.name), 32);
            line += (d.dir ? rpad(U("<DIR>"), 10) : rpad(sizeText(d.size), 10)) + U("  ");
            if (d.name != L"..") line += fmtFileTime(d.mtime, false);
            s.text(boxX + 2, listY0 + r, pad(line, w - 4), i == listSel ? P.boxHi : (d.dir ? P.boxKey : P.box));
        }
        unsigned long long fr = freeSpace(dirPath);
        s.text(boxX + 2, boxY + h - 2,
               itou((long long)dirList.size()) + U(" entries, ") + itou((long long)(fr / (1024 * 1024))) + U(" MB free   Enter opens   M mask   Esc"),
               P.boxDim, w - 4);
    }
    void dirEnter() {
        if (listSel < 0 || listSel >= (int)dirList.size()) return;
        const DirEntry& d = dirList[listSel];
        std::wstring base = dirPath;
        if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base += L'\\';
        if (d.dir) {
            if (d.name == L"..") {
                std::wstring p = dirPath;
                while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
                size_t k = p.find_last_of(L"\\/");
                openDir(k == std::wstring::npos ? p : (k <= 2 ? p.substr(0, k + 1) : p.substr(0, k)));
            } else openDir(base + d.name);
            return;
        }
        modal = MD_NONE;
        openPath(base + d.name);
    }

    void drawFiles(Screen& s) {
        int n = (int)A.eds.size();
        box(s, std::min(64, W - 2), std::min(H - 2, n + 4), U"Open Files");
        listY0 = boxY + 1;
        listRows = boxH - 3;
        if (listSel < listTop) listTop = listSel;
        if (listSel >= listTop + listRows) listTop = listSel - listRows + 1;
        for (int r = 0; r < listRows; ++r) {
            int i = listTop + r;
            if (i >= n) break;
            Editor& e = *A.eds[i];
            std::u32string line = U(" ") + itou(i + 1) + U(". ") + docName(e, true) + (e.doc->dirty ? U(" *") : U(""));
            s.text(boxX + 2, listY0 + r, pad(line, boxW - 4), i == listSel ? P.boxHi : P.box);
        }
        s.text(boxX + 2, boxY + boxH - 2, "Enter selects, Del closes, Esc returns", P.boxDim, boxW - 4);
    }

    // thesaurus
    void openThes() {
        thWords.clear();
        thLines.clear();
        if (!synonyms(thA, thB, thHead, thWords, &thLines)) {
            say(thesAvailable() ? U("No synonyms for the word at the cursor.") : U("The thesaurus is not available."));
            return;
        }
        modal = MD_THES;
        listSel = 0;
        listTop = 0;
    }
    void drawThes(Screen& s) {
        int w = std::min(60, W - 2), h = std::min(H - 2, (int)thWords.size() + 4);
        box(s, w, h, U("Thesaurus: ") + thHead);
        listY0 = boxY + 1;
        listRows = h - 3;
        if (listSel < listTop) listTop = listSel;
        if (listSel >= listTop + listRows) listTop = listSel - listRows + 1;
        for (int r = 0; r < listRows; ++r) {
            int i = listTop + r;
            if (i >= (int)thWords.size()) break;
            s.text(boxX + 2, listY0 + r, pad(U(" ") + thWords[i], w - 4), i == listSel ? P.boxHi : P.box);
        }
        s.text(boxX + 2, boxY + h - 2, "Enter replaces the word, Esc returns", P.boxDim, w - 4);
    }

    // spelling
    void spellFrom(Pos from, bool first) {
        if (!spellAvailable()) {
            say(U("The spelling checker is not available on this system."));
            return;
        }
        if (!nextMisspelling(from, spA, spB, spWord, spSugg)) {
            modal = MD_NONE;
            say(first ? U("No misspelled words found.") : U("Spell check complete."));
            return;
        }
        Editor& e = E();
        e.moveTo(spA, false);
        e.moveTo(spB, true);
        modal = MD_SPELL;
    }
    void drawSpell(Screen& s) {
        int h = std::max(6, (int)spSugg.size() + 6);
        box(s, 50, h, U"Spell Check", -1, H - h - 2);
        s.text(boxX + 2, boxY + 1, U("Not in dictionary: ") + spWord, P.boxTitle, 46);
        for (int i = 0; i < (int)spSugg.size(); ++i)
            s.text(boxX + 4, boxY + 2 + i, itou(i + 1) + U("  ") + spSugg[i], P.box, 42);
        if (spSugg.empty()) s.text(boxX + 4, boxY + 2, "(no suggestions)", P.boxDim);
        s.text(boxX + 2, boxY + h - 2, "1-9 replace  S skip  I ignore  A add  E edit  Esc", P.boxDim, 46);
    }

    // ---------------------------------------------------------------- modal input
    void modalKey(const Key& k) {
        eatChar = true;
        if (modal == MD_MENU) {
            menuKey(k);
            return;
        }
        if (k.vk == VK_ESCAPE || (modal == MD_HELP && k.vk == FK(1))) {
            modal = MD_NONE;
            return;
        }
        switch (modal) {
            case MD_HELP: {
                int vk = k.vk;
                if (k.alt && vk == 'Z') {
                    modal = MD_NONE;
                    return;
                }
                for (int i = 0; i < B->nHelp; ++i)
                    if (B->help[i].vk && B->help[i].vk == vk) {
                        modal = MD_NONE;
                        run(B->help[i].cmd);
                        return;
                    }
                return;
            }
            case MD_INFO: modal = MD_NONE; return;
            case MD_SPELL: {
                Editor& e = E();
                int n = k.vk - '1';
                if (k.vk >= '1' && k.vk <= '9' && n < (int)spSugg.size()) {
                    e.replaceWord(spA, spB, spSugg[n]);
                    spellFrom(Pos{spA.p, spA.o + (int)spSugg[n].size()}, false);
                } else if (k.vk == 'S') spellFrom(spB, false);
                else if (k.vk == 'I') {
                    spellIgnore(spWord);
                    spellFrom(spB, false);
                } else if (k.vk == 'A') {
                    spellAdd(spWord);
                    spellFrom(spB, false);
                } else if (k.vk == 'E') {
                    modal = MD_NONE;
                    ask(U("Replace with: "), spWord, [this](const std::u32string& t) {
                        if (t.empty()) return;
                        E().replaceWord(spA, spB, t);
                        spellFrom(Pos{spA.p, spA.o + (int)t.size()}, false);
                    });
                }
                return;
            }
            default: break;
        }
        // lists
        int n = listCount();
        switch (k.vk) {
            case VK_UP: listSel = std::max(0, listSel - 1); return;
            case VK_DOWN: listSel = std::min(std::max(0, n - 1), listSel + 1); return;
            case VK_PRIOR: listSel = std::max(0, listSel - std::max(1, listRows - 1)); return;
            case VK_NEXT: listSel = std::min(std::max(0, n - 1), listSel + std::max(1, listRows - 1)); return;
            case VK_HOME: listSel = 0; return;
            case VK_END: listSel = std::max(0, n - 1); return;
            case VK_LEFT:
            case VK_RIGHT:
                if (modal == MD_OPTIONS) optToggle(listSel, k.vk == VK_LEFT ? -1 : 1);
                return;
            case VK_SPACE:
            case VK_RETURN: listEnter(); return;
            case VK_DELETE:
                if (modal == MD_FILES && n > 0) {
                    A.selectDoc(listSel);
                    closeCurrent([this]() {
                        modal = MD_FILES;
                        listSel = std::min(listSel, (int)A.eds.size() - 1);
                    });
                    modal = MD_NONE;
                }
                return;
            default: break;
        }
        if (modal == MD_DIR && k.vk == 'M') {
            modal = MD_NONE;
            ask(U("File mask: "), fromW(dirMask), [this](const std::u32string& m) {
                dirMask = m.empty() ? L"*.*" : toW(m);
                openDir(dirPath);
            });
            return;
        }
        eatChar = false;  // letters: jump in lists (onChar)
    }
    void modalChar(char32_t c) {
        if (modal != MD_DIR && modal != MD_THES) return;
        char32_t u = upc(c);
        int n = listCount();
        for (int j = 1; j <= n; ++j) {
            int i = (listSel + j) % n;
            std::u32string name = modal == MD_DIR ? fromW(dirList[i].name) : thWords[i];
            if (!name.empty() && upc(name[0]) == u) {
                listSel = i;
                return;
            }
        }
    }
    void listEnter() {
        switch (modal) {
            case MD_DIR: dirEnter(); break;
            case MD_FILES:
                if (listSel < (int)A.eds.size()) A.selectDoc(listSel);
                modal = MD_NONE;
                break;
            case MD_OPTIONS: optToggle(listSel, 1); break;
            case MD_THES:
                if (listSel < (int)thWords.size()) E().replaceWord(thA, thB, thWords[listSel]);
                modal = MD_NONE;
                break;
            default: break;
        }
    }
    void listMouse(int x, int y, MouseEv ev) {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (x < boxX || x >= boxX + boxW || y < boxY || y >= boxY + boxH) {
            modal = MD_NONE;
            return;
        }
        int r = y - listY0;
        if (r < 0 || r >= listRows) return;
        int i = (modal == MD_OPTIONS ? 0 : listTop) + r;
        if (i >= listCount()) return;
        bool again = i == listSel;
        listSel = i;
        if (ev == ME_DBL || again || modal == MD_OPTIONS) listEnter();
    }

    // ---------------------------------------------------------------- QModemPro menus
    std::vector<int> menuXs;
    int menuAt(int x) {
        const auto& m = menus();
        for (int i = 0; i < (int)m.size() && i < (int)menuXs.size(); ++i)
            if (x >= menuXs[i] - 1 && x < menuXs[i] + Screen::hotLen(m[i].label) + 1) return i;
        return -1;
    }
    void openMenu(int m) {
        modal = MD_MENU;
        menuSel = std::clamp(m, 0, (int)menus().size() - 1);
        itemSel = 0;
        menuDrop = true;
    }
    void drawMenuBar(Screen& s, bool active) {
        s.fill(0, 0, W, 1, U' ', P.menu);
        const auto& m = menus();
        menuXs.clear();
        int x = 2;
        for (int i = 0; i < (int)m.size(); ++i) {
            menuXs.push_back(x);
            bool sel = active && i == menuSel;
            if (sel) s.fill(x - 1, 0, Screen::hotLen(m[i].label) + 2, 1, U' ', P.menuSel);
            s.hot(x, 0, m[i].label, sel ? P.menuSel : P.menu, sel ? P.menuSelHot : P.menuHot);
            x += Screen::hotLen(m[i].label) + 3;
        }
        std::u32string c = clock();
        if (x + 1 < W - (int)c.size() - 1) s.text(W - (int)c.size() - 1, 0, c, P.menu);  // the clock, where it fits
    }
    int pullX = 0, pullY = 1, pullW = 0;
    void drawMenu(Screen& s) {
        const MMenu& m = menus()[menuSel];
        int w = 0;
        for (const MItem& it : m.items)
            if (it.label) w = std::max(w, Screen::hotLen(it.label) + (int)std::strlen(it.key) + 4);
        w += 2;
        int x = std::min(menuXs.empty() ? 1 : menuXs[menuSel] - 1, W - w - 1);
        int h = (int)m.items.size() + 2;
        pullX = x;
        pullW = w;
        s.fill(x, 1, w, h, U' ', P.menu);
        s.box(x, 1, w, h, P.menu, false);
        for (int i = 0; i < (int)m.items.size(); ++i) {
            const MItem& it = m.items[i];
            int y = 2 + i;
            if (!it.label) {
                s.put(x, y, 0x251C, P.menu);
                s.fill(x + 1, y, w - 2, 1, 0x2500, P.menu);
                s.put(x + w - 1, y, 0x2524, P.menu);
                continue;
            }
            bool sel = i == itemSel;
            uint8_t a = sel ? P.menuSel : P.menu;
            s.fill(x + 1, y, w - 2, 1, U' ', a);
            s.hot(x + 2, y, it.label, a, sel ? P.menuSelHot : P.menuHot);
            bool checked = (it.cmd == C_WRAP && wrap) || (it.cmd == C_INDENT && autoIndent);
            if (checked) s.put(x + 1, y, 0x221A, a);
            int kl = (int)std::strlen(it.key);
            s.text(x + w - 2 - kl, y, it.key, a);
        }
        shadowBox(s, x, 1, w, h);
    }
    void menuStep(int d) {
        const MMenu& m = menus()[menuSel];
        int n = (int)m.items.size();
        for (int j = 0; j < n; ++j) {
            itemSel = (itemSel + d + n) % n;
            if (m.items[itemSel].label) return;
        }
    }
    void menuChoose() {
        const MMenu& m = menus()[menuSel];
        if (itemSel < 0 || itemSel >= (int)m.items.size() || !m.items[itemSel].label) return;
        int c = m.items[itemSel].cmd;
        modal = MD_NONE;
        run(c);
    }
    void menuKey(const Key& k) {
        int n = (int)menus().size();
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(10): modal = MD_NONE; return;
            case VK_LEFT: menuSel = (menuSel + n - 1) % n; itemSel = 0; return;
            case VK_RIGHT: menuSel = (menuSel + 1) % n; itemSel = 0; return;
            case VK_UP: menuStep(-1); return;
            case VK_DOWN: menuStep(1); return;
            case VK_HOME: itemSel = 0; return;
            case VK_END: itemSel = (int)menus()[menuSel].items.size() - 1; return;
            case VK_RETURN: menuChoose(); return;
            default: break;
        }
        if (k.alt) {  // Alt+letter on an open menu: that menu
            for (int i = 0; i < n; ++i) {
                const char* l = menus()[i].label;
                const char* t = std::strchr(l, '~');
                if (t && upc((char32_t)t[1]) == (char32_t)k.vk) {
                    menuSel = i;
                    itemSel = 0;
                    return;
                }
            }
        }
        eatChar = false;
    }
    void menuChar(char32_t c) {
        char32_t u = upc(c);
        const MMenu& m = menus()[menuSel];
        for (int i = 0; i < (int)m.items.size(); ++i) {
            const char* l = m.items[i].label;
            if (!l) continue;
            const char* t = std::strchr(l, '~');
            if (t && upc((char32_t)t[1]) == u) {
                itemSel = i;
                menuChoose();
                return;
            }
        }
    }
    void menuMouse(int x, int y, MouseEv ev) {
        if (y == 0 && (ev == ME_DOWN || ev == ME_MOVE)) {
            int m = menuAt(x);
            if (m >= 0 && m != menuSel) {
                menuSel = m;
                itemSel = 0;
            }
            return;
        }
        const MMenu& m = menus()[menuSel];
        int i = y - 2;
        bool inside = x >= pullX && x < pullX + pullW && i >= 0 && i < (int)m.items.size();
        if (ev == ME_MOVE && inside && m.items[i].label) itemSel = i;
        if (ev == ME_UP && inside && m.items[i].label) {
            itemSel = i;
            menuChoose();
        }
        if (ev == ME_DOWN && !inside) modal = MD_NONE;
    }
};

using QmBase = MenuLook;

}  // namespace menulook
