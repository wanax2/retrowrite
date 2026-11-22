// qanda.cpp - Q&A 4 (Symantec, 1985 / 1991): a forms database, a report writer, a word processor
// with mail merge, and the Intelligent Assistant that answers questions typed in English.
//
//   File        Design a file (type the form: every "Label:" is a field), Add data, Search/Update
//               (type what to find into the form: Smith, ..ton.., >100, 1/1/89->6/30/89, /Smith;
//               F10 next form, F9 previous, F3 delete, Alt+F6 the table view), Mass update,
//               Remove, Print (a quick list)
//   Report      Column/Sort Spec typed onto the form: 1, 2, 3 - columns in that order; AS / DS sort
//               ascending / descending; T totals, A averages, C counts (1,AS,T)
//   Write       a document (the RetroWrite editor) with a ruler; Print merges *Field* names with a
//               file - one letter per form
//   Assistant   "Ask me to do something": a question in English is said back ("Shall I do the
//               following? ...") and answered; Teach adds words it should know
//   Utilities   export a file, DOS facilities (XTree), the data directory
// Files live in %APPDATA%\RetroWrite\QA: CUSTOMER.DTF (RetroWrite's text form of a database
// under Q&A's extension) and LETTER.RTF, a merge letter.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include "fcdb.h"
#include "look.h"
#include "fileio.h"
#include "qaia.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::string up(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string padR(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s.resize(w);
    return s + std::string(w - s.size(), ' ');
}
std::string padL(std::string s, int w) {
    if ((int)s.size() >= w) return s.substr(0, w);
    return std::string(w - s.size(), ' ') + s;
}
std::wstring qaDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\QA";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void makeSamples(App& A) {
    std::wstring d = qaDir() + L"\\";
    std::string err;
    if (!fileExists(d + L"CUSTOMER.DTF")) {
        fc::Db db;
        db.setForm({"", "                          CUSTOMER RECORD", "",
                    "  Name: ", "  Company: ", "  Address: ", "  City:                    State:      Zip: ", "",
                    "  Phone: ", "  Balance:                 Last Order: ", "", "  Notes: "},
                   err);
        auto add = [&](std::vector<std::string> v) {
            v.resize(db.fields.size());
            db.recs.push_back(v);
        };
        // Name Company Address City State Zip Phone Balance Last Order Notes
        add({"Ann Smith", "Smith & Daughters", "40 High St", "Columbus", "OH", "43215", "(614) 555-0101", "1250.50", "03/14/89", "Pays in 30 days"});
        add({"Bob Grant", "Grant Hardware", "18 Lake Shore Dr", "Chicago", "IL", "60611", "(312) 555-0102", "310.00", "07/01/89", ""});
        add({"Lisa Park", "Park Design", "5 Euclid Ave", "Cleveland", "OH", "44115", "(216) 555-0103", "75.25", "11/20/88", "New account"});
        add({"Tom Reyes", "Reyes Imports", "77 Atlantic Ave", "Boston", "MA", "02110", "(617) 555-0104", "4410.75", "02/08/90", "Call before shipping"});
        add({"Joe Smyth", "Harbor Supply", "2 Harbor Rd", "Toledo", "OH", "43604", "(419) 555-0105", "980.00", "05/30/89", ""});
        add({"Nora Chen", "Cascade Lumber", "9 Harbor Way", "Seattle", "WA", "98101", "(206) 555-0106", "0", "06/17/88", "Inactive"});
        add({"Sam Ortiz", "Delta Air Parts", "77 Airport Rd", "Atlanta", "GA", "30320", "(404) 555-0107", "2205.00", "09/12/89", ""});
        add({"Ruth Klein", "Empire Printing", "301 Fifth Ave", "New York", "NY", "10016", "(212) 555-0108", "512.40", "01/22/90", "Prefers mail"});
        db.path = wToUtf8(d + L"CUSTOMER.DTF");
        db.save(err);
    }
    if (!fileExists(d + L"LETTER.RTF")) {
        Editor e(std::make_shared<Document>());
        e.insertText(U"*Name*\n*Company*\n*Address*\n*City*, *State*  *Zip*\n\nDear *Name*:\n\n"
                     U"Thank you for your business this year. Our records show a balance of $*Balance* on your account, "
                     U"and your last order was on *Last Order*.\n\nWe look forward to serving you again.\n\nSincerely,\n\n\nThe Sales Department\n");
        std::wstring werr;
        saveDocument(d + L"LETTER.RTF", FMT_RTF, *e.doc, werr, ENC_AUTO);
    }
}

struct MenuDef {
    std::string title;
    std::vector<std::pair<std::string, std::function<void()>>> items;   // "F - File" style labels
};

// ================================================================ the look
class QATheme : public LookBase {
public:
    explicit QATheme(App& a) : LookBase(a) {
        static bool once = false;
        if (!once) {
            once = true;
            makeSamples(A);
        }
        mainMenu();
    }
    const wchar_t* name() const override { return L"Q&A"; }
    bool idle() const override { return pr.type == Prompt::NONE && scr == S_MENU && menus.size() == 1; }
    bool requestClose() override {
        saveDb();
        exitCheck();
        return false;
    }

private:
    enum Scr { S_MENU, S_FORM, S_DESIGN, S_TABLE, S_WRITE, S_ASK, S_HELP };
    int scr = S_MENU, helpFrom = S_MENU;
    std::vector<MenuDef> menus;
    int menuSel = 0;
    // the database
    fc::Db db;
    std::string dbName;            // CUSTOMER
    qa::Assistant ia;
    // forms
    enum FMode { F_ADD, F_RETRIEVE, F_UPDATE, F_REMOVE_SPEC, F_MASS_SPEC, F_MASS_UPDATE, F_COLSPEC, F_REPORT_SPEC };
    int fmode = F_ADD;
    std::vector<std::string> vals;  // the form on the screen (one per field)
    int fsel = 0, fcaret = 0;
    std::vector<int> found;         // retrieved forms
    int fpos = 0;
    std::vector<std::string> spec;  // the retrieve spec
    std::string reportName;
    // the table / report screen
    std::vector<std::string> table;
    std::string tableTitle;
    int ttop = 0, tleft = 0;
    int tableFrom = S_MENU;
    // design
    std::vector<std::u32string> dlines;
    int drow = 0, dcol = 0;
    bool dNew = false;
    // write
    std::unique_ptr<Editor> wed;
    std::wstring wpath;
    // assistant
    std::u32string question;
    std::vector<std::string> answer;
    qa::Request lastReq;
    bool askConfirm = false;
    bool askFresh = false;
    std::wstring werr_;         // after an answer, typing starts a new question

    const uint8_t cBg = AT(WHITE, BLUE), cDim = AT(LIGHTGRAY, BLUE), cBox = AT(WHITE, BLUE), cSel = AT(BLACK, CYAN),
                  cKeys = AT(BLACK, CYAN), cTitle = AT(YELLOW, BLUE), cVal = AT(YELLOW, BLUE), cValOn = AT(BLACK, LIGHTGRAY),
                  cMsg = AT(WHITE, RED), cText = AT(LIGHTGRAY, BLUE);

    void errS(const std::string& s) { error(s.c_str()); }
    std::wstring dbPath(const std::string& n) { return qaDir() + L"\\" + utf8ToW(up(n)) + L".DTF"; }
    std::vector<std::string> filesWith(const wchar_t* ext) {
        std::vector<std::string> v;
        for (const DirEntry& d : listDir(qaDir(), std::wstring(L"*") + ext)) {
            if (d.dir) continue;
            std::wstring n = d.name;
            v.push_back(up(wToUtf8(n.substr(0, n.rfind(L'.')))));
        }
        std::sort(v.begin(), v.end());
        return v;
    }

    // ============================================================ menus
    void mainMenu() {
        menus.clear();
        menus.push_back({"Q&A MAIN MENU",
                         {{"F - File", [this] { fileMenu(); }},
                          {"R - Report", [this] { reportMenu(); }},
                          {"W - Write", [this] { writeMenu(); }},
                          {"A - Assistant", [this] { assistantMenu(); }},
                          {"U - Utilities", [this] { utilMenu(); }},
                          {"X - Exit Q&A", [this] { saveDb(); exitCheck(); }}}});
        menuSel = 0;
        scr = S_MENU;
    }
    void push(MenuDef m) {
        menus.push_back(std::move(m));
        menuSel = 0;
        scr = S_MENU;
    }
    void back() {
        if (menus.size() > 1) menus.pop_back();
        menuSel = 0;
        scr = S_MENU;
    }
    void fileMenu() {
        push({"FILE MENU",
              {{"D - Design file", [this] { withFile(true, [this] { startDesign(); }); }},
               {"A - Add data", [this] { withFile(false, [this] { startAdd(); }); }},
               {"S - Search/Update", [this] { withFile(false, [this] { startRetrieve(F_RETRIEVE); }); }},
               {"P - Print", [this] { withFile(false, [this] { quickList(); }); }},
               {"M - Mass update", [this] { withFile(false, [this] { startRetrieve(F_MASS_SPEC); }); }},
               {"R - Remove", [this] { withFile(false, [this] { startRetrieve(F_REMOVE_SPEC); }); }},
               {"C - Copy", [this] { withFile(false, [this] { copyFile(); }); }}}});
    }
    void reportMenu() {
        push({"REPORT MENU",
              {{"D - Design/Redesign a report", [this] { withFile(false, [this] { designReport(); }); }},
               {"P - Print a report", [this] { withFile(false, [this] { printReport(); }); }},
               {"R - Rename/Delete a report", [this] { withFile(false, [this] { deleteReport(); }); }}}});
    }
    void writeMenu() {
        push({"WRITE MENU",
              {{"T - Type/Edit", [this] { startWrite(); }},
               {"G - Get", [this] { getDoc(); }},
               {"S - Save", [this] { saveDoc(); }},
               {"P - Print (merges with a file)", [this] { printDoc(); }},
               {"C - Clear", [this] { clearDoc(); }}}});
    }
    void assistantMenu() {
        push({"ASSISTANT MENU",
              {{"A - Ask me to do something", [this] { withFile(false, [this] { startAsk(); }); }},
               {"T - Teach me about your database", [this] { withFile(false, [this] { teach(); }); }},
               {"G - Get acquainted", [this] { withFile(false, [this] { acquaint(); }); }}}});
    }
    void utilMenu() {
        push({"UTILITIES MENU",
              {{"E - Export a file (ASCII, comma separated)", [this] { withFile(false, [this] { exportFile(); }); }},
               {"D - DOS file facilities", [this] { A.switchTheme(TH_XTREE); }},
               {"S - Show the data directory", [this] { say(U("Data directory: ") + fromW(qaDir())); }}}});
    }
    // ask for the file (a .DTF), then do it
    void withFile(bool allowNew, std::function<void()> then) {
        std::vector<std::string> fl = filesWith(L".DTF");
        std::string list;
        for (auto& f : fl) list += (list.empty() ? "" : "  ") + f;
        say(U8("Files: " + list));
        ask(U("File name: "), U8(dbName.empty() ? (fl.empty() ? std::string("") : fl[0]) : dbName), [this, allowNew, then](const std::u32string& v) {
            msg.clear();
            std::string n = up(trim(S8(v)));
            size_t dot = n.find('.');
            if (dot != std::string::npos) n.resize(dot);
            if (n.empty()) return;
            if (n != dbName) {
                saveDb();
                if (fileExists(dbPath(n))) {
                    fc::Db d;
                    std::string err;
                    if (!d.load(wToUtf8(dbPath(n)), err)) {
                        errS(err);
                        return;
                    }
                    db = d;
                } else {
                    if (!allowNew) {
                        errS("File " + n + ".DTF not found (Design file makes a new one)");
                        return;
                    }
                    db = fc::Db{};
                    db.path = wToUtf8(dbPath(n));
                }
                dbName = n;
                ia = qa::Assistant{};
                if (!ia.load(wToUtf8(qaDir() + L"\\" + utf8ToW(n) + L".IA"))) ia.defaultSynonyms(db);
            }
            then();
        });
    }
    void saveDb() {
        if (dbName.empty() || !db.dirty) return;
        std::string err;
        if (!db.save(err)) errS(err);
    }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBg);
        s.curOn = false;
        switch (scr) {
            case S_MENU: drawMenus(s); break;
            case S_FORM: drawForm(s); break;
            case S_DESIGN: drawDesign(s); break;
            case S_TABLE: drawTable(s); break;
            case S_WRITE: drawWrite(s); break;
            case S_ASK: drawAsk(s); break;
            case S_HELP: drawHelp(s); break;
        }
        if (pr.type != Prompt::NONE) {
            int w = std::min(W - 4, std::max(60, (int)pr.label.size() + 30)), x = (W - w) / 2, y = H - 6;
            s.fill(x, y, w, 3, U' ', cSel);
            s.box(x, y, w, 3, cSel, true);
            drawPrompt(s, x + 2, y + 1, cSel, AT(WHITE, BLACK), w - 4);
        }
        if (!msg.empty()) {
            s.fill(0, H - 2, W, 1, U' ', cMsg);
            s.text(1, H - 2, fitMsg(msg, W - 2), cMsg, W - 2);
        }
    }

private:
    void keys(Screen& s, const std::string& k) {
        s.fill(0, H - 1, W, 1, U' ', cKeys);
        s.text(1, H - 1, U8(k), cKeys, W - 2);
    }
    void drawMenus(Screen& s) {
        for (size_t i = 0; i < menus.size(); ++i) {
            const MenuDef& m = menus[i];
            int w = 34;
            for (auto& it : m.items) w = std::max(w, (int)it.first.size() + 10);
            int h = (int)m.items.size() + 4;
            int x = (W - w) / 2 + (int)i * 4 - (int)(menus.size() - 1) * 2, y = std::max(2, (H - h) / 2 - 2 + (int)i * 2);
            bool top = i + 1 == menus.size();
            s.fill(x, y, w, h, U' ', cBox);
            s.box(x, y, w, h, cBox, true);
            if (i) s.shadow(x, y, w, h);
            std::string t = " " + m.title + " ";
            s.text(x + (w - (int)t.size()) / 2, y, U8(t), cTitle);
            for (int k = 0; k < (int)m.items.size(); ++k) {
                bool on = top && k == menuSel;
                uint8_t at = on ? cSel : cBox;
                s.fill(x + 3, y + 2 + k, w - 6, 1, U' ', at);
                s.text(x + 5, y + 2 + k, U8(m.items[k].first), at, w - 8);
                if (!on) s.put(x + 5, y + 2 + k, (char32_t)m.items[k].first[0], cTitle);
            }
        }
        if (menus.size() == 1) {
            const char* t = "Q&A - the database that understands English";
            s.text((W - (int)std::strlen(t)) / 2, H - 4, t, cDim);
        }
        keys(s, menus.size() == 1 ? "Esc-Exit    F1-Help    ◄┘-Continue" : "Esc-Exit    F1-Help    ◄┘-Continue");
        if (!dbName.empty()) s.text(W - (int)dbName.size() - 6, H - 1, U8(dbName + ".DTF"), cKeys);
    }

    // ------------------------------------------------------------ forms
    void loadVals(int rec) {
        vals.assign(db.fields.size(), "");
        if (rec >= 0 && rec < (int)db.recs.size()) vals = db.recs[rec];
        vals.resize(db.fields.size());
        fsel = 0;
        fcaret = vals.empty() ? 0 : (int)U8(vals[0]).size();
    }
    void startAdd() {
        if (db.fields.empty()) {
            error("Design the file first");
            return;
        }
        fmode = F_ADD;
        loadVals(-1);
        scr = S_FORM;
    }
    void startRetrieve(int mode) {
        if (db.fields.empty()) {
            error("Design the file first");
            return;
        }
        fmode = mode;
        loadVals(-1);
        scr = S_FORM;
    }
    std::string modeLine() {
        switch (fmode) {
            case F_ADD: return "Adding Form " + std::to_string(db.recs.size() + 1);
            case F_RETRIEVE: return "Retrieve Spec";
            case F_REMOVE_SPEC: return "Retrieve Spec for Remove";
            case F_MASS_SPEC: return "Retrieve Spec for Mass Update";
            case F_MASS_UPDATE: return "Update Spec";
            case F_COLSPEC: return "Column/Sort Spec for " + reportName;
            case F_REPORT_SPEC: return "Retrieve Spec for " + reportName;
            case F_UPDATE: return "Retrieved form " + std::to_string(fpos + 1) + " of " + std::to_string(found.size());
        }
        return "";
    }
    void drawForm(Screen& s) {
        int y0 = 1;
        for (int i = 0; i < (int)db.form.size() && y0 + i < H - 3; ++i) s.text(0, y0 + i, U8(db.form[i]), cBg, W);
        for (int f = 0; f < (int)db.fields.size(); ++f) {
            const fc::Field& fd = db.fields[f];
            int y = y0 + fd.line;
            if (y >= H - 3) continue;
            int w = std::min(fd.width, W - fd.col - 1);
            bool on = f == fsel && pr.type == Prompt::NONE;
            uint8_t at = on ? cValOn : cVal;
            s.fill(fd.col, y, w, 1, U' ', at);
            std::u32string v = U8(vals[f]);
            int sc = on ? std::max(0, fcaret - w + 1) : 0;
            s.text(fd.col, y, v.substr(std::min((size_t)sc, v.size())), at, w);
            if (on) {
                s.curX = fd.col + fcaret - sc;
                s.curY = y;
                s.curOn = true;
                s.curBlock = false;
            }
        }
        // the status line
        s.fill(0, H - 2, W, 1, U' ', cSel);
        s.text(1, H - 2, U8(dbName + ".DTF   " + modeLine()), cSel, W - 30);
        std::string tot = "Total Forms: " + std::to_string(db.recs.size());
        s.text(W - (int)tot.size() - 2, H - 2, U8(tot), cSel);
        std::string k;
        switch (fmode) {
            case F_ADD: k = "Esc-Exit F1-Help F10-Add next  Shift-F10-Add+exit  Ctrl-F4-Clear"; break;
            case F_UPDATE: k = "Esc-Exit F3-Delete F9-Prev F10-Next Alt-F6-Table Shift-F10-Save+exit"; break;
            case F_COLSPEC: k = "Esc-Exit  F1-Help  Type 1,2,3 for columns; AS/DS sort; T total  F10-Continue"; break;
            case F_MASS_UPDATE: k = "Esc-Exit  Type the new values into the fields to change  F10-Continue"; break;
            default: k = "Esc-Exit F1-Help F10-Continue  e.g. Smith ..ton.. >100 1/1/89->6/30/89 /Smith"; break;
        }
        keys(s, k);
    }
    void storeForm() {
        if (fmode == F_ADD) {
            bool any = false;
            for (auto& v : vals) any = any || !trim(v).empty();
            if (!any) return;
            db.recs.push_back(vals);
            db.dirty = true;
        } else if (fmode == F_UPDATE && fpos < (int)found.size()) {
            if (db.recs[found[fpos]] != vals) {
                db.recs[found[fpos]] = vals;
                db.dirty = true;
            }
        }
    }
    void formContinue() {
        switch (fmode) {
            case F_ADD:
                storeForm();
                saveDb();
                loadVals(-1);
                return;
            case F_RETRIEVE:
                spec = vals;
                found = db.search(spec);
                if (found.empty()) {
                    error("No forms match your request");
                    return;
                }
                fmode = F_UPDATE;
                fpos = 0;
                loadVals(found[0]);
                return;
            case F_UPDATE:
                storeForm();
                if (fpos + 1 < (int)found.size()) {
                    ++fpos;
                    loadVals(found[fpos]);
                } else say(U("This is the last form"));
                return;
            case F_REMOVE_SPEC: {
                std::vector<int> f = db.search(vals);
                if (f.empty()) {
                    error("No forms match your request");
                    return;
                }
                askYN(U8(std::to_string(f.size()) + " forms will be removed. Are you sure? (Y/N) "), [this, f](bool y) {
                    if (!y) return;
                    std::vector<int> v = f;
                    std::sort(v.rbegin(), v.rend());
                    for (int i : v) db.recs.erase(db.recs.begin() + i);
                    db.dirty = true;
                    saveDb();
                    back();
                    say(U8(std::to_string(f.size()) + " forms removed"));
                });
                return;
            }
            case F_MASS_SPEC:
                spec = vals;
                found = db.search(spec);
                if (found.empty()) {
                    error("No forms match your request");
                    return;
                }
                fmode = F_MASS_UPDATE;
                loadVals(-1);
                say(U8(std::to_string(found.size()) + " forms will be updated: type the new values"));
                return;
            case F_MASS_UPDATE: {
                std::vector<std::string> upd = vals;
                askYN(U8("Update " + std::to_string(found.size()) + " forms? (Y/N) "), [this, upd](bool y) {
                    if (!y) return;
                    for (int r : found)
                        for (size_t f = 0; f < upd.size(); ++f)
                            if (!trim(upd[f]).empty()) db.recs[r][f] = trim(upd[f]) == "\"\"" ? "" : trim(upd[f]);
                    db.dirty = true;
                    saveDb();
                    scr = S_MENU;
                    say(U8(std::to_string(found.size()) + " forms updated"));
                });
                return;
            }
            case F_REPORT_SPEC:
                spec = vals;
                fmode = F_COLSPEC;
                loadVals(-1);
                loadColSpec();
                fcaret = vals.empty() ? 0 : (int)U8(vals[0]).size();
                return;
            case F_COLSPEC:
                saveReportSpec();
                runReport();
                return;
        }
    }
    void formKey(const Key& k) {
        int nf = (int)db.fields.size();
        std::u32string v = U8(vals[fsel]);
        auto setV = [&](const std::u32string& x) { vals[fsel] = S8(x); };
        if (k.vk == FK(10)) {
            eatChar = true;
            if (k.shift) {
                if (fmode == F_ADD) {
                    storeForm();
                    saveDb();
                } else if (fmode == F_UPDATE) {
                    storeForm();
                    saveDb();
                }
                scr = S_MENU;
                return;
            }
            formContinue();
            return;
        }
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            if (fmode == F_UPDATE) {
                storeForm();
                saveDb();
            }
            scr = S_MENU;
            return;
        }
        if (fmode == F_UPDATE) {
            if (k.vk == FK(9)) {
                storeForm();
                if (fpos > 0) loadVals(found[--fpos]);
                return;
            }
            if (k.vk == FK(3)) {
                askYN(U("Delete this form? (Y/N) "), [this](bool y) {
                    if (!y) return;
                    int r = found[fpos];
                    db.recs.erase(db.recs.begin() + r);
                    db.dirty = true;
                    found.erase(found.begin() + fpos);
                    for (auto& x : found)
                        if (x > r) --x;
                    if (found.empty()) {
                        saveDb();
                        scr = S_MENU;
                        return;
                    }
                    fpos = std::min(fpos, (int)found.size() - 1);
                    loadVals(found[fpos]);
                });
                return;
            }
            if (k.alt && k.vk == FK(6)) {
                storeForm();
                showTable(found, {}, "Table view - " + dbName, S_FORM);
                return;
            }
        }
        if (k.ctrl && k.vk == FK(4)) {
            vals[fsel].clear();
            fcaret = 0;
            return;
        }
        switch (k.vk) {
            case VK_TAB:
            case VK_RETURN:
            case VK_DOWN:
                eatChar = k.vk != VK_DOWN;
                fsel = (fsel + (k.shift ? nf - 1 : 1)) % nf;
                fcaret = (int)U8(vals[fsel]).size();
                return;
            case VK_UP:
                fsel = (fsel + nf - 1) % nf;
                fcaret = (int)U8(vals[fsel]).size();
                return;
            case VK_LEFT: if (fcaret > 0) --fcaret; return;
            case VK_RIGHT: if (fcaret < (int)v.size()) ++fcaret; return;
            case VK_HOME: fcaret = 0; return;
            case VK_END: fcaret = (int)v.size(); return;
            case VK_BACK:
                eatChar = true;
                if (fcaret > 0) {
                    v.erase(--fcaret, 1);
                    setV(v);
                }
                return;
            case VK_DELETE:
                if (fcaret < (int)v.size()) {
                    v.erase(fcaret, 1);
                    setV(v);
                }
                return;
        }
    }
    void formChar(char32_t c) {
        if (c < 32) return;
        std::u32string v = U8(vals[fsel]);
        v.insert(v.begin() + std::min(fcaret, (int)v.size()), c);
        ++fcaret;
        vals[fsel] = S8(v);
    }

    // ------------------------------------------------------------ designing a file
    void startDesign() {
        dlines.clear();
        dNew = db.fields.empty();
        if (dNew) dlines = {U"", U"  Name: ", U"  Address: ", U"  City:                    State:      Zip: ", U"  Phone: "};
        else
            for (auto& l : db.form) dlines.push_back(U8(l));
        if (dlines.empty()) dlines.push_back(U"");
        drow = dcol = 0;
        scr = S_DESIGN;
    }
    void drawDesign(Screen& s) {
        for (int i = 0; i < (int)dlines.size() && 1 + i < H - 3; ++i) s.text(0, 1 + i, dlines[i], cBg, W);
        // the fields it will make, underlined in yellow
        std::vector<std::string> L;
        for (auto& l : dlines) L.push_back(S8(l));
        for (const fc::Field& f : fc::parseForm(L)) {
            int y = 1 + f.line;
            if (y >= H - 3) continue;
            for (int x = f.col; x < std::min(W, f.col + std::min(f.width, 60)); ++x) s.attr(x, y, AT(BLACK, CYAN));
        }
        s.curX = std::min(dcol, W - 1);
        s.curY = 1 + drow;
        s.curOn = pr.type == Prompt::NONE;
        s.curBlock = false;
        s.fill(0, H - 2, W, 1, U' ', cSel);
        s.text(1, H - 2, U8((dNew ? "Designing a new form for " : "Redesigning ") + dbName + ".DTF   Line " + std::to_string(drow + 1)), cSel, W - 2);
        keys(s, "End each field's name with a colon (Name:)   Esc-Exit   F10-Save the form");
    }
    void designKey(const Key& k) {
        std::u32string& l = dlines[drow];
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                askYN(U("Leave without saving the form? (Y/N) "), [this](bool y) {
                    if (y) back();
                });
                return;
            case FK(10): {
                std::vector<std::string> L;
                for (auto& x : dlines) {
                    std::string s8 = S8(x);
                    L.push_back(s8);
                }
                std::string err;
                if (!db.setForm(L, err)) {
                    errS(err);
                    return;
                }
                db.path = wToUtf8(dbPath(dbName));
                db.dirty = true;
                saveDb();
                ia.defaultSynonyms(db);
                scr = S_MENU;
                say(U8("Form saved: " + std::to_string(db.fields.size()) + " fields"));
                return;
            }
            case VK_UP: if (drow > 0) --drow; return;
            case VK_DOWN:
                if (drow + 1 < (int)dlines.size()) ++drow;
                else if (drow + 1 < H - 4) {
                    dlines.push_back(U"");
                    ++drow;
                }
                return;
            case VK_LEFT: if (dcol > 0) --dcol; return;
            case VK_RIGHT: if (dcol < W - 2) ++dcol; return;
            case VK_HOME: dcol = 0; return;
            case VK_END: dcol = (int)l.size(); return;
            case VK_RETURN:
                eatChar = true;
                if (drow + 1 >= H - 4) return;
                {
                    std::u32string rest = dcol < (int)l.size() ? l.substr(dcol) : U"";
                    if (dcol < (int)l.size()) l.resize(dcol);
                    dlines.insert(dlines.begin() + drow + 1, rest);
                }
                ++drow;
                dcol = 0;
                return;
            case VK_BACK:
                eatChar = true;
                if (dcol > 0) {
                    if (dcol <= (int)l.size()) l.erase(dcol - 1, 1);
                    --dcol;
                } else if (drow > 0) {
                    dcol = (int)dlines[drow - 1].size();
                    dlines[drow - 1] += l;
                    dlines.erase(dlines.begin() + drow);
                    --drow;
                }
                return;
            case VK_DELETE:
                if (dcol < (int)l.size()) l.erase(dcol, 1);
                else if (drow + 1 < (int)dlines.size()) {
                    l += dlines[drow + 1];
                    dlines.erase(dlines.begin() + drow + 1);
                }
                return;
        }
    }
    void designChar(char32_t c) {
        if (c < 32) return;
        std::u32string& l = dlines[drow];
        if ((int)l.size() < dcol) l.resize(dcol, U' ');
        l.insert(l.begin() + dcol, c);
        ++dcol;
    }

    // ------------------------------------------------------------ tables (reports, the IA, quick lists)
    void showTable(const std::vector<int>& rows, std::vector<int> cols, const std::string& title, int from) {
        if (cols.empty())
            for (int f = 0; f < (int)db.fields.size(); ++f) cols.push_back(f);
        std::vector<int> w;
        for (int f : cols) {
            int x = (int)db.fields[f].name.size();
            for (int r : rows) x = std::max(x, (int)U8(db.recs[r][f]).size());
            w.push_back(std::min(x, 30));
        }
        table.clear();
        std::string head, rule;
        for (size_t i = 0; i < cols.size(); ++i) {
            head += padR(db.fields[cols[i]].name, w[i]) + "  ";
            rule += std::string(w[i], '-') + "  ";
        }
        table.push_back(head);
        table.push_back(rule);
        for (int r : rows) {
            std::string l;
            for (size_t i = 0; i < cols.size(); ++i) {
                double d;
                std::string v = db.recs[r][cols[i]];
                l += (qa::numberOf(v, d) ? padL(trim(v), w[i]) : padR(v, w[i])) + "  ";
            }
            table.push_back(l);
        }
        tableTitle = title;
        ttop = tleft = 0;
        tableFrom = from;
        scr = S_TABLE;
    }
    void drawTable(Screen& s) {
        s.text(1, 1, U8(tableTitle), cTitle, W - 2);
        int rows = H - 5;
        ttop = std::clamp(ttop, 0, std::max(0, (int)table.size() - rows));
        for (int i = 0; i < rows && ttop + i < (int)table.size(); ++i) {
            const std::string& l = table[ttop + i];
            s.text(1, 3 + i, U8(tleft < (int)l.size() ? l.substr(tleft) : ""), ttop + i == 0 ? cTitle : cBg, W - 2);
        }
        keys(s, "Esc-Exit   ↑↓ PgUp PgDn ←→ to scroll   F2-Print");
    }
    void quickList() {
        std::vector<int> all;
        for (int i = 0; i < (int)db.recs.size(); ++i) all.push_back(i);
        showTable(all, {}, "Print - all the forms of " + dbName + ".DTF", S_MENU);
    }
    void printTable() {
        std::u32string t = U8(tableTitle) + U"\n\n";
        for (auto& l : table) t += U8(l) + U"\n";
        Editor* e = A.newDoc();
        e->insertText(t);
        e->doc->dirty = false;
        std::wstring err;
        if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
        A.closeDoc(A.curEd);
    }

    // ------------------------------------------------------------ reports
    // a report's specs: <DB>.RPT lines "REPORT name", "R field\tspec", "C field\tspec"
    std::wstring rptPath() { return qaDir() + L"\\" + utf8ToW(dbName) + L".RPT"; }
    std::map<std::string, std::pair<std::vector<std::string>, std::vector<std::string>>> readReports() {
        std::map<std::string, std::pair<std::vector<std::string>, std::vector<std::string>>> m;
        FILE* f = _wfopen(rptPath().c_str(), L"rb");
        if (!f) return m;
        char buf[1024];
        std::string cur;
        while (std::fgets(buf, sizeof buf, f)) {
            std::string l = buf;
            while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
            if (l.compare(0, 7, "REPORT ") == 0) {
                cur = l.substr(7);
                m[cur].first.assign(db.fields.size(), "");
                m[cur].second.assign(db.fields.size(), "");
                continue;
            }
            if (cur.empty() || l.size() < 3) continue;
            size_t tab = l.find('\t');
            if (tab == std::string::npos) continue;
            int fi = db.field(l.substr(2, tab - 2));
            if (fi < 0) continue;
            (l[0] == 'R' ? m[cur].first : m[cur].second)[fi] = l.substr(tab + 1);
        }
        std::fclose(f);
        return m;
    }
    void writeReports(const std::map<std::string, std::pair<std::vector<std::string>, std::vector<std::string>>>& m) {
        FILE* f = _wfopen(rptPath().c_str(), L"wb");
        if (!f) return;
        for (auto& kv : m) {
            std::fprintf(f, "REPORT %s\r\n", kv.first.c_str());
            for (size_t i = 0; i < db.fields.size(); ++i) {
                if (i < kv.second.first.size() && !kv.second.first[i].empty())
                    std::fprintf(f, "R %s\t%s\r\n", db.fields[i].name.c_str(), kv.second.first[i].c_str());
                if (i < kv.second.second.size() && !kv.second.second[i].empty())
                    std::fprintf(f, "C %s\t%s\r\n", db.fields[i].name.c_str(), kv.second.second[i].c_str());
            }
        }
        std::fclose(f);
    }
    void designReport() {
        auto m = readReports();
        std::string list;
        for (auto& kv : m) list += (list.empty() ? "" : "  ") + kv.first;
        say(U8("Reports: " + (list.empty() ? std::string("(none yet)") : list)));
        ask(U("Report name: "), U"", [this](const std::u32string& v) {
            msg.clear();
            std::string n = up(trim(S8(v)));
            if (n.empty()) return;
            reportName = n;
            auto m = readReports();
            fmode = F_REPORT_SPEC;
            loadVals(-1);
            if (m.count(n)) vals = m[n].first;
            vals.resize(db.fields.size());
            scr = S_FORM;
        });
    }
    void loadColSpec() {
        auto m = readReports();
        if (m.count(reportName)) vals = m[reportName].second;
        vals.resize(db.fields.size());
        bool any = false;
        for (auto& v : vals) any = any || !trim(v).empty();
        if (!any)
            for (size_t i = 0; i < vals.size() && i < 4; ++i) vals[i] = std::to_string(i + 1);
    }
    void saveReportSpec() {
        auto m = readReports();
        m[reportName] = {spec, vals};
        m[reportName].first.resize(db.fields.size());
        writeReports(m);
    }
    void printReport() {
        auto m = readReports();
        if (m.empty()) {
            error("There are no reports for this file - Design one first");
            return;
        }
        std::string list;
        for (auto& kv : m) list += (list.empty() ? "" : "  ") + kv.first;
        say(U8("Reports: " + list));
        ask(U("Report to print: "), U8(m.begin()->first), [this](const std::u32string& v) {
            msg.clear();
            std::string n = up(trim(S8(v)));
            auto m = readReports();
            if (!m.count(n)) {
                errS("No report named " + n);
                return;
            }
            reportName = n;
            spec = m[n].first;
            vals = m[n].second;
            runReport();
        });
    }
    void deleteReport() {
        ask(U("Report to delete: "), U"", [this](const std::u32string& v) {
            std::string n = up(trim(S8(v)));
            auto m = readReports();
            if (!m.erase(n)) {
                errS("No report named " + n);
                return;
            }
            writeReports(m);
            say(U8("Report " + n + " deleted"));
        });
    }
    // the column/sort spec in vals: "1", "2,AS", "3,T", "4,DS,A"
    void runReport() {
        spec.resize(db.fields.size());
        std::vector<int> rows = db.search(spec);
        struct Col {
            int field, order;
            bool total = false, avg = false, count = false;
        };
        std::vector<Col> cols;
        int sortF = -1;
        bool desc = false;
        for (int f = 0; f < (int)vals.size(); ++f) {
            std::string v = up(trim(vals[f]));
            if (v.empty()) continue;
            Col c{f, 0};
            std::string cur;
            for (char ch : v + ",") {
                if (ch == ',') {
                    std::string p = trim(cur);
                    cur.clear();
                    if (p.empty()) continue;
                    if (std::isdigit((unsigned char)p[0])) c.order = std::atoi(p.c_str());
                    else if (p == "AS") sortF = f;
                    else if (p == "DS") {
                        sortF = f;
                        desc = true;
                    } else if (p == "T") c.total = true;
                    else if (p == "A") c.avg = true;
                    else if (p == "C") c.count = true;
                } else cur += ch;
            }
            if (c.order > 0) cols.push_back(c);
        }
        std::sort(cols.begin(), cols.end(), [](const Col& a, const Col& b) { return a.order < b.order; });
        if (cols.empty()) {
            error("Type column numbers (1, 2, 3 ...) into the fields to show");
            return;
        }
        if (sortF >= 0)
            std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {
                double x, y;
                const std::string &sa = db.recs[a][sortF], &sb = db.recs[b][sortF];
                bool lt = qa::numberOf(sa, x) && qa::numberOf(sb, y) ? x < y : up(sa) < up(sb);
                bool gt = qa::numberOf(sa, x) && qa::numberOf(sb, y) ? x > y : up(sa) > up(sb);
                return desc ? gt : lt;
            });
        std::vector<int> fl;
        for (auto& c : cols) fl.push_back(c.field);
        showTable(rows, fl, reportName + " - " + dbName + ".DTF   " + std::to_string(rows.size()) + " forms", S_MENU);
        // totals, averages and counts under their columns
        bool any = false;
        for (auto& c : cols) any = any || c.total || c.avg || c.count;
        if (any) {
            std::vector<int> w;
            for (int f : fl) {
                int x = (int)db.fields[f].name.size();
                for (int r : rows) x = std::max(x, (int)U8(db.recs[r][f]).size());
                w.push_back(std::min(x, 30));
            }
            std::string rule, line, label;
            for (size_t i = 0; i < cols.size(); ++i) {
                double s = 0;
                int n = 0;
                for (int r : rows) {
                    double d;
                    if (qa::numberOf(db.recs[r][cols[i].field], d)) {
                        s += d;
                        ++n;
                    }
                }
                char b[48] = "";
                if (cols[i].total) std::snprintf(b, sizeof b, "%.2f", s);
                else if (cols[i].avg) std::snprintf(b, sizeof b, "%.2f", n ? s / n : 0);
                else if (cols[i].count) std::snprintf(b, sizeof b, "%d", (int)rows.size());
                rule += std::string(b[0] ? w[i] : 0, '=') + std::string(b[0] ? 0 : w[i], ' ') + "  ";
                line += padL(b, w[i]) + "  ";
            }
            table.push_back(rule);
            table.push_back(line);
        }
    }
    void copyFile() {
        ask(U("Copy design and forms to file: "), U"", [this](const std::u32string& v) {
            std::string n = up(trim(S8(v)));
            if (n.empty()) return;
            fc::Db c = db;
            c.path = wToUtf8(dbPath(n));
            std::string err;
            if (!c.save(err)) errS(err);
            else say(U8("Copied to " + n + ".DTF"));
        });
    }
    void exportFile() {
        std::wstring p = qaDir() + L"\\" + utf8ToW(dbName) + L".CSV";
        FILE* f = _wfopen(p.c_str(), L"wb");
        if (!f) {
            error("Can't write the file");
            return;
        }
        std::string c = db.csv();
        std::fwrite(c.data(), 1, c.size(), f);
        std::fclose(f);
        say(U("Exported to ") + fromW(p));
    }

    // ------------------------------------------------------------ write
    void startWrite() {
        if (!wed) {
            wed = std::make_unique<Editor>(std::make_shared<Document>());
            std::wstring err;
            wpath = qaDir() + L"\\LETTER.RTF";
            if (!A.openInto(*wed, wpath, err)) wpath.clear();
            wed->doc->dirty = false;
        }
        scr = S_WRITE;
    }
    void getDoc() {
        std::string list;
        for (auto& f : filesWith(L".RTF")) list += (list.empty() ? "" : "  ") + f;
        auto docs = filesWith(L".RTF");
        say(U8("Documents: " + (list.empty() ? std::string("(none yet)") : list)));
        ask(U("Document: "), docs.empty() ? U"" : U8(docs[0]), [this](const std::u32string& v) {
            msg.clear();
            if (trim(S8(v)).empty()) return;
            std::wstring p = toW(v);
            if (p.find_first_of(L"\\/:") == std::wstring::npos) p = qaDir() + L"\\" + p;
            if (extOf(p).empty()) p += L".RTF";
            auto e = std::make_unique<Editor>(std::make_shared<Document>());
            std::wstring err;
            if (!A.openInto(*e, p, err)) {
                error(err);
                return;
            }
            e->doc->dirty = false;
            wed = std::move(e);
            wpath = p;
            scr = S_WRITE;
        });
    }
    void saveDoc() {
        if (!wed) {
            error("There is no document");
            return;
        }
        ask(U("Save as: "), fromW(wpath.empty() ? qaDir() + L"\\DOCUMENT.RTF" : wpath), [this](const std::u32string& v) {
            std::wstring p = toW(v);
            if (p.find_first_of(L"\\/:") == std::wstring::npos) p = qaDir() + L"\\" + p;
            if (extOf(p).empty()) p += L".RTF";
            std::wstring err;
            if (!A.save(*wed, p, err, FMT_RTF)) error(err);
            else {
                wpath = p;
                say(U("Saved"));
            }
        });
    }
    void clearDoc() {
        wed = std::make_unique<Editor>(std::make_shared<Document>());
        wpath.clear();
        say(U("Document cleared"));
    }
    void printDoc() {
        if (!wed) startWrite();
        ask(U("Merge with file (blank: no merge): "), U8(dbName), [this](const std::u32string& v) {
            std::string n = up(trim(S8(v)));
            std::u32string text = wed->doc->text(Pos{}, wed->doc->end());
            if (n.empty()) {
                std::wstring err;
                if (!A.print(*wed, 0, 0, true, err) && !err.empty()) error(err);
                return;
            }
            fc::Db m;
            std::string err;
            if (!m.load(wToUtf8(dbPath(n)), err)) {
                errS(err);
                return;
            }
            // one copy per form, *Field* replaced, a page break between
            std::u32string out;
            std::vector<int> starts;
            for (size_t r = 0; r < m.recs.size(); ++r) {
                std::u32string t = text;
                for (size_t f = 0; f < m.fields.size(); ++f) {
                    std::u32string key = U"*" + U8(m.fields[f].name) + U"*";
                    std::u32string val = U8(trim(m.recs[r][f]));
                    for (size_t p = t.find(key); p != std::u32string::npos; p = t.find(key, p + val.size())) t.replace(p, key.size(), val);
                }
                if (r > 0) {
                    if (out.empty() || out.back() != U'\n') out += U'\n';
                    starts.push_back((int)std::count(out.begin(), out.end(), U'\n'));
                }
                out += t;
            }
            // a hard page before every letter after the first
            auto breaks = [starts](Editor& ed) {
                for (int i : starts)
                    if (i < (int)ed.doc->paras.size()) ed.doc->paras[i].pageBefore = true;
            };
            Editor* e = A.newDoc();
            e->insertText(out);
            breaks(*e);
            e->docHome(false);
            e->doc->dirty = true;
            askKey(U8(std::to_string(m.recs.size()) + " letters merged.  P Print  V View  K Keep as a document? "), [this, out, breaks](char32_t c) {
                if (c == U'V') {
                    if (wed && wed->doc->dirty) saveDocument(wpath, FMT_RTF, *wed->doc, werr_, ENC_AUTO);
                    A.ed().doc->dirty = false;
                    A.closeDoc(A.curEd);
                    auto v = std::make_unique<Editor>(std::make_shared<Document>());
                    v->insertText(out);
                    breaks(*v);
                    v->docHome(false);
                    v->doc->dirty = false;
                    wed = std::move(v);
                    wpath = qaDir() + L"\\MERGED.RTF";
                    scr = S_WRITE;
                    say(U("Merged letters - Write, Save keeps them as MERGED.RTF"));
                } else if (c == U'P') {
                    std::wstring werr;
                    if (!A.print(A.ed(), 0, 0, true, werr) && !werr.empty()) error(werr);
                    A.ed().doc->dirty = false;
                    A.closeDoc(A.curEd);
                } else say(U("The letters are in a new RetroWrite document"));
            });
        });
    }
    void drawWrite(Screen& s) {
        Editor& e = *wed;
        setLayout(e, true, std::min(W - 2, 70), 5, 54, true);
        TextStyle st;
        st.text = cText;
        st.bold = AT(WHITE, BLUE);
        st.under = AT(LIGHTCYAN, BLUE);
        st.ital = AT(LIGHTGREEN, BLUE);
        st.boldUnder = AT(YELLOW, BLUE);
        st.sel = cSel;
        st.softPage = 0;
        st.pageAttr = AT(LIGHTCYAN, BLUE);
        drawText(s, e, 1, 0, W - 2, H - 3, st, pr.type == Prompt::NONE);
        // the ruler and the status line at the bottom, Q&A Write style
        std::u32string r = U"L";
        for (int c = 1; c < std::min(W - 2, 70) - 1; ++c) r += c % 5 == 0 ? U'T' : U'-';
        r += U"R";
        s.fill(0, H - 3, W, 1, U' ', cBg);
        s.text(1, H - 3, r, cDim);
        e.ensureLayout();
        const VLine& vl = e.lay.lines[e.lay.lineOf(e.cur)];
        std::string name = wpath.empty() ? "Untitled" : up(wToUtf8(fileNameOf(wpath)));
        s.fill(0, H - 2, W, 1, U' ', cSel);
        s.text(1, H - 2, U8(name + "     Line " + std::to_string(vl.lineInPage) + " of Page " + std::to_string(vl.page) +
                         (e.doc->dirty ? "   (changed)" : "")),
               cSel, W - 2);
        keys(s, "Esc-Exit  F1-Help  F2-Print  Ctrl-B/U/I bold/underline/italic  Shift-F8-Save  *Field* merges");
    }
    void writeKey(const Key& k) {
        Editor& e = *wed;
        bool sh = k.shift;
        int rows = std::max(1, H - 4);
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            scr = S_MENU;
            return;
        }
        if (k.vk == FK(2)) {
            printDoc();
            return;
        }
        if (k.vk == FK(8) && k.shift) {
            saveDoc();
            return;
        }
        if (k.ctrl) {
            eatChar = true;
            switch (k.vk) {
                case 'B': e.toggleAttr(A_BOLD); return;
                case 'U': e.toggleAttr(A_UNDER); return;
                case 'I': e.toggleAttr(A_ITALIC); return;
                case 'C': A.copy(e); return;
                case 'X': A.cut(e); return;
                case 'V': A.paste(e); return;
                case 'Z': e.undo(); return;
                case VK_LEFT: e.wordLeft(sh); return;
                case VK_RIGHT: e.wordRight(sh); return;
                case VK_HOME: e.docHome(sh); return;
                case VK_END: e.docEnd(sh); return;
            }
            eatChar = false;
            return;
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
        }
    }

    // ------------------------------------------------------------ the Intelligent Assistant
    void startAsk() {
        if (db.fields.empty()) {
            error("Design the file first");
            return;
        }
        question.clear();
        answer.clear();
        askConfirm = false;
        scr = S_ASK;
        askFresh = !question.empty();
    }
    void drawAsk(Screen& s) {
        s.text(2, 1, "THE INTELLIGENT ASSISTANT", cTitle);
        s.text(2, 3, U8("Type your request in English, then press ◄┘.   File: " + dbName + ".DTF"), cBg, W - 4);
        int bx = 2, by = 5, bw = W - 4, bh = 5;
        s.box(bx, by, bw, bh, cBg, true);
        // the question, wrapped
        std::u32string q = question;
        int lw = bw - 4, row = 0;
        size_t i = 0;
        int cx = bx + 2, cy = by + 1;
        while (row < bh - 2) {
            std::u32string part = q.substr(std::min(i, q.size()), lw);
            s.text(bx + 2, by + 1 + row, part, cVal, lw);
            if (i + lw >= q.size()) {
                cx = bx + 2 + (int)(q.size() - std::min(i, q.size()));
                cy = by + 1 + row;
                break;
            }
            i += lw;
            ++row;
        }
        if (!askConfirm && pr.type == Prompt::NONE) {
            s.curX = std::min(cx, bx + bw - 2);
            s.curY = cy;
            s.curOn = true;
            s.curBlock = false;
        }
        int y = by + bh + 1;
        for (auto& l : answer) {
            if (y >= H - 2) break;
            s.text(2, y++, U8(l), l.compare(0, 6, "Shall ") == 0 ? cTitle : cBg, W - 4);
        }
        if (answer.empty()) {
            static const char* ex[] = {"For example:", "  Show the names and cities of customers in Ohio who owe more than 500",
                                       "  How many customers are in Ohio?", "  What is the total balance of the customers in Ohio?",
                                       "  Who owes the most?", "  List the companies whose last order was before 1/1/89"};
            for (int k = 0; k < 6 && y + k < H - 2; ++k) s.text(2, y + k, ex[k], cDim, W - 4);
        }
        keys(s, askConfirm ? "Y-Yes, do it   N-No, let me rephrase   Esc-Exit" : "Esc-Exit   F1-Help   ◄┘-Ask");
    }
    // wrap a long line for the answer area
    void addWrapped(const std::string& t) {
        int w = std::max(20, W - 6);
        std::string s = t;
        while ((int)s.size() > w) {
            size_t cut = s.rfind(' ', w);
            if (cut == std::string::npos || cut == 0) cut = w;
            answer.push_back(s.substr(0, cut));
            s = trim(s.substr(cut));
        }
        answer.push_back(s);
    }
    void askKey2(const Key& k) {
        if (askConfirm) {
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                askConfirm = false;
                answer.clear();
            }
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; scr = S_MENU; return;
            case VK_BACK: eatChar = true; askFresh = false; if (!question.empty()) question.pop_back(); return;
            case VK_RETURN: {
                eatChar = true;
                if (trim(S8(question)).empty()) return;
                lastReq = ia.ask(db, S8(question));
                answer.clear();
                if (!lastReq.unknown.empty()) {
                    std::string u;
                    for (auto& w : lastReq.unknown) u += (u.empty() ? "" : ", ") + w;
                    addWrapped("I don't know the word(s): " + u + " - I'll go on without them. (Assistant, Teach adds words.)");
                }
                if (!lastReq.ok) {
                    addWrapped("Sorry, I didn't understand your request. Try naming a field (" + db.fields[0].name +
                               ", ...) or a value in your file.");
                    return;
                }
                answer.push_back("");
                addWrapped("Shall I do the following?  " + lastReq.restate);
                answer.push_back("");
                answer.push_back("Yes - No");
                askConfirm = true;
                return;
            }
        }
    }
    void askChar(char32_t c) {
        if (askConfirm) {
            c = upc(c);
            if (c == U'Y') {
                askConfirm = false;
                qa::Answer a = ia.run(db, lastReq);
                if (lastReq.agg == qa::AG_COUNT || lastReq.agg == qa::AG_SUM || lastReq.agg == qa::AG_AVG) {
                    answer.clear();
                    addWrapped(lastReq.restate);
                    answer.push_back("");
                    addWrapped(a.summary);
                    askFresh = true;
                    return;
                }
                showTable(a.rows, lastReq.show, a.summary + "   (" + S8(question) + ")", S_ASK);
                answer.clear();
                askFresh = true;
            } else if (c == U'N') {
                askConfirm = false;
                answer.clear();
            }
            return;
        }
        if (c >= 32) {
            if (askFresh) {
                question.clear();
                answer.clear();
            }
            askFresh = false;
            question += c;
        }
    }
    void teach() {
        std::string fl;
        for (auto& f : db.fields) fl += (fl.empty() ? "" : ", ") + f.name;
        say(U8("Fields: " + fl));
        ask(U("Teach me a word: "), U"", [this](const std::u32string& w) {
            std::string word = trim(S8(w));
            if (word.empty()) return;
            ask(U8("\"" + word + "\" means which field? "), U"", [this, word](const std::u32string& f) {
                msg.clear();
                std::string field = trim(S8(f));
                int fi = db.field(field);
                if (fi < 0) {
                    errS("No field named " + field);
                    return;
                }
                ia.teach(word, db.fields[fi].name);
                ia.save(wToUtf8(qaDir() + L"\\" + utf8ToW(dbName) + L".IA"));
                say(U8("Thank you - \"" + word + "\" now means " + db.fields[fi].name));
            });
        });
    }
    void acquaint() {
        int n = 0;
        for (auto& r : db.recs)
            for (auto& v : r)
                if (!trim(v).empty()) ++n;
        say(U8("I have looked over " + std::to_string(db.recs.size()) + " forms and " + std::to_string(n) +
               " values in " + dbName + ".DTF - ask me about them"));
    }

    // ============================================================ help
    void drawHelp(Screen& s) {
        static const char* sections[][2] = {
            {"FILE", "Design file: type the form - every word that ends with a colon is a field. "
                     "Add data: F10 adds the form and gives a new one; Shift-F10 adds it and stops. "
                     "Search/Update: type what to find into the form - Smith, ..ton.. (contains), Sm.. (starts), "
                     ">100, <=12/31/89, 1/1/89->6/30/89 (range), /Smith (not) - then F10. F10/F9 go to the next "
                     "and previous form, F3 deletes it, Alt-F6 shows a table."},
            {"REPORT", "Retrieve Spec as in Search, then the Column/Sort Spec: type 1, 2, 3 into the fields to "
                       "show, in order; add AS or DS to sort, T total, A average, C count."},
            {"WRITE", "Type a letter; *Name* and other field names between asterisks are filled in from a file "
                      "when you print it (Merge with file)."},
            {"ASSISTANT", "Ask me to do something: type a question in English. Teach me tells it that a word "
                          "(\"owe\") means a field (Balance)."},
        };
        int y = 1;
        s.text(2, y++, U("Q&A HELP"), cTitle, W - 4);
        ++y;
        s.text(2, y++, U("Choose from a menu with its letter or the arrows and Enter; Esc goes back."), cBg, W - 4);
        ++y;
        const int x1 = 13, w = W - x1 - 2;
        for (auto& sec : sections) {
            s.text(2, y, U8(sec[0]), cTitle, x1 - 3);
            std::string t = sec[1], line;
            auto flush = [&] {
                if (y < H - 2) s.text(x1, y, U8(line), cBg, w);
                ++y;
                line.clear();
            };
            size_t i = 0;
            while (i < t.size()) {
                size_t j = t.find(' ', i);
                if (j == std::string::npos) j = t.size();
                std::string word = t.substr(i, j - i);
                if (!line.empty() && (int)(line.size() + 1 + word.size()) > w) flush();
                line += (line.empty() ? "" : " ") + word;
                i = j + 1;
            }
            if (!line.empty()) flush();
        }
        ++y;
        if (y < H - 1) s.text(2, y, U("Press any key to continue."), cBg, W - 4);
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        if (promptKey(k)) return;
        if (!msg.empty() && k.vk != VK_RETURN) msg.clear();
        if (scr == S_HELP) {
            eatChar = true;
            scr = helpFrom;
            return;
        }
        if (k.vk == FK(1)) {
            helpFrom = scr;
            scr = S_HELP;
            return;
        }
        switch (scr) {
            case S_MENU: {
                MenuDef& m = menus.back();
                int n = (int)m.items.size();
                switch (k.vk) {
                    case VK_UP: menuSel = (menuSel + n - 1) % n; return;
                    case VK_DOWN: menuSel = (menuSel + 1) % n; return;
                    case VK_RETURN: {
                        eatChar = true;
                        auto f = m.items[menuSel].second;
                        if (f) f();
                        return;
                    }
                    case VK_ESCAPE:
                        eatChar = true;
                        if (menus.size() > 1) back();
                        return;
                }
                return;
            }
            case S_FORM: formKey(k); return;
            case S_DESIGN: designKey(k); return;
            case S_WRITE: writeKey(k); return;
            case S_ASK: askKey2(k); return;
            case S_TABLE:
                switch (k.vk) {
                    case VK_ESCAPE: eatChar = true; scr = tableFrom; return;
                    case VK_UP: --ttop; return;
                    case VK_DOWN: ++ttop; return;
                    case VK_PRIOR: ttop -= H - 6; return;
                    case VK_NEXT: ttop += H - 6; return;
                    case VK_LEFT: tleft = std::max(0, tleft - 8); return;
                    case VK_RIGHT: tleft += 8; return;
                    case FK(2): printTable(); return;
                }
                return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        switch (scr) {
            case S_MENU: {
                MenuDef& m = menus.back();
                for (int i = 0; i < (int)m.items.size(); ++i)
                    if (upc((char32_t)(unsigned char)m.items[i].first[0]) == upc(c)) {
                        menuSel = i;
                        auto f = m.items[i].second;
                        if (f) f();
                        return;
                    }
                return;
            }
            case S_FORM: formChar(c); return;
            case S_DESIGN: designChar(c); return;
            case S_WRITE:
                if (c >= 32) wed->typeChar(c);
                return;
            case S_ASK: askChar(c); return;
            default: return;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (scr == S_FORM) {
            for (int f = 0; f < (int)db.fields.size(); ++f) {
                const fc::Field& fd = db.fields[f];
                if (y == 1 + fd.line && x >= fd.col && x < fd.col + fd.width) {
                    fsel = f;
                    fcaret = std::min(x - fd.col, (int)U8(vals[f]).size());
                }
            }
        } else if (scr == S_WRITE && y < H - 3) {
            wed->moveTo(posAt(*wed, 1, 0, x, y), false);
        }
    }
};

}  // namespace

Theme* makeQATheme(App& a) { return new QATheme(a); }
