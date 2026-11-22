// firstchoice.cpp - First Choice (Software Publishing Corporation, 1986), the PFS family's
// integrated program: from its Main Menu - documents, forms databases, spreadsheets, graphs and
// "Access another computer".
//
// The database is PFS's: you design a FORM by typing it - every "Label:" starts a field - and
// then add records on that form, search by typing criteria into it (Smith, ..ton.., >100,
// 1/1/89->6/30/89, /Smith), and update, sort, remove, list them in a table or print a report.
// F10 continues (adds the record, starts the search, shows the next match), Esc goes back.
// Files live in %APPDATA%\RetroWrite\FirstChoice unless you name another folder:
// documents .TXT, databases .FOL (RetroWrite's own text format), spreadsheets .WK1.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include "fcdb.h"
#include "look.h"
#include "session.h"
#include "sheet.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring fcDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\FirstChoice";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
bool readAllW(const std::wstring& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
bool writeAllW(const std::wstring& p, const std::string& d) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
    return std::fclose(f) == 0 && ok;
}

struct State {
    bool init = false;
    fc::Db db;
    bool haveDb = false;
    std::unique_ptr<Editor> doc;
    std::wstring docPath;
    sheet::Sheet sheet;
    std::wstring sheetPath;
    bool sheetDirty = false;
    bool haveSheet = false;
    int gKind = 0;            // graph: 0 bar, 1 line, 2 pie
    sheet::Range gRange;
    bool haveGraph = false;
};
State& ST() {
    static State s;
    return s;
}

struct MenuDef {
    std::string title;
    std::vector<std::string> items;
    std::vector<std::function<void()>> acts;
};

// ================================================================ the look
class FirstChoiceTheme : public LookBase {
public:
    explicit FirstChoiceTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            std::wstring p = fcDir() + L"\\ADDRESS.FOL";
            std::string err;
            if (!fileExists(p)) {
                fc::Db d;
                d.sample();
                d.path = wToUtf8(p);
                d.save(err);
            }
        }
        showMain();
    }
    const wchar_t* name() const override { return L"First Choice"; }
    bool idle() const override { return pr.type == Prompt::NONE && scr == SC_MENU && menus.size() == 1; }
    bool requestClose() override {
        exitAsk();
        return false;
    }

private:
    State& S;
    enum Screen_ { SC_MENU, SC_DOC, SC_DESIGN, SC_FORM, SC_TABLE, SC_SHEET, SC_GRAPH, SC_COMM, SC_FILES, SC_HELP };
    int scr = SC_MENU;
    std::vector<MenuDef> menus;   // stacked menus (Main, Database, Features ...)
    int menuSel = 0;
    std::u32string hint;

    // colours
    uint8_t cBg = AT(WHITE, BLUE), cTitle = AT(BLACK, CYAN), cBox = AT(BLACK, LIGHTGRAY), cBoxHi = AT(WHITE, BLACK),
            cBoxTitle = AT(BLUE, LIGHTGRAY), cField = AT(BLACK, CYAN), cFieldOn = AT(BLACK, YELLOW), cLabel = AT(YELLOW, BLUE),
            cKeys = AT(BLACK, CYAN), cDim = AT(LIGHTGRAY, BLUE), cHead = AT(BLACK, LIGHTGRAY);

    // ============================================================ menus
    void showMain() {
        menus.clear();
        MenuDef m;
        m.title = "Main Menu";
        m.items = {"Create a document", "Create a database", "Create a spreadsheet", "Create a graph", "Get a file",
                   "Access another computer", "Remove a file", "Exit First Choice"};
        m.acts = {[this] { newDocument(); }, [this] { newDatabase(); }, [this] { newSheet(); }, [this] { newGraph(); },
                  [this] { getFile(); }, [this] { openComm(); }, [this] { removeFile(); }, [this] { exitAsk(); }};
        menus.push_back(m);
        menuSel = 0;
        scr = SC_MENU;
    }
    void pushMenu(MenuDef m) {
        menus.push_back(std::move(m));
        menuSel = 0;
        scr = SC_MENU;
    }
    void popMenu() {
        if (menus.size() > 1) menus.pop_back();
        menuSel = 0;
        scr = SC_MENU;
    }
    void dbMenu() {
        while (menus.size() > 1) menus.pop_back();
        MenuDef m;
        m.title = "Database Menu";
        m.items = {"Add records", "Search/update records", "Show records in a table", "Sort records", "Remove records",
                   "Change form design", "Print a report", "Save the database", "Return to Main menu"};
        m.acts = {[this] { addRecords(); }, [this] { startSearch(SR_UPDATE); }, [this] { startSearch(SR_TABLE); },
                  [this] { sortAsk(); }, [this] { startSearch(SR_REMOVE); }, [this] { designForm(false); },
                  [this] { startSearch(SR_REPORT); }, [this] { saveDb(); }, [this] { showMain(); }};
        menus.push_back(m);
        menuSel = 0;
        scr = SC_MENU;
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBg);
        s.curOn = false;
        s.fill(0, 0, W, 1, U' ', cTitle);
        s.text(1, 0, "First Choice", cTitle);
        std::u32string where = titleRight();
        s.text(W - (int)where.size() - 1, 0, where, cTitle);
        switch (scr) {
            case SC_MENU: drawMenus(s); break;
            case SC_DOC: drawDoc(s); break;
            case SC_DESIGN: drawDesign(s); break;
            case SC_FORM: drawForm(s); break;
            case SC_TABLE: drawTable(s); break;
            case SC_SHEET: drawSheet(s); break;
            case SC_GRAPH: drawGraph(s); break;
            case SC_COMM: drawComm(s); break;
            case SC_FILES: drawFiles(s); break;
            case SC_HELP: drawHelp(s); break;
        }
        drawKeys(s);
        if (feat >= 0) drawFeatures(s);
        if (pr.type != Prompt::NONE) {
            int w = std::min(W - 4, std::max(50, (int)pr.label.size() + 30)), x = (W - w) / 2, y = H / 2 - 2;
            s.fill(x, y, w, 4, U' ', cBox);
            s.box(x, y, w, 4, cBox, true);
            drawPrompt(s, x + 2, y + 1, cBox, cField, w - 4);
            if (pr.type == Prompt::TEXT) s.text(x + 2, y + 2, "Enter: OK   Esc: cancel", cBox, w - 4);
        }
        if (!msg.empty()) {
            s.fill(0, H - 2, W, 1, U' ', AT(YELLOW, BLUE));
            s.text(1, H - 2, fitMsg(msg, W - 2), AT(YELLOW, BLUE), W - 2);
        }
    }
    std::u32string titleRight() {
        switch (scr) {
            case SC_DOC: return U("Document: ") + (S.docPath.empty() ? U("(new)") : fromW(fileNameOf(S.docPath)));
            case SC_DESIGN:
            case SC_FORM:
            case SC_TABLE: return U("Database: ") + U8(S.db.path.empty() ? std::string("(new)") : wToUtf8(fileNameOf(utf8ToW(S.db.path))));
            case SC_SHEET: return U("Spreadsheet: ") + (S.sheetPath.empty() ? U("(new)") : fromW(fileNameOf(S.sheetPath)));
            case SC_GRAPH: return U("Graph");
            case SC_COMM: return U("Access another computer");
            default: return U("");
        }
    }
    void drawKeys(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cKeys);
        std::u32string k;
        switch (scr) {
            case SC_MENU: k = menus.size() == 1 ? U("Type a number or use the arrows, then Enter     F1 Help") : U("Type a number, Enter selects     Esc Previous menu     F1 Help"); break;
            case SC_DOC: k = U("F10 Features   F1 Help   Esc Main menu"); break;
            case SC_DESIGN: k = U("Type the form: end each field name with a colon (Name:)    F10 Continue    Esc Cancel"); break;
            case SC_FORM: k = formKeys(); break;
            case SC_TABLE: k = U("Arrows move   Enter shows the record   Esc Database menu"); break;
            case SC_SHEET: k = U("F10 Features   F2 Edit   Shift+arrows highlight   Esc Main menu"); break;
            case SC_GRAPH: k = U("F10 Features   Esc Return"); break;
            case SC_COMM: k = U("F10 Features   Esc Main menu (the call stays up)"); break;
            case SC_FILES: k = U("Arrows choose   Enter opens   Esc cancels"); break;
            default: k = U("Press any key to return"); break;
        }
        if (!hint.empty() && scr != SC_MENU) k = hint;
        s.text(1, y, k, cKeys, W - 2);
    }
    void drawMenus(Screen& s) {
        // each menu a box, the newest in front
        for (size_t i = 0; i < menus.size(); ++i) {
            const MenuDef& m = menus[i];
            int w = 44, h = (int)m.items.size() + 6;
            int x = (W - w) / 2 + (int)i * 3 - (int)(menus.size() - 1) * 2, y = std::max(2, (H - h) / 2 - 1 + (int)i);
            s.fill(x, y, w, h, U' ', cBox);
            s.box(x, y, w, h, cBox, true);
            s.shadow(x, y, w, h);
            std::u32string t = U(" ") + U8(m.title) + U(" ");
            s.text(x + (w - (int)t.size()) / 2, y, t, cBoxTitle);
            bool top = i == menus.size() - 1;
            for (int k = 0; k < (int)m.items.size(); ++k) {
                bool on = top && k == menuSel;
                uint8_t at = on ? cBoxHi : cBox;
                s.fill(x + 2, y + 2 + k, w - 4, 1, U' ', at);
                s.text(x + 3, y + 2 + k, U8(std::to_string(k + 1) + ".  " + m.items[k]), at, w - 6);
            }
            if (top) s.text(x + 3, y + h - 2, U8("Selection: " + std::to_string(menuSel + 1)), cBox);
        }
        if (menus.size() == 1) {
            const char* tag = "Software Publishing's integrated software";
            s.text((W - (int)std::strlen(tag)) / 2, H - 3, tag, cDim);
        }
    }
    void menuKey(const Key& k) {
        MenuDef& m = menus.back();
        int n = (int)m.items.size();
        switch (k.vk) {
            case VK_UP: menuSel = (menuSel + n - 1) % n; return;
            case VK_DOWN: menuSel = (menuSel + 1) % n; return;
            case VK_HOME: menuSel = 0; return;
            case VK_END: menuSel = n - 1; return;
            case VK_RETURN:
            case FK(10): {
                eatChar = true;
                auto f = m.acts[menuSel];
                if (f) f();
                return;
            }
            case VK_ESCAPE:
                eatChar = true;
                if (menus.size() > 1) {
                    if (menus.back().title == "Database Menu") askSaveDb([this] { showMain(); });
                    else popMenu();
                }
                return;
            case FK(1): helpFrom = scr; scr = SC_HELP; return;
            default: return;
        }
    }
    void menuChar(char32_t c) {
        MenuDef& m = menus.back();
        if (c >= U'1' && c <= U'9' && (int)(c - U'1') < (int)m.items.size()) {
            menuSel = (int)(c - U'1');
            auto f = m.acts[menuSel];
            if (f) f();
        }
    }

    // ============================================================ F10 Features (documents, sheets)
    int feat = -1;    // selected feature, -1 = closed
    std::vector<std::pair<std::string, std::function<void()>>> feats;
    void openFeatures(std::vector<std::pair<std::string, std::function<void()>>> f) {
        feats = std::move(f);
        feat = 0;
    }
    void drawFeatures(Screen& s) {
        int w = 36, h = (int)feats.size() + 4, x = W - w - 3, y = 2;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        s.shadow(x, y, w, h);
        s.text(x + 2, y, " Features ", cBoxTitle);
        for (int i = 0; i < (int)feats.size(); ++i) {
            bool on = i == feat;
            uint8_t at = on ? cBoxHi : cBox;
            s.fill(x + 1, y + 2 + i, w - 2, 1, U' ', at);
            s.text(x + 2, y + 2 + i, U8((feats.size() > 9 && i < 9 ? " " : "") + std::to_string(i + 1) + ". " + feats[i].first), at, w - 4);
        }
    }
    bool featKey(const Key& k) {
        if (feat < 0) return false;
        int n = (int)feats.size();
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(10): eatChar = true; feat = -1; return true;
            case VK_UP: feat = (feat + n - 1) % n; return true;
            case VK_DOWN: feat = (feat + 1) % n; return true;
            case VK_RETURN: {
                eatChar = true;
                auto f = feats[feat].second;
                feat = -1;
                if (f) f();
                return true;
            }
            default: return true;
        }
    }
    bool featChar(char32_t c) {
        if (feat < 0) return false;
        int i = c == U'0' ? 9 : (int)(c - U'1');      // 0 picks the tenth
        if (c >= U'0' && c <= U'9' && i < (int)feats.size()) {
            auto f = feats[i].second;
            feat = -1;
            if (f) f();
        }
        return true;
    }

    // ============================================================ keys
    int helpFrom = SC_MENU;
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) return;
        msg.clear();
        if (featKey(k)) return;
        switch (scr) {
            case SC_MENU: menuKey(k); return;
            case SC_DOC: docKey(k); return;
            case SC_DESIGN: designKey(k); return;
            case SC_FORM: formKey(k); return;
            case SC_TABLE: tableKey(k); return;
            case SC_SHEET: sheetKey(k); return;
            case SC_GRAPH: graphKey(k); return;
            case SC_COMM: commKey(k); return;
            case SC_FILES: filesKey(k); return;
            case SC_HELP: eatChar = true; scr = helpFrom; return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (featChar(c)) return;
        switch (scr) {
            case SC_MENU: menuChar(c); return;
            case SC_DOC:
                if (c >= 32) S.doc->typeChar(c);
                return;
            case SC_DESIGN: designChar(c); return;
            case SC_FORM: formChar(c); return;
            case SC_SHEET: sheetChar(c); return;
            case SC_COMM: Session::get().typeChar(c); return;
            case SC_FILES: filesChar(c); return;
            default: return;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (scr == SC_MENU && pr.type == Prompt::NONE) {
            const MenuDef& m = menus.back();
            int w = 44, h = (int)m.items.size() + 6, i = (int)menus.size() - 1;
            int mx = (W - w) / 2 + i * 3 - (int)(menus.size() - 1) * 2, my = std::max(2, (H - h) / 2 - 1 + i);
            int k = y - my - 2;
            if (x >= mx && x < mx + w && k >= 0 && k < (int)m.items.size()) {
                menuSel = k;
                if (ev == ME_DBL) {
                    auto f = m.acts[k];
                    if (f) f();
                }
            }
        }
    }

    // ============================================================ documents
    void newDocument() {
        S.doc = std::make_unique<Editor>(std::make_shared<Document>());
        S.docPath.clear();
        scr = SC_DOC;
    }
    bool loadDocument(const std::wstring& p) {
        S.doc = std::make_unique<Editor>(std::make_shared<Document>());
        std::wstring e;
        if (!A.openInto(*S.doc, p, e)) {
            error(e);
            return false;
        }
        S.doc->doc->dirty = false;
        S.docPath = p;
        scr = SC_DOC;
        return true;
    }
    void drawDoc(Screen& s) {
        Editor& e = *S.doc;
        setLayout(e, true, std::min(W - 2, 76), 8, 66, false);
        // the ruler
        s.fill(0, 1, W, 1, U' ', cDim);
        for (int c = 0; c < std::min(W, 77); ++c) s.put(c, 1, c % 10 == 0 ? U'|' : c % 5 == 0 ? U'+' : U'-', cDim);
        TextStyle st;
        st.text = cBg;
        st.bold = AT(YELLOW, BLUE);
        st.under = AT(LIGHTCYAN, BLUE);
        st.ital = AT(LIGHTCYAN, BLUE);
        st.boldUnder = AT(YELLOW, BLUE);
        st.sel = cField;
        st.realUnder = true;
        st.softPage = 0;
        drawText(s, e, 0, 2, W, H - 4, st, pr.type == Prompt::NONE && feat < 0);
        s.curBlock = e.overwrite;
        std::u32string pos = U("Page ") + itou(e.lay.lineOf(e.cur) / 54 + 1) + U("  Line ") + itou(e.lay.lineOf(e.cur) % 54 + 1) +
                             U("  Col ") + itou(e.curCol() + 1) + (e.doc->dirty ? U("   *") : U(""));
        s.fill(0, H - 2, W, 1, U' ', cDim);
        s.text(W - (int)pos.size() - 1, H - 2, pos, cDim);
    }
    void docKey(const Key& k) {
        Editor& e = *S.doc;
        int rows = std::max(1, H - 5);
        bool sh = k.shift;
        if (k.vk == FK(10)) {
            eatChar = true;
            openFeatures({{"Save document", [this] { saveDoc(false); }},
                          {"Save as...", [this] { saveDoc(true); }},
                          {"Print", [this] { printDoc(); }},
                          {"Search and replace", [this] { replaceDoc(); }},
                          {"Count words", [this] {
                               App::WordStats st = A.wordStats(*S.doc);
                               msg = itou(st.words) + U(" words, ") + itou(st.chars) + U(" characters");
                           }},
                          {"Bold (highlighted text)", [this] { S.doc->toggleAttr(A_BOLD); }},
                          {"Underline (highlighted text)", [this] { S.doc->toggleAttr(A_UNDER); }},
                          {"Return to Main menu", [this] { leaveDoc(); }}});
            return;
        }
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            leaveDoc();
            return;
        }
        if (k.vk == FK(1)) {
            helpFrom = scr;
            scr = SC_HELP;
            return;
        }
        if (k.ctrl) {
            switch (k.vk) {
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: e.docHome(sh); return;
                case VK_END: e.docEnd(sh); return;
                case 'C': A.copy(e); eatChar = true; return;
                case 'X': A.cut(e); eatChar = true; return;
                case 'V': A.paste(e); eatChar = true; return;
                case 'Z': e.undo(); eatChar = true; return;
                case 'B': e.toggleAttr(A_BOLD); eatChar = true; return;
                case 'U': e.toggleAttr(A_UNDER); eatChar = true; return;
                case 'Y': e.delLine(); eatChar = true; return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: e.left(sh); break;
            case VK_RIGHT: e.right(sh); break;
            case VK_UP: e.up(sh); break;
            case VK_DOWN: e.down(sh); break;
            case VK_HOME: e.lineHome(sh); break;
            case VK_END: e.lineEnd(sh); break;
            case VK_PRIOR: e.pageUp(rows, sh); break;
            case VK_NEXT: e.pageDown(rows, sh); break;
            case VK_RETURN: eatChar = true; e.newline(); break;
            case VK_BACK: eatChar = true; if (e.hasSel()) e.deleteSel(); else e.backspace(); break;
            case VK_DELETE: if (e.hasSel()) e.deleteSel(); else e.del(); break;
            case VK_INSERT: e.overwrite = !e.overwrite; break;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); break;
            default: break;
        }
    }
    void saveDoc(bool as) {
        if (S.docPath.empty() || as) {
            ask(U("Save the document as: "), fromW(S.docPath.empty() ? fcDir() + L"\\" : S.docPath), [this](const std::u32string& v) {
                std::wstring p = A.fullPath(toW(v));
                if (p.empty()) return;
                if (extOf(p).empty()) p += L".txt";
                S.docPath = p;
                saveDoc(false);
            });
            pr.fresh = false;
            return;
        }
        std::wstring e;
        if (A.save(*S.doc, S.docPath, e)) msg = U("Saved ") + fromW(S.docPath);
        else error(e);
    }
    void leaveDoc() {
        if (S.doc && S.doc->doc->dirty) {
            askKey(U("Save the document before leaving? (Y/N, Esc stays) "), [this](char32_t c) {
                if (c == U'Y') {
                    if (S.docPath.empty()) {
                        saveDoc(true);
                        return;
                    }
                    saveDoc(false);
                    showMain();
                } else if (c == U'N') {
                    S.doc->doc->dirty = false;
                    showMain();
                }
            });
            return;
        }
        showMain();
    }
    void printDoc() {
        Editor* e = A.newDoc();
        e->insertText(S.doc->doc->text(Pos{}, S.doc->doc->end()));
        e->doc->dirty = false;
        std::wstring err;
        int keep = A.curEd;
        if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
        A.closeDoc(A.curEd);
        A.selectDoc(std::min(keep, (int)A.eds.size() - 1));
    }
    void replaceDoc() {
        ask(U("Search for: "), S.doc->find.text, [this](const std::u32string& a) {
            if (a.empty()) return;
            ask(U("Replace with (Enter alone just finds): "), U(""), [this, a](const std::u32string& b) {
                Editor& e = *S.doc;
                e.find.text = a;
                e.find.backward = false;
                if (b.empty()) {
                    if (!e.findNext()) msg = U("Not found");
                    return;
                }
                e.find.repl = b;
                e.docHome(false);
                msg = itou(e.replaceAll()) + U(" replaced");
            });
        });
    }

    // ============================================================ databases
    void newDatabase() {
        ask(U("Name of the new database: "), fromW(fcDir() + L"\\"), [this](const std::u32string& v) {
            std::wstring p = A.fullPath(toW(v));
            if (p.empty()) return;
            if (extOf(p).empty()) p += L".fol";
            if (fileExists(p)) {
                error("That database exists: Get a file opens it");
                return;
            }
            S.db = fc::Db{};
            S.db.path = wToUtf8(p);
            S.haveDb = true;
            designForm(true);
        });
        pr.fresh = false;
    }
    bool openDb(const std::wstring& p) {
        fc::Db d;
        std::string err;
        if (!d.load(wToUtf8(p), err)) {
            error(err.c_str());
            return false;
        }
        S.db = d;
        S.haveDb = true;
        dbMenu();
        return true;
    }
    void saveDb() {
        std::string err;
        if (!S.db.save(err)) error(err.c_str());
        else msg = U("Saved ") + U8(S.db.path);
    }
    void askSaveDb(std::function<void()> then) {
        if (!S.db.dirty) {
            then();
            return;
        }
        askKey(U("Save the changes to the database? (Y/N, Esc stays) "), [this, then](char32_t c) {
            if (c == U'Y') {
                std::string err;
                if (!S.db.save(err)) {
                    error(err.c_str());
                    return;
                }
                then();
            } else if (c == U'N') {
                std::string err;
                if (!S.db.path.empty() && fileExists(utf8ToW(S.db.path))) S.db.load(S.db.path, err);  // back to the saved copy
                then();
            }
        });
    }

    // ---- form design: a free text screen
    std::vector<std::u32string> dLines;
    int dRow = 0, dCol = 0;
    bool dNew = false;
    void designForm(bool isNew) {
        dNew = isNew;
        dLines.clear();
        if (isNew) {
            dLines = {U(""), U("  Name:                                  Phone:"), U(""), U("  Address:"), U("  City:                  State:      Zip:"),
                      U(""), U("  Notes:")};
            hint = U("A form to start from: change it, then F10. Each Label: makes a field.");
        } else {
            for (auto& l : S.db.form) dLines.push_back(U8(l));
            hint.clear();
        }
        while ((int)dLines.size() < std::max(1, H - 4)) dLines.push_back(U(""));
        dRow = 1;
        dCol = 2;
        scr = SC_DESIGN;
    }
    void drawDesign(Screen& s) {
        s.text(1, 1, "FORM DESIGN", cLabel);
        for (int i = 0; i < (int)dLines.size() && 2 + i < H - 1; ++i) {
            s.text(0, 2 + i, dLines[i], cBg, W);
            // labels highlighted
            const std::u32string& l = dLines[i];
            for (int c = 0; c < (int)l.size(); ++c)
                if (l[c] == U':') {
                    int st = c - 1;
                    while (st > 0 && !(l[st] == U' ' && l[st - 1] == U' ')) --st;
                    for (int k = std::max(0, st); k <= c; ++k)
                        if (l[k] != U' ') s.attr(k, 2 + i, cLabel);
                }
        }
        s.curX = dCol;
        s.curY = 2 + dRow;
        s.curOn = pr.type == Prompt::NONE;
        s.curBlock = false;
    }
    void designKey(const Key& k) {
        int n = (int)dLines.size();
        std::u32string& l = dLines[dRow];
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                hint.clear();
                if (dNew) showMain();
                else dbMenu();
                return;
            case FK(10): {
                eatChar = true;
                std::vector<std::string> lines;
                for (auto& x : dLines) lines.push_back(S8(x));
                while (!lines.empty() && lines.back().find_first_not_of(' ') == std::string::npos) lines.pop_back();
                std::string err;
                if (!S.db.setForm(lines, err)) {
                    error(err.c_str());
                    return;
                }
                hint.clear();
                if (!S.db.save(err)) error(err.c_str());
                dbMenu();
                msg = U("The form has ") + itou((long long)S.db.fields.size()) + U(" fields");
                return;
            }
            case VK_UP: if (dRow > 0) --dRow; return;
            case VK_DOWN: if (dRow < n - 1) ++dRow; return;
            case VK_LEFT: if (dCol > 0) --dCol; return;
            case VK_RIGHT: if (dCol < 78) ++dCol; return;
            case VK_HOME: dCol = 0; return;
            case VK_END: dCol = (int)l.size(); return;
            case VK_RETURN:
                eatChar = true;
                if (dRow < n - 1) ++dRow;
                else dLines.push_back(U(""));
                dCol = 0;
                return;
            case VK_BACK:
                eatChar = true;
                if (dCol > 0) {
                    --dCol;
                    if (dCol < (int)l.size()) l.erase(dCol, 1);
                }
                return;
            case VK_DELETE:
                if (dCol < (int)l.size()) l.erase(dCol, 1);
                return;
            case VK_INSERT:
                if (k.ctrl || k.shift) dLines.insert(dLines.begin() + dRow, U(""));
                return;
            default:
                if (k.ctrl && k.vk == 'Y' && n > 1) {
                    dLines.erase(dLines.begin() + dRow);
                    dRow = std::min(dRow, (int)dLines.size() - 1);
                    eatChar = true;
                }
                return;
        }
    }
    void designChar(char32_t c) {
        if (c < 32) return;
        std::u32string& l = dLines[dRow];
        while ((int)l.size() < dCol) l += U' ';
        l.insert(l.begin() + dCol, c);
        if ((int)l.size() > 79) l.resize(79);
        if (dCol < 78) ++dCol;
    }

    // ---- the form: adding, searching, updating
    enum FormMode { FM_ADD, FM_CRIT, FM_SHOW };
    enum SearchFor { SR_UPDATE, SR_TABLE, SR_REMOVE, SR_REPORT };
    int fmode = FM_ADD, searchFor = SR_UPDATE;
    std::vector<std::u32string> fvals;
    int fField = 0, fcur = 0;
    std::vector<int> hits;
    int hit = 0;
    bool fChanged = false;
    void blankForm() {
        fvals.assign(S.db.fields.size(), U(""));
        fField = 0;
        fcur = 0;
        fChanged = false;
    }
    void addRecords() {
        fmode = FM_ADD;
        blankForm();
        scr = SC_FORM;
    }
    void startSearch(int what) {
        searchFor = what;
        fmode = FM_CRIT;
        blankForm();
        scr = SC_FORM;
        if (what == SR_TABLE) hint = U("Type what to look for (or nothing for every record), then F10 for the table");
        else if (what == SR_REMOVE) hint = U("Type what the records to REMOVE contain, then F10");
        else if (what == SR_REPORT) hint = U("Type what to look for (or nothing for every record), then F10 for the report");
        else hint.clear();
    }
    void showHit() {
        fmode = FM_SHOW;
        int r = hits[hit];
        fvals.clear();
        for (size_t i = 0; i < S.db.fields.size(); ++i) fvals.push_back(U8(i < S.db.recs[r].size() ? S.db.recs[r][i] : std::string()));
        fField = 0;
        fcur = (int)fvals[0].size();
        fChanged = false;
    }
    void storeHit() {
        if (fmode != FM_SHOW || !fChanged || hit >= (int)hits.size()) return;
        int r = hits[hit];
        for (size_t i = 0; i < fvals.size(); ++i) S.db.recs[r][i] = S8(fvals[i]);
        S.db.dirty = true;
        fChanged = false;
    }
    std::u32string formKeys() {
        if (fmode == FM_ADD) return U("F10 Add this record   Tab next field   Esc Database menu   F1 Help");
        if (fmode == FM_CRIT) return U("F10 Search   Tab next field   Esc Database menu");
        return U("F10 Next   F9 Previous   F7 Remove this record   Esc Database menu");
    }
    void drawForm(Screen& s) {
        std::u32string head = fmode == FM_ADD ? U("ADD RECORD ") + itou((long long)S.db.recs.size() + 1)
                              : fmode == FM_CRIT ? U("SEARCH SPECIFICATIONS")
                                                 : U("RECORD ") + itou(hit + 1) + U(" OF ") + itou((long long)hits.size()) + U(" FOUND");
        s.text(1, 1, head, cLabel);
        const fc::Db& d = S.db;
        int y0 = 2;
        for (int i = 0; i < (int)d.form.size() && y0 + i < H - 2; ++i) s.text(0, y0 + i, U8(d.form[i]), cBg, W);
        // labels in their colour
        for (const fc::Field& f : d.fields) {
            int y = y0 + f.line;
            if (y >= H - 2) continue;
            std::u32string line = U8(d.form[f.line]);
            int colon = f.col - 2;
            if (colon >= 0 && colon < (int)line.size() && line[colon] != U':') colon = f.col - 1;
            int st = colon;
            while (st > 0 && !(line[st - 1] == U' ' && st - 2 >= 0 && line[st - 2] == U' ') && st > 0) --st;
            for (int k = std::max(0, st); k <= colon && k < W; ++k)
                if (k < (int)line.size() && line[k] != U' ') s.attr(k, y, cLabel);
        }
        for (int i = 0; i < (int)d.fields.size(); ++i) {
            const fc::Field& f = d.fields[i];
            int y = y0 + f.line;
            if (y >= H - 2) continue;
            int w = std::min(f.width, W - f.col);
            bool on = i == fField;
            s.fill(f.col, y, w, 1, U' ', on ? cFieldOn : cField);
            std::u32string v = i < (int)fvals.size() ? fvals[i] : U("");
            int sc = on ? std::max(0, fcur - w + 1) : 0;
            s.text(f.col, y, v.substr(std::min((size_t)sc, v.size())), on ? cFieldOn : cField, w);
            if (on && pr.type == Prompt::NONE) {
                s.curX = f.col + fcur - sc;
                s.curY = y;
                s.curOn = true;
                s.curBlock = false;
            }
        }
    }
    void formKey(const Key& k) {
        int nf = (int)S.db.fields.size();
        if (nf == 0) {
            dbMenu();
            return;
        }
        std::u32string& v = fvals[fField];
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                storeHit();
                hint.clear();
                if (fmode == FM_ADD) {
                    bool any = false;
                    for (auto& x : fvals) any = any || !x.empty();
                    if (any) {
                        askYN(U("Add this record before leaving? (Y/N) "), [this](bool y) {
                            if (y) addCurrent();
                            dbMenu();
                        });
                        return;
                    }
                }
                dbMenu();
                return;
            case VK_TAB:
            case VK_RETURN:
            case VK_DOWN:
                eatChar = k.vk != VK_DOWN;
                fField = (fField + (k.shift && k.vk == VK_TAB ? nf - 1 : 1)) % nf;
                fcur = (int)fvals[fField].size();
                return;
            case VK_UP:
                fField = (fField + nf - 1) % nf;
                fcur = (int)fvals[fField].size();
                return;
            case VK_LEFT: if (fcur > 0) --fcur; return;
            case VK_RIGHT: if (fcur < (int)v.size()) ++fcur; return;
            case VK_HOME: fcur = 0; return;
            case VK_END: fcur = (int)v.size(); return;
            case VK_BACK:
                eatChar = true;
                if (fcur > 0) {
                    v.erase(--fcur, 1);
                    fChanged = true;
                }
                return;
            case VK_DELETE:
                if (fcur < (int)v.size()) {
                    v.erase(fcur, 1);
                    fChanged = true;
                }
                return;
            case FK(1): helpFrom = scr; scr = SC_HELP; return;
            case FK(10):
                eatChar = true;
                if (fmode == FM_ADD) {
                    addCurrent();
                    blankForm();
                    return;
                }
                if (fmode == FM_CRIT) {
                    runSearch();
                    return;
                }
                storeHit();
                if (hit + 1 < (int)hits.size()) {
                    ++hit;
                    showHit();
                } else {
                    msg = U("No more records match: Esc returns to the Database menu");
                }
                return;
            case FK(9):
                if (fmode == FM_SHOW && hit > 0) {
                    storeHit();
                    --hit;
                    showHit();
                }
                return;
            case FK(7):
                if (fmode != FM_SHOW) return;
                askYN(U("Remove this record? (Y/N) "), [this](bool y) {
                    if (!y) return;
                    int r = hits[hit];
                    S.db.recs.erase(S.db.recs.begin() + r);
                    S.db.dirty = true;
                    hits.erase(hits.begin() + hit);
                    for (int& h : hits)
                        if (h > r) --h;
                    if (hits.empty()) {
                        dbMenu();
                        msg = U("Record removed");
                        return;
                    }
                    hit = std::min(hit, (int)hits.size() - 1);
                    showHit();
                });
                return;
            default: return;
        }
    }
    void formChar(char32_t c) {
        if (c < 32 || fvals.empty()) return;
        std::u32string& v = fvals[fField];
        v.insert(v.begin() + fcur++, c);
        fChanged = true;
    }
    void addCurrent() {
        std::vector<std::string> r;
        bool any = false;
        for (auto& x : fvals) {
            r.push_back(S8(x));
            any = any || !x.empty();
        }
        if (!any) return;
        S.db.recs.push_back(r);
        S.db.dirty = true;
        msg = U("Record ") + itou((long long)S.db.recs.size()) + U(" added");
    }
    void runSearch() {
        std::vector<std::string> crit;
        for (auto& x : fvals) crit.push_back(S8(x));
        hits = S.db.search(crit);
        hint.clear();
        if (hits.empty()) {
            msg = U("No records match");
            return;
        }
        switch (searchFor) {
            case SR_UPDATE:
                hit = 0;
                showHit();
                return;
            case SR_TABLE:
                tRow = tCol = tTop = tLeft = 0;
                scr = SC_TABLE;
                return;
            case SR_REMOVE: {
                int n = (int)hits.size();
                askYN(U("Remove ") + itou(n) + U(" record") + (n == 1 ? U("") : U("s")) + U("? (Y/N) "), [this](bool y) {
                    if (!y) return;
                    for (int i = (int)hits.size() - 1; i >= 0; --i) S.db.recs.erase(S.db.recs.begin() + hits[i]);
                    S.db.dirty = true;
                    dbMenu();
                    msg = itou((long long)hits.size()) + U(" records removed");
                });
                return;
            }
            case SR_REPORT: report(); return;
        }
    }

    // ---- table view
    int tRow = 0, tCol = 0, tTop = 0, tLeft = 0;
    std::vector<int> colWidths() {
        std::vector<int> w;
        for (size_t f = 0; f < S.db.fields.size(); ++f) {
            int m = (int)U8(S.db.fields[f].name).size();
            for (int r : hits) m = std::max(m, (int)U8(S.db.recs[r][f]).size());
            w.push_back(std::min(m, 30) + 2);
        }
        return w;
    }
    void drawTable(Screen& s) {
        std::vector<int> w = colWidths();
        int rows = H - 5;
        if (tRow < tTop) tTop = tRow;
        if (tRow >= tTop + rows) tTop = tRow - rows + 1;
        if (tCol < tLeft) tLeft = tCol;
        for (;;) {
            int x = 0, last = tLeft - 1;
            for (int c = tLeft; c < (int)w.size(); ++c) {
                if (x + w[c] > W) break;
                x += w[c];
                last = c;
            }
            if (tCol <= last || tLeft >= tCol) break;
            ++tLeft;
        }
        s.text(1, 1, U("TABLE VIEW   ") + itou((long long)hits.size()) + U(" records"), cLabel);
        s.fill(0, 2, W, 1, U' ', cHead);
        int x = 0;
        std::vector<std::pair<int, int>> xs;
        for (int c = tLeft; c < (int)w.size() && x < W; ++c) {
            xs.push_back({c, x});
            s.text(x, 2, U8(S.db.fields[c].name), cHead, std::min(w[c] - 1, W - x));
            x += w[c];
        }
        for (int i = 0; i < rows && tTop + i < (int)hits.size(); ++i) {
            int r = hits[tTop + i];
            for (auto& p : xs) {
                bool on = tTop + i == tRow && p.first == tCol;
                int ww = std::min(w[p.first] - 1, W - p.second);
                if (on) s.fill(p.second, 3 + i, ww, 1, U' ', cFieldOn);
                s.text(p.second, 3 + i, U8(S.db.recs[r][p.first]), on ? cFieldOn : cBg, ww);
            }
        }
    }
    void tableKey(const Key& k) {
        int n = (int)hits.size(), nf = (int)S.db.fields.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; dbMenu(); return;
            case VK_UP: tRow = std::max(0, tRow - 1); return;
            case VK_DOWN: tRow = std::min(n - 1, tRow + 1); return;
            case VK_LEFT: tCol = std::max(0, tCol - 1); return;
            case VK_RIGHT:
            case VK_TAB: eatChar = true; tCol = std::min(nf - 1, tCol + 1); return;
            case VK_PRIOR: tRow = std::max(0, tRow - (H - 6)); return;
            case VK_NEXT: tRow = std::min(n - 1, tRow + (H - 6)); return;
            case VK_HOME: tRow = 0; tCol = 0; return;
            case VK_END: tRow = n - 1; return;
            case VK_RETURN:
                eatChar = true;
                hit = tRow;
                searchFor = SR_UPDATE;
                showHit();
                scr = SC_FORM;
                return;
            default: return;
        }
    }

    // ---- sort and report
    void sortAsk() {
        std::string list;
        for (auto& f : S.db.fields) list += (list.empty() ? "" : ", ") + f.name;
        ask(U8("Sort by which field? (" + list + ") "), U(""), [this](const std::u32string& v) {
            std::string nm = S8(v);
            bool desc = false;
            if (nm.size() > 2 && (nm.substr(nm.size() - 2) == " d" || nm.substr(nm.size() - 2) == " D")) {
                desc = true;
                nm = nm.substr(0, nm.size() - 2);
            }
            int f = S.db.field(nm);
            if (f < 0) {
                error("No field by that name (add  d  after it to sort descending)");
                return;
            }
            S.db.sort(f, desc);
            msg = U("Sorted by ") + U8(S.db.fields[f].name) + (desc ? U(", descending") : U(""));
        });
    }
    void report() {
        std::vector<int> w = colWidths();
        std::string out = "Report: " + wToUtf8(fileNameOf(utf8ToW(S.db.path))) + "   (" + std::to_string(hits.size()) + " records)\n\n";
        auto pad = [](const std::string& s, int n) {
            std::u32string u = fromUtf8(s);
            if ((int)u.size() > n) u.resize(n);
            while ((int)u.size() < n) u += U' ';
            return toUtf8(u);
        };
        std::string head, rule;
        for (size_t f = 0; f < S.db.fields.size(); ++f) {
            head += pad(S.db.fields[f].name, w[f]);
            rule += std::string(w[f] - 2, '-') + "  ";
        }
        out += head + "\n" + rule + "\n";
        for (int r : hits) {
            std::string line;
            for (size_t f = 0; f < S.db.fields.size(); ++f) line += pad(S.db.recs[r][f], w[f]);
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out += line + "\n";
        }
        Editor* e = A.newDoc();
        e->insertText(U8(out));
        e->docHome(false);
        e->doc->dirty = true;
        dbMenu();
        msg = U("The report is in a new RetroWrite document (Ctrl-Shift-L, a word processor, prints it)");
    }

    // ============================================================ spreadsheets
    int sc = 0, sr = 0, stop = 0, sleft = 0;
    bool smark = false;
    int smc = 0, smr = 0;
    bool sEditing = false;
    std::u32string sbuf;
    int scur = 0;
    void newSheet() {
        S.sheet.clear();
        S.sheetPath.clear();
        S.sheetDirty = false;
        S.haveSheet = true;
        sc = sr = stop = sleft = 0;
        scr = SC_SHEET;
    }
    bool openSheet(const std::wstring& p) {
        std::string data, err;
        if (!readAllW(p, data)) {
            error("Cannot read the file");
            return false;
        }
        sheet::Sheet s2;
        bool ok = extOf(p) == L".csv" ? s2.loadCSV(data, 0, 0, false) : s2.loadWK1(data, err);
        if (!ok) {
            error(err.empty() ? "Not a worksheet" : err.c_str());
            return false;
        }
        s2.recalc();
        S.sheet = s2;
        S.sheetPath = p;
        S.sheetDirty = false;
        S.haveSheet = true;
        sc = sr = stop = sleft = 0;
        scr = SC_SHEET;
        return true;
    }
    sheet::Range markRange() {
        if (!smark) return sheet::Range(sc, sr, sc, sr);
        return sheet::Range(std::min(smc, sc), std::min(smr, sr), std::max(smc, sc), std::max(smr, sr));
    }
    void drawSheet(Screen& s) {
        sheet::Sheet& sh = S.sheet;
        int x0 = 0, y0 = 2, rowW = 5, rows = H - 5;
        if (sr < stop) stop = sr;
        if (sr >= stop + rows) stop = sr - rows + 1;
        if (sc < sleft) sleft = sc;
        for (;;) {
            int cx = rowW, last = sleft - 1;
            for (int c = sleft; c < sheet::MAXCOL; ++c) {
                int cw = sh.colWidth(c);
                if (cw <= 0) continue;
                if (cx + cw > W) break;
                cx += cw;
                last = c;
            }
            if (sc <= last || sleft >= sc) break;
            ++sleft;
        }
        // the entry line
        std::string cell = sheet::cellName(sc, sr) + ": ";
        s.fill(0, 1, W, 1, U' ', cDim);
        if (sEditing) {
            int x = s.text(1, 1, U8(cell), cDim);
            s.text(1 + x, 1, sbuf, cBg, W - x - 2);
            s.curX = 1 + x + scur;
            s.curY = 1;
            s.curOn = pr.type == Prompt::NONE;
            s.curBlock = false;
        } else {
            s.text(1, 1, U8(cell + sh.contents(sc, sr)), cDim, W - 2);
        }
        std::vector<std::pair<int, int>> cols;
        int cx = x0 + rowW;
        for (int c = sleft; c < sheet::MAXCOL && cx < W; ++c) {
            int cw = sh.colWidth(c);
            if (cw <= 0) continue;
            cols.push_back({c, cx});
            cx += cw;
        }
        s.fill(0, y0, W, 1, U' ', cHead);
        for (auto& cp : cols) {
            std::string l = sheet::colName(cp.first);
            s.text(cp.second + (sh.colWidth(cp.first) - (int)l.size()) / 2, y0, l.c_str(), cHead);
        }
        sheet::Range mr = markRange();
        for (int i = 0; i < rows; ++i) {
            int r = stop + i, y = y0 + 1 + i;
            s.fill(0, y, rowW, 1, U' ', cHead);
            s.text(0, y, std::to_string(r + 1).c_str(), cHead);
            if (!cols.empty()) s.text(cols.front().second, y, U8(sh.rowText(r, cols.front().first, cols.back().first)), cBg, W - cols.front().second);
            for (auto& cp : cols) {
                bool on = (cp.first == sc && r == sr) || (smark && mr.contains(cp.first, r));
                if (!on) continue;
                int cw = std::min(sh.colWidth(cp.first), W - cp.second);
                for (int k = 0; k < cw; ++k) s.attr(cp.second + k, y, cField);
            }
        }
    }
    void sheetCommit() {
        sEditing = false;
        std::string t = S8(sbuf), err;
        if (t.empty()) S.sheet.erase(sc, sr);
        else if (!S.sheet.enter(sc, sr, t, err)) {
            error(err.empty() ? "Invalid entry" : err.c_str());
            sEditing = true;
            return;
        }
        S.sheet.changed();
        S.sheetDirty = true;
    }
    void sheetKey(const Key& k) {
        if (sEditing) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; sEditing = false; return;
                case VK_LEFT: if (scur > 0) --scur; return;
                case VK_RIGHT: if (scur < (int)sbuf.size()) ++scur; return;
                case VK_HOME: scur = 0; return;
                case VK_END: scur = (int)sbuf.size(); return;
                case VK_BACK: eatChar = true; if (scur > 0) sbuf.erase(--scur, 1); return;
                case VK_DELETE: if (scur < (int)sbuf.size()) sbuf.erase(scur, 1); return;
                case VK_RETURN:
                case VK_UP:
                case VK_DOWN:
                case VK_TAB:
                    eatChar = k.vk == VK_RETURN || k.vk == VK_TAB;
                    sheetCommit();
                    if (sEditing) return;
                    if (k.vk == VK_UP) sr = std::max(0, sr - 1);
                    else if (k.vk == VK_DOWN || k.vk == VK_RETURN) sr = std::min(sheet::MAXROW - 1, sr + 1);
                    else sc = std::min(sheet::MAXCOL - 1, sc + 1);
                    return;
                default: return;
            }
        }
        auto move = [&](int dc, int dr) {
            if (k.shift && !smark) {
                smark = true;
                smc = sc;
                smr = sr;
            } else if (!k.shift) {
                smark = false;
            }
            sc = std::clamp(sc + dc, 0, sheet::MAXCOL - 1);
            sr = std::clamp(sr + dr, 0, sheet::MAXROW - 1);
        };
        switch (k.vk) {
            case VK_LEFT: move(-1, 0); return;
            case VK_RIGHT: move(1, 0); return;
            case VK_UP: move(0, -1); return;
            case VK_DOWN: move(0, 1); return;
            case VK_PRIOR: move(0, -(H - 6)); return;
            case VK_NEXT: move(0, H - 6); return;
            case VK_HOME: move(-sc, -sr); return;
            case VK_TAB: eatChar = true; move(1, 0); return;
            case VK_DELETE:
                S.sheet.eraseRange(markRange());
                S.sheet.changed();
                S.sheetDirty = true;
                return;
            case FK(2):
                sEditing = true;
                sbuf = U8(S.sheet.contents(sc, sr));
                scur = (int)sbuf.size();
                return;
            case FK(1): helpFrom = scr; scr = SC_HELP; return;
            case VK_ESCAPE:
                eatChar = true;
                if (smark) {
                    smark = false;
                    return;
                }
                leaveSheet();
                return;
            case FK(10):
                eatChar = true;
                openFeatures({{"Save spreadsheet", [this] { saveSheet(false); }},
                              {"Save as...", [this] { saveSheet(true); }},
                              {"Recalculate", [this] { S.sheet.recalc(); }},
                              {"Format: currency 2", [this] { formatRange((uint8_t)(sheet::F_CURRENCY | 2)); }},
                              {"Format: fixed 2", [this] { formatRange((uint8_t)(sheet::F_FIXED | 2)); }},
                              {"Format: percent 1", [this] { formatRange((uint8_t)(sheet::F_PERCENT | 1)); }},
                              {"Format: general", [this] { formatRange(sheet::F_GENERAL); }},
                              {"Column width...", [this] { widthAsk(); }},
                              {"Graph the highlighted range", [this] { graphMark(); }},
                              {"Return to Main menu", [this] { leaveSheet(); }}});
                return;
            default: return;
        }
    }
    void sheetChar(char32_t c) {
        if (c < 32) return;
        if (!sEditing) {
            sEditing = true;
            sbuf.clear();
            scur = 0;
        }
        sbuf.insert(sbuf.begin() + scur++, c);
    }
    void formatRange(uint8_t f) {
        S.sheet.formatRange(markRange(), f);
        S.sheetDirty = true;
    }
    void widthAsk() {
        ask(U("Column width: "), itou(S.sheet.colWidth(sc)), [this](const std::u32string& v) {
            int w = std::atoi(S8(v).c_str());
            if (w < 1 || w > 72) return;
            sheet::Range r = markRange();
            for (int c = r.c1; c <= r.c2; ++c) S.sheet.setWidth(c, w);
            S.sheetDirty = true;
        });
    }
    void saveSheet(bool as) {
        if (S.sheetPath.empty() || as) {
            ask(U("Save the spreadsheet as: "), fromW(S.sheetPath.empty() ? fcDir() + L"\\" : S.sheetPath), [this](const std::u32string& v) {
                std::wstring p = A.fullPath(toW(v));
                if (p.empty()) return;
                if (extOf(p).empty()) p += L".wk1";
                S.sheetPath = p;
                saveSheet(false);
            });
            pr.fresh = false;
            return;
        }
        std::string data = extOf(S.sheetPath) == L".csv" ? S.sheet.saveCSV(S.sheet.extent()) : S.sheet.saveWK1();
        if (writeAllW(S.sheetPath, data)) {
            S.sheetDirty = false;
            msg = U("Saved ") + fromW(S.sheetPath);
        } else {
            error("Cannot write the file");
        }
    }
    void leaveSheet() {
        if (S.sheetDirty) {
            askKey(U("Save the spreadsheet before leaving? (Y/N, Esc stays) "), [this](char32_t c) {
                if (c == U'Y') {
                    if (S.sheetPath.empty()) {
                        saveSheet(true);
                        return;
                    }
                    saveSheet(false);
                    showMain();
                } else if (c == U'N') {
                    S.sheetDirty = false;
                    showMain();
                }
            });
            return;
        }
        showMain();
    }

    // ============================================================ graphs
    void newGraph() {
        if (!S.haveSheet || S.sheet.empty()) {
            error("A graph draws numbers from a spreadsheet: open or create one, highlight the numbers, then F10 Graph");
            return;
        }
        if (!S.haveGraph) {
            sheet::Range e = S.sheet.extent();
            S.gRange = e;
            S.haveGraph = true;
        }
        scr = SC_GRAPH;
    }
    void graphMark() {
        sheet::Range r = markRange();
        if (r.cols() * r.rows() < 2) {
            error("Highlight the labels and numbers first (Shift+arrows)");
            return;
        }
        S.gRange = r;
        S.haveGraph = true;
        smark = false;
        scr = SC_GRAPH;
    }
    void drawGraph(Screen& s) {
        sheet::Sheet& sh = S.sheet;
        sheet::Range r = S.gRange;
        std::vector<std::string> labels;
        std::vector<std::vector<double>> ser;
        bool labelCol = true;
        for (int row = r.r1; row <= r.r2; ++row)
            if (sh.value(r.c1, row).t == sheet::V_NUM) labelCol = false;
        int first = labelCol && r.cols() > 1 ? r.c1 + 1 : r.c1;
        for (int row = r.r1; row <= r.r2; ++row) {
            sheet::Value v = sh.value(r.c1, row);
            labels.push_back(first > r.c1 && v.t == sheet::V_STR ? v.s : std::to_string(row - r.r1 + 1));
        }
        for (int c = first; c <= r.c2; ++c) {
            std::vector<double> v;
            for (int row = r.r1; row <= r.r2; ++row) {
                sheet::Value x = sh.value(c, row);
                v.push_back(x.t == sheet::V_NUM ? x.n : 0);
            }
            ser.push_back(v);
        }
        static const char* kinds[] = {"Bar graph", "Line graph", "Pie graph"};
        s.text(1, 1, U8(std::string(kinds[S.gKind]) + " of " + sheet::rangeName(r)), cLabel);
        if (ser.empty()) return;
        static const uint8_t col[] = {YELLOW, LIGHTGREEN, LIGHTCYAN, LIGHTRED, LIGHTMAGENTA, WHITE};
        int n = (int)labels.size();
        int px = 8, py = 3, pw = W - 12, ph = H - 8;
        if (S.gKind == 2) {
            double total = 0;
            for (double v : ser[0]) total += std::max(0.0, v);
            if (total <= 0) return;
            for (int i = 0; i < n && i < ph; ++i) {
                double share = std::max(0.0, ser[0][i]) / total;
                s.text(px, py + i, U8(labels[i]), cBg, 14);
                int len = (int)std::lround(share * (pw - 24));
                for (int k = 0; k < len; ++k) s.put(px + 16 + k, py + i, 0x2588, AT(col[i % 6], BLUE));
                char b[16];
                std::snprintf(b, sizeof b, " %.0f%%", share * 100);
                s.text(px + 16 + len, py + i, b, cBg);
            }
            return;
        }
        double mx = 0;
        for (auto& sv : ser)
            for (double v : sv) mx = std::max(mx, v);
        if (mx <= 0) mx = 1;
        char top[32];
        std::snprintf(top, sizeof top, "%g", mx);
        s.text(0, py, top, cBg);
        s.text(0, py + ph - 1, "0", cBg);
        for (int y = 0; y < ph; ++y) s.put(px - 1, py + y, 0x2502, cBg);
        for (int x = 0; x < pw; ++x) s.put(px + x, py + ph, 0x2500, cBg);
        int slot = std::max(1, pw / std::max(1, n));
        int ns = (int)ser.size();
        for (int i = 0; i < n; ++i) {
            int sx = px + i * slot;
            s.text(sx, py + ph + 1, U8(labels[i]), cBg, std::max(1, slot - 1));
            for (int k = 0; k < ns; ++k) {
                int hh = (int)std::lround(std::max(0.0, ser[k][i]) / mx * ph * 2);
                if (S.gKind == 1) {
                    int y = py + ph - 1 - std::max(0, hh - 1) / 2;
                    s.put(sx + slot / 2, std::clamp(y, py, py + ph - 1), k == 0 ? 0x25A0 : 0x25CF, AT(col[k % 6], BLUE));
                    continue;
                }
                int bw = std::max(1, (slot - 1) / ns), bx = sx + k * bw;
                for (int half = 0; half < hh; ++half) {
                    int y = py + ph - 1 - half / 2;
                    if (y < py) break;
                    for (int c = 0; c < bw; ++c) s.put(bx + c, y, half % 2 ? 0x2588 : 0x2584, AT(col[k % 6], BLUE));
                }
            }
        }
    }
    void graphKey(const Key& k) {
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            scr = S.haveSheet ? SC_SHEET : SC_MENU;
            return;
        }
        if (k.vk == FK(10)) {
            eatChar = true;
            openFeatures({{"Bar graph", [this] { S.gKind = 0; }},
                          {"Line graph", [this] { S.gKind = 1; }},
                          {"Pie graph", [this] { S.gKind = 2; }},
                          {"Print (as a table of values)", [this] { graphReport(); }},
                          {"Return to the spreadsheet", [this] { scr = SC_SHEET; }},
                          {"Return to Main menu", [this] { showMain(); }}});
        }
    }
    void graphReport() {
        std::vector<std::string> l = S.sheet.printLines(S.gRange, false);
        std::u32string t;
        for (auto& x : l) t += U8(x) + U("\n");
        Editor* e = A.newDoc();
        e->insertText(t);
        e->doc->dirty = true;
        msg = U("The graph's numbers are in a new RetroWrite document");
    }

    // ============================================================ access another computer
    void openComm() {
        Session::get().init(A.hwnd);
        scr = SC_COMM;
    }
    void drawComm(Screen& s) {
        Session& C = Session::get();
        C.init(A.hwnd);
        C.poll();
        int rows = H - 3;
        C.resize(W, rows);
        Terminal& t = C.term;
        for (int y = 0; y < rows && y < t.rows; ++y)
            for (int x = 0; x < W && x < t.cols; ++x) {
                const TCell& c = t.at(x, y);
                s.put(x, 1 + y, c.ch, c.at, c.fx);
            }
        if (feat < 0 && pr.type == Prompt::NONE && t.cursorOn) {
            s.curOn = true;
            s.curX = std::min(t.cx, W - 1);
            s.curY = 1 + t.cy;
            s.curBlock = false;
        }
        std::u32string st = C.online() ? U("Connected to ") + U8(C.connName + "  " + C.elapsed()) : C.dialing() ? U("Calling ") + U8(C.connName) : U("Not connected: F10, Dial");
        s.fill(0, H - 2, W, 1, U' ', cDim);
        s.text(1, H - 2, st, cDim, W - 2);
    }
    void commKey(const Key& k) {
        Session& C = Session::get();
        if (k.vk == VK_ESCAPE && !C.online()) {
            eatChar = true;
            if (C.dialing()) C.cancelDial();
            else showMain();
            return;
        }
        if (k.vk == FK(10)) {
            eatChar = true;
            openFeatures({{"Dial (a Telnet address or a directory entry)", [this] {
                               ask(U("Call: "), U(""), [this](const std::u32string& v) {
                                   Session& C2 = Session::get();
                                   std::string a = S8(v);
                                   if (a.empty()) return;
                                   for (int i = 0; i < (int)C2.book.entries.size(); ++i)
                                       if (upper(U8(C2.book.entries[i].name)) == upper(v)) {
                                           C2.dial(i);
                                           return;
                                       }
                                   C2.dialAddress(a, "Telnet");
                               });
                           }},
                          {"Hang up", [] { Session::get().hangup(); }},
                          {"Capture to a document", [this] {
                               Session& C2 = Session::get();
                               std::u32string t;
                               for (auto& line : C2.term.back) {
                                   std::u32string l;
                                   for (auto& c : line) l += c.ch;
                                   while (!l.empty() && l.back() == U' ') l.pop_back();
                                   t += l + U("\n");
                               }
                               for (int y = 0; y < C2.term.rows; ++y) t += C2.term.lineText(y) + U("\n");
                               Editor* e = A.newDoc();
                               e->insertText(t);
                               e->doc->dirty = true;
                               msg = U("The session so far is in a new RetroWrite document");
                           }},
                          {"Return to Main menu", [this] { showMain(); }}});
            return;
        }
        if (k.vk == VK_RETURN || k.vk == VK_BACK || k.vk == VK_TAB || k.vk == VK_ESCAPE) eatChar = true;
        if (C.online()) C.key(k.vk, k.shift, k.ctrl, k.alt);
    }

    // ============================================================ get / remove a file
    std::vector<std::wstring> files;
    std::wstring filesDir;
    int fSel = 0;
    bool removing = false;
    void listFiles(bool remove) {
        removing = remove;
        filesDir = fcDir();
        files.clear();
        for (const DirEntry& d : listDir(filesDir, L"*")) {
            if (d.dir) continue;
            std::wstring x = extOf(d.name);
            if (x == L".txt" || x == L".doc" || x == L".fol" || x == L".wk1" || x == L".csv") files.push_back(d.name);
        }
        std::sort(files.begin(), files.end());
        fSel = 0;
        scr = SC_FILES;
    }
    void getFile() { listFiles(false); }
    void removeFile() { listFiles(true); }
    void drawFiles(Screen& s) {
        int w = 56, h = std::min(H - 4, std::max(6, (int)files.size() + 5)), x = (W - w) / 2, y = 2;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        s.shadow(x, y, w, h);
        s.text(x + 2, y, removing ? " Remove a file " : " Get a file ", cBoxTitle);
        s.text(x + 2, y + 1, fromW(filesDir), cBox, w - 4);
        int rows = h - 4, top = std::max(0, fSel - rows + 1);
        for (int i = 0; i < rows && top + i < (int)files.size(); ++i) {
            bool on = top + i == fSel;
            std::wstring x2 = extOf(files[top + i]);
            const char* kind = x2 == L".fol" ? "database" : x2 == L".wk1" || x2 == L".csv" ? "spreadsheet" : "document";
            s.fill(x + 1, y + 2 + i, w - 2, 1, U' ', on ? cBoxHi : cBox);
            s.text(x + 2, y + 2 + i, fromW(files[top + i]), on ? cBoxHi : cBox, w - 18);
            s.text(x + w - 14, y + 2 + i, kind, on ? cBoxHi : cBox);
        }
        if (files.empty()) s.text(x + 2, y + 2, "(no files here yet)", cBox);
        s.text(x + 2, y + h - 1, " O: open another folder or file name ", cBoxTitle);
    }
    void filesKey(const Key& k) {
        int n = (int)files.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; showMain(); return;
            case VK_UP: fSel = std::max(0, fSel - 1); return;
            case VK_DOWN: fSel = std::min(n - 1, fSel + 1); return;
            case VK_RETURN: {
                eatChar = true;
                if (fSel >= n) return;
                std::wstring p = filesDir + L"\\" + files[fSel];
                if (removing) {
                    askYN(U("Remove ") + fromW(files[fSel]) + U(" from the disk? (Y/N) "), [this, p](bool y) {
                        if (!y) return;
                        if (!deleteFileW(p)) error("Cannot remove the file");
                        listFiles(true);
                    });
                    return;
                }
                openPath(p);
                return;
            }
            default: return;
        }
    }
    void filesChar(char32_t c) {
        if (upc(c) == U'O') {
            ask(U("File name: "), fromW(filesDir + L"\\"), [this](const std::u32string& v) {
                std::wstring p = A.fullPath(toW(v));
                if (p.empty()) return;
                if (removing) {
                    if (!deleteFileW(p)) error("Cannot remove the file");
                    showMain();
                    return;
                }
                openPath(p);
            });
            pr.fresh = false;
        }
    }
    void openPath(const std::wstring& p) {
        std::wstring x = extOf(p);
        if (x == L".fol") openDb(p);
        else if (x == L".wk1" || x == L".wks" || x == L".csv") openSheet(p);
        else loadDocument(p);
    }

    // ============================================================ help, exit
    void drawHelp(Screen& s) {
        const char* lines[] = {
            "FIRST CHOICE HELP",
            "",
            "Main menu: type a number, or the arrows and Enter. Esc goes back,",
            "  F10 continues (or opens Features), F1 shows this help.",
            "Documents: Shift+arrows highlight; Ctrl-B bold, Ctrl-U underline;",
            "  F10 Features: save, print, search and replace, count words.",
            "Databases: type the form - every Label: starts a field that runs",
            "  to the next label. Database menu: Add records (F10 adds each),",
            "  Search/update - type what to look for in the fields:",
            "    Smith  ..ton..  Sm..  >100  1/1/26->6/30/26  /Smith",
            "  F10 finds and goes to the next, F9 previous, F7 removes;",
            "  table view, sort (add  d  after the name for descending),",
            "  remove records, change the form, print a report.",
            "Spreadsheets: numbers, labels or formulas (+B2*2, @SUM(B2..B9));",
            "  F2 edits; Shift+arrows highlight; F10 Features: save (.WK1),",
            "  formats, widths, and Graph the highlighted range.",
            "Access another computer: F10 Dial a Telnet address or an entry",
            "  of the communications looks' dialing directory.",
            "",
            "Press any key to return.",
            nullptr};
        int w = std::min(W - 4, 78), h = std::min(H - 2, 27), x = (W - w) / 2, y = 1;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        for (int i = 0; lines[i] && i < h - 2; ++i) s.text(x + 2, y + 1 + i, lines[i], i == 0 ? cBoxTitle : cBox, w - 4);
    }
    void exitAsk() {
        askYN(U("Leave First Choice? (Y/N) "), [this](bool y) {
            if (!y) return;
            auto go = [this] { exitCheck(); };
            if (S.haveDb && S.db.dirty) {
                askSaveDb(go);
                return;
            }
            go();
        });
    }
};

}  // namespace

Theme* makeFirstChoiceTheme(App& a) { return new FirstChoiceTheme(a); }
