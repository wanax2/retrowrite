// dbase4cc.cpp - the dBASE IV Control Center (Ashton-Tate, 1988): the catalog's files in six
// panels - Data, Queries, Forms, Reports, Labels, Applications - with <create> at the top of
// each. A file in use sits above the panel's line.
//
//   Data          Enter uses a file (or offers Close / Modify structure / Display data), F2 shows
//                 its records in Browse or Edit (F2 switches), Shift+F2 designs its structure
//   Queries       Query By Example on the file skeleton: a condition under a field (>100,
//                 "MA", $"son", Asc / Dsc to sort), F5 adds the field to the view
//   Forms         an edit screen: Quick layout, then move fields (arrows), labels, add fields
//   Reports       column reports with a title, groups and totals; Shift+F9 is a Quick Report
//   Labels        mailing labels, up to five lines of expressions, three across
//   Applications  .PRG programs - they run at the dot prompt
//
// The engine is the dBASE III PLUS look's (apps/db/core), so the files in use, filters and
// memory variables are the same at the dot prompt (Exit, Exit to dot prompt).
// The catalog is %APPDATA%\RetroWrite\dBASEIV with a sample customer file, query, form,
// report, labels and program.
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <map>
#include <sstream>
#include "look.h"
#include "xbase.h"

using namespace look;

xb::Engine& dbaseEngine();          // apps/db/dos/dbase.cpp
void dbaseInitEngine(App& a);

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::string up(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string padR(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s.resize(w);
    return s + std::string(w - s.size(), ' ');
}
std::string padL(std::string s, int w) {
    if ((int)s.size() >= w) return s;
    return std::string(w - s.size(), ' ') + s;
}
std::wstring catDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\dBASEIV";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
bool readText(const std::wstring& p, std::vector<std::string>& lines) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    std::string d;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) d.append(buf, n);
    std::fclose(f);
    lines.clear();
    std::string cur;
    for (char c : d) {
        if (c == '\r') continue;
        if (c == '\n') {
            lines.push_back(cur);
            cur.clear();
        } else cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);
    return true;
}
bool writeText(const std::wstring& p, const std::vector<std::string>& lines) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    for (auto& l : lines) {
        std::fwrite(l.data(), 1, l.size(), f);
        std::fwrite("\r\n", 1, 2, f);
    }
    return std::fclose(f) == 0;
}

// the panels and their files
enum Panel { P_DATA, P_QUERY, P_FORM, P_REPORT, P_LABEL, P_APP, P_COUNT };
const char* panelName(int p) {
    static const char* n[] = {"Data", "Queries", "Forms", "Reports", "Labels", "Applications"};
    return n[p];
}
const wchar_t* panelExt(int p) {
    static const wchar_t* e[] = {L".DBF", L".QBE", L".SCR", L".FRM", L".LBL", L".PRG"};
    return e[p];
}

// a design file: KEY value lines (our own format, kept beside the data)
struct Design {
    std::map<std::string, std::string> kv;
    std::vector<std::string> items;   // forms: "LABEL r c text" / "FIELD r c NAME"; queries: "COND FIELD text", "VIEW FIELD"
    bool load(const std::wstring& p) {
        std::vector<std::string> L;
        if (!readText(p, L)) return false;
        kv.clear();
        items.clear();
        for (auto& l : L) {
            size_t sp = l.find(' ');
            std::string k = up(l.substr(0, sp)), v = sp == std::string::npos ? "" : l.substr(sp + 1);
            if (k == "LABEL" || k == "FIELD" || k == "COND" || k == "VIEW") items.push_back(l);
            else if (!k.empty()) kv[k] = v;
        }
        return true;
    }
    bool save(const std::wstring& p) {
        std::vector<std::string> L;
        for (auto& x : kv) L.push_back(x.first + " " + x.second);
        for (auto& i : items) L.push_back(i);
        return writeText(p, L);
    }
    std::string get(const std::string& k, const std::string& d = "") const {
        auto it = kv.find(k);
        return it == kv.end() ? d : it->second;
    }
};

void makeSamples() {
    std::wstring d = catDir() + L"\\";
    std::string err;
    if (!fileExists(d + L"CUSTOMER.DBF")) {
        std::vector<xb::Field> f = {{"CUST_ID", 'C', 6}, {"COMPANY", 'C', 24}, {"CONTACT", 'C', 18}, {"ADDRESS", 'C', 24},
                                    {"CITY", 'C', 14}, {"STATE", 'C', 2}, {"ZIP", 'C', 5}, {"SINCE", 'D', 8},
                                    {"BALANCE", 'N', 10, 2}, {"ACTIVE", 'L', 1}};
        if (xb::Table::create(wToUtf8(d + L"CUSTOMER.DBF"), f, err)) {
            xb::Table t;
            if (t.load(wToUtf8(d + L"CUSTOMER.DBF"), err)) {
                struct R { const char *id, *co, *ct, *ad, *ci, *st, *zp; int y, m, dd; double bal; bool act; };
                static const R rows[] = {
                    {"A1001", "Ashton Office Supply", "Grace Hopper", "12 Market St", "Culver City", "CA", "90230", 1986, 3, 14, 1250.50, true},
                    {"B2040", "Bay State Instruments", "Ed Lowe", "455 Summer St", "Boston", "MA", "02110", 1987, 7, 1, 310.00, true},
                    {"C3311", "Cascade Lumber", "Nora Chen", "9 Harbor Way", "Seattle", "WA", "98101", 1985, 11, 20, 0, false},
                    {"D4120", "Delta Air Parts", "Sam Ortiz", "77 Airport Rd", "Atlanta", "GA", "30320", 1988, 2, 8, 4410.75, true},
                    {"E5005", "Empire Printing", "Ruth Klein", "301 Fifth Ave", "New York", "NY", "10016", 1984, 5, 30, 980.00, true},
                    {"F6180", "Frontier Feed & Seed", "Bill Dawes", "1 Grange Rd", "Omaha", "NE", "68102", 1986, 9, 12, 75.25, true},
                    {"G7002", "Golden Gate Bakery", "Lin Wu", "88 Grant Ave", "San Francisco", "CA", "94108", 1987, 4, 3, 512.40, true},
                    {"H8300", "Hudson Valley Farms", "Pat Ryan", "40 River Rd", "Poughkeepsie", "NY", "12601", 1985, 6, 17, 2205.00, false},
                };
                for (const R& r : rows) {
                    int n = t.appendBlank();
                    t.put(n, 0, xb::Val::C(r.id));
                    t.put(n, 1, xb::Val::C(r.co));
                    t.put(n, 2, xb::Val::C(r.ct));
                    t.put(n, 3, xb::Val::C(r.ad));
                    t.put(n, 4, xb::Val::C(r.ci));
                    t.put(n, 5, xb::Val::C(r.st));
                    t.put(n, 6, xb::Val::C(r.zp));
                    t.put(n, 7, xb::Val::D(xb::julian(r.y, r.m, r.dd)));
                    t.put(n, 8, xb::Val::N(r.bal, 2));
                    t.put(n, 9, xb::Val::L(r.act));
                }
                t.save(err);
            }
        }
    }
    if (!fileExists(d + L"CALIF.QBE")) {
        Design q;
        q.kv["FILE"] = "CUSTOMER";
        q.items = {"COND STATE \"CA\"", "COND COMPANY Asc", "VIEW CUST_ID", "VIEW COMPANY", "VIEW CITY", "VIEW BALANCE"};
        q.save(d + L"CALIF.QBE");
    }
    if (!fileExists(d + L"CUSTOMER.SCR")) {
        Design f;
        f.kv["FILE"] = "CUSTOMER";
        f.items = {"LABEL 2 25 Customer Information",
                   "LABEL 4 4 Customer ID",  "FIELD 4 18 CUST_ID",
                   "LABEL 6 4 Company",      "FIELD 6 18 COMPANY",
                   "LABEL 7 4 Contact",      "FIELD 7 18 CONTACT",
                   "LABEL 9 4 Address",      "FIELD 9 18 ADDRESS",
                   "FIELD 10 18 CITY",       "FIELD 10 34 STATE", "FIELD 10 38 ZIP",
                   "LABEL 12 4 Customer since", "FIELD 12 20 SINCE",
                   "LABEL 13 4 Balance",     "FIELD 13 20 BALANCE",
                   "LABEL 13 36 Active",     "FIELD 13 44 ACTIVE"};
        f.save(d + L"CUSTOMER.SCR");
    }
    if (!fileExists(d + L"BALANCES.FRM")) {
        Design r;
        r.kv["FILE"] = "CUSTOMER";
        r.kv["TITLE"] = "Customer Balances by State";
        r.kv["FIELDS"] = "STATE,COMPANY,CITY,BALANCE";
        r.kv["GROUP"] = "STATE";
        r.kv["TOTALS"] = "Y";
        r.save(d + L"BALANCES.FRM");
    }
    if (!fileExists(d + L"MAILING.LBL")) {
        Design l;
        l.kv["FILE"] = "CUSTOMER";
        l.kv["LINE1"] = "TRIM(CONTACT)";
        l.kv["LINE2"] = "TRIM(COMPANY)";
        l.kv["LINE3"] = "TRIM(ADDRESS)";
        l.kv["LINE4"] = "TRIM(CITY)+\", \"+STATE+\"  \"+ZIP";
        l.save(d + L"MAILING.LBL");
    }
    if (!fileExists(d + L"OVERDUE.PRG")) {
        writeText(d + L"OVERDUE.PRG",
                  {"* OVERDUE.PRG - customers who owe more than $1,000", "SET TALK OFF", "USE CUSTOMER", "CLEAR",
                   "? \"Customers with a balance over $1,000\"", "?", "LIST COMPANY, CONTACT, BALANCE FOR BALANCE > 1000 OFF",
                   "?", "WAIT", "USE"});
    }
}

struct Menu {
    std::vector<std::string> titles;
    std::vector<std::vector<std::pair<std::string, std::function<void()>>>> items;
};

// ================================================================ the look
class DBase4Theme : public LookBase {
public:
    explicit DBase4Theme(App& a) : LookBase(a), X(dbaseEngine()) {
        dbaseInitEngine(A);
        static bool once = false;
        if (!once) {
            once = true;
            makeSamples();
            X.defaultDir = wToUtf8(catDir());
            X.talk = false;
        }
        dir = utf8ToW(X.defaultDir);
        if (dir.empty()) dir = catDir();
    }
    const wchar_t* name() const override { return L"dBASE IV"; }
    bool idle() const override { return pr.type == Prompt::NONE && scr == S_CC && menuOpen < 0 && popup.empty(); }
    bool requestClose() override {
        quit();
        return false;
    }

private:
    xb::Engine& X;
    std::wstring dir;
    enum Scr { S_CC, S_BROWSE, S_STRUCT, S_QUERY, S_FORMDES, S_PREVIEW, S_HELP };
    int scr = S_CC, helpFrom = S_CC;
    int col = 0, row = 0;               // the highlighted panel item (row 0 = <create>)
    std::string queryInUse;             // the query whose view is active (name)
    std::string formInUse;
    // menus
    int menuOpen = -1, menuSel = 0;
    // a choice box over the panels ("Close file / Modify structure / Display data")
    std::vector<std::pair<std::string, std::function<void()>>> popup;
    std::string popupTitle;
    int popupSel = 0;

    const uint8_t cBg = AT(LIGHTGRAY, BLUE), cBright = AT(WHITE, BLUE), cBar = AT(BLACK, LIGHTGRAY), cBarSel = AT(WHITE, BLACK),
                  cHot = AT(WHITE, LIGHTGRAY), cSel = AT(BLUE, LIGHTGRAY), cLine = AT(LIGHTCYAN, BLUE), cStat = AT(BLACK, CYAN),
                  cHead = AT(YELLOW, BLUE), cField = AT(BLACK, CYAN), cFieldOn = AT(WHITE, BLACK), cMsg = AT(YELLOW, BLUE);

    xb::Table* T() { return X.T(); }
    std::string tableName() {
        if (!T()) return "";
        std::wstring n = fileNameOf(utf8ToW(T()->path));
        size_t dot = n.rfind(L'.');
        return up(wToUtf8(dot == std::wstring::npos ? n : n.substr(0, dot)));
    }
    std::vector<std::string> files(int p) {
        std::vector<std::string> v;
        for (const DirEntry& d : listDir(dir, std::wstring(L"*") + panelExt(p))) {
            if (d.dir) continue;
            std::wstring n = d.name;
            size_t dot = n.rfind(L'.');
            v.push_back(up(wToUtf8(dot == std::wstring::npos ? n : n.substr(0, dot))));
        }
        std::sort(v.begin(), v.end());
        return v;
    }
    // the panel's list: the file in use first (above the line), then the others
    std::vector<std::string> panelItems(int p, std::string* inUse) {
        std::vector<std::string> f = files(p);
        std::string u = p == P_DATA ? tableName() : p == P_QUERY ? queryInUse : p == P_FORM ? formInUse : "";
        if (inUse) *inUse = u;
        if (!u.empty()) {
            f.erase(std::remove(f.begin(), f.end(), u), f.end());
            f.insert(f.begin(), u);
        }
        return f;
    }
    std::wstring pathOf(int p, const std::string& n) { return dir + L"\\" + utf8ToW(n) + panelExt(p); }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBg);
        s.curOn = false;
        switch (scr) {
            case S_CC: drawCC(s); break;
            case S_BROWSE: drawBrowse(s); break;
            case S_STRUCT: drawStruct(s); break;
            case S_QUERY: drawQuery(s); break;
            case S_FORMDES: drawFormDesign(s); break;
            case S_PREVIEW: drawPreview(s); break;
            case S_HELP: drawHelp(s); break;
        }
        drawMenu(s);
        if (!popup.empty()) drawPopup(s);
        if (pr.type != Prompt::NONE) {
            int w = std::min(W - 4, std::max(56, (int)pr.label.size() + 30)), x = (W - w) / 2, y = H / 2 - 1;
            s.fill(x, y, w, 3, U' ', cBar);
            s.box(x, y, w, 3, cBar, true);
            s.shadow(x, y, w, 3);
            drawPrompt(s, x + 2, y + 1, cBar, AT(WHITE, BLUE), w - 4);
        }
        if (!msg.empty()) {
            s.fill(0, H - 2, W, 1, U' ', cBg);
            s.text(1, H - 2, fitMsg(msg, W - 2), cMsg, W - 2);
        }
    }

private:
    void clockRight(Screen& s) {
        std::string t = X.clock ? X.clock() : "";
        s.text(W - (int)t.size() - 1, 0, U8(t), cBar);
    }
    void navLine(Screen& s, const std::string& t) {
        s.fill(0, H - 1, W, 1, U' ', cBg);
        s.text(1, H - 1, U8(t), cBright, W - 2);
    }
    void drawCC(Screen& s) {
        s.fill(0, 0, W, 1, U' ', cBar);
        clockRight(s);
        std::string title = "dBASE IV CONTROL CENTER";
        s.text((W - (int)title.size()) / 2, 2, U8(title), cBright);
        std::string cat = "CATALOG: " + up(wToUtf8(dir)) + "\\UNTITLED.CAT";
        if ((int)cat.size() > W - 4) cat = "CATALOG: ..." + cat.substr(cat.size() - (W - 16));
        s.text((W - (int)cat.size()) / 2, 3, U8(cat), cBg);
        int x0 = 1, y0 = 5, cw = (W - 2) / P_COUNT, h = std::max(8, H - 11);
        int w = cw * P_COUNT + 1;
        s.box(x0, y0, w, h, cLine, false);
        for (int p = 1; p < P_COUNT; ++p) {
            int x = x0 + p * cw;
            s.put(x, y0, 0x252C, cLine);
            for (int y = y0 + 1; y < y0 + h - 1; ++y) s.put(x, y, 0x2502, cLine);
            s.put(x, y0 + h - 1, 0x2534, cLine);
        }
        for (int p = 0; p < P_COUNT; ++p) {
            int x = x0 + p * cw + 1;
            std::string n = panelName(p);
            s.text(x + (cw - 1 - (int)n.size()) / 2, y0 + 1, U8(n), cHead);
            s.fill(x, y0 + 2, cw - 1, 1, 0x2550, cLine);
            std::string inUse;
            std::vector<std::string> it = panelItems(p, &inUse);
            int y = y0 + 3;
            auto item = [&](int r, const std::string& label) {
                bool on = p == col && r == row && menuOpen < 0 && popup.empty();
                uint8_t at = on ? cSel : cBright;
                if (on) s.fill(x, y, cw - 1, 1, U' ', at);
                s.text(x + (cw - 1 - (int)label.size()) / 2, y, U8(label), at, cw - 1);
                ++y;
            };
            item(0, "<create>");
            int r = 1;
            if (!inUse.empty()) {
                item(r++, inUse);
                it.erase(it.begin());
            }
            s.fill(x, y, cw - 1, 1, 0x2500, cLine);
            ++y;
            for (auto& f : it) {
                if (y >= y0 + h - 1) break;
                item(r++, f);
            }
        }
        // what is highlighted
        int fy = y0 + h;
        std::string sel = selectedName();
        std::string file = sel.empty() ? "New file" : sel + up(wToUtf8(panelExt(col)));
        s.text(2, fy, U8("File:        " + file), cBright, W - 4);
        s.text(2, fy + 1, U8("Description: " + describe()), cBg, W - 4);
        navLine(s, "Help:F1  Use:◄┘  Data:F2  Design:Shift-F2  Quick Report:Shift-F9  Menus:F10");
        drawBarTitles(s);
    }
    std::string selectedName() {
        if (row == 0) return "";
        std::vector<std::string> it = panelItems(col, nullptr);
        return row - 1 < (int)it.size() ? it[row - 1] : "";
    }
    std::string describe() {
        if (row == 0) {
            static const char* d[] = {"Press ENTER on <create> to create a new database file", "Press ENTER on <create> to create a new query",
                                      "Press ENTER on <create> to create a new form", "Press ENTER on <create> to create a new report",
                                      "Press ENTER on <create> to create new labels", "Press ENTER on <create> to create a new program"};
            return d[col];
        }
        std::string n = selectedName();
        if (col == P_DATA && n == tableName()) {
            std::string idx = X.A().order ? "  Order: " + X.A().idx[X.A().order - 1].expr : "";
            return "In use: " + std::to_string(T()->count()) + " records" + idx;
        }
        if (col == P_QUERY && n == queryInUse) return "This view is in use";
        if (col == P_APP) return "A dBASE program - Enter runs it at the dot prompt";
        Design d;
        if (col != P_DATA && d.load(pathOf(col, n))) {
            std::string t = d.get("TITLE");
            return "For " + d.get("FILE") + ".DBF" + (t.empty() ? "" : " - " + t);
        }
        return "Press ENTER to use this file";
    }

    // ------------------------------------------------------------ menus
    Menu menuFor() {
        Menu m;
        if (scr == S_CC) {
            m.titles = {"Catalog", "Tools", "Exit"};
            m.items = {{{"Use a different catalog", [this] { changeCatalog(); }},
                        {"Remove highlighted file from catalog", [this] { removeFile(); }},
                        {"Refresh the panels", [this] {}}},
                       {{"Import (delimited text file)", [this] { importFile(); }},
                        {"Export (delimited text file)", [this] { exportFile(); }},
                        {"DOS utilities", [this] { A.switchTheme(TH_XTREE); }},
                        {std::string("Settings: Deleted ") + (X.deleted ? "ON" : "OFF"), [this] { X.deleted = !X.deleted; }}},
                       {{"Exit to dot prompt", [this] { toDot(""); }}, {"Quit to DOS", [this] { quit(); }}}};
        } else if (scr == S_BROWSE) {
            m.titles = {"Records", "Organize", "Go To", "Exit"};
            m.items = {{{"Add new records", [this] { addRecord(); }},
                        {"Mark record for deletion", [this] { toggleDelete(); }},
                        {"Blank record", [this] { blankRecord(); }}},
                       {{"Create new index", [this] { createIndex(); }},
                        {"Order records by index", [this] { orderBy(); }},
                        {"Unmark all records", [this] { unmarkAll(); }},
                        {"Erase marked records", [this] { pack(); }}},
                       {{"Top record", [this] { bsel = 0; }},
                        {"Last record", [this] { bsel = std::max(0, (int)recs.size() - 1); }},
                        {"Record number", [this] { gotoRecord(); }},
                        {"Forward search", [this] { search(); }}},
                       {{"Exit", [this] { leaveBrowse(); }}, {"Transfer to Query Design", [this] { leaveBrowse(); newQuery(); }}}};
        } else if (scr == S_STRUCT) {
            m.titles = {"Layout", "Append", "Exit"};
            m.items = {{{"Insert field (Ctrl+N)", [this] { structInsert(); }}, {"Delete field (Ctrl+U)", [this] { structDelete(); }}},
                       {{"Enter records (after saving)", [this] { structSave(true); }}},
                       {{"Save changes and exit", [this] { structSave(false); }}, {"Abandon changes and exit", [this] { scr = S_CC; }}}};
        } else if (scr == S_QUERY) {
            m.titles = {"Fields", "Condition", "Exit"};
            m.items = {{{"Add field to view (F5)", [this] { qToggleView(); }}, {"Add all fields to view", [this] { qAllView(); }}},
                       {{"Clear the conditions", [this] { for (auto& c : qcond) c.clear(); }}},
                       {{"Save changes and exit", [this] { qSave(true); }}, {"Abandon changes and exit", [this] { scr = S_CC; }},
                        {"Display data (F2)", [this] { qRun(); }}}};
        } else if (scr == S_FORMDES) {
            m.titles = {"Layout", "Fields", "Exit"};
            m.items = {{{"Quick layout", [this] { quickLayout(); }}, {"Add text (Ins)", [this] { fdAddText(); }}},
                       {{"Add field (F5)", [this] { fdAddField(); }}, {"Remove field (Del)", [this] { fdDelete(); }}},
                       {{"Save changes and exit", [this] { fdSave(); }}, {"Abandon changes and exit", [this] { scr = S_CC; }}}};
        } else if (scr == S_PREVIEW) {
            m.titles = {"Print", "Exit"};
            m.items = {{{"Begin printing", [this] { printPreview(); }}},
                       {{"Exit", [this] { scr = S_CC; }}}};
        }
        return m;
    }
    int barX(const Menu& m, int i) {
        int x = 1;
        for (int j = 0; j < i; ++j) x += (int)m.titles[j].size() + 3;
        return x;
    }
    void drawBarTitles(Screen& s) {
        Menu m = menuFor();
        for (int i = 0; i < (int)m.titles.size(); ++i) {
            int x = barX(m, i);
            bool on = i == menuOpen;
            s.text(x, 0, U8(" " + m.titles[i] + " "), on ? cBarSel : cBar);
            if (!on) s.put(x + 1, 0, (char32_t)m.titles[i][0], cHot);
        }
    }
    void drawMenu(Screen& s) {
        if (scr != S_CC) {
            s.fill(0, 0, W, 1, U' ', cBar);
            clockRight(s);
            drawBarTitles(s);
        }
        if (menuOpen < 0) return;
        Menu m = menuFor();
        if (menuOpen >= (int)m.items.size()) return;
        auto& it = m.items[menuOpen];
        int w = 0;
        for (auto& i : it) w = std::max(w, (int)i.first.size() + 4);
        int x = std::min(barX(m, menuOpen), W - w - 2), h = (int)it.size() + 2;
        s.fill(x, 1, w, h, U' ', cBar);
        s.box(x, 1, w, h, cBar, false);
        s.shadow(x, 1, w, h);
        for (int i = 0; i < (int)it.size(); ++i) {
            uint8_t at = i == menuSel ? cBarSel : cBar;
            s.fill(x + 1, 2 + i, w - 2, 1, U' ', at);
            s.text(x + 2, 2 + i, U8(it[i].first), at, w - 3);
        }
        navLine(s, "Position selection bar: ↑↓  Select: ◄┘  Leave menu: Esc");
    }
    bool menuKey(const Key& k) {
        if (menuOpen < 0) return false;
        Menu m = menuFor();
        int n = (int)m.titles.size(), ni = (int)m.items[menuOpen].size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; menuOpen = -1; return true;
            case VK_LEFT: menuOpen = (menuOpen + n - 1) % n; menuSel = 0; return true;
            case VK_RIGHT: menuOpen = (menuOpen + 1) % n; menuSel = 0; return true;
            case VK_UP: menuSel = (menuSel + ni - 1) % ni; return true;
            case VK_DOWN: menuSel = (menuSel + 1) % ni; return true;
            case VK_RETURN: {
                eatChar = true;
                auto f = m.items[menuOpen][menuSel].second;
                menuOpen = -1;
                if (f) f();
                return true;
            }
        }
        return true;
    }
    void drawPopup(Screen& s) {
        int w = (int)popupTitle.size() + 6;
        for (auto& p : popup) w = std::max(w, (int)p.first.size() + 6);
        int h = (int)popup.size() + 3, x = (W - w) / 2, y = std::max(3, H / 2 - h / 2);
        s.fill(x, y, w, h, U' ', cBar);
        s.box(x, y, w, h, cBar, true);
        s.shadow(x, y, w, h);
        s.text(x + 2, y + 1, U8(popupTitle), cBar, w - 4);
        for (int i = 0; i < (int)popup.size(); ++i) {
            uint8_t at = i == popupSel ? cBarSel : cBar;
            s.fill(x + 1, y + 2 + i, w - 2, 1, U' ', at);
            s.text(x + 3, y + 2 + i, U8(popup[i].first), at, w - 4);
        }
    }
    void openPopup(const std::string& title, std::vector<std::pair<std::string, std::function<void()>>> items) {
        popup = std::move(items);
        popupTitle = title;
        popupSel = 0;
    }

    // ============================================================ the control center
    bool useFile(const std::string& name) {
        std::string err;
        X.cur = 0;
        if (!X.use(wToUtf8(dir + L"\\" + utf8ToW(name) + L".DBF"), {}, "", err)) {
            errS(err);
            return false;
        }
        queryInUse.clear();
        viewFields.clear();
        sortField.clear();
        return true;
    }
    void errS(const std::string& m) { error(m.c_str()); }
    void ccEnter() {
        std::string n = selectedName();
        switch (col) {
            case P_DATA:
                if (row == 0) {
                    newStructure();
                    return;
                }
                if (n != tableName()) {
                    useFile(n);
                    row = 1;
                    return;
                }
                openPopup("File " + n + ".DBF is in use:",
                          {{"Close file", [this] { X.closeArea(X.cur); queryInUse.clear(); }},
                           {"Modify structure/order", [this] { modifyStructure(); }},
                           {"Display data", [this] { startBrowse(); }}});
                return;
            case P_QUERY:
                if (row == 0) {
                    newQuery();
                    return;
                }
                openPopup("Query " + n + ".QBE:", {{"Use view", [this, n] { useQuery(n, false); }},
                                                    {"Modify query", [this, n] { loadQuery(n); }},
                                                    {"Display data", [this, n] { useQuery(n, true); }}});
                return;
            case P_FORM:
                if (row == 0) {
                    newForm();
                    return;
                }
                openPopup("Form " + n + ".SCR:", {{"Display data", [this, n] { useForm(n); }}, {"Modify layout", [this, n] { loadForm(n); }}});
                return;
            case P_REPORT:
                if (row == 0) {
                    reportSetup("");
                    return;
                }
                openPopup("Report " + n + ".FRM:", {{"Print report", [this, n] { runReport(n); }}, {"Modify layout", [this, n] { reportSetup(n); }}});
                return;
            case P_LABEL:
                if (row == 0) {
                    labelSetup("");
                    return;
                }
                openPopup("Labels " + n + ".LBL:", {{"Print labels", [this, n] { runLabels(n); }}, {"Modify layout", [this, n] { labelSetup(n); }}});
                return;
            case P_APP:
                if (row == 0) {
                    ask(U("Name of the new program: "), U"", [this](const std::u32string& v) {
                        std::string n = up(trim(S8(v)));
                        if (!n.empty()) toDot("MODIFY COMMAND " + n);
                    });
                    return;
                }
                openPopup("Application " + n + ".PRG:", {{"Run application", [this, n] { toDot("DO " + n); }},
                                                         {"Modify application", [this, n] { toDot("MODIFY COMMAND " + n); }}});
                return;
        }
    }
    void toDot(const std::string& cmd) {
        X.defaultDir = wToUtf8(dir);
        if (!cmd.empty()) X.command(cmd);
        A.switchTheme(TH_DBASE);
    }
    void quit() {
        X.flushAll();
        exitCheck();
    }
    void changeCatalog() {
        ask(U("Catalog directory: "), fromW(dir), [this](const std::u32string& v) {
            std::wstring d = A.fullPath(toW(v));
            DWORD a = GetFileAttributesW(d.c_str());
            if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
                error("Directory not found");
                return;
            }
            dir = d;
            X.defaultDir = wToUtf8(d);
            row = 0;
        });
    }
    void removeFile() {
        std::string n = selectedName();
        if (n.empty()) return;
        askYN(U8("Delete " + n + up(wToUtf8(panelExt(col))) + " from the disk? (Y/N) "), [this, n](bool y) {
            if (!y) return;
            if (col == P_DATA && n == tableName()) X.closeArea(X.cur);
            DeleteFileW(pathOf(col, n).c_str());
            row = 0;
        });
    }
    void importFile() {
        if (!T()) {
            error("Use a database file first");
            return;
        }
        ask(U("Import from delimited file: "), U"", [this](const std::u32string& v) {
            if (v.empty()) return;
            X.command("APPEND FROM " + S8(v) + " DELIMITED");
            X.afterFullScreen();
            say(U8(std::to_string(T()->count()) + " records"));
        });
    }
    void exportFile() {
        if (!T()) {
            error("Use a database file first");
            return;
        }
        ask(U("Export to delimited file: "), U8(tableName() + ".TXT"), [this](const std::u32string& v) {
            if (v.empty()) return;
            X.command("COPY TO " + S8(v) + " DELIMITED");
            say(U("Exported"));
        });
    }

    // ============================================================ browse / edit
    std::vector<int> recs;       // the records shown (visible ones, in order)
    int bsel = 0, btop = 0, bfld = 0, bleft = 0;
    bool editView = false;       // F2: Edit (one record) instead of Browse
    bool bediting = false;
    std::u32string bbuf;
    int bcaret = 0;
    Design form;                 // Edit view with a form (empty: the standard one)
    bool haveForm = false;
    std::string sortField;
    bool sortDesc = false;
    void loadRecs() {
        recs.clear();
        if (!T()) return;
        X.top();
        int guard = 0;
        while (!X.A().eof && guard++ < 1000000) {
            recs.push_back(X.A().rec);
            X.skip(1);
        }
        if (!sortField.empty()) {
            int f = T()->fieldIndex(sortField);
            if (f >= 0) {
                std::stable_sort(recs.begin(), recs.end(), [&](int a, int b) {
                    xb::Val x = T()->get(a, f), y = T()->get(b, f);
                    bool lt = x.t == 'C' ? x.s < y.s : x.t == 'L' ? x.b < y.b : x.n < y.n;
                    bool gt = x.t == 'C' ? x.s > y.s : x.t == 'L' ? x.b > y.b : x.n > y.n;
                    return sortDesc ? gt : lt;
                });
            }
        }
        bsel = std::clamp(bsel, 0, std::max(0, (int)recs.size() - 1));
    }
    void startBrowse() {
        if (!T()) {
            if (col == P_DATA && row > 0) useFile(selectedName());
            if (!T()) {
                error("No database file in use");
                return;
            }
        }
        haveForm = false;
        loadRecs();
        bsel = btop = bfld = bleft = 0;
        editView = false;
        bediting = false;
        scr = S_BROWSE;
    }
    int curRec() { return recs.empty() ? 0 : recs[std::clamp(bsel, 0, (int)recs.size() - 1)]; }
    // the fields Browse shows: the query's view, or all of them
    std::vector<int> viewFields;
    std::vector<int> shownFields() {
        std::vector<int> v;
        if (!queryInUse.empty())
            for (int f : viewFields)
                if (f < (int)T()->fields.size()) v.push_back(f);
        if (v.empty())
            for (int f = 0; f < (int)T()->fields.size(); ++f) v.push_back(f);
        return v;
    }
    std::string shown(int rec, int f) {
        xb::Val v = T()->get(rec, f);
        const xb::Field& fd = T()->fields[f];
        if (fd.type == 'M') return "memo";
        if (fd.type == 'L') return v.b ? "Y" : "N";
        return X.toEditText(v, fd.type, fd.len, fd.dec);
    }
    void drawStatusBar(Screen& s, const std::string& mode) {
        int y = H - 3;
        s.fill(0, y, W, 1, U' ', cStat);
        std::string path = up(wToUtf8(dir)) + "\\" + tableName();
        if (path.size() > 30) path = "..." + path.substr(path.size() - 27);
        int rec = curRec();
        std::string st = mode + " │" + path + " │Rec " + (rec ? std::to_string(rec) : std::string("None")) + "/" +
                         std::to_string(T() ? T()->count() : 0) + " │" + (queryInUse.empty() ? "File" : "View") + " │" +
                         (rec && T()->deleted(rec) ? "Del" : "   ") + " │";
        s.text(1, y, U8(st), cStat, W - 2);
        s.text(W - 5, y, A.capsLock() ? "Caps" : "", cStat);
    }
    void drawBrowse(Screen& s) {
        if (!T()) {
            scr = S_CC;
            return;
        }
        if (editView) {
            drawEditView(s);
            return;
        }
        int y0 = 2, rows = H - 7;
        std::vector<int> L = shownFields();
        int nl = (int)L.size();
        int bpos = (int)(std::find(L.begin(), L.end(), bfld) - L.begin());
        if (bpos >= nl) {
            bpos = 0;
            bfld = L[0];
        }
        if (bpos < bleft) bleft = bpos;
        // columns that fit
        auto widthOf = [&](int f) {
            const xb::Field& fd = T()->fields[f];
            int w = fd.type == 'D' ? 8 : fd.type == 'M' ? 4 : fd.type == 'L' ? 1 : fd.len;
            return std::max(w, (int)fd.name.size());
        };
        for (;;) {
            int x = 1;
            int last = bleft;
            for (int i = bleft; i < nl; ++i) {
                if (x + widthOf(L[i]) + 1 > W - 1 && i > bleft) break;
                x += widthOf(L[i]) + 1;
                last = i;
            }
            if (bpos <= last || bleft >= bpos) break;
            ++bleft;
        }
        // the header box
        s.fill(0, y0, W, 1, 0x2550, cLine);
        int x = 1;
        std::vector<std::pair<int, int>> cols;
        for (int i = bleft; i < nl; ++i) {
            int f = L[i];
            int w = widthOf(f);
            if (x + w + 1 > W - 1 && i > bleft) break;
            cols.push_back({f, x});
            s.text(x, y0 + 1, U8(T()->fields[f].name), cHead, w);
            x += w + 1;
            if (x - 1 < W) {
                s.put(x - 1, y0, 0x2564, cLine);
                s.put(x - 1, y0 + 1, 0x2502, cLine);
                s.put(x - 1, y0 + 2, 0x256A, cLine);
            }
        }
        for (int i = 0; i < W; ++i)
            if (s.at(i, y0 + 2)->ch != 0x256A) s.put(i, y0 + 2, 0x2550, cLine);
        if (bsel < btop) btop = bsel;
        if (bsel >= btop + rows) btop = bsel - rows + 1;
        for (int r = 0; r < rows && btop + r < (int)recs.size(); ++r) {
            int rec = recs[btop + r], y = y0 + 3 + r;
            for (auto& c : cols) {
                int w = widthOf(c.first);
                bool on = btop + r == bsel && c.first == bfld;
                std::u32string t = on && bediting ? bbuf : U8(shown(rec, c.first));
                uint8_t at = on ? cFieldOn : (btop + r == bsel ? cBright : cBg);
                if (on) s.fill(c.second, y, w, 1, U' ', at);
                s.text(c.second, y, t, at, w);
                if (on && pr.type == Prompt::NONE && menuOpen < 0) {
                    s.curX = c.second + (bediting ? std::min(bcaret, w - 1) : 0);
                    s.curY = y;
                    s.curOn = true;
                }
                if (c.second + w < W) s.put(c.second + w, y, 0x2502, cLine);
            }
            if (T()->deleted(rec)) s.put(0, y, U'*', cMsg);
        }
        if (recs.empty()) s.text(2, y0 + 3, "No records (PgDn adds one)", cBright);
        drawStatusBar(s, "Browse");
        navLine(s, "Edit:F2  Field:Tab/Shift-Tab  Delete:Ctrl-U  Save/Exit:Ctrl-End  Menus:F10");
    }
    // the fields of the Edit view: (row, col, field) from the form, or one per line
    struct FPos {
        int r, c, f;
    };
    struct TPos {
        int r, c;
        std::string text;
    };
    void editLayout(std::vector<FPos>& fp, std::vector<TPos>& tp) {
        fp.clear();
        tp.clear();
        if (haveForm) {
            for (auto& it : form.items) {
                std::istringstream is(it);
                std::string kind;
                int r, c;
                is >> kind >> r >> c;
                std::string rest;
                std::getline(is, rest);
                rest = trim(rest);
                if (up(kind) == "LABEL") tp.push_back({r, c, rest});
                else {
                    int f = T()->fieldIndex(up(rest));
                    if (f >= 0) fp.push_back({r, c, f});
                }
            }
            std::stable_sort(fp.begin(), fp.end(), [](const FPos& a, const FPos& b) { return a.r != b.r ? a.r < b.r : a.c < b.c; });
            return;
        }
        int lw = 0;
        for (auto& f : T()->fields) lw = std::max(lw, (int)f.name.size());
        for (int f = 0; f < (int)T()->fields.size(); ++f) {
            tp.push_back({2 + f, 2, T()->fields[f].name});
            fp.push_back({2 + f, 4 + lw, f});
        }
    }
    void drawEditView(Screen& s) {
        std::vector<FPos> fp;
        std::vector<TPos> tp;
        editLayout(fp, tp);
        int rec = curRec();
        for (auto& t : tp)
            if (t.r < H - 3) s.text(t.c, t.r, U8(t.text), cBright, W - t.c);
        if (!rec) {
            s.text(2, 3, "No records (PgDn adds one)", cBright);
        } else {
            for (int i = 0; i < (int)fp.size(); ++i) {
                const FPos& p = fp[i];
                if (p.r >= H - 3) continue;
                const xb::Field& fd = T()->fields[p.f];
                int w = std::min(fd.type == 'D' ? 8 : fd.type == 'L' ? 1 : fd.type == 'M' ? 4 : fd.len, W - p.c - 1);
                bool on = p.f == bfld;
                std::u32string t = on && bediting ? bbuf : U8(shown(rec, p.f));
                uint8_t at = on ? cFieldOn : cField;
                s.fill(p.c, p.r, w, 1, U' ', at);
                s.text(p.c, p.r, t, at, w);
                if (on && pr.type == Prompt::NONE && menuOpen < 0) {
                    s.curX = p.c + (bediting ? std::min(bcaret, w - 1) : 0);
                    s.curY = p.r;
                    s.curOn = true;
                }
            }
        }
        drawStatusBar(s, "Edit  ");
        navLine(s, "Browse:F2  Record:PgUp/PgDn  Delete:Ctrl-U  Save/Exit:Ctrl-End  Menus:F10");
    }
    bool commitCell() {
        if (!bediting) return true;
        int rec = curRec();
        if (!rec) return true;
        const xb::Field& fd = T()->fields[bfld];
        std::string t = S8(bbuf);
        if (fd.type == 'L') {
            char c = t.empty() ? 'F' : (char)toupper((unsigned char)t[0]);
            T()->put(rec, bfld, xb::Val::L(c == 'Y' || c == 'T'));
        } else {
            xb::Val v = X.fromText(t, fd.type, fd.dec);
            if (fd.type == 'D' && !trim(t).empty() && v.n == 0) {
                error("Invalid date (MM/DD/YY)");
                return false;
            }
            T()->put(rec, bfld, v);
        }
        T()->dirty = true;
        X.indexesChanged(X.A());
        bediting = false;
        return true;
    }
    void startCellEdit(char32_t first) {
        bediting = true;
        bbuf = first ? std::u32string(1, first) : U8(trim(shown(curRec(), bfld)));
        bcaret = (int)bbuf.size();
    }
    void addRecord() {
        commitCell();
        int n = T()->appendBlank();
        T()->dirty = true;
        X.indexesChanged(X.A());
        recs.push_back(n);
        bsel = (int)recs.size() - 1;
        bfld = editView ? (editFields().empty() ? 0 : editFields()[0]) : 0;
    }
    std::vector<int> editFields() {
        std::vector<FPos> fp;
        std::vector<TPos> tp;
        editLayout(fp, tp);
        std::vector<int> v;
        for (auto& p : fp) v.push_back(p.f);
        return v;
    }
    void toggleDelete() {
        int rec = curRec();
        if (!rec) return;
        T()->setDeleted(rec, !T()->deleted(rec));
        T()->dirty = true;
    }
    void blankRecord() {
        int rec = curRec();
        if (!rec) return;
        for (int f = 0; f < (int)T()->fields.size(); ++f) {
            const xb::Field& fd = T()->fields[f];
            T()->put(rec, f, fd.type == 'N' ? xb::Val::N(0) : fd.type == 'D' ? xb::Val::D(0) : fd.type == 'L' ? xb::Val::L(false) : xb::Val::C(""));
        }
        T()->dirty = true;
    }
    void unmarkAll() {
        for (int r = 1; r <= T()->count(); ++r) T()->setDeleted(r, false);
        T()->dirty = true;
    }
    void pack() {
        askYN(U("Erase the records marked for deletion? (Y/N) "), [this](bool y) {
            if (!y) return;
            X.afterFullScreen();
            X.command("PACK");
            loadRecs();
        });
    }
    void createIndex() {
        ask(U("Index on field or expression: "), U8(T()->fields[bfld].name), [this](const std::u32string& v) {
            std::string e = trim(S8(v));
            if (e.empty()) return;
            std::string tag = up(e.substr(0, std::min<size_t>(8, e.find_first_of(" (+-,") == std::string::npos ? e.size() : e.find_first_of(" (+-,"))));
            X.afterFullScreen();
            X.command("INDEX ON " + e + " TO " + tag);
            if (!X.lastError.empty()) {
                errS(X.lastError);
                X.lastError.clear();
            }
            loadRecs();
            say(U8("Ordered by " + e));
        });
    }
    void orderBy() {
        int n = (int)X.A().idx.size();
        if (!n) {
            ask(U("Sort the view by field: "), U8(T()->fields[bfld].name), [this](const std::u32string& v) {
                sortField = up(trim(S8(v)));
                sortDesc = false;
                loadRecs();
            });
            return;
        }
        X.command("SET ORDER TO " + std::to_string((X.A().order % n) + 1));
        loadRecs();
        say(U8("Order: " + X.A().idx[X.A().order - 1].expr));
    }
    void gotoRecord() {
        ask(U("Record number: "), U"", [this](const std::u32string& v) {
            int n = std::atoi(S8(v).c_str());
            for (int i = 0; i < (int)recs.size(); ++i)
                if (recs[i] == n) {
                    bsel = i;
                    return;
                }
            error("Record not in view");
        });
    }
    void search() {
        ask(U("Search the field for: "), U"", [this](const std::u32string& v) {
            std::string t = up(trim(S8(v)));
            for (int k = 1; k <= (int)recs.size(); ++k) {
                int i = (bsel + k) % (int)recs.size();
                if (up(shown(recs[i], bfld)).find(t) != std::string::npos) {
                    bsel = i;
                    return;
                }
            }
            error("Not found");
        });
    }
    void leaveBrowse() {
        commitCell();
        X.afterFullScreen();
        scr = S_CC;
    }
    void browseKey(const Key& k) {
        int n = (int)recs.size();
        std::vector<int> ef = editView ? editFields() : std::vector<int>();
        auto nextField = [&](int d) {
            if (!editView) {
                std::vector<int> L = shownFields();
                int i = (int)(std::find(L.begin(), L.end(), bfld) - L.begin());
                i = std::clamp(i + d, 0, (int)L.size() - 1);
                bfld = L[i];
                return;
            }
            if (ef.empty()) return;
            int i = (int)(std::find(ef.begin(), ef.end(), bfld) - ef.begin());
            i = std::clamp(i + d, 0, (int)ef.size() - 1);
            bfld = ef[i];
        };
        if (bediting) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; bediting = false; return;
                case VK_LEFT: if (bcaret > 0) --bcaret; return;
                case VK_RIGHT: if (bcaret < (int)bbuf.size()) ++bcaret; return;
                case VK_HOME: bcaret = 0; return;
                case VK_END: if (!k.ctrl) { bcaret = (int)bbuf.size(); return; } break;
                case VK_BACK: eatChar = true; if (bcaret > 0) bbuf.erase(--bcaret, 1); return;
                case VK_DELETE: if (bcaret < (int)bbuf.size()) bbuf.erase(bcaret, 1); return;
            }
            if (!commitCell()) return;
        }
        if (k.ctrl && k.vk == VK_END) {
            leaveBrowse();
            return;
        }
        if (k.ctrl && k.vk == 'U') {
            eatChar = true;
            toggleDelete();
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; leaveBrowse(); return;
            case FK(2): editView = !editView; if (editView && !ef.empty()) bfld = editFields()[0]; return;
            case VK_TAB: eatChar = true; nextField(k.shift ? -1 : 1); return;
            case VK_RETURN:
                eatChar = true;
                if (editView) nextField(1);
                else if (bsel < n - 1) ++bsel;
                return;
            case VK_UP:
                if (editView) nextField(-1);
                else if (bsel > 0) --bsel;
                return;
            case VK_DOWN:
                if (editView) nextField(1);
                else if (bsel < n - 1) ++bsel;
                else askAdd();
                return;
            case VK_LEFT: if (!editView) nextField(-1); return;
            case VK_RIGHT: if (!editView) nextField(1); return;
            case VK_PRIOR:
                if (editView) bsel = std::max(0, bsel - 1);
                else bsel = std::max(0, bsel - (H - 7));
                return;
            case VK_NEXT:
                if (bsel >= n - 1) askAdd();
                else if (editView) ++bsel;
                else bsel = std::min(n - 1, bsel + (H - 7));
                return;
            case VK_HOME: if (k.ctrl) bsel = 0; else bfld = editView && !ef.empty() ? ef[0] : shownFields()[0]; return;
            case VK_END: bfld = editView && !ef.empty() ? ef.back() : shownFields().back(); return;
            case FK(3): if (!editView) nextField(-1); return;
            case FK(4): if (!editView) nextField(1); return;
        }
    }
    void askAdd() {
        askYN(U("===> Add new records? (Y/N) "), [this](bool y) {
            if (y) addRecord();
        });
    }
    void browseChar(char32_t c) {
        if (c < 32 || !curRec()) return;
        if (T()->fields[bfld].type == 'M') {
            error("Memo fields: use the dot prompt (EDIT)");
            return;
        }
        if (!bediting) startCellEdit(c);
        else {
            bbuf.insert(bbuf.begin() + bcaret, c);
            ++bcaret;
        }
        const xb::Field& fd = T()->fields[bfld];
        int w = fd.type == 'D' ? 8 : fd.type == 'L' ? 1 : fd.len;
        if ((int)bbuf.size() >= w && fd.type != 'C') {
            // a full numeric / date / logical field moves on, as dBASE does
            commitCell();
        }
    }

    // ============================================================ database design
    std::vector<xb::Field> sfields;
    bool sNew = false;
    int ssel = 0, scol = 0;
    std::u32string sbuf;
    bool sedit = false;
    int scaret = 0;
    std::string sNewName;
    void newStructure() {
        sfields.clear();
        sfields.push_back({"", 'C', 10, 0});
        sNew = true;
        ssel = scol = 0;
        sedit = false;
        scr = S_STRUCT;
    }
    void modifyStructure() {
        if (!T()) return;
        sfields = T()->fields;
        sNew = false;
        ssel = scol = 0;
        sedit = false;
        scr = S_STRUCT;
    }
    static const char* typeName(char t) {
        switch (t) {
            case 'N': return "Numeric";
            case 'D': return "Date";
            case 'L': return "Logical";
            case 'M': return "Memo";
            case 'F': return "Float";
            default: return "Character";
        }
    }
    void drawStruct(Screen& s) {
        int y0 = 3;
        s.text(2, y0 - 1, U8(sNew ? "Layout of a new database file" : "Layout of " + tableName() + ".DBF"), cHead);
        int rw = 0;
        for (auto& f : sfields) rw += f.len;
        s.text(W - 30, y0 - 1, U8("Bytes remaining: " + std::to_string(4000 - rw - 1)), cBg);
        s.box(1, y0, 60, std::min(H - 6 - y0, (int)sfields.size() + 4), cLine, false);
        s.text(3, y0 + 1, " Num  Field Name   Field Type  Width   Dec    Index", cHead);
        s.fill(2, y0 + 2, 58, 1, 0x2500, cLine);
        int rows = std::min(H - 9 - y0, (int)sfields.size());
        int top = std::max(0, ssel - rows + 1);
        for (int r = 0; r < rows && top + r < (int)sfields.size(); ++r) {
            int i = top + r, y = y0 + 3 + r;
            const xb::Field& f = sfields[i];
            s.text(3, y, U8(padL(std::to_string(i + 1), 4)), cBg);
            std::string cells[4] = {f.name, typeName(f.type), std::to_string(f.len), f.type == 'N' || f.type == 'F' ? std::to_string(f.dec) : ""};
            int cx[4] = {9, 22, 34, 42}, cw[4] = {10, 10, 3, 2};
            for (int c = 0; c < 4; ++c) {
                bool on = i == ssel && c == scol;
                uint8_t at = on ? cFieldOn : cField;
                s.fill(cx[c], y, cw[c], 1, U' ', at);
                std::u32string t = on && sedit ? sbuf : U8(cells[c]);
                s.text(cx[c], y, t, at, cw[c]);
                if (on && pr.type == Prompt::NONE && menuOpen < 0) {
                    s.curX = cx[c] + (sedit ? std::min(scaret, cw[c] - 1) : 0);
                    s.curY = y;
                    s.curOn = true;
                }
            }
            s.text(49, y, "N", cBg);
        }
        int y = H - 3;
        s.fill(0, y, W, 1, U' ', cStat);
        s.text(1, y, U8("Database │" + (sNew ? std::string("<NEW>") : tableName()) + " │Field " +
                         std::to_string(ssel + 1) + "/" + std::to_string(sfields.size())),
               cStat, W - 2);
        navLine(s, scol == 1 ? "Type: C N D L M (or Space)  Insert:Ctrl-N  Delete:Ctrl-U  Save:Ctrl-End  Menus:F10"
                             : "Field names begin with a letter  Insert:Ctrl-N  Delete:Ctrl-U  Save:Ctrl-End  Menus:F10");
    }
    void structCommit() {
        if (!sedit) return;
        xb::Field& f = sfields[ssel];
        std::string t = up(trim(S8(sbuf)));
        if (scol == 0) {
            std::string n;
            for (char c : t)
                if (std::isalnum((unsigned char)c) || c == '_') n += c;
            if (n.size() > 10) n.resize(10);
            if (!n.empty() && !std::isalpha((unsigned char)n[0])) n = "F" + n.substr(0, 9);
            f.name = n;
        } else if (scol == 2) {
            int w = std::atoi(t.c_str());
            if (f.type == 'C') f.len = std::clamp(w, 1, 254);
            else if (f.type == 'N' || f.type == 'F') f.len = std::clamp(w, 1, 20);
        } else if (scol == 3) {
            if (f.type == 'N' || f.type == 'F') f.dec = std::clamp(std::atoi(t.c_str()), 0, std::max(0, f.len - 2));
        }
        sedit = false;
    }
    void setType(xb::Field& f, char t) {
        f.type = t == 'F' ? 'N' : t;
        if (t == 'D') f.len = 8;
        if (t == 'L') f.len = 1;
        if (t == 'M') f.len = 10;
        if (t == 'N' && (f.len < 1 || f.len > 20)) f.len = 10;
        if (t != 'N') f.dec = 0;
    }
    void structInsert() {
        structCommit();
        sfields.insert(sfields.begin() + ssel, xb::Field{"", 'C', 10, 0});
        scol = 0;
    }
    void structDelete() {
        structCommit();
        if (sfields.size() > 1) sfields.erase(sfields.begin() + ssel);
        ssel = std::min(ssel, (int)sfields.size() - 1);
    }
    void structSave(bool thenEnter) {
        structCommit();
        std::vector<xb::Field> f;
        for (auto& x : sfields)
            if (!x.name.empty()) f.push_back(x);
        if (f.empty()) {
            error("Define at least one field");
            return;
        }
        for (size_t i = 0; i < f.size(); ++i)
            for (size_t j = i + 1; j < f.size(); ++j)
                if (f[i].name == f[j].name) {
                    errS("Field name already in use: " + f[i].name);
                    return;
                }
        if (sNew) {
            ask(U("Save as: "), U"", [this, f, thenEnter](const std::u32string& v) {
                std::string n = up(trim(S8(v)));
                if (n.empty()) return;
                std::string err;
                std::string p = wToUtf8(dir + L"\\" + utf8ToW(n) + L".DBF");
                if (!X.createTable(p, f, err)) {
                    errS(err);
                    return;
                }
                useFile(n);
                scr = S_CC;
                col = P_DATA;
                row = 1;
                if (thenEnter) startBrowse();
            });
            return;
        }
        std::string err;
        X.afterFullScreen();
        if (!X.modifyStructure(f, err)) {
            errS(err);
            return;
        }
        scr = S_CC;
        if (thenEnter) startBrowse();
    }
    void structKey(const Key& k) {
        int n = (int)sfields.size();
        if (sedit) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; sedit = false; return;
                case VK_LEFT: if (scaret > 0) --scaret; return;
                case VK_RIGHT: if (scaret < (int)sbuf.size()) ++scaret; return;
                case VK_BACK: eatChar = true; if (scaret > 0) sbuf.erase(--scaret, 1); return;
                case VK_DELETE: if (scaret < (int)sbuf.size()) sbuf.erase(scaret, 1); return;
            }
            structCommit();
        }
        if (k.ctrl && k.vk == VK_END) {
            structSave(false);
            return;
        }
        if (k.ctrl && k.vk == 'N') {
            eatChar = true;
            structInsert();
            return;
        }
        if (k.ctrl && k.vk == 'U') {
            eatChar = true;
            structDelete();
            return;
        }
        auto next = [&]() {
            int maxCol = sfields[ssel].type == 'N' ? 3 : (sfields[ssel].type == 'C' ? 2 : 1);
            if (scol < maxCol) ++scol;
            else {
                scol = 0;
                if (ssel == n - 1) {
                    if (!sfields[ssel].name.empty()) sfields.push_back({"", 'C', 10, 0});
                    else return;
                }
                ++ssel;
            }
        };
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                askYN(U("Are you sure you want to abandon operation? (Y/N) "), [this](bool y) {
                    if (y) scr = S_CC;
                });
                return;
            case VK_RETURN:
            case VK_TAB:
                eatChar = true;
                if (k.shift) scol = std::max(0, scol - 1);
                else next();
                return;
            case VK_UP: ssel = std::max(0, ssel - 1); return;
            case VK_DOWN:
                if (ssel < n - 1) ++ssel;
                else if (!sfields[ssel].name.empty()) {
                    sfields.push_back({"", 'C', 10, 0});
                    ++ssel;
                    scol = 0;
                }
                return;
            case VK_LEFT: scol = std::max(0, scol - 1); return;
            case VK_RIGHT: scol = std::min(3, scol + 1); return;
        }
    }
    void structChar(char32_t c) {
        if (c < 32) return;
        xb::Field& f = sfields[ssel];
        if (scol == 1) {
            char t = (char)toupper((int)(c < 128 ? c : 'C'));
            static const char order[] = {'C', 'N', 'D', 'L', 'M'};
            if (c == U' ') {
                int i = 0;
                while (i < 5 && order[i] != f.type) ++i;
                setType(f, order[(i + 1) % 5]);
            } else if (t == 'C' || t == 'N' || t == 'D' || t == 'L' || t == 'M' || t == 'F') {
                setType(f, t);
                int maxCol = f.type == 'N' ? 3 : f.type == 'C' ? 2 : 1;
                if (maxCol > 1) scol = 2;
            }
            return;
        }
        if (scol == 2 && f.type != 'C' && f.type != 'N') return;
        if (scol == 3 && f.type != 'N') return;
        if (!sedit) {
            sedit = true;
            sbuf.clear();
            scaret = 0;
        }
        sbuf.insert(sbuf.begin() + scaret, c);
        ++scaret;
    }

    // ============================================================ query design
    std::vector<std::string> qcond;   // per field of the file in use
    std::vector<bool> qview;
    int qsel = 0, qleft = 0;
    std::u32string qbuf;
    bool qedit = false;
    std::string qName;
    void newQuery() {
        if (!T()) {
            error("Use a database file first");
            return;
        }
        qName.clear();
        int nf = (int)T()->fields.size();
        qcond.assign(nf, "");
        qview.assign(nf, false);
        qsel = qleft = 0;
        qedit = false;
        scr = S_QUERY;
    }
    bool readQuery(const std::string& n, Design& d) {
        if (!d.load(pathOf(P_QUERY, n))) {
            error("Can't read the query");
            return false;
        }
        std::string f = d.get("FILE");
        if (f != tableName() && !useFile(f)) return false;
        return true;
    }
    void loadQuery(const std::string& n) {
        Design d;
        if (!readQuery(n, d)) return;
        newQuery();
        qName = n;
        for (auto& it : d.items) {
            std::istringstream is(it);
            std::string kind, field;
            is >> kind >> field;
            std::string rest;
            std::getline(is, rest);
            int f = T()->fieldIndex(up(field));
            if (f < 0) continue;
            if (up(kind) == "COND") qcond[f] = trim(rest);
            else qview[f] = true;
        }
    }
    // a condition cell -> a dBASE expression; also the sort it asks for
    std::string cellExpr(const xb::Field& fd, const std::string& cell0, std::string* sort) {
        std::vector<std::string> parts;
        std::string cur;
        bool q = false;
        for (char c : cell0) {
            if (c == '"') q = !q;
            if (c == ',' && !q) {
                parts.push_back(trim(cur));
                cur.clear();
            } else cur += c;
        }
        parts.push_back(trim(cur));
        std::vector<std::string> out;
        for (auto p : parts) {
            if (p.empty()) continue;
            std::string u = up(p);
            if (u == "ASC" || u == "ASC1" || u == "DSC" || u == "DSC1") {
                if (sort) *sort = (u[0] == 'D' ? "-" : "+") + fd.name;
                continue;
            }
            if (u.compare(0, 4, "LIKE") == 0) {
                // Like "S*": the start of the field
                std::string pat = trim(p.substr(4));
                if (pat.size() >= 2 && pat.front() == '"') pat = pat.substr(1, pat.size() - 2);
                size_t star = pat.find_first_of("*?");
                out.push_back("UPPER(" + fd.name + ")=\"" + up(pat.substr(0, star)) + "\"");
                continue;
            }
            std::string op = "=";
            for (const char* o : {"<>", "<=", ">=", "#", "<", ">", "=", "$"})
                if (p.compare(0, std::strlen(o), o) == 0) {
                    op = o;
                    p = trim(p.substr(std::strlen(o)));
                    break;
                }
            if (op == "#") op = "<>";
            std::string val = p;
            if (fd.type == 'C' && (val.empty() || val[0] != '"')) val = "\"" + val + "\"";
            if (fd.type == 'D' && (val.empty() || val[0] != '{')) {
                if (!val.empty() && val[0] == '"') val = val.substr(1, val.size() - 2);
                val = "CTOD(\"" + val + "\")";
            }
            if (fd.type == 'L') val = (up(val).find('Y') != std::string::npos || up(val).find('T') != std::string::npos) ? ".T." : ".F.";
            if (op == "$") out.push_back(val + " $ " + fd.name);
            else if (fd.type == 'L') out.push_back(op == "=" ? (val == ".T." ? fd.name : ".NOT. " + fd.name) : "(" + fd.name + " <> " + val + ")");
            else if (fd.type == 'C' && op == "=") out.push_back("TRIM(" + fd.name + ")==TRIM(" + val + ")");
            else out.push_back(fd.name + " " + op + " " + val);
        }
        std::string e;
        for (auto& x : out) e += (e.empty() ? "" : " .AND. ") + x;
        return e;
    }
    std::string qFilter(std::string* sort) {
        std::string e;
        for (int f = 0; f < (int)qcond.size(); ++f) {
            if (trim(qcond[f]).empty()) continue;
            std::string x = cellExpr(T()->fields[f], qcond[f], sort);
            if (!x.empty()) e += (e.empty() ? "" : " .AND. ") + std::string("(") + x + ")";
        }
        return e;
    }
    void applyQuery(const std::string& name) {
        std::string sort;
        std::string e = qFilter(&sort);
        X.command(e.empty() ? "SET FILTER TO" : "SET FILTER TO " + e);
        if (!X.lastError.empty()) {
            errS(X.lastError + " (" + e + ")");
            X.lastError.clear();
        }
        viewFields.clear();
        for (int f = 0; f < (int)qview.size(); ++f)
            if (qview[f]) viewFields.push_back(f);
        sortField = sort.empty() ? "" : sort.substr(1);
        sortDesc = !sort.empty() && sort[0] == '-';
        queryInUse = name;
    }
    void useQuery(const std::string& n, bool show) {
        loadQuery(n);
        if (!T()) return;
        applyQuery(n);
        scr = S_CC;
        col = P_QUERY;
        row = 1;
        if (show) qShowView();
    }
    void qShowView() {
        haveForm = false;
        loadRecs();
        bsel = btop = bfld = bleft = 0;
        editView = false;
        bediting = false;
        scr = S_BROWSE;
    }
    void qRun() {
        qCommitCell();
        applyQuery(qName.empty() ? "(new)" : qName);
        qShowView();
    }
    void qToggleView() {
        if (qsel < (int)qview.size()) qview[qsel] = !qview[qsel];
    }
    void qAllView() {
        for (size_t i = 0; i < qview.size(); ++i) qview[i] = true;
    }
    void qCommitCell() {
        if (!qedit) return;
        qcond[qsel] = trim(S8(qbuf));
        qedit = false;
    }
    void qSave(bool exit) {
        qCommitCell();
        auto save = [this, exit](const std::string& n) {
            Design d;
            d.kv["FILE"] = tableName();
            for (int f = 0; f < (int)qcond.size(); ++f)
                if (!trim(qcond[f]).empty()) d.items.push_back("COND " + T()->fields[f].name + " " + qcond[f]);
            for (int f = 0; f < (int)qview.size(); ++f)
                if (qview[f]) d.items.push_back("VIEW " + T()->fields[f].name);
            if (!d.save(pathOf(P_QUERY, n))) {
                error("Can't save the query");
                return;
            }
            qName = n;
            applyQuery(n);
            if (exit) {
                scr = S_CC;
                col = P_QUERY;
                row = 1;
            }
        };
        if (qName.empty()) {
            ask(U("Save this query as: "), U"", [save](const std::u32string& v) {
                std::string n = up(trim(toUtf8(v)));
                if (!n.empty()) save(n);
            });
        } else save(qName);
    }
    void drawQuery(Screen& s) {
        int nf = (int)T()->fields.size();
        qsel = std::clamp(qsel, 0, nf - 1);
        if (qsel < qleft) qleft = qsel;
        // the file skeleton
        int y = 3;
        std::string fn = tableName() + ".DBF";
        int x = 1;
        s.box(0, y - 1, W, 4, cLine, false);
        s.text(x, y, U8(padR(fn, 14)), cHead);
        s.put(x + 14, y, 0x2502, cLine);
        s.put(x + 14, y + 1, 0x2502, cLine);
        std::vector<std::pair<int, int>> cols;
        int cx = x + 15;
        for (;;) {
            cols.clear();
            cx = x + 15;
            for (int f = qleft; f < nf; ++f) {
                int w = std::max(10, (int)T()->fields[f].name.size() + 2);
                if (cx + w + 1 > W - 1) break;
                cols.push_back({f, cx});
                cx += w + 1;
            }
            bool vis = false;
            for (auto& c : cols) vis = vis || c.first == qsel;
            if (vis || qleft >= qsel) break;
            ++qleft;
        }
        for (auto& c : cols) {
            int w = std::max(10, (int)T()->fields[c.first].name.size() + 2);
            std::string nm = (qview[c.first] ? "↓" : "") + T()->fields[c.first].name;
            s.text(c.second, y, U8(nm), qview[c.first] ? cBright : cBg, w);
            bool on = c.first == qsel;
            std::u32string t = on && qedit ? qbuf : U8(qcond[c.first]);
            s.fill(c.second, y + 1, w, 1, U' ', on ? cFieldOn : cBg);
            s.text(c.second, y + 1, t, on ? cFieldOn : cBright, w);
            if (on && pr.type == Prompt::NONE && menuOpen < 0) {
                s.curX = c.second + std::min((int)t.size(), w - 1);
                s.curY = y + 1;
                s.curOn = true;
            }
            s.put(c.second + w, y, 0x2502, cLine);
            s.put(c.second + w, y + 1, 0x2502, cLine);
        }
        // the view skeleton
        int vy = H - 7;
        std::string view = "View─ " + (qName.empty() ? std::string("<NEW>") : qName);
        s.text(1, vy, U8(view), cHead);
        int vx = 1;
        int vy2 = vy + 1;
        bool any = false;
        for (int f = 0; f < nf; ++f)
            if (qview[f]) {
                std::string t = tableName() + "->" + T()->fields[f].name;
                if (vx + (int)t.size() + 3 > W) break;
                s.text(vx, vy2, U8(" " + t + " "), cField);
                vx += (int)t.size() + 3;
                any = true;
            }
        if (!any) s.text(1, vy2, "(F5 puts the highlighted field in the view)", cBg);
        std::string e = qFilter(nullptr);
        s.text(1, vy + 3, U8("Filter: " + (e.empty() ? std::string("(all records)") : e)), cBg, W - 2);
        int sy = H - 3;
        s.fill(0, sy, W, 1, U' ', cStat);
        s.text(1, sy, U8("Query │" + up(wToUtf8(dir)) + "\\" + (qName.empty() ? "<NEW>" : qName) + " │File 1/1"), cStat, W - 2);
        navLine(s, "Conditions: >100  \"MA\"  $\"son\"  Like \"S*\"  Asc/Dsc  Field:F5  Data:F2  Save:Ctrl-End");
    }
    void queryKey(const Key& k) {
        int nf = (int)qcond.size();
        if (qedit) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; qedit = false; return;
                case VK_BACK: eatChar = true; if (!qbuf.empty()) qbuf.pop_back(); return;
            }
            qCommitCell();
        }
        if (k.ctrl && k.vk == VK_END) {
            qSave(true);
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                scr = S_CC;
                return;
            case VK_TAB:
            case VK_RIGHT: eatChar = k.vk == VK_TAB; qsel = std::min(nf - 1, qsel + (k.shift ? -1 : 1)); if (qsel < 0) qsel = 0; return;
            case VK_LEFT: qsel = std::max(0, qsel - 1); return;
            case VK_RETURN: eatChar = true; return;
            case FK(5): qToggleView(); return;
            case FK(2): qRun(); return;
            case VK_DELETE: qcond[qsel].clear(); return;
        }
    }
    void queryChar(char32_t c) {
        if (c < 32) return;
        if (!qedit) {
            qedit = true;
            qbuf = U8(qcond[qsel]);
        }
        qbuf += c;
    }

    // ============================================================ forms
    Design fdes;
    std::string fdName;
    int fdSel = 0;
    void newForm() {
        if (!T()) {
            error("Use a database file first");
            return;
        }
        fdName.clear();
        fdes = Design{};
        fdes.kv["FILE"] = tableName();
        quickLayout();
        scr = S_FORMDES;
    }
    void quickLayout() {
        fdes.items.clear();
        int lw = 0;
        for (auto& f : T()->fields) lw = std::max(lw, (int)f.name.size());
        for (int f = 0; f < (int)T()->fields.size(); ++f) {
            fdes.items.push_back("LABEL " + std::to_string(2 + f) + " 2 " + T()->fields[f].name);
            fdes.items.push_back("FIELD " + std::to_string(2 + f) + " " + std::to_string(4 + lw) + " " + T()->fields[f].name);
        }
        fdSel = 0;
    }
    void loadForm(const std::string& n) {
        Design d;
        if (!d.load(pathOf(P_FORM, n))) {
            error("Can't read the form");
            return;
        }
        if (d.get("FILE") != tableName() && !useFile(d.get("FILE"))) return;
        fdes = d;
        fdName = n;
        fdSel = 0;
        scr = S_FORMDES;
    }
    void useForm(const std::string& n) {
        Design d;
        if (!d.load(pathOf(P_FORM, n))) {
            error("Can't read the form");
            return;
        }
        if (d.get("FILE") != tableName() && !useFile(d.get("FILE"))) return;
        form = d;
        haveForm = true;
        formInUse = n;
        loadRecs();
        bsel = btop = bleft = 0;
        editView = true;
        bediting = false;
        std::vector<int> ef = editFields();
        bfld = ef.empty() ? 0 : ef[0];
        scr = S_BROWSE;
    }
    struct Item {
        std::string kind;
        int r, c;
        std::string text;
    };
    Item parseItem(const std::string& s) {
        std::istringstream is(s);
        Item it;
        is >> it.kind >> it.r >> it.c;
        std::getline(is, it.text);
        it.text = trim(it.text);
        it.kind = up(it.kind);
        return it;
    }
    std::string itemStr(const Item& it) { return it.kind + " " + std::to_string(it.r) + " " + std::to_string(it.c) + " " + it.text; }
    void drawFormDesign(Screen& s) {
        for (int i = 0; i < (int)fdes.items.size(); ++i) {
            Item it = parseItem(fdes.items[i]);
            bool on = i == fdSel;
            if (it.r < 1 || it.r >= H - 3) continue;
            if (it.kind == "LABEL") s.text(it.c, it.r, U8(it.text), on ? cSel : cBright, W - it.c);
            else {
                int f = T()->fieldIndex(it.text);
                int w = f < 0 ? 10 : T()->fields[f].type == 'D' ? 8 : T()->fields[f].type == 'L' ? 1 : T()->fields[f].type == 'M' ? 4 : T()->fields[f].len;
                char ch = f >= 0 && T()->fields[f].type == 'N' ? '9' : f >= 0 && T()->fields[f].type == 'D' ? 'D' : f >= 0 && T()->fields[f].type == 'L' ? 'L' : 'X';
                s.fill(it.c, it.r, std::min(w, W - it.c), 1, (char32_t)ch, on ? cSel : cField);
            }
        }
        int sy = H - 3;
        s.fill(0, sy, W, 1, U' ', cStat);
        Item cur = fdes.items.empty() ? Item{} : parseItem(fdes.items[fdSel]);
        s.text(1, sy, U8("Form │" + (fdName.empty() ? std::string("<NEW>") : fdName) + " │Row:" + std::to_string(cur.r) +
                         " Col:" + std::to_string(cur.c) + " │" + (cur.kind == "FIELD" ? "Field " + cur.text : "Text")),
               cStat, W - 2);
        navLine(s, "Select:Tab  Move:arrows  Add field:F5  Add text:Ins  Edit text:Enter  Remove:Del  Save:Ctrl-End");
    }
    void fdAddField() {
        std::vector<std::pair<std::string, std::function<void()>>> it;
        for (auto& f : T()->fields) {
            std::string n = f.name;
            it.push_back({n, [this, n] {
                              fdes.items.push_back("FIELD 20 10 " + n);
                              fdSel = (int)fdes.items.size() - 1;
                          }});
        }
        openPopup("Add field:", it);
    }
    void fdAddText() {
        ask(U("Text: "), U"", [this](const std::u32string& v) {
            if (v.empty()) return;
            fdes.items.push_back("LABEL 20 4 " + S8(v));
            fdSel = (int)fdes.items.size() - 1;
        });
    }
    void fdDelete() {
        if (fdes.items.empty()) return;
        fdes.items.erase(fdes.items.begin() + fdSel);
        fdSel = std::max(0, std::min(fdSel, (int)fdes.items.size() - 1));
    }
    void fdSave() {
        auto save = [this](const std::string& n) {
            if (!fdes.save(pathOf(P_FORM, n))) {
                error("Can't save the form");
                return;
            }
            fdName = n;
            scr = S_CC;
            col = P_FORM;
        };
        if (fdName.empty())
            ask(U("Save this form as: "), U8(tableName()), [save](const std::u32string& v) {
                std::string n = up(trim(toUtf8(v)));
                if (!n.empty()) save(n);
            });
        else save(fdName);
    }
    void formKey(const Key& k) {
        int n = (int)fdes.items.size();
        if (k.ctrl && k.vk == VK_END) {
            fdSave();
            return;
        }
        if (!n && k.vk != VK_ESCAPE && k.vk != FK(5) && k.vk != VK_INSERT) return;
        Item it = n ? parseItem(fdes.items[fdSel]) : Item{};
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                askYN(U("Abandon the changes to this form? (Y/N) "), [this](bool y) {
                    if (y) scr = S_CC;
                });
                return;
            case VK_TAB: eatChar = true; fdSel = (fdSel + (k.shift ? n - 1 : 1)) % n; return;
            case VK_UP: it.r = std::max(1, it.r - 1); break;
            case VK_DOWN: it.r = std::min(H - 4, it.r + 1); break;
            case VK_LEFT: it.c = std::max(0, it.c - 1); break;
            case VK_RIGHT: it.c = std::min(W - 2, it.c + 1); break;
            case VK_DELETE: fdDelete(); return;
            case VK_INSERT: fdAddText(); return;
            case FK(5): fdAddField(); return;
            case VK_RETURN:
                eatChar = true;
                if (it.kind == "LABEL") {
                    int sel = fdSel;
                    ask(U("Text: "), U8(it.text), [this, sel, it](const std::u32string& v) {
                        Item x = it;
                        x.text = S8(v);
                        if (sel < (int)fdes.items.size()) fdes.items[sel] = itemStr(x);
                    });
                }
                return;
            default: return;
        }
        fdes.items[fdSel] = itemStr(it);
    }

    // ============================================================ reports and labels
    std::vector<std::string> preview;
    int pvTop = 0;
    std::string pvTitle;
    void reportSetup(const std::string& n) {
        Design d;
        if (!n.empty() && !d.load(pathOf(P_REPORT, n))) {
            error("Can't read the report");
            return;
        }
        if (!n.empty() && d.get("FILE") != tableName() && !useFile(d.get("FILE"))) return;
        if (!T()) {
            error("Use a database file first");
            return;
        }
        std::string all;
        for (auto& f : T()->fields) all += (all.empty() ? "" : ",") + f.name;
        auto step = std::make_shared<Design>(d);
        if (n.empty()) {
            step->kv["FILE"] = tableName();
            step->kv["FIELDS"] = all;
            step->kv["TOTALS"] = "Y";
        }
        ask(U("Report title: "), U8(step->get("TITLE", tableName() + " Report")), [this, step, n](const std::u32string& t) {
            step->kv["TITLE"] = S8(t);
            ask(U("Fields (in order, separated by commas): "), U8(step->get("FIELDS")), [this, step, n](const std::u32string& f) {
                step->kv["FIELDS"] = up(S8(f));
                ask(U("Group by field (blank for none): "), U8(step->get("GROUP")), [this, step, n](const std::u32string& g) {
                    step->kv["GROUP"] = up(trim(S8(g)));
                    askYN(U("Totals of the numeric fields? (Y/N) "), [this, step, n](bool y) {
                        step->kv["TOTALS"] = y ? "Y" : "N";
                        auto save = [this, step](const std::string& name) {
                            step->save(pathOf(P_REPORT, name));
                            runReport(name);
                        };
                        if (n.empty())
                            ask(U("Save this report as: "), U"", [save](const std::u32string& v) {
                                std::string nm = up(trim(toUtf8(v)));
                                if (!nm.empty()) save(nm);
                            });
                        else save(n);
                    });
                });
            });
        });
    }
    std::vector<std::string> splitList(const std::string& s) {
        std::vector<std::string> v;
        std::string cur;
        for (char c : s + ",") {
            if (c == ',') {
                if (!trim(cur).empty()) v.push_back(up(trim(cur)));
                cur.clear();
            } else cur += c;
        }
        return v;
    }
    void buildReport(const Design& d) {
        loadRecs();
        std::vector<int> fs;
        for (auto& n : splitList(d.get("FIELDS"))) {
            int f = T()->fieldIndex(n);
            if (f >= 0) fs.push_back(f);
        }
        if (fs.empty())
            for (int f = 0; f < (int)T()->fields.size(); ++f) fs.push_back(f);
        int g = T()->fieldIndex(d.get("GROUP"));
        bool totals = d.get("TOTALS", "Y") == "Y";
        std::vector<int> rs = recs;
        if (g >= 0)
            std::stable_sort(rs.begin(), rs.end(), [&](int a, int b) { return shown(a, g) < shown(b, g); });
        auto width = [&](int f) {
            const xb::Field& fd = T()->fields[f];
            int w = fd.type == 'D' ? 8 : fd.type == 'L' ? 3 : fd.type == 'M' ? 4 : fd.len;
            return std::max(w, (int)fd.name.size());
        };
        auto cell = [&](int f, const std::string& v) {
            const xb::Field& fd = T()->fields[f];
            return fd.type == 'N' ? padL(trim(v), width(f)) : padR(v, width(f));
        };
        preview.clear();
        double jd = X.today ? X.today() : 0;
        preview.push_back("Page No.     1");
        preview.push_back(X.dateStr(jd));
        std::string title = d.get("TITLE");
        int totalW = 0;
        for (int f : fs) totalW += width(f) + 1;
        preview.push_back(std::string(std::max(0, (totalW - (int)title.size()) / 2), ' ') + title);
        preview.push_back("");
        std::string head, rule;
        for (int f : fs) {
            head += cell(f, T()->fields[f].name) + " ";
            rule += std::string(width(f), '-') + " ";
        }
        preview.push_back(head);
        preview.push_back(rule);
        std::vector<double> grand(fs.size(), 0), sub(fs.size(), 0);
        std::string lastGroup;
        bool first = true;
        auto subtotal = [&](const std::string& label, std::vector<double>& v) {
            std::string l;
            bool any = false;
            for (size_t i = 0; i < fs.size(); ++i) {
                const xb::Field& fd = T()->fields[fs[i]];
                if (fd.type == 'N') {
                    char b[64];
                    std::snprintf(b, sizeof b, "%.*f", fd.dec, v[i]);
                    l += padL(b, width(fs[i])) + " ";
                    any = true;
                } else l += std::string(width(fs[i]) + 1, ' ');
            }
            if (!any) return;
            std::string u;
            for (size_t i = 0; i < fs.size(); ++i)
                u += (T()->fields[fs[i]].type == 'N' ? std::string(width(fs[i]), '-') : std::string(width(fs[i]), ' ')) + " ";
            preview.push_back(u);
            l.replace(0, std::min(label.size(), l.size()), label.substr(0, l.size()));
            preview.push_back(l);
        };
        for (int r : rs) {
            if (g >= 0) {
                std::string gv = trim(shown(r, g));
                if (first || gv != lastGroup) {
                    if (!first && totals) {
                        subtotal("Subtotal", sub);
                        preview.push_back("");
                    }
                    std::fill(sub.begin(), sub.end(), 0);
                    preview.push_back("Group: " + T()->fields[g].name + " " + gv);
                    lastGroup = gv;
                }
            }
            first = false;
            std::string l;
            for (size_t i = 0; i < fs.size(); ++i) {
                l += cell(fs[i], shown(r, fs[i])) + " ";
                xb::Val v = T()->get(r, fs[i]);
                if (v.t == 'N') {
                    grand[i] += v.n;
                    sub[i] += v.n;
                }
            }
            preview.push_back(l);
        }
        if (totals) {
            if (g >= 0 && !rs.empty()) subtotal("Subtotal", sub);
            preview.push_back("");
            subtotal("Total", grand);
        }
        preview.push_back("");
        preview.push_back(std::to_string(rs.size()) + " records");
        pvTop = 0;
        pvTitle = title;
        scr = S_PREVIEW;
    }
    void runReport(const std::string& n) {
        Design d;
        if (!d.load(pathOf(P_REPORT, n))) {
            error("Can't read the report");
            return;
        }
        if (d.get("FILE") != tableName() && !useFile(d.get("FILE"))) return;
        buildReport(d);
    }
    void quickReport() {
        if (!T()) {
            if (col == P_DATA && row > 0) useFile(selectedName());
            if (!T()) {
                error("No database file in use");
                return;
            }
        }
        Design d;
        d.kv["TITLE"] = "";
        d.kv["TOTALS"] = "Y";
        buildReport(d);
    }
    void labelSetup(const std::string& n) {
        Design d;
        if (!n.empty() && !d.load(pathOf(P_LABEL, n))) {
            error("Can't read the labels");
            return;
        }
        if (!n.empty() && d.get("FILE") != tableName() && !useFile(d.get("FILE"))) return;
        if (!T()) {
            error("Use a database file first");
            return;
        }
        auto step = std::make_shared<Design>(d);
        step->kv["FILE"] = tableName();
        if (n.empty()) {
            for (int i = 0; i < 3 && i < (int)T()->fields.size(); ++i) step->kv["LINE" + std::to_string(i + 1)] = "TRIM(" + T()->fields[i].name + ")";
        }
        auto lineAsk = std::make_shared<std::function<void(int)>>();
        *lineAsk = [this, step, n, lineAsk](int i) {
            if (i > 5) {
                auto save = [this, step](const std::string& name) {
                    step->save(pathOf(P_LABEL, name));
                    runLabels(name);
                };
                if (n.empty())
                    ask(U("Save these labels as: "), U"", [save](const std::u32string& v) {
                        std::string nm = up(trim(toUtf8(v)));
                        if (!nm.empty()) save(nm);
                    });
                else save(n);
                return;
            }
            std::string key = "LINE" + std::to_string(i);
            ask(U8("Line " + std::to_string(i) + " (a dBASE expression): "), U8(step->get(key)), [step, key, lineAsk, i](const std::u32string& v) {
                step->kv[key] = toUtf8(v);
                (*lineAsk)(i + 1);
            });
        };
        (*lineAsk)(1);
    }
    void runLabels(const std::string& n) {
        Design d;
        if (!d.load(pathOf(P_LABEL, n))) {
            error("Can't read the labels");
            return;
        }
        if (d.get("FILE") != tableName() && !useFile(d.get("FILE"))) return;
        loadRecs();
        std::vector<xb::NodeP> lines;
        for (int i = 1; i <= 5; ++i) {
            std::string e = trim(d.get("LINE" + std::to_string(i)));
            if (e.empty()) continue;
            std::string err;
            xb::NodeP p = X.parse(e, err);
            if (!p) {
                errS("Line " + std::to_string(i) + ": " + err);
                return;
            }
            lines.push_back(p);
        }
        const int across = 3, lw = 25;
        preview.clear();
        for (size_t i = 0; i < recs.size(); i += across) {
            std::vector<std::string> block(lines.size() + 1);
            for (int k = 0; k < across && i + k < recs.size(); ++k) {
                X.go(recs[i + k]);
                for (size_t l = 0; l < lines.size(); ++l) {
                    std::string t;
                    try {
                        t = X.str(X.eval(lines[l]), false);
                    } catch (...) {
                        t = "?";
                    }
                    block[l] += padR(t, lw) + "  ";
                }
            }
            for (auto& b : block) preview.push_back(b);
        }
        pvTop = 0;
        pvTitle = n + ".LBL";
        scr = S_PREVIEW;
    }
    void drawPreview(Screen& s) {
        int rows = H - 4;
        pvTop = std::clamp(pvTop, 0, std::max(0, (int)preview.size() - rows));
        for (int r = 0; r < rows && pvTop + r < (int)preview.size(); ++r) s.text(1, 1 + r, U8(preview[pvTop + r]), cBright, W - 2);
        navLine(s, "Cancel viewing:Esc  Continue viewing:PgDn/arrows  Print:Ctrl-P  Menus:F10");
    }
    void printPreview() {
        std::u32string t;
        for (auto& l : preview) t += U8(l) + U"\n";
        Editor* e = A.newDoc();
        e->insertText(t);
        e->doc->dirty = false;
        std::wstring err;
        if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
        A.closeDoc(A.curEd);
    }

    // ============================================================ help
    void drawHelp(Screen& s) {
        static const char* lines[] = {
            "dBASE IV Control Center",
            "",
            "Arrows move between the panels and the files.  A file in use is above the line.",
            "Enter       use the file, or choose what to do with it",
            "F2          Data: the records in Browse (F2 again: Edit, one at a time)",
            "Shift+F2    Design: the database structure, query, form, report or labels",
            "Shift+F9    Quick Report of the file in use",
            "F10         the menus (Catalog, Tools, Exit); Exit to dot prompt opens the",
            "            dBASE dot prompt with the same files in use",
            "",
            "Browse/Edit: type over a field, Tab / Shift+Tab between fields, PgDn past the",
            "end adds a record, Ctrl+U marks it for deletion, Ctrl+End or Esc saves and leaves.",
            "Queries: under a field type  >100  \"MA\"  $\"son\"  Like \"S*\"  Asc  Dsc  (commas",
            "join several), F5 puts the field in the view, F2 shows the result.",
            "",
            "Press any key.",
        };
        int n = (int)(sizeof lines / sizeof *lines);
        for (int i = 0; i < n && 2 + i < H - 1; ++i) s.text(2, 2 + i, lines[i], i == 0 ? cHead : cBright, W - 4);
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        if (promptKey(k)) return;
        msg.clear();
        if (scr == S_HELP) {
            eatChar = true;
            scr = helpFrom;
            return;
        }
        if (!popup.empty()) {
            int n = (int)popup.size();
            switch (k.vk) {
                case VK_UP: popupSel = (popupSel + n - 1) % n; return;
                case VK_DOWN: popupSel = (popupSel + 1) % n; return;
                case VK_ESCAPE: eatChar = true; popup.clear(); return;
                case VK_RETURN: {
                    eatChar = true;
                    auto f = popup[popupSel].second;
                    popup.clear();
                    if (f) f();
                    return;
                }
            }
            return;
        }
        if (menuKey(k)) return;
        if (k.vk == FK(1)) {
            helpFrom = scr;
            scr = S_HELP;
            return;
        }
        if (k.vk == FK(10) || (k.alt && !k.ctrl && k.vk >= 'A' && k.vk <= 'Z')) {
            Menu m = menuFor();
            if (m.titles.empty()) return;
            eatChar = true;
            menuOpen = 0;
            if (k.alt)
                for (int i = 0; i < (int)m.titles.size(); ++i)
                    if (m.titles[i][0] == k.vk) menuOpen = i;
            menuSel = 0;
            if (k.alt && m.titles[menuOpen][0] != k.vk) menuOpen = -1;
            return;
        }
        switch (scr) {
            case S_CC: ccKey(k); return;
            case S_BROWSE: browseKey(k); return;
            case S_STRUCT: structKey(k); return;
            case S_QUERY: queryKey(k); return;
            case S_FORMDES: formKey(k); return;
            case S_PREVIEW:
                switch (k.vk) {
                    case VK_ESCAPE: eatChar = true; scr = S_CC; return;
                    case VK_UP: --pvTop; return;
                    case VK_DOWN: ++pvTop; return;
                    case VK_PRIOR: pvTop -= H - 4; return;
                    case VK_NEXT: pvTop += H - 4; return;
                }
                if (k.ctrl && k.vk == 'P') printPreview();
                return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (!popup.empty() || menuOpen >= 0) {
            c = upc(c);
            if (!popup.empty()) {
                for (int i = 0; i < (int)popup.size(); ++i)
                    if (upc((char32_t)(unsigned char)popup[i].first[0]) == c) popupSel = i;
            } else {
                Menu m = menuFor();
                auto& it = m.items[menuOpen];
                for (int i = 0; i < (int)it.size(); ++i)
                    if (upc((char32_t)(unsigned char)it[i].first[0]) == c) {
                        auto f = it[i].second;
                        menuOpen = -1;
                        if (f) f();
                        return;
                    }
            }
            return;
        }
        switch (scr) {
            case S_BROWSE: browseChar(c); return;
            case S_STRUCT: structChar(c); return;
            case S_QUERY: queryChar(c); return;
            default: return;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (scr != S_CC || pr.type != Prompt::NONE || !popup.empty() || menuOpen >= 0) return;
        int cw = (W - 2) / P_COUNT, y0 = 5;
        int p = (x - 2) / cw;
        if (p < 0 || p >= P_COUNT || y < y0 + 3) return;
        std::string inUse;
        std::vector<std::string> it = panelItems(p, &inUse);
        int line = y - (y0 + 3);
        int r;
        if (line == 0) r = 0;
        else if (!inUse.empty()) {
            if (line == 1) r = 1;
            else if (line == 2) return;   // the line
            else r = 2 + (line - 3);
        } else {
            if (line == 1) return;
            r = 1 + (line - 2);
        }
        if (r > (int)it.size()) return;
        col = p;
        row = r;
        if (ev == ME_DBL) ccEnter();
    }

private:
    void ccKey(const Key& k) {
        int n = (int)panelItems(col, nullptr).size();
        switch (k.vk) {
            case VK_LEFT: col = (col + P_COUNT - 1) % P_COUNT; row = std::min(row, (int)panelItems(col, nullptr).size()); return;
            case VK_RIGHT: col = (col + 1) % P_COUNT; row = std::min(row, (int)panelItems(col, nullptr).size()); return;
            case VK_UP: row = std::max(0, row - 1); return;
            case VK_DOWN: row = std::min(n, row + 1); return;
            case VK_HOME: row = 0; return;
            case VK_END: row = n; return;
            case VK_RETURN: eatChar = true; ccEnter(); return;
            case VK_DELETE: removeFile(); return;
            case VK_ESCAPE:
                eatChar = true;
                askYN(U("Are you sure you want to abandon operation? (Y/N) "), [this](bool y) {
                    if (y) toDot("");
                });
                return;
            case FK(2):
                if (k.shift) {
                    design();
                    return;
                }
                if (col == P_QUERY && row > 0) {
                    useQuery(selectedName(), true);
                    return;
                }
                if (col == P_FORM && row > 0) {
                    useForm(selectedName());
                    return;
                }
                if (col == P_DATA && row > 0 && selectedName() != tableName()) useFile(selectedName());
                startBrowse();
                return;
            case FK(9):
                if (k.shift) quickReport();
                return;
        }
    }
    void design() {
        std::string n = selectedName();
        switch (col) {
            case P_DATA:
                if (row == 0) newStructure();
                else {
                    if (n != tableName()) useFile(n);
                    modifyStructure();
                }
                return;
            case P_QUERY: if (row == 0) newQuery(); else loadQuery(n); scr = T() ? S_QUERY : S_CC; return;
            case P_FORM: if (row == 0) newForm(); else loadForm(n); return;
            case P_REPORT: reportSetup(row == 0 ? "" : n); return;
            case P_LABEL: labelSetup(row == 0 ? "" : n); return;
            case P_APP:
                if (row > 0) toDot("MODIFY COMMAND " + n);
                return;
        }
    }
};

}  // namespace

Theme* makeDBase4Theme(App& a) { return new DBase4Theme(a); }
