// paradox.cpp - Paradox 3.5 (Borland, 1990): the relational database with Query By Example.
//
// The Main menu runs across the top two lines (View Ask Report Create Modify Image Forms Tools
// Scripts Help Exit) and everything happens on the workspace below it: table images (a grid with
// the record numbers down the left), query images (Ask: one row of cells under the fields, F6
// checks a field, F5 starts an example element, F2 DO-IT! makes the ANSWER table), structure
// images (Create, Restructure) and the sort form. F9 edits the table the cursor is in, F7 flips
// between the table and the standard form, F3 / F4 go up and down the images, F8 clears an image,
// Alt-F8 the whole workspace, F10 brings the menu back.
//
// Tables are .DBF files (the dBASE look opens the same files) with a .PXS beside each for the
// Paradox field names, types and key; queries and tables are in pdx.h. Scripts are text files
// (.SC) of menu choices in braces, key names and typed text, as Paradox records them
// (Scripts BeginRecord, Alt-F3 instant script, Alt-F4 plays it); QuerySave writes a query.
// Files live in %APPDATA%\RetroWrite\Paradox until Tools More Directory names another folder.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include "look.h"
#include "pdx.h"
#include "xbase.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
int ulen(const std::string& s) { return (int)fromUtf8(s).size(); }
std::string padTo(const std::string& s, int n, bool right = false) {
    std::u32string u = fromUtf8(s);
    if ((int)u.size() > n) u.resize(std::max(0, n));
    std::u32string pad((size_t)std::max(0, n - (int)u.size()), U' ');
    return toUtf8(right ? pad + u : u + pad);
}
std::string titleCase(const std::string& s) {   // CUSTOMER -> Customer
    std::string o = s;
    for (size_t i = 1; i < o.size(); ++i)
        if (o[i] >= 'A' && o[i] <= 'Z') o[i] += 32;
    return o;
}

std::wstring pdxHome() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\Paradox";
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
double todayJd() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return xb::julian(st.wYear, st.wMonth, st.wDay);
}

// temporary tables: Paradox's own, replaced by each operation and removed on Exit
bool isTemp(const std::string& n) {
    static const char* t[] = {"ANSWER", "DELETED", "INSERTED", "CHANGED", "KEYVIOL", "PROBLEMS", "STRUCT", "ENTRY", "LIST", nullptr};
    for (int i = 0; t[i]; ++i)
        if (n == t[i]) return true;
    return false;
}
bool memOnly(const std::string& n) { return n == "STRUCT" || n == "ENTRY" || n == "LIST"; }

enum ImgKind { IM_TABLE, IM_QUERY, IM_SORT };
struct Img {
    int kind = IM_TABLE;
    std::string table;           // table name (upper case)
    int rec = 0, fld = 1;        // cursor: record (or query row), column (0 = the table column)
    int top = 0, left = 0;       // first record shown, first field column shown (index into order)
    std::vector<int> order;      // fields as shown (Rotate, Image Move)
    std::vector<int> width;      // per field
    bool form = false;           // F7: the standard form
    int size = 0;                // Image TableSize: rows shown (0 = as many as fit)
    int bodyH = 1;               // rows shown at the last draw
    pdx::QImage q;               // IM_QUERY
    std::vector<std::string> sortSpec;   // IM_SORT: "1", "2D" per field
    std::string sortTo;                  // IM_SORT: the table sorted into
    int drawY = -1;                      // where the last draw put it (mouse clicks)
    std::vector<std::pair<int, int>> drawCols;
};

struct State {
    bool init = false;
    std::wstring dir;
    std::map<std::string, std::unique_ptr<pdx::Table>> tabs;
    std::vector<Img> ws;         // the workspace
    int cur = -1;
};
State& ST() {
    static State s;
    return s;
}

// a Lotus-style menu: names across a line, the highlighted one's description below
struct MItem {
    std::string name, desc;
    std::function<void()> act;
};

enum Mode { M_MAIN, M_EDIT, M_COEDIT, M_ENTRY, M_CREATE, M_RESTRUCT, M_SORT, M_REPORT, M_GRAPH, M_HELP, M_SIZE };

// ================================================================ the look
class ParadoxTheme : public LookBase {
public:
    explicit ParadoxTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            S.dir = pdxHome();
            // the sample tables and a script, the first time
            for (const char* n : {"CUSTOMER", "ORDERS", "STOCK"}) {
                std::wstring p = S.dir + L"\\" + fromUtf8w(n) + L".DBF";
                if (fileExists(p)) continue;
                pdx::Table t;
                t.sample(n);
                t.path = wToUtf8(p);
                std::string err;
                t.save(err);
            }
            std::wstring sc = S.dir + L"\\BIGORDER.SC";
            if (!fileExists(sc))
                writeAllW(sc,
                          "; BIGORDER.SC - a query saved with Scripts QuerySave, then DO-IT!\r\n"
                          "; Customers with an order of $300 or more, and what they ordered.\r\n"
                          "Query\r\n\r\n"
                          " CUSTOMER | Cust ID | Name | City |\r\n"
                          "          | _c | Check | Check |\r\n\r\n"
                          " ORDERS | Cust ID | Item | Qty | Price |\r\n"
                          "        | _c | Check | _q | _p, calc _q * _p as Total, >= 300 / _q |\r\n\r\n"
                          "Endquery\r\n"
                          "Do_It!\r\n");
        }
        mainMenu();
    }
    const wchar_t* name() const override { return L"Paradox"; }
    bool idle() const override { return pr.type == Prompt::NONE && mode == M_MAIN; }
    bool requestClose() override {
        exitMenu();
        return false;
    }

private:
    State& S;
    int mode = M_MAIN;
    std::vector<std::vector<MItem>> menus;   // stacked menus (empty = workspace)
    std::vector<int> msel;
    std::string prHelp;                      // second line under a prompt
    std::u32string bigMsg;                   // the message at the bottom right
    // field editing
    bool fe = false;            // the current field is being typed
    std::u32string feBuf;
    bool fv = false;            // field view (Alt-F5): a cursor inside the field
    int fvPos = 0;
    bool example = false;       // F5: the next characters are an example element
    // edit sessions
    std::vector<std::vector<pdx::V>> editSnap;   // Edit: the table as it was (Cancel)
    std::vector<pdx::V> recSnap;                 // the record as it was when the cursor came to it (Undo)
    int recSnapAt = -1;
    std::string editTable, entryTarget, restructTable, createName;
    // scripts
    bool recording = false;
    std::string recName, recText, recTyped;
    int playDepth = 0;
    // report / graph screens
    std::vector<std::string> repLines;
    int repTop = 0;
    std::string zoomValue;
    // colours
    uint8_t cWs = AT(LIGHTGRAY, BLUE), cHead = AT(WHITE, BLUE), cFrame = AT(LIGHTGRAY, BLUE), cCur = AT(YELLOW, BLUE),
            cMenu = AT(WHITE, BLUE), cMenuSel = AT(BLUE, LIGHTGRAY), cDesc = AT(LIGHTGRAY, BLUE), cMode = AT(BLUE, LIGHTGRAY),
            cElem = AT(BLUE, LIGHTGRAY), cCheck = AT(WHITE, BLUE), cMsg = AT(BLUE, LIGHTGRAY), cRec = AT(LIGHTCYAN, BLUE);

    static std::wstring fromUtf8w(const char* s) { return utf8ToW(s); }
    void errS(const std::string& m) {
        msg = U8(m);
        A.beep();
    }

    // ============================================================ tables
    std::wstring tablePath(const std::string& n) const { return S.dir + L"\\" + utf8ToW(n) + L".DBF"; }
    pdx::Table* table(const std::string& n0) {
        std::string n = pdx::upper(pdx::trim(n0));
        size_t dot = n.rfind(".DBF");
        if (dot != std::string::npos && dot == n.size() - 4) n.resize(dot);
        auto it = S.tabs.find(n);
        if (it != S.tabs.end()) return it->second.get();
        if (memOnly(n)) return nullptr;
        std::wstring p = tablePath(n);
        if (!fileExists(p)) return nullptr;
        auto t = std::make_unique<pdx::Table>();
        std::string err;
        if (!t->load(wToUtf8(p), err)) {
            errS("Cannot read " + n + ": " + err);
            return nullptr;
        }
        t->name = n;
        pdx::Table* r = t.get();
        S.tabs[n] = std::move(t);
        return r;
    }
    bool saveTable(pdx::Table* t) {
        if (!t || memOnly(t->name)) return true;
        if (t->path.empty()) t->path = wToUtf8(tablePath(t->name));
        std::string err;
        if (!t->save(err)) {
            errS("Cannot save " + t->name + ": " + err);
            return false;
        }
        return true;
    }
    pdx::Table* putTable(const std::string& n, pdx::Table&& t, bool save) {
        auto p = std::make_unique<pdx::Table>(std::move(t));
        p->name = n;
        p->path = memOnly(n) ? "" : wToUtf8(tablePath(n));
        pdx::Table* r = p.get();
        S.tabs[n] = std::move(p);
        if (save) saveTable(r);
        return r;
    }
    void forget(const std::string& n) { S.tabs.erase(n); }
    std::vector<std::string> tableNames() {
        std::vector<std::string> v;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((S.dir + L"\\*.DBF").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                std::string n = pdx::upper(wToUtf8(fd.cFileName));
                if (n.size() > 4) n.resize(n.size() - 4);
                v.push_back(n);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        std::sort(v.begin(), v.end());
        return v;
    }
    std::vector<std::string> fileNames(const std::wstring& pattern) {
        std::vector<std::string> v;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((S.dir + L"\\" + pattern).c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) v.push_back(pdx::upper(wToUtf8(fd.cFileName)));
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        std::sort(v.begin(), v.end());
        return v;
    }
    static bool validName(const std::string& n) {
        if (n.empty() || n.size() > 8) return false;
        for (char c : n)
            if (!std::isalnum((unsigned char)c) && c != '_' && c != '$' && c != '#') return false;
        return true;
    }

    // ============================================================ images
    Img* curImg() { return S.cur >= 0 && S.cur < (int)S.ws.size() ? &S.ws[S.cur] : nullptr; }
    pdx::Table* imgTable(Img& im) { return table(im.table); }
    void initImg(Img& im, pdx::Table* t) {
        im.order.clear();
        im.width.clear();
        for (int f = 0; f < (int)t->fields.size(); ++f) {
            im.order.push_back(f);
            im.width.push_back(im.kind == IM_QUERY ? std::max(ulen(t->fields[f].name), 6) : t->fields[f].width());
        }
    }
    int findImg(const std::string& table, int kind) {
        for (int i = 0; i < (int)S.ws.size(); ++i)
            if (S.ws[i].table == table && S.ws[i].kind == kind) return i;
        return -1;
    }
    // a table image on the workspace (the existing one, or a new one at the end)
    Img& viewTable(const std::string& n, bool replace = false) {
        int i = findImg(n, IM_TABLE);
        pdx::Table* t = table(n);
        if (i >= 0 && replace) {
            Img& im = S.ws[i];
            Img fresh;
            fresh.table = n;
            initImg(fresh, t);
            fresh.form = im.form;
            im = fresh;
        } else if (i < 0) {
            Img im;
            im.table = n;
            initImg(im, t);
            S.ws.push_back(im);
            i = (int)S.ws.size() - 1;
        }
        S.cur = i;
        clampCursor(S.ws[i]);
        return S.ws[i];
    }
    void removeImg(int i) {
        if (i < 0 || i >= (int)S.ws.size()) return;
        S.ws.erase(S.ws.begin() + i);
        if (S.cur >= (int)S.ws.size()) S.cur = (int)S.ws.size() - 1;
        else if (S.cur > i) --S.cur;
    }
    int nRows(Img& im) {
        if (im.kind == IM_QUERY) return (int)im.q.rows.size();
        if (im.kind == IM_SORT) return (int)im.order.size();
        pdx::Table* t = imgTable(im);
        return t ? (int)t->rows.size() : 0;
    }
    void clampCursor(Img& im) {
        int n = nRows(im);
        if (im.kind == IM_TABLE) im.rec = std::clamp(im.rec, 0, std::max(0, n - 1));
        else if (im.kind == IM_QUERY) im.rec = std::clamp(im.rec, 0, std::max(0, n - 1));
        else im.rec = std::clamp(im.rec, 0, std::max(0, n - 1));
        im.fld = std::clamp(im.fld, 0, (int)im.order.size());
    }
    int curField(Img& im) { return im.fld >= 1 && im.fld <= (int)im.order.size() ? im.order[im.fld - 1] : -1; }

    // ============================================================ menus
    void openMenu(std::vector<MItem> items) {
        menus.push_back(std::move(items));
        msel.push_back(0);
    }
    void closeMenus() {
        menus.clear();
        msel.clear();
    }
    void chooseItem(int i) {
        if (menus.empty() || i < 0 || i >= (int)menus.back().size()) return;
        MItem it = menus.back()[i];
        rec("{" + it.name + "}");
        if (it.act) it.act();
    }
    // a menu that replaces the one shown (a submenu goes on top)
    void sub(std::vector<MItem> items) { openMenu(std::move(items)); }

    void mainMenu() {
        closeMenus();
        openMenu({
            {"View", "View a table.", [this] { askTable("Table:", "Enter name of table to view, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { doView(n); }); }},
            {"Ask", "Query a table.", [this] { askTable("Table:", "Enter name of table to ask about, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { doAsk(n); }); }},
            {"Report", "Output, design, or change a report specification.", [this] { reportMenu(); }},
            {"Create", "Create a new table.", [this] { doCreateAsk(); }},
            {"Modify", "Sort, edit, coedit, add data to, or restructure a table.", [this] { modifyMenu(); }},
            {"Image", "Change the format of the current image; graph it.", [this] { imageMenu(); }},
            {"Forms", "Design or change a form.", [this] { formsMenu(); }},
            {"Tools", "Rename, copy, delete, export and import tables; table information.", [this] { toolsMenu(); }},
            {"Scripts", "Play, record, or save scripts and queries.", [this] { scriptsMenu(); }},
            {"Help", "Help with using Paradox.", [this] { closeMenus(); helpFrom = mode; mode = M_HELP; }},
            {"Exit", "Leave Paradox.", [this] { exitMenu(); }},
        });
    }
    void exitMenu() {
        if (menus.empty()) mainMenu();
        sub({{"No", "Do not leave Paradox.", [this] { menus.pop_back(); msel.pop_back(); }},
             {"Yes", "Leave Paradox and return to RetroWrite.", [this] { leave(); }}});
        msel.back() = 0;
    }
    void leave() {
        closeMenus();
        // Paradox removes its temporary tables on the way out
        for (const char* n : {"ANSWER", "DELETED", "INSERTED", "CHANGED", "KEYVIOL", "PROBLEMS"}) {
            DeleteFileW(tablePath(n).c_str());
            DeleteFileW((S.dir + L"\\" + utf8ToW(n) + L".PXS").c_str());
            forget(n);
            int i;
            while ((i = findImg(n, IM_TABLE)) >= 0) removeImg(i);
        }
        exitCheck();
        mainMenu();
    }

    void reportMenu() {
        sub({{"Output", "Print a report on the printer, the screen, or a file.", [this] {
                  askTable("Table:", "Enter name of table to report on, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) {
                      openMenu({{"1", "Standard report (the table in columns).", [this, n] {
                                     sub({{"Printer", "Send the report to the printer (a RetroWrite document).", [this, n] { reportTo(n, 0); }},
                                          {"Screen", "Show the report on the screen.", [this, n] { reportTo(n, 1); }},
                                          {"File", "Send the report to a text file.", [this, n] { reportTo(n, 2); }}});
                                 }}});
                  });
              }},
             {"Design", "Create a new report specification.", [this] { closeMenus(); error("RetroWrite's Paradox prints the standard report: Report Output"); }},
             {"Change", "Change a report specification.", [this] { closeMenus(); error("RetroWrite's Paradox prints the standard report: Report Output"); }}});
    }
    void formsMenu() {
        sub({{"Design", "Create a new form.", [this] { closeMenus(); error("RetroWrite's Paradox uses the standard form: F7 in a table image"); }},
             {"Change", "Change a form.", [this] { closeMenus(); error("RetroWrite's Paradox uses the standard form: F7 in a table image"); }}});
    }
    void modifyMenu() {
        sub({{"Sort", "Sort a table.", [this] { askTable("Table:", "Enter name of table to sort, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { doSortAsk(n); }); }},
             {"Edit", "Edit a table.", [this] { askTable("Table:", "Enter name of table to edit, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { startEdit(n, M_EDIT); }); }},
             {"CoEdit", "Edit a table, saving each record as you leave it.", [this] { askTable("Table:", "Enter name of table to coedit, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { startEdit(n, M_COEDIT); }); }},
             {"DataEntry", "Enter new records into a table.", [this] { askTable("Table:", "Enter name of table to add records to, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { startEntry(n); }); }},
             {"MultiEntry", "Enter records into several tables at once.", [this] { closeMenus(); error("MultiEntry is not in RetroWrite's Paradox: use DataEntry"); }},
             {"Restructure", "Change the structure of a table.", [this] { askTable("Table:", "Enter name of table to restructure, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { startRestructure(n); }); }}});
    }
    void imageMenu() {
        Img* im = curImg();
        if (!im) {
            closeMenus();
            error("There are no images on the workspace");
            return;
        }
        sub({{"TableSize", "Change the number of records shown in the table.", [this] { closeMenus(); sizeWhat = 0; mode0 = mode; mode = M_SIZE; }},
             {"ColumnSize", "Change the width of a column.", [this] { closeMenus(); sizeWhat = 1; mode0 = mode; mode = M_SIZE; }},
             {"Format", "Change the format of a numeric or date field.", [this] { closeMenus(); error("Numbers show in Paradox's General, currency and short formats"); }},
             {"Zoom", "Move to a field, a record, or a value.", [this] { zoomMenu(); }},
             {"Move", "Move a column to the cursor position.", [this] { moveMenu(); }},
             {"PickForm", "Choose a form for the table.", [this] { closeMenus(); if (Img* i = curImg()) i->form = true; }},
             {"KeepSet", "Keep the image settings.", [this] { closeMenus(); say(U("Settings recorded")); }},
             {"Graph", "Graph the field the cursor is in.", [this] { closeMenus(); startGraph(); }}});
    }
    void zoomMenu() {
        sub({{"Field", "Move to a field.", [this] {
                  Img* im = curImg();
                  if (!im) return;
                  std::vector<MItem> fs;
                  pdx::Table* t = imgTable(*im);
                  for (int k = 0; k < (int)im->order.size(); ++k) {
                      std::string nm = t ? t->fields[im->order[k]].name : "";
                      fs.push_back({nm, "Move to " + nm + ".", [this, k] { closeMenus(); if (Img* i = curImg()) i->fld = k + 1; }});
                  }
                  sub(fs);
              }},
             {"Record", "Move to a record by its number.", [this] {
                  closeMenus();
                  askP("Record number:", "Enter the number of the record to move to.", "", [this](const std::string& v) {
                      Img* im = curImg();
                      if (!im) return;
                      int n = std::atoi(v.c_str());
                      if (n < 1 || n > nRows(*im)) error("No such record");
                      else leaveRecordThen([this, n] { if (Img* i = curImg()) { i->rec = n - 1; enterRecord(); } });
                  });
              }},
             {"Value", "Move to a value in the current field.", [this] { closeMenus(); zoomAsk(); }}});
    }
    void moveMenu() {
        Img* im = curImg();
        if (!im || im->kind == IM_SORT) return;
        pdx::Table* t = imgTable(*im);
        std::vector<MItem> fs;
        for (int k = 0; k < (int)im->order.size(); ++k) {
            std::string nm = t ? t->fields[im->order[k]].name : "";
            fs.push_back({nm, "Move " + nm + " to the cursor.", [this, k] {
                              closeMenus();
                              Img* i = curImg();
                              if (!i) return;
                              int to = std::max(0, i->fld - 1);
                              int f = i->order[k];
                              i->order.erase(i->order.begin() + k);
                              i->order.insert(i->order.begin() + std::min(to, (int)i->order.size()), f);
                              i->fld = std::min(to, (int)i->order.size() - 1) + 1;
                          }});
        }
        sub(fs);
    }
    void toolsMenu() {
        sub({{"Rename", "Rename a table.", [this] {
                  askTable("Table:", "Enter name of table to rename, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) {
                      askP("New name:", "Enter the new name for " + n + ".", "", [this, n](const std::string& to) { doRename(n, pdx::upper(to)); });
                  });
              }},
             {"QuerySpeedup", "Make a query run faster next time.", [this] { closeMenus(); say(U("Queries here are always as fast as they will be")); }},
             {"ExportImport", "Write a table to a delimited text file, or read one into a table.", [this] {
                  sub({{"Export", "Write a table to a delimited (comma-separated) text file.", [this] {
                           askTable("Table:", "Enter name of table to export, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) {
                               askP("File name:", "Enter the name of the delimited text file to write.", n + ".CSV", [this, n](const std::string& f) { doExport(n, f); });
                           });
                       }},
                       {"Import", "Read a delimited (comma-separated) text file into a new table.", [this] {
                           askP("File name:", "Enter the name of the delimited text file to read (the first line names the fields).", "", [this](const std::string& f) {
                               std::string base = f;
                               size_t sl = base.find_last_of("\\/");
                               if (sl != std::string::npos) base = base.substr(sl + 1);
                               size_t dot = base.find('.');
                               if (dot != std::string::npos) base.resize(dot);
                               askP("Table:", "Enter the name of the new table.", pdx::upper(base).substr(0, 8), [this, f](const std::string& n) { doImport(f, pdx::upper(n)); });
                           });
                       }}});
              }},
             {"Copy", "Copy a table.", [this] {
                  askTable("Table:", "Enter name of table to copy, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) {
                      askP("New table:", "Enter the name for the copy of " + n + ".", "", [this, n](const std::string& to) { doCopy(n, pdx::upper(to)); });
                  });
              }},
             {"Delete", "Delete a table.", [this] {
                  askTable("Table:", "Enter name of table to delete, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) {
                      openMenu({{"Cancel", "Do not delete the table.", [this] { closeMenus(); }},
                                {"OK", "Delete " + n + " and all its records.", [this, n] { doDelete(n); }}});
                  });
              }},
             {"Info", "Structure of a table; the tables and files in the directory.", [this] {
                  sub({{"Structure", "Show the structure of a table.", [this] {
                           askTable("Table:", "Enter name of table, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) { showStructure(n); });
                       }},
                       {"Inventory", "List the tables, scripts or files in the directory.", [this] {
                           sub({{"Tables", "List the tables.", [this] { inventory(0); }},
                                {"Scripts", "List the scripts.", [this] { inventory(1); }},
                                {"Files", "List all the files.", [this] { inventory(2); }}});
                       }}});
              }},
             {"Net", "Network settings.", [this] { closeMenus(); say(U("RetroWrite's Paradox runs on one computer")); }},
             {"More", "Add, subtract, empty tables; change the directory.", [this] {
                  sub({{"Add", "Add the records of one table to another.", [this] {
                           askTable("Source table:", "Enter name of the table with the records to add.", [this](const std::string& s) {
                               askTable("Target table:", "Enter name of the table to add them to.", [this, s](const std::string& t) { doAdd(s, t); });
                           });
                       }},
                       {"MultiAdd", "Add records to several tables.", [this] { closeMenus(); error("MultiAdd is not in RetroWrite's Paradox: use Add"); }},
                       {"FormAdd", "Add records through a form.", [this] { closeMenus(); error("FormAdd is not in RetroWrite's Paradox: use Add"); }},
                       {"Subtract", "Remove from one table the records found in another.", [this] {
                           askTable("Table:", "Enter name of the table with the records to subtract.", [this](const std::string& s) {
                               askTable("From table:", "Enter name of the table to remove them from.", [this, s](const std::string& t) { doSubtract(s, t); });
                           });
                       }},
                       {"Empty", "Remove every record from a table.", [this] {
                           askTable("Table:", "Enter name of table to empty, or press \x11\xd9 to see a list of tables.", [this](const std::string& n) {
                               openMenu({{"Cancel", "Do not empty the table.", [this] { closeMenus(); }},
                                         {"OK", "Remove every record of " + n + ".", [this, n] { doEmpty(n); }}});
                           });
                       }},
                       {"Protect", "Passwords and write protection.", [this] { closeMenus(); say(U("Use Windows to protect the folder")); }},
                       {"Directory", "Change the working directory.", [this] {
                           askP("Directory:", "Enter the new working directory.", wToUtf8(S.dir), [this](const std::string& d) { doDirectory(d); });
                       }},
                       {"ToDOS", "Go to a command prompt.", [this] {
                           closeMenus();
                           ShellExecuteW(nullptr, L"open", L"cmd.exe", nullptr, S.dir.c_str(), SW_SHOWNORMAL);
                           say(U("A command prompt is open in the working directory"));
                       }}});
              }}});
    }
    void scriptsMenu() {
        if (recording) {
            sub({{"Cancel", "Stop recording and throw the script away.", [this] { closeMenus(); recording = false; say(U("Script recording cancelled")); }},
                 {"End-Record", "Stop recording and save the script.", [this] { closeMenus(); endRecord(); }}});
            return;
        }
        sub({{"Play", "Play a script.", [this] {
                  askScript("Script:", "Enter name of script to play, or press \x11\xd9 to see a list of scripts.", [this](const std::string& n) { playScript(n, 1); });
              }},
             {"BeginRecord", "Record your keystrokes in a script.", [this] {
                  askP("Script:", "Enter the name for the new script.", "", [this](const std::string& n) {
                      closeMenus();
                      recording = true;
                      recName = pdx::upper(n);
                      recText.clear();
                      recTyped.clear();
                      say(U("Recording ") + U8(recName) + U(" - Scripts End-Record (or Alt-F3) stops"));
                  });
              }},
             {"QuerySave", "Save the query on the workspace as a script.", [this] {
                  bool any = false;
                  for (auto& im : S.ws) any = any || im.kind == IM_QUERY;
                  if (!any) {
                      closeMenus();
                      error("There is no query on the workspace");
                      return;
                  }
                  askP("Query name:", "Enter the name of the script to save the query in.", "", [this](const std::string& n) { querySave(pdx::upper(n)); });
              }},
             {"ShowPlay", "Play a script, showing each step.", [this] {
                  askScript("Script:", "Enter name of script to play, or press \x11\xd9 to see a list of scripts.", [this](const std::string& n) { playScript(n, 1); });
              }},
             {"RepeatPlay", "Play a script a number of times.", [this] {
                  askScript("Script:", "Enter name of script to play, or press \x11\xd9 to see a list of scripts.", [this](const std::string& n) {
                      askP("Number of times:", "Enter how many times to play " + n + ".", "2", [this, n](const std::string& k) { playScript(n, std::max(1, std::atoi(k.c_str()))); });
                  });
              }},
             {"Editor", "Write or edit a script.", [this] {
                  askScript("Script:", "Enter name of script to edit, or press \x11\xd9 to see a list of scripts.", [this](const std::string& n) { editScript(n); });
              }}});
    }

    // ============================================================ prompts
    // a prompt on the top two lines; the answer is recorded in a script as {answer}
    void askP(const std::string& label, const std::string& help, const std::string& def, std::function<void(const std::string&)> done) {
        prHelp = help;
        ask(U8(label + " "), U8(def), [this, done](const std::u32string& v) {
            std::string s = pdx::trim(S8(v));
            rec("{" + s + "}");
            prHelp.clear();
            done(s);
        });
        pr.onCancel = [this] { prHelp.clear(); };
    }
    std::string prHelpLast;
    void askTable(const std::string& label, const std::string& help, std::function<void(const std::string&)> done) {
        prHelpLast = help;
        askP(label, help, "", [this, done, label](const std::string& v) {
            if (!v.empty()) {
                std::string n = pdx::upper(v);
                size_t dot = n.rfind('.');
                if (dot != std::string::npos) n.resize(dot);
                if (!table(n)) {
                    errS("Table " + n + " not found");
                    askTable(label, prHelpLast, done);
                    return;
                }
                done(n);
                return;
            }
            // Enter: the tables as a menu
            std::vector<MItem> items;
            for (auto& n : tableNames()) items.push_back({n, "", [this, done, n] { done(n); }});
            for (auto& t : S.tabs)
                if (memOnly(t.first)) items.push_back({t.first, "", [this, done, n = t.first] { done(n); }});
            if (items.empty()) {
                error("There are no tables in the working directory");
                return;
            }
            openMenu(items);
        });
    }
    void askScript(const std::string& label, const std::string& help, std::function<void(const std::string&)> done) {
        askP(label, help, "", [this, done](const std::string& v) {
            if (!v.empty()) {
                std::string n = pdx::upper(v);
                size_t dot = n.rfind('.');
                if (dot != std::string::npos) n.resize(dot);
                done(n);
                return;
            }
            std::vector<MItem> items;
            for (auto& f : fileNames(L"*.SC")) {
                std::string n = f.substr(0, f.size() - 3);
                items.push_back({n, "", [this, done, n] { done(n); }});
            }
            if (items.empty()) {
                error("There are no scripts in the working directory");
                return;
            }
            openMenu(items);
        });
    }

    // ============================================================ drawing
    int helpFrom = M_MAIN, mode0 = M_MAIN, sizeWhat = 0;
    const char* modeName() const {
        switch (mode) {
            case M_EDIT: return "Edit";
            case M_COEDIT: return "CoEdit";
            case M_ENTRY: return "DataEntry";
            case M_CREATE: return "Create";
            case M_RESTRUCT: return "Restructure";
            case M_SORT: return "Sort";
            case M_REPORT: return "Report";
            case M_GRAPH: return "Graph";
            case M_HELP: return "Help";
            case M_SIZE: return "Image";
        }
        return "Main";
    }
    bool editing() const { return mode == M_EDIT || mode == M_COEDIT || mode == M_ENTRY || mode == M_CREATE || mode == M_RESTRUCT; }

public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        adoptDocument();
        s.clear(cWs);
        s.curOn = false;
        switch (mode) {
            case M_HELP: drawHelp(s); break;
            case M_REPORT: drawReport(s); break;
            case M_GRAPH: drawGraph(s); break;
            case M_SORT: drawSort(s); break;
            default: drawWorkspace(s);
        }
        // the top two lines: menu, prompt or status; the mode at the right
        std::string md = modeName();
        if (recording) md = "Rec  " + md;
        if (!menus.empty()) drawMenu(s);
        else if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, 0, cMenu, cMenu, W - (int)md.size() - 2);
            s.text(0, 1, U8(prHelp), cDesc, W);
        } else if (mode != M_REPORT && mode != M_GRAPH && mode != M_HELP)
            drawStatus(s);
        s.text(W - (int)md.size(), 0, U8(md), cMode);
        // the message at the bottom right
        std::u32string m = !bigMsg.empty() ? bigMsg : msg;
        if (!m.empty()) {
            int w = std::min((int)m.size() + 2, W);
            s.fill(W - w, H - 1, w, 1, U' ', cMsg);
            s.text(W - w + 1, H - 1, m, cMsg, w - 2);
        }
    }

private:
    void drawMenu(Screen& s) {
        const auto& m = menus.back();
        int sel = msel.back();
        int x = 0;
        for (int i = 0; i < (int)m.size(); ++i) {
            std::string nm = m[i].name;
            int w = ulen(nm);
            if (x + w > W - (int)std::strlen(modeName()) - 1) break;
            s.text(x, 0, U8(nm), i == sel ? cMenuSel : cMenu);
            if (i == sel) {
                s.curX = x;
                s.curY = 0;
            }
            x += w + 2;
        }
        if (sel >= 0 && sel < (int)m.size()) s.text(0, 1, U8(m[sel].desc), cDesc, W);
    }
    void drawStatus(Screen& s) {
        Img* im = curImg();
        std::string st, help;
        if (mode == M_SORT) {
            st = "";
        } else if (mode == M_SIZE) {
            st = sizeWhat == 0 ? "Now use \x18 to decrease the table by one row; \x19 to increase by one row." : "Now use \x1b to decrease column width by one space; \x1a to increase by one space.";
            help = "Press \x11\xd9 when finished.";
        } else if (!im) {
            st = "";
        } else if (im->kind == IM_QUERY) {
            st = "Use F6 to include a field in the ANSWER; F5 to give an Example.";
            help = "F2 DO-IT! answers the query; F10 for the menu.";
        } else if (im->table == "STRUCT" && (mode == M_CREATE || mode == M_RESTRUCT)) {
            st = (mode == M_CREATE ? "Creating new " + titleCase(createName) : "Restructuring " + titleCase(restructTable)) + " table";
            help = "Field names up to 25 characters; types at the right. F2 DO-IT! when done.";
        } else {
            pdx::Table* t = imgTable(*im);
            int n = t ? (int)t->rows.size() : 0;
            const char* verb = mode == M_EDIT ? "Editing" : mode == M_COEDIT ? "Coediting" : im->table == "ENTRY" ? "Entering records for" : "Viewing";
            std::string nm = im->table == "ENTRY" ? titleCase(entryTarget) : titleCase(im->table);
            st = std::string(verb) + " " + nm + " table" + (im->form ? " with form F" : "") + ": Record " + std::to_string(n ? im->rec + 1 : 0) + " of " + std::to_string(n);
            if (mode == M_ENTRY) help = "F2 DO-IT! adds the records to " + titleCase(entryTarget) + "; F10 for the menu.";
            else if (editing()) help = "F2 DO-IT! ends the edit; Ins adds a record, Del removes one; F10 for the menu.";
        }
        s.text(0, 0, U8(st), cMenu, W - 14);
        s.text(0, 1, U8(help), cDesc, W);
    }

    // ---------------------------------------------------------------- the workspace
    int desiredH(Img& im) {
        if (im.form) {
            pdx::Table* t = imgTable(im);
            return (t ? (int)t->fields.size() : 1) + 3;
        }
        int rows = im.size > 0 ? im.size : std::max(1, nRows(im));
        return rows + 2;
    }
    void drawWorkspace(Screen& s) {
        if (S.ws.empty()) return;
        for (auto& im : S.ws) im.drawY = -1;
        int y0 = 2, avail = H - 3;
        int cur = std::clamp(S.cur, 0, (int)S.ws.size() - 1);
        // images from `first` on, the current one shown
        int first = cur, used = std::min(desiredH(S.ws[cur]), avail);
        while (first > 0 && used + desiredH(S.ws[first - 1]) <= avail) used += desiredH(S.ws[--first]);
        int y = y0;
        for (int i = first; i < (int)S.ws.size(); ++i) {
            int room = y0 + avail - y;
            if (room < 3) break;
            int h = std::min(desiredH(S.ws[i]), room);
            if (i == cur) h = std::min(std::max(h, std::min(desiredH(S.ws[i]), room)), room);
            if (S.ws[i].form) drawForm(s, S.ws[i], y, h, i == cur);
            else if (S.ws[i].kind == IM_QUERY) drawGrid(s, S.ws[i], y, h, i == cur, true);
            else drawGrid(s, S.ws[i], y, h, i == cur, false);
            y += h;
        }
        if (mode == M_CREATE || mode == M_RESTRUCT) drawTypesHelp(s);
    }
    int col0Width(Img& im) {
        if (im.kind == IM_QUERY) return std::max(ulen(im.table), 6);
        return std::max(ulen(im.table), (int)std::to_string(std::max(1, nRows(im))).size());
    }
    // visible field columns from im.left; keeps the cursor's column in view
    std::vector<std::pair<int, int>> layoutCols(Img& im, int w0) {
        if (im.fld >= 1) {
            int c = im.fld - 1;
            if (c < im.left) im.left = c;
            for (;;) {
                int x = w0 + 2;
                bool fits = false;
                for (int k = im.left; k < (int)im.order.size(); ++k) {
                    int w = im.width[im.order[k]];
                    if (k == c) { fits = x + w + 2 <= W || k == im.left; break; }
                    x += w + 3;
                }
                if (fits || im.left >= c) break;
                ++im.left;
            }
        }
        im.left = std::clamp(im.left, 0, std::max(0, (int)im.order.size() - 1));
        std::vector<std::pair<int, int>> out;   // (order index, x of its separator)
        int x = w0 + 2;
        for (int k = im.left; k < (int)im.order.size(); ++k) {
            if (x >= W) break;
            out.push_back({k, x});
            x += im.width[im.order[k]] + 3;
        }
        return out;
    }
    static const char32_t* checkGlyph(int ck) {
        switch (ck) {
            case pdx::CK_CHECK: return U"√";
            case pdx::CK_PLUS: return U"√+";
            case pdx::CK_DESC: return U"√▼";
            case pdx::CK_GROUP: return U"G";
        }
        return U"";
    }
    // query cell text with example elements highlighted; returns the width used
    int drawQueryText(Screen& s, int x, int y, const std::string& t, uint8_t a, int maxw) {
        std::u32string u = fromUtf8(t);
        int n = 0;
        for (size_t i = 0; i < u.size() && n < maxw; ++i) {
            if (u[i] == U'_' && i + 1 < u.size() && (std::isalnum((int)(u[i + 1] < 128 ? u[i + 1] : 'a')))) {
                ++i;
                while (i < u.size() && n < maxw && (u[i] == U'_' || (u[i] < 128 && std::isalnum((int)u[i])))) s.put(x + n++, y, u[i++], cElem);
                --i;
                continue;
            }
            s.put(x + n++, y, u[i], a);
        }
        return n;
    }
    void drawGrid(Screen& s, Img& im, int y, int h, bool isCur, bool query) {
        pdx::Table* t = imgTable(im);
        if (!t) {
            s.text(1, y, U8(im.table + " (not found)"), cHead);
            return;
        }
        int w0 = col0Width(im);
        auto cols = layoutCols(im, w0);
        im.drawY = y;
        im.drawCols = cols;
        int bodyH = std::max(1, h - 2);
        im.bodyH = bodyH;
        int n = nRows(im);
        if (im.rec < im.top) im.top = im.rec;
        if (im.rec >= im.top + bodyH) im.top = im.rec - bodyH + 1;
        im.top = std::clamp(im.top, 0, std::max(0, n - 1));
        // header: the table name, then the field names in the top border
        int right = cols.empty() ? w0 + 2 : cols.back().second + im.width[im.order[cols.back().first]] + 3;
        right = std::min(right, W);
        s.fill(0, y, right, 1, U'═', cFrame);
        s.text(1, y, U8(query ? titleCase(im.table) : pdx::upper(im.table)), cHead);
        for (auto& c : cols) {
            int w = im.width[im.order[c.first]];
            s.put(c.second, y, U'╤', cFrame);
            std::string nm = t->fields[im.order[c.first]].name;
            int nw = std::min(ulen(nm), w + 2);
            s.text(c.second + 1 + (w + 2 - nw) / 2, y, U8(nm), cHead, nw);
        }
        // records (or query rows)
        for (int r = 0; r < bodyH; ++r) {
            int ri = im.top + r, yy = y + 1 + r;
            bool have = ri < n;
            if (have) {
                if (query) s.text(1, yy, U8(im.q.rows[ri].op.empty() ? "" : titleCase(pdx::upper(im.q.rows[ri].op))), isCur && im.rec == ri && im.fld == 0 ? cCur : cRec, w0);
                else {
                    std::string num = std::to_string(ri + 1);
                    s.text(1 + w0 - (int)num.size(), yy, U8(num), isCur && im.rec == ri && im.fld == 0 ? cCur : cRec);
                }
            }
            for (auto& c : cols) {
                s.put(c.second, yy, U'│', cFrame);
                if (!have) continue;
                int f = im.order[c.first], w = im.width[f];
                bool here = isCur && im.rec == ri && im.fld == c.first + 1;
                uint8_t a = here ? cCur : cWs;
                int x = c.second + 2;
                if (query) {
                    const pdx::QRow& qr = im.q.rows[ri];
                    std::u32string g = checkGlyph(f < (int)qr.check.size() ? qr.check[f] : 0);
                    int gx = s.text(x, yy, g, cCheck, w);
                    if (!g.empty()) ++gx;
                    std::string txt = f < (int)qr.text.size() ? qr.text[f] : "";
                    if (here && fv) {
                        std::u32string u = fromUtf8(txt);
                        int room = std::max(1, w - gx), sc = std::max(0, fvPos - room + 1);
                        s.text(x + gx, yy, u.substr(std::min((size_t)sc, u.size())), a, room);
                        s.curX = x + gx + fvPos - sc;
                    } else {
                        int used = drawQueryText(s, x + gx, yy, txt, a, std::max(0, w - gx));
                        s.curX = x + gx + used;
                    }
                    if (here) {
                        s.curY = yy;
                        s.curOn = true;
                    }
                    continue;
                }
                const pdx::Field& fd = t->fields[f];
                if (here && fe) {
                    int room = std::max(1, w), pos = fv ? fvPos : (int)feBuf.size();
                    int sc = std::max(0, pos - room + 1);
                    s.text(x, yy, feBuf.substr(std::min((size_t)sc, feBuf.size())), a, room);
                    s.curX = x + pos - sc;
                    s.curY = yy;
                    s.curOn = true;
                    continue;
                }
                std::string txt = pdx::show(t->rows[ri][f], fd);
                bool rightAlign = fd.kind() == 'N';
                int tw = std::min(ulen(txt), w);
                int tx = rightAlign ? x + w - tw : x;
                if (here) s.fill(x, yy, w, 1, U' ', a);
                s.text(tx, yy, U8(txt), a, w);
                if (here) {
                    s.curX = rightAlign ? x + w : x + tw;
                    s.curY = yy;
                    s.curOn = editing();
                }
            }
            if (!cols.empty()) {
                int lastX = cols.back().second + im.width[im.order[cols.back().first]] + 3;
                if (lastX < W) s.put(lastX, yy, U'│', cFrame);
            }
        }
        // the bottom border
        int yb = y + 1 + bodyH;
        if (yb < y + h + 1 && yb < H - 1 && h >= 3) {
            s.fill(0, yb, right, 1, U'═', cFrame);
            for (auto& c : cols) s.put(c.second, yb, U'╧', cFrame);
            if (!cols.empty()) {
                int lastX = cols.back().second + im.width[im.order[cols.back().first]] + 3;
                if (lastX < W) {
                    s.put(lastX, y, U'╤', cFrame);
                    s.put(lastX, yb, U'╧', cFrame);
                }
            }
        }
    }
    void drawForm(Screen& s, Img& im, int y, int h, bool isCur) {
        pdx::Table* t = imgTable(im);
        if (!t) return;
        int n = (int)t->rows.size();
        im.bodyH = 1;
        s.fill(0, y, W, 1, U'═', cFrame);
        s.text(1, y, U8(" " + titleCase(im.table) + " #" + std::to_string(n ? im.rec + 1 : 0) + " "), cHead);
        int lw = 0;
        for (auto& f : t->fields) lw = std::max(lw, ulen(f.name));
        for (int k = 0; k < (int)im.order.size() && k + 2 < h; ++k) {
            int f = im.order[k], yy = y + 2 + k;
            const pdx::Field& fd = t->fields[f];
            s.text(3, yy, U8(fd.name + ":"), cHead);
            int x = 3 + lw + 3, w = std::min(std::max(fd.width(), 8), W - x - 2);
            bool here = isCur && im.fld == k + 1;
            uint8_t a = here ? cCur : cWs;
            if (here && fe) {
                int pos = fv ? fvPos : (int)feBuf.size(), sc = std::max(0, pos - w + 1);
                s.text(x, yy, feBuf.substr(std::min((size_t)sc, feBuf.size())), a, w);
                s.curX = x + pos - sc;
                s.curY = yy;
                s.curOn = true;
                continue;
            }
            std::string txt = n ? pdx::show(t->rows[im.rec][f], fd) : "";
            if (here) s.fill(x, yy, w, 1, U' ', a);
            s.text(x, yy, U8(txt), a, w);
            if (here) {
                s.curX = x + std::min(ulen(txt), w);
                s.curY = yy;
                s.curOn = editing();
            }
        }
    }
    void drawTypesHelp(Screen& s) {
        static const char* lines[] = {"FIELD TYPES",
                                      "A_: Alphanumeric (ex: A25)",
                                      "    any characters, up to",
                                      "    the width (most 255)",
                                      "N: Numbers, with or",
                                      "   without decimals",
                                      "$: Currency amounts",
                                      "D: Dates: mm/dd/yy or",
                                      "   dd-mon-yy",
                                      "S: Short numbers: whole",
                                      "   numbers to 32,767",
                                      "",
                                      "Use '*' after the type",
                                      "to mark a key field",
                                      "(ex: A4*). Key fields",
                                      "come first.",
                                      nullptr};
        int x = W - 30, y = 3;
        if (x < 50) return;
        s.fill(x, y, 30, 18, U' ', cWs);
        s.box(x, y, 30, 18, cFrame, false);
        for (int i = 0; lines[i]; ++i) s.text(x + 2, y + 1 + i, lines[i], i == 0 ? cHead : cWs, 26);
    }
    void drawSort(Screen& s) {
        Img* im = curImg();
        if (!im) return;
        pdx::Table* t = imgTable(*im);
        if (!t) return;
        std::string into = im->sortTo == im->table ? "" : " into new " + titleCase(im->sortTo) + " table";
        s.text(0, 2, U8("Sorting " + titleCase(im->table) + " table" + into), cHead);
        s.text(0, 4, "Number fields to set up sort order (1, 2, etc.). If you want a field sorted in", cWs);
        s.text(0, 5, "descending order, put a 'D' next to the number (ex: 2D). Ascending is the normal order.", cWs, W);
        s.text(0, 6, "F2 DO-IT! sorts; Esc or F10 Cancel leaves the table as it was.", cWs);
        for (int k = 0; k < (int)im->order.size() && 8 + k < H - 1; ++k) {
            int f = im->order[k], y = 8 + k;
            bool here = im->rec == k;
            if (here) s.put(2, y, U'►', cHead);
            s.text(4, y, U8(padTo(im->sortSpec[f], 3)), here ? cCur : cWs);
            s.text(8, y, U8(t->fields[f].name), cWs);
            if (here) {
                s.curX = 4 + ulen(im->sortSpec[f]);
                s.curY = y;
                s.curOn = true;
            }
        }
    }
    void drawReport(Screen& s) {
        for (int r = 0; r + 2 < H - 1; ++r) {
            int i = repTop + r;
            if (i >= (int)repLines.size()) break;
            s.text(0, 2 + r, U8(repLines[i]), cWs, W);
        }
        if (menus.empty() && pr.type == Prompt::NONE) {
            s.text(0, 0, "Report on the screen", cMenu);
            s.text(0, 1, "Arrows, PgUp and PgDn scroll; Esc returns to the workspace.", cDesc);
        }
    }
    void drawHelp(Screen& s) {
        static const char* lines[] = {
            "PARADOX HELP",
            "",
            "The menu: arrows and Enter, or the first letter; Esc backs up a level; F10",
            "brings it back. View puts a table on the workspace, Ask a query form.",
            "",
            "On the workspace: arrows, Home End PgUp PgDn, Tab and Shift-Tab, Ctrl-Home",
            "Ctrl-End. F3/F4 up/down image, F7 form view, F8 clear the image, Alt-F8",
            "clear the workspace, Ctrl-R rotate the column, Ctrl-Z zoom to a value,",
            "Alt-Z the next one, Alt-F5 (or Ctrl-F) field view.",
            "",
            "F9 Edit: type to change a field, Backspace, Ctrl-Backspace erases it, Ins",
            "adds a record, Del removes one, Ctrl-D dittos the field above, Ctrl-U",
            "undoes the record. F2 DO-IT! saves; F10 Cancel puts the table back.",
            "",
            "Queries: F6 check (Alt-F6 check plus, Ctrl-F6 descending, Shift-F6",
            "group by), F5 then a name for an example element (it links tables:",
            "the same example in two tables' fields). Conditions: Smith  S..  ..ith",
            "  >100  <=12/31/26  not MA  MA or CO  blank  today  like Smyth",
            "  calc _q * _p as Total   calc sum   calc count   calc average",
            "In the table column: Insert, Delete or Find; 'old, changeto new'.",
            "F2 DO-IT! makes the ANSWER table.",
            "",
            "Scripts: Alt-F3 records the instant script, Alt-F4 plays it.",
            "Press any key to return.",
            nullptr};
        int w = std::min(W - 2, 78), x = (W - w) / 2;
        s.fill(x, 2, w, H - 3, U' ', cWs);
        s.box(x, 2, w, H - 3, cFrame, true);
        for (int i = 0; lines[i] && 3 + i < H - 2; ++i) s.text(x + 2, 3 + i, lines[i], i == 0 ? cHead : cWs, w - 4);
    }

    // ============================================================ keys
    static Key mk(int vk, bool ctrl = false, bool shift = false, bool alt = false) {
        Key k;
        k.vk = vk;
        k.ctrl = ctrl;
        k.shift = shift;
        k.alt = alt;
        return k;
    }
    struct KeyName { const char* name; Key k; };
    static const std::vector<KeyName>& keyNames() {
        static const std::vector<KeyName> v = {
            {"Enter", mk(VK_RETURN)}, {"Esc", mk(VK_ESCAPE)}, {"Tab", mk(VK_TAB)}, {"ReverseTab", mk(VK_TAB, false, true)},
            {"Up", mk(VK_UP)}, {"Down", mk(VK_DOWN)}, {"Left", mk(VK_LEFT)}, {"Right", mk(VK_RIGHT)}, {"Home", mk(VK_HOME)},
            {"End", mk(VK_END)}, {"PgUp", mk(VK_PRIOR)}, {"PgDn", mk(VK_NEXT)}, {"Ins", mk(VK_INSERT)}, {"Del", mk(VK_DELETE)},
            {"Backspace", mk(VK_BACK)}, {"CtrlBackspace", mk(VK_BACK, true)}, {"CtrlHome", mk(VK_HOME, true)},
            {"CtrlEnd", mk(VK_END, true)}, {"CtrlLeft", mk(VK_LEFT, true)}, {"CtrlRight", mk(VK_RIGHT, true)},
            {"Do_It!", mk(FK(2))}, {"Menu", mk(FK(10))}, {"Edit", mk(FK(9))}, {"CoEditKey", mk(FK(9), false, false, true)},
            {"FormKey", mk(FK(7))}, {"Check", mk(FK(6))}, {"CheckPlus", mk(FK(6), false, false, true)},
            {"CheckDescending", mk(FK(6), true)}, {"GroupBy", mk(FK(6), false, true)}, {"Example", mk(FK(5))},
            {"FieldView", mk(FK(5), false, false, true)}, {"ClearImage", mk(FK(8))}, {"ClearAll", mk(FK(8), false, false, true)},
            {"UpImage", mk(FK(3))}, {"DownImage", mk(FK(4))}, {"Rotate", mk('R', true)}, {"Zoom", mk('Z', true)},
            {"ZoomNext", mk('Z', false, false, true)}, {"Ditto", mk('D', true)}, {"Undo", mk('U', true)}, {"Help", mk(FK(1))},
        };
        return v;
    }
    static const char* nameOfKey(const Key& k) {
        for (auto& n : keyNames())
            if (n.k.vk == k.vk && n.k.ctrl == k.ctrl && n.k.shift == k.shift && n.k.alt == k.alt) return n.name;
        return nullptr;
    }

public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        // the instant script
        if (k.alt && !k.ctrl && k.vk == FK(3)) {
            eatChar = true;
            if (recording) endRecord();
            else {
                recording = true;
                recName = "INSTANT";
                recText.clear();
                recTyped.clear();
                say(U("Beginning recording of Instant script (Alt-F3 again ends it)"));
            }
            return;
        }
        if (k.alt && !k.ctrl && k.vk == FK(4) && pr.type == Prompt::NONE) {
            eatChar = true;
            playScript("INSTANT", 1);
            return;
        }
        if (pr.type != Prompt::NONE) {
            if (k.vk == VK_ESCAPE) rec("Esc");
            promptKey(k);
            return;
        }
        msg.clear();
        bigMsg.clear();
        if (!menus.empty()) {
            menuKey(k);
            return;
        }
        if (const char* n = nameOfKey(k)) rec(n);
        switch (mode) {
            case M_HELP: eatChar = true; mode = helpFrom; return;
            case M_REPORT: reportKey(k); return;
            case M_GRAPH: eatChar = true; mode = mode0; return;
            case M_SIZE: sizeKey(k); return;
            case M_SORT: sortKey(k); return;
            default: wsKey(k);
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        if (!menus.empty()) {
            menuChar(c);
            return;
        }
        if (mode == M_SORT) {
            sortChar(c);
            if (recording && playDepth == 0) recTyped += S8(std::u32string(1, c));
            return;
        }
        if (mode != M_MAIN && !editing()) return;
        if (recording && playDepth == 0) recTyped += S8(std::u32string(1, c));
        wsChar(c);
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (!menus.empty() && y == 0 && pr.type == Prompt::NONE) {
            const auto& m = menus.back();
            int mx = 0;
            for (int i = 0; i < (int)m.size(); ++i) {
                int w = ulen(m[i].name);
                if (x >= mx && x < mx + w) {
                    msel.back() = i;
                    chooseItem(i);
                    return;
                }
                mx += w + 2;
            }
            return;
        }
        if (!menus.empty() || pr.type != Prompt::NONE || (mode != M_MAIN && !editing())) return;
        // a cell of an image (positions from the last draw)
        for (int i = 0; i < (int)S.ws.size(); ++i) {
            Img& im = S.ws[i];
            if (im.form || im.drawY < 0 || y <= im.drawY || y > im.drawY + im.bodyH) continue;
            int r = im.top + (y - im.drawY - 1);
            if (r >= nRows(im)) return;
            int fld = 0;
            for (auto& c : im.drawCols)
                if (x >= c.second) fld = c.first + 1;
            if (i != S.cur && editing()) return;
            if (!commitField()) return;
            if (i == S.cur && r != im.rec && !postRecord()) return;
            S.cur = i;
            im.rec = r;
            im.fld = fld;
            enterRecord();
            return;
        }
    }
    void onWheel(int lines) override {
        Img* im = curImg();
        if (!im || !menus.empty() || pr.type != Prompt::NONE) return;
        if (mode == M_REPORT) {
            repTop = std::clamp(repTop + (lines > 0 ? -3 : 3), 0, std::max(0, (int)repLines.size() - 1));
            return;
        }
        if (mode == M_MAIN || editing()) moveRec(lines > 0 ? -1 : 1);
    }

private:
    void menuKey(const Key& k) {
        auto& m = menus.back();
        int& sel = msel.back();
        int n = (int)m.size();
        switch (k.vk) {
            case VK_LEFT: sel = (sel + n - 1) % n; return;
            case VK_RIGHT:
            case VK_SPACE: sel = (sel + 1) % n; return;
            case VK_HOME: sel = 0; return;
            case VK_END: sel = n - 1; return;
            case VK_RETURN: eatChar = true; chooseItem(sel); return;
            case VK_ESCAPE:
                eatChar = true;
                rec("Esc");
                menus.pop_back();
                msel.pop_back();
                return;
            case VK_F1:
                eatChar = true;
                closeMenus();
                helpFrom = mode;
                mode = M_HELP;
                return;
        }
    }
    void menuChar(char32_t c) {
        auto& m = menus.back();
        char32_t u = upc(c);
        for (int i = 0; i < (int)m.size(); ++i) {
            std::u32string nm = U8(m[i].name);
            if (!nm.empty() && upc(nm[0]) == u) {
                msel.back() = i;
                chooseItem(i);
                return;
            }
        }
    }
    void f10Menu() {
        Img* im = curImg();
        switch (mode) {
            case M_MAIN: mainMenu(); return;
            case M_EDIT:
            case M_ENTRY:
                openMenu({{"Image", "Change the format of the image.", [this] { imageMenu(); }},
                          {"Undo", "Undo the last change to a record.", [this] { closeMenus(); undoRecord(); }},
                          {"Ditto", "Copy the field from the record above.", [this] { closeMenus(); ditto(); }},
                          {"Field", "Edit the field with a cursor in it (field view).", [this] { closeMenus(); fieldView(); }},
                          {"Help", "Help with editing.", [this] { closeMenus(); helpFrom = mode; mode = M_HELP; }},
                          {"DO-IT!", mode == M_ENTRY ? "Add the new records to the table." : "Save the changes and end the edit.", [this] { closeMenus(); doIt(); }},
                          {"Cancel", "Throw away the changes.", [this] {
                               sub({{"No", "Keep editing.", [this] { closeMenus(); }}, {"Yes", "Throw the changes away.", [this] { closeMenus(); cancelEdit(); }}});
                           }}});
                return;
            case M_COEDIT:
                openMenu({{"Image", "Change the format of the image.", [this] { imageMenu(); }},
                          {"Undo", "Undo the last change to a record.", [this] { closeMenus(); undoRecord(); }},
                          {"Help", "Help with editing.", [this] { closeMenus(); helpFrom = mode; mode = M_HELP; }},
                          {"DO-IT!", "End the coedit (every record is saved already).", [this] { closeMenus(); doIt(); }}});
                return;
            case M_CREATE:
            case M_RESTRUCT:
                openMenu({{"Help", "Help with field types.", [this] { closeMenus(); say(U("Types: A1..A255, N, $, D, S; * after the type marks a key field")); }},
                          {"DO-IT!", mode == M_CREATE ? "Create the table." : "Restructure the table.", [this] { closeMenus(); doIt(); }},
                          {"Cancel", "Leave the table as it was.", [this] { closeMenus(); cancelEdit(); }}});
                return;
            default: (void)im; return;
        }
    }

    // ---------------------------------------------------------------- the workspace
    void wsKey(const Key& k) {
        Img* im = curImg();
        if (k.vk == FK(10)) {
            eatChar = true;
            f10Menu();
            return;
        }
        if (k.vk == FK(1)) {
            eatChar = true;
            helpFrom = mode;
            mode = M_HELP;
            return;
        }
        if (k.vk == FK(2) && !k.alt && !k.ctrl) {
            eatChar = true;
            if (editing()) doIt();
            else if (im && im->kind == IM_QUERY) runQueryNow();
            else error("Nothing to do: F2 DO-IT! answers a query or ends an edit");
            return;
        }
        if (k.vk == FK(8) && k.alt) {
            eatChar = true;
            if (editing()) { error("Finish the edit first (F2 DO-IT!)"); return; }
            S.ws.clear();
            S.cur = -1;
            return;
        }
        if (!im) {
            if (k.vk == VK_ESCAPE) mainMenu();
            return;
        }
        if (example && !(k.vk >= 'A' && k.vk <= 'Z' && !k.ctrl && !k.alt) && !(k.vk >= '0' && k.vk <= '9' && !k.ctrl && !k.alt) && k.vk != FK(5))
            example = false;
        if (fv && fieldViewKey(k)) return;
        bool q = im->kind == IM_QUERY;
        switch (k.vk) {
            case VK_UP:
                if (im->form) moveFld(-1, false);
                else moveRec(-1);
                return;
            case VK_DOWN:
                if (im->form) moveFld(1, false);
                else moveRec(1);
                return;
            case VK_PRIOR: moveRec(im->form ? -1 : -std::max(1, im->bodyH)); return;
            case VK_NEXT: moveRec(im->form ? 1 : std::max(1, im->bodyH)); return;
            case VK_HOME:
                if (k.ctrl) moveFld(-1000, false);
                else moveRec(-1000000);
                return;
            case VK_END:
                if (k.ctrl) moveFld(1000, false);
                else moveRec(1000000);
                return;
            case VK_LEFT: moveFld(k.ctrl ? -5 : -1, false); return;
            case VK_RIGHT: moveFld(k.ctrl ? 5 : 1, false); return;
            case VK_TAB: eatChar = true; moveFld(k.shift ? -1 : 1, false); return;
            case VK_RETURN: eatChar = true; moveFld(1, editing()); return;
            case VK_ESCAPE: eatChar = true; return;
            case VK_INSERT:
                if (q) {
                    pdx::QRow r;
                    r.check.assign(im->q.fields.size(), pdx::CK_NONE);
                    r.text.assign(im->q.fields.size(), "");
                    im->q.rows.insert(im->q.rows.begin() + im->rec, r);
                } else if (editing()) insertRecord();
                else error("Press F9 to edit data");
                return;
            case VK_DELETE:
                if (q) {
                    if (im->q.rows.size() > 1) im->q.rows.erase(im->q.rows.begin() + im->rec);
                    else {
                        im->q.rows[0].check.assign(im->q.fields.size(), pdx::CK_NONE);
                        im->q.rows[0].text.assign(im->q.fields.size(), "");
                        im->q.rows[0].op.clear();
                    }
                    clampCursor(*im);
                } else if (editing()) deleteRecord();
                else error("Press F9 to edit data");
                return;
            case VK_BACK:
                eatChar = true;
                if (q) queryBack(k.ctrl);
                else if (editing()) fieldBack(k.ctrl);
                return;
            case VK_F1 + 2:   // F3
                imageStep(-1);
                return;
            case VK_F1 + 3:   // F4
                if (k.alt) return;
                imageStep(1);
                return;
            case VK_F1 + 4:   // F5
                eatChar = true;
                if (k.alt) fieldView();
                else if (q) {
                    example = true;
                    exampleStarted = false;
                } else
                    error("Examples (F5) are for query forms");
                return;
            case VK_F1 + 5:   // F6
                eatChar = true;
                if (!q) {
                    error("Check marks (F6) are for query forms");
                    return;
                }
                checkMark(k.alt ? pdx::CK_PLUS : k.ctrl ? pdx::CK_DESC : k.shift ? pdx::CK_GROUP : pdx::CK_CHECK);
                return;
            case VK_F1 + 6:   // F7
                eatChar = true;
                if (q) error("Query forms have no form view");
                else if (commitField()) im->form = !im->form;
                return;
            case VK_F1 + 7:   // F8
                eatChar = true;
                if (editing()) error("Finish the edit first (F2 DO-IT!)");
                else removeImg(S.cur);
                return;
            case VK_F1 + 8:   // F9
                eatChar = true;
                if (editing()) {
                    say(U("Already editing"));
                    return;
                }
                if (q) error("A query form is always ready for typing");
                else if (memOnly(im->table)) error("Use Modify Restructure to change a structure");
                else startEdit(im->table, k.alt ? M_COEDIT : M_EDIT);
                return;
        }
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'R': eatChar = true; rotate(); return;
                case 'Z': eatChar = true; zoomAsk(); return;
                case 'F': eatChar = true; fieldView(); return;
                case 'D': eatChar = true; ditto(); return;
                case 'U': eatChar = true; undoRecord(); return;
            }
        }
        if (k.alt && !k.ctrl && k.vk == 'Z') {
            eatChar = true;
            zoomNext();
        }
    }
    bool exampleStarted = false;
    void wsChar(char32_t c) {
        Img* im = curImg();
        if (!im) return;
        if (im->kind == IM_QUERY) {
            queryChar(c);
            return;
        }
        if (mode == M_MAIN) {
            error("Press F9 to edit data");
            return;
        }
        if (im->fld == 0 || nRows(*im) == 0) return;
        if (!fe) {
            fe = true;
            feBuf = U8(curEditText());
        }
        if (fv) feBuf.insert(feBuf.begin() + fvPos++, c);
        else feBuf += c;
    }
    std::string curEditText() {
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        int f = im ? curField(*im) : -1;
        if (!t || f < 0 || im->rec >= (int)t->rows.size()) return "";
        return pdx::editText(t->rows[im->rec][f], t->fields[f]);
    }
    void fieldBack(bool all) {
        Img* im = curImg();
        if (!im || im->fld == 0 || nRows(*im) == 0) return;
        if (!fe) {
            fe = true;
            feBuf = U8(curEditText());
            fvPos = (int)feBuf.size();
        }
        if (all) {
            feBuf.clear();
            fvPos = 0;
        } else if (fv) {
            if (fvPos > 0) feBuf.erase(--fvPos, 1);
        } else if (!feBuf.empty())
            feBuf.pop_back();
    }
    void fieldView() {
        Img* im = curImg();
        if (!im || im->fld == 0) return;
        if (im->kind == IM_QUERY) {
            int f = curField(*im);
            fv = true;
            fvPos = (int)U8(im->q.rows[im->rec].text[f]).size();
            return;
        }
        if (!editing()) {
            error("Press F9 to edit data");
            return;
        }
        if (nRows(*im) == 0) return;
        if (!fe) {
            fe = true;
            feBuf = U8(curEditText());
        }
        fv = true;
        fvPos = (int)feBuf.size();
    }
    // keys inside a field in field view; false = not for field view (it ends it)
    bool fieldViewKey(const Key& k) {
        Img* im = curImg();
        if (!im) return false;
        bool q = im->kind == IM_QUERY;
        std::u32string qs;
        if (q) qs = U8(im->q.rows[im->rec].text[curField(*im)]);
        std::u32string& buf = q ? qs : feBuf;
        bool changed = false;
        switch (k.vk) {
            case VK_LEFT: if (fvPos > 0) --fvPos; break;
            case VK_RIGHT: if (fvPos < (int)buf.size()) ++fvPos; break;
            case VK_HOME: fvPos = 0; break;
            case VK_END: fvPos = (int)buf.size(); break;
            case VK_DELETE: if (fvPos < (int)buf.size()) { buf.erase(fvPos, 1); changed = true; } break;
            case VK_BACK: eatChar = true; if (fvPos > 0) { buf.erase(--fvPos, 1); changed = true; } break;
            case VK_RETURN:
            case VK_ESCAPE:
                eatChar = true;
                fv = false;
                return true;
            default:
                fv = false;
                return false;
        }
        if (q && changed) im->q.rows[im->rec].text[curField(*im)] = S8(qs);
        return true;
    }
    void queryChar(char32_t c) {
        Img* im = curImg();
        if (im->fld == 0) {
            std::string& op = im->q.rows[im->rec].op;
            op += S8(std::u32string(1, c));
            return;
        }
        int f = curField(*im);
        std::string& t = im->q.rows[im->rec].text[f];
        std::u32string u = U8(t);
        std::u32string add(1, c);
        if (example) {
            bool alnum = c < 128 && std::isalnum((int)c);
            if (alnum) {
                if (!exampleStarted) add = U"_" + add;
                exampleStarted = true;
            } else
                example = false;
        }
        if (fv) {
            u.insert(fvPos, add);
            fvPos += (int)add.size();
        } else
            u += add;
        t = S8(u);
    }
    void queryBack(bool all) {
        Img* im = curImg();
        if (im->fld == 0) {
            std::u32string u = U8(im->q.rows[im->rec].op);
            if (all) u.clear();
            else if (!u.empty()) u.pop_back();
            im->q.rows[im->rec].op = S8(u);
            return;
        }
        int f = curField(*im);
        std::string& t = im->q.rows[im->rec].text[f];
        std::u32string u = U8(t);
        if (all) u.clear();
        else if (fv) {
            if (fvPos > 0) u.erase(--fvPos, 1);
        } else if (!u.empty()) {
            u.pop_back();
            if (!u.empty() && u.back() == U'_') u.pop_back();   // the rest of an example element
        }
        t = S8(u);
    }
    void checkMark(int ck) {
        Img* im = curImg();
        auto& r = im->q.rows[im->rec];
        if (im->fld == 0) {   // the table column: every field
            bool all = true;
            for (int c : r.check) all = all && c == ck;
            for (auto& c : r.check) c = all ? pdx::CK_NONE : ck;
            return;
        }
        int f = curField(*im);
        r.check[f] = r.check[f] == ck ? pdx::CK_NONE : ck;
    }

    // ---------------------------------------------------------------- moving
    bool commitField() {
        if (!fe) {
            fv = false;
            return true;
        }
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        int f = im ? curField(*im) : -1;
        if (!t || f < 0 || im->rec >= (int)t->rows.size()) {
            fe = fv = false;
            return true;
        }
        std::string text = S8(feBuf), err;
        if (t->name == "STRUCT" && f == 1 && !pdx::trim(text).empty()) {
            std::string ty = pdx::upper(pdx::trim(text));
            std::string bare = ty;
            if (!bare.empty() && bare.back() == '*') bare.pop_back();
            if (!pdx::validType(bare)) {
                error("Not a valid field type: A1..A255, N, $, D or S (add * for a key field)");
                return false;
            }
            text = ty;
        }
        pdx::V v;
        if (!pdx::parse(text, t->fields[f], v, err)) {
            errS(err);
            return false;
        }
        auto& cell = t->rows[im->rec][f];
        if (pdx::compare(cell, v) != 0 || (cell.t == 'A' && v.t == 'A' && cell.s != v.s)) {
            cell = v;
            t->dirty = true;
        }
        fe = fv = false;
        return true;
    }
    bool rowBlank(const std::vector<pdx::V>& r) {
        for (auto& v : r)
            if (!v.blank()) return false;
        return true;
    }
    bool rowSame(const std::vector<pdx::V>& a, const std::vector<pdx::V>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (pdx::compare(a[i], b[i]) != 0 || (a[i].t == 'A' && a[i].s != b[i].s)) return false;
        return true;
    }
    // leaving a record in an edit: the key must be there and unique; keyed tables re-sort
    bool postRecord() {
        if (!editing()) return true;
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        if (!t || im->kind != IM_TABLE || im->rec >= (int)t->rows.size()) return true;
        auto row = t->rows[im->rec];
        if (recSnapAt == im->rec && rowSame(row, recSnap)) return true;
        if (rowBlank(row) && t->rows.size() > 1) {   // an empty new record goes away
            t->rows.erase(t->rows.begin() + im->rec);
            if (im->rec > 0 && im->rec >= (int)t->rows.size()) --im->rec;
            recSnapAt = -1;
            return true;
        }
        if (t->keyCount && mode != M_ENTRY) {
            if (t->keyBlank(row)) {
                error("Key field(s) cannot be blank: fill them in, or Ctrl-U to undo");
                return false;
            }
            if (t->findKey(row, im->rec) >= 0) {
                error("Key violation: a record with that key exists (change it, or Ctrl-U to undo)");
                return false;
            }
            t->sortByKey();
            im->rec = std::max(0, t->findKey(row));
        }
        t->dirty = true;
        if (mode == M_COEDIT) saveTable(t);
        recSnapAt = -1;
        return true;
    }
    void enterRecord() {
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        if (!t || im->kind != IM_TABLE || im->rec >= (int)t->rows.size()) {
            recSnapAt = -1;
            return;
        }
        recSnap = t->rows[im->rec];
        recSnapAt = im->rec;
    }
    void leaveRecordThen(std::function<void()> f) {
        if (!commitField() || !postRecord()) return;
        f();
    }
    void moveRec(int d) {
        Img* im = curImg();
        if (!im) return;
        if (!commitField()) return;
        int n = nRows(*im);
        int to = im->rec + d;
        if (im->kind == IM_QUERY) {
            if (to >= n && d == 1) {   // a query grows a row at a time
                bool lastEmpty = true;
                auto& r = im->q.rows.back();
                for (size_t f = 0; f < r.text.size(); ++f) lastEmpty = lastEmpty && r.check[f] == 0 && pdx::trim(r.text[f]).empty();
                if (!lastEmpty || !pdx::trim(r.op).empty()) {
                    pdx::QRow nr;
                    nr.check.assign(im->q.fields.size(), pdx::CK_NONE);
                    nr.text.assign(im->q.fields.size(), "");
                    im->q.rows.push_back(nr);
                    n++;
                }
            }
            im->rec = std::clamp(to, 0, std::max(0, n - 1));
            return;
        }
        to = std::clamp(to, 0, std::max(0, n - 1));
        if (to == im->rec) {
            // Down past the last record of an edit adds a new one
            if (d > 0 && editing() && im->kind == IM_TABLE && n > 0 && d < 1000000) {
                pdx::Table* t = imgTable(*im);
                if (!postRecord()) return;
                if (!rowBlank(t->rows.back())) {
                    t->rows.push_back(t->blankRow());
                    im->rec = (int)t->rows.size() - 1;
                    enterRecord();
                }
            }
            return;
        }
        if (!postRecord()) return;
        n = nRows(*im);
        im->rec = std::clamp(im->rec + (to - im->rec), 0, std::max(0, n - 1));
        if (d == -1000000) im->rec = 0;
        if (d == 1000000) im->rec = std::max(0, n - 1);
        enterRecord();
    }
    void moveFld(int d, bool wrap) {
        Img* im = curImg();
        if (!im) return;
        if (!commitField()) return;
        int n = (int)im->order.size();
        int lo = im->form ? 1 : 0;
        int to = im->fld + d;
        if (wrap && to > n) {
            // Enter at the end of a record goes on to the next one
            im->fld = lo == 1 ? 1 : 1;
            moveRec(1);
            return;
        }
        im->fld = std::clamp(to, lo, n);
    }
    void imageStep(int d) {
        if (!commitField()) return;
        if (editing()) {
            error("Finish the edit first (F2 DO-IT!)");
            return;
        }
        int to = S.cur + d;
        if (to < 0 || to >= (int)S.ws.size()) return;
        S.cur = to;
        enterRecord();
    }
    void rotate() {
        Img* im = curImg();
        if (!im || im->fld == 0 || im->order.size() < 2 || !commitField()) return;
        int k = im->fld - 1;
        int f = im->order[k];
        im->order.erase(im->order.begin() + k);
        im->order.push_back(f);
    }
    void insertRecord() {
        Img* im = curImg();
        pdx::Table* t = imgTable(*im);
        if (!t || !commitField() || !postRecord()) return;
        t->rows.insert(t->rows.begin() + std::min(im->rec, (int)t->rows.size()), t->blankRow());
        if (im->fld == 0) im->fld = 1;
        enterRecord();
    }
    void deleteRecord() {
        Img* im = curImg();
        pdx::Table* t = imgTable(*im);
        if (!t || t->rows.empty()) return;
        fe = fv = false;
        t->rows.erase(t->rows.begin() + im->rec);
        t->dirty = true;
        if (t->rows.empty()) t->rows.push_back(t->blankRow());
        clampCursor(*im);
        if (mode == M_COEDIT) saveTable(t);
        enterRecord();
    }
    void undoRecord() {
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        if (!editing() || !t) return;
        fe = fv = false;
        if (recSnapAt == im->rec && im->rec < (int)t->rows.size()) {
            t->rows[im->rec] = recSnap;
            say(U("Record changes undone"));
        }
    }
    void ditto() {
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        int f = im ? curField(*im) : -1;
        if (!editing() || !t || f < 0 || im->rec == 0) return;
        fe = true;
        fv = false;
        feBuf = U8(pdx::editText(t->rows[im->rec - 1][f], t->fields[f]));
    }

    // ============================================================ View, Ask, queries
    void doView(const std::string& n) {
        closeMenus();
        viewTable(n);
        enterRecord();
    }
    void doAsk(const std::string& n) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        Img im;
        im.kind = IM_QUERY;
        im.table = n;
        im.q.table = n;
        im.q.fields = t->fields;
        pdx::QRow r;
        r.check.assign(t->fields.size(), pdx::CK_NONE);
        r.text.assign(t->fields.size(), "");
        im.q.rows.push_back(r);
        initImg(im, t);
        im.fld = 0;
        S.ws.push_back(im);
        S.cur = (int)S.ws.size() - 1;
    }
    std::vector<pdx::QImage> workspaceQuery() {
        std::vector<pdx::QImage> q;
        for (auto& im : S.ws)
            if (im.kind == IM_QUERY) {
                pdx::Table* t = table(im.table);
                if (!t) continue;
                pdx::QImage qi = im.q;
                qi.fields = t->fields;
                for (auto& r : qi.rows) {
                    r.check.resize(t->fields.size(), pdx::CK_NONE);
                    r.text.resize(t->fields.size());
                }
                q.push_back(qi);
            }
        return q;
    }
    // a result table in its image: the existing one is refreshed, or a new one goes at the end
    void showResult(const std::string& n) {
        int i = findImg(n, IM_TABLE);
        if (i >= 0) {
            Img& im = S.ws[i];
            pdx::Table* t = table(n);
            Img fresh;
            fresh.table = n;
            initImg(fresh, t);
            im = fresh;
            S.cur = i;
        } else
            viewTable(n);
        enterRecord();
    }
    void refreshImages(const std::string& n) {
        for (auto& im : S.ws)
            if (im.table == n && im.kind == IM_TABLE) clampCursor(im);
    }
    void runQueryNow() {
        auto q = workspaceQuery();
        bigMsg = U("Processing query...");
        pdx::QResult r = pdx::runQuery(q, [this](const std::string& n) { return table(n); }, todayJd());
        bigMsg.clear();
        if (!r.ok) {
            errS(r.err);
            return;
        }
        for (auto& n : r.changedTables) {
            saveTable(table(n));
            refreshImages(n);
        }
        if (r.kind == "FIND") {
            if (r.findRow < 0) {
                error("No records match");
                return;
            }
            Img& im = viewTable(r.findTable);
            im.rec = r.findRow;
            enterRecord();
            say(U8(std::to_string(r.count) + (r.count == 1 ? " record matches" : " records match")));
            return;
        }
        putTable(r.kind, std::move(r.answer), true);
        showResult(r.kind);
        if (r.kind != "ANSWER") say(U8(std::to_string(r.count) + " record(s) " + pdx::upper(r.kind).substr(0, 1) + titleCase(r.kind).substr(1)));
    }

    // ============================================================ Edit, CoEdit, DataEntry
    void startEdit(const std::string& n, int m) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        if (memOnly(n)) {
            error("Use Modify Restructure to change a structure");
            return;
        }
        Img& im = viewTable(n);
        mode = m;
        editTable = n;
        editSnap = t->rows;
        if (t->rows.empty()) t->rows.push_back(t->blankRow());
        if (im.fld == 0) im.fld = 1;
        fe = fv = false;
        enterRecord();
    }
    void startEntry(const std::string& n) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        pdx::Table e;
        e.fields = t->fields;
        e.keyCount = 0;   // keys are checked when DO-IT! adds the records
        e.rows.push_back(e.blankRow());
        putTable("ENTRY", std::move(e), false);
        int old = findImg("ENTRY", IM_TABLE);
        if (old >= 0) removeImg(old);
        viewTable("ENTRY");
        mode = M_ENTRY;
        entryTarget = n;
        fe = fv = false;
        enterRecord();
    }
    void doCreateAsk() {
        askP("Table:", "Enter new table name.", "", [this](const std::string& v) {
            std::string n = pdx::upper(v);
            if (!validName(n) || isTemp(n)) {
                closeMenus();
                error("A table name has up to 8 letters and digits (and not ANSWER, STRUCT ...)");
                return;
            }
            if (table(n)) {
                openMenu({{"Cancel", "Do not create the table.", [this] { closeMenus(); }},
                          {"Replace", "Replace the existing " + n + " table.", [this, n] { startCreate(n); }}});
                return;
            }
            startCreate(n);
        });
    }
    pdx::Table structTable() {
        pdx::Table st;
        st.fields = {{"Field Name", "A25"}, {"Field Type", "A5"}};
        return st;
    }
    void showStruct(pdx::Table&& st) {
        putTable("STRUCT", std::move(st), false);
        int old = findImg("STRUCT", IM_TABLE);
        if (old >= 0) removeImg(old);
        Img& im = viewTable("STRUCT");
        im.width = {25, 10};
    }
    void startCreate(const std::string& n) {
        closeMenus();
        pdx::Table st = structTable();
        st.rows.push_back(st.blankRow());
        showStruct(std::move(st));
        mode = M_CREATE;
        createName = n;
        fe = fv = false;
        enterRecord();
    }
    void startRestructure(const std::string& n) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        pdx::Table st = structTable();
        for (int f = 0; f < (int)t->fields.size(); ++f)
            st.rows.push_back({pdx::V::A(t->fields[f].name), pdx::V::A(t->fields[f].type + (f < t->keyCount ? "*" : ""))});
        showStruct(std::move(st));
        mode = M_RESTRUCT;
        restructTable = n;
        fe = fv = false;
        enterRecord();
    }
    void showStructure(const std::string& n) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        pdx::Table st = structTable();
        for (int f = 0; f < (int)t->fields.size(); ++f)
            st.rows.push_back({pdx::V::A(t->fields[f].name), pdx::V::A(t->fields[f].type + (f < t->keyCount ? "*" : ""))});
        showStruct(std::move(st));
        say(U8("The structure of " + titleCase(n)));
    }
    // STRUCT rows -> fields; false with a message if they will not do
    bool structFields(std::vector<pdx::Field>& out, int& keys) {
        pdx::Table* st = table("STRUCT");
        out.clear();
        keys = 0;
        bool keyRun = true;
        std::set<std::string> names;
        for (auto& r : st->rows) {
            std::string nm = r[0].blank() ? "" : pdx::trim(r[0].s), ty = r[1].blank() ? "" : pdx::upper(pdx::trim(r[1].s));
            if (nm.empty() && ty.empty()) continue;
            if (nm.empty() || ty.empty()) {
                error("Every field needs a name and a type");
                return false;
            }
            if (names.count(pdx::upper(nm))) {
                errS("Two fields are called " + nm);
                return false;
            }
            names.insert(pdx::upper(nm));
            bool key = !ty.empty() && ty.back() == '*';
            if (key) ty.pop_back();
            if (!pdx::validType(ty)) {
                errS("Not a valid field type: " + ty);
                return false;
            }
            if (key && !keyRun) {
                error("Key fields (*) must be the first fields of the table");
                return false;
            }
            if (key) ++keys;
            else keyRun = false;
            out.push_back({nm, ty});
        }
        if (out.empty()) {
            error("A table needs at least one field");
            return false;
        }
        return true;
    }
    void endStruct() {
        int i = findImg("STRUCT", IM_TABLE);
        if (i >= 0) removeImg(i);
        forget("STRUCT");
        mode = M_MAIN;
    }
    void doIt() {
        if (!commitField() || !postRecord()) return;
        Img* im = curImg();
        switch (mode) {
            case M_EDIT:
            case M_COEDIT: {
                pdx::Table* t = table(editTable);
                if (t) {
                    std::vector<std::vector<pdx::V>> keep;
                    for (auto& r : t->rows)
                        if (!rowBlank(r)) keep.push_back(r);
                    t->rows = keep;
                    t->sortByKey();
                    saveTable(t);
                }
                mode = M_MAIN;
                if (im) clampCursor(*im);
                say(U("Ending edit"));
                return;
            }
            case M_ENTRY: {
                pdx::Table* e = table("ENTRY");
                pdx::Table* t = table(entryTarget);
                if (!e || !t) return;
                pdx::Table kv;
                kv.fields = t->fields;
                int added = 0;
                for (auto& r : e->rows) {
                    if (rowBlank(r)) continue;
                    if (t->keyCount && (t->keyBlank(r) || t->findKey(r) >= 0)) {
                        kv.rows.push_back(r);
                        continue;
                    }
                    t->rows.push_back(r);
                    ++added;
                }
                t->sortByKey();
                saveTable(t);
                int i = findImg("ENTRY", IM_TABLE);
                if (i >= 0) removeImg(i);
                forget("ENTRY");
                mode = M_MAIN;
                showResult(entryTarget);
                if (!kv.rows.empty()) {
                    putTable("KEYVIOL", std::move(kv), true);
                    showResult("KEYVIOL");
                    errS(std::to_string(added) + " added; records with keys that exist are in KEYVIOL");
                } else
                    say(U8(std::to_string(added) + " record(s) added to " + titleCase(entryTarget)));
                return;
            }
            case M_CREATE: {
                std::vector<pdx::Field> fs;
                int keys;
                if (!structFields(fs, keys)) return;
                pdx::Table t;
                t.fields = fs;
                t.keyCount = keys;
                forget(createName);
                putTable(createName, std::move(t), true);
                endStruct();
                for (int i; (i = findImg(createName, IM_TABLE)) >= 0;) removeImg(i);
                viewTable(createName);
                say(U8("Creating " + titleCase(createName) + " done"));
                return;
            }
            case M_RESTRUCT: {
                std::vector<pdx::Field> fs;
                int keys;
                if (!structFields(fs, keys)) return;
                pdx::Table* old = table(restructTable);
                if (!old) return;
                pdx::Table t;
                t.fields = fs;
                t.keyCount = keys;
                int problems = 0;
                for (auto& r : old->rows) {
                    std::vector<pdx::V> nr = t.blankRow();
                    for (int f = 0; f < (int)fs.size(); ++f) {
                        int of = old->field(fs[f].name);
                        if (of < 0 || r[of].blank()) continue;
                        std::string err;
                        std::string txt = pdx::editText(r[of], old->fields[of]);
                        if (!pdx::parse(txt, fs[f], nr[f], err)) {
                            if (fs[f].kind() == 'A') nr[f] = pdx::V::A(fromUtf8(txt).substr(0, fs[f].alen()).empty() ? "" : toUtf8(fromUtf8(txt).substr(0, fs[f].alen())));
                            ++problems;
                        }
                    }
                    t.rows.push_back(nr);
                }
                pdx::Table kv;
                kv.fields = fs;
                if (keys) {
                    t.sortByKey();
                    std::vector<std::vector<pdx::V>> keep;
                    for (auto& r : t.rows) {
                        bool dup = false;
                        if (t.keyBlank(r)) dup = true;
                        else
                            for (auto& k : keep) {
                                bool same = true;
                                for (int f = 0; f < keys; ++f)
                                    if (pdx::compare(k[f], r[f]) != 0) same = false;
                                if (same) dup = true;
                            }
                        (dup ? kv.rows : keep).push_back(r);
                    }
                    t.rows = keep;
                }
                std::string path = old->path;
                t.path = path;
                forget(restructTable);
                putTable(restructTable, std::move(t), true);
                endStruct();
                showResult(restructTable);
                std::string m = "Restructuring " + titleCase(restructTable) + " done";
                if (problems) m += "; " + std::to_string(problems) + " value(s) did not fit and were cut or left blank";
                if (!kv.rows.empty()) {
                    putTable("KEYVIOL", std::move(kv), true);
                    showResult("KEYVIOL");
                    m += "; duplicate keys are in KEYVIOL";
                }
                say(U8(m));
                return;
            }
            default: return;
        }
    }
    void cancelEdit() {
        fe = fv = false;
        switch (mode) {
            case M_EDIT: {
                pdx::Table* t = table(editTable);
                if (t) {
                    t->rows = editSnap;
                    t->dirty = false;
                }
                if (Img* im = curImg()) clampCursor(*im);
                say(U("Cancelling edit: the table is as it was"));
                break;
            }
            case M_COEDIT: break;
            case M_ENTRY: {
                int i = findImg("ENTRY", IM_TABLE);
                if (i >= 0) removeImg(i);
                forget("ENTRY");
                say(U("No records added"));
                break;
            }
            case M_CREATE:
            case M_RESTRUCT: endStruct(); return;
        }
        mode = M_MAIN;
    }

    // ============================================================ Sort
    void doSortAsk(const std::string& n) {
        pdx::Table* t = table(n);
        if (!t) return;
        sub({{"Same", "Place results of sort in same table.", [this, n] {
                  pdx::Table* t = table(n);
                  if (t && t->keyCount) {
                      closeMenus();
                      error("A keyed table stays in key order: sort it to a New table");
                      return;
                  }
                  startSort(n, n);
              }},
             {"New", "Place results of sort in new table.", [this, n] {
                  askP("Table:", "Enter name for new sorted table.", "", [this, n](const std::string& v) {
                      std::string to = pdx::upper(v);
                      if (!validName(to)) {
                          closeMenus();
                          error("A table name has up to 8 letters and digits");
                          return;
                      }
                      startSort(n, to);
                  });
              }}});
    }
    void startSort(const std::string& n, const std::string& to) {
        closeMenus();
        pdx::Table* t = table(n);
        Img im;
        im.kind = IM_SORT;
        im.table = n;
        im.sortTo = to;
        initImg(im, t);
        im.sortSpec.assign(t->fields.size(), "");
        im.rec = 0;
        S.ws.push_back(im);
        S.cur = (int)S.ws.size() - 1;
        mode = M_SORT;
    }
    void sortKey(const Key& k) {
        Img* im = curImg();
        if (!im || im->kind != IM_SORT) {
            mode = M_MAIN;
            return;
        }
        int n = (int)im->order.size();
        switch (k.vk) {
            case VK_UP: im->rec = std::max(0, im->rec - 1); return;
            case VK_DOWN:
            case VK_RETURN:
            case VK_TAB: eatChar = true; im->rec = std::min(n - 1, im->rec + 1); return;
            case VK_HOME: im->rec = 0; return;
            case VK_END: im->rec = n - 1; return;
            case VK_BACK: {
                eatChar = true;
                std::string& s = im->sortSpec[im->order[im->rec]];
                if (!s.empty()) s.pop_back();
                return;
            }
            case VK_ESCAPE:
            case VK_F1 + 9:
                eatChar = true;
                openMenu({{"Help", "Help with sorting.", [this] { closeMenus(); say(U("Number the fields to sort on: 1 first, 2 next; a D after the number sorts descending")); }},
                          {"DO-IT!", "Sort the table.", [this] { closeMenus(); doSort(); }},
                          {"Cancel", "Do not sort.", [this] { closeMenus(); endSort(); }}});
                return;
            case VK_F1 + 1: eatChar = true; doSort(); return;
        }
    }
    void sortChar(char32_t c) {
        Img* im = curImg();
        if (!im || im->kind != IM_SORT) return;
        std::string& s = im->sortSpec[im->order[im->rec]];
        if (c >= U'0' && c <= U'9' && s.size() < 2 && (s.empty() || std::isdigit((unsigned char)s.back()))) s += (char)c;
        else if ((c == U'D' || c == U'd') && !s.empty() && std::isdigit((unsigned char)s.back())) s += 'D';
        else A.beep();
    }
    void endSort() {
        int i = S.cur;
        if (i >= 0 && i < (int)S.ws.size() && S.ws[i].kind == IM_SORT) removeImg(i);
        mode = M_MAIN;
    }
    void doSort() {
        Img* im = curImg();
        if (!im || im->kind != IM_SORT) return;
        pdx::Table* t = table(im->table);
        if (!t) return;
        // the numbered fields first, then the others left to right as tie-breakers
        std::vector<std::pair<int, std::pair<int, bool>>> spec;   // (number, (field, descending))
        std::set<int> used;
        for (int f = 0; f < (int)t->fields.size(); ++f) {
            const std::string& s = im->sortSpec[f];
            if (s.empty()) continue;
            int num = std::atoi(s.c_str());
            if (num <= 0) continue;
            spec.push_back({num, {f, s.back() == 'D'}});
        }
        std::sort(spec.begin(), spec.end());
        std::vector<std::pair<int, bool>> keys;
        for (auto& s : spec)
            if (!used.count(s.second.first)) {
                keys.push_back(s.second);
                used.insert(s.second.first);
            }
        for (int f = 0; f < (int)t->fields.size(); ++f)
            if (!used.count(f)) keys.push_back({f, false});
        std::vector<std::vector<pdx::V>> rows = t->rows;
        std::stable_sort(rows.begin(), rows.end(), [&](const std::vector<pdx::V>& a, const std::vector<pdx::V>& b) {
            for (auto& k : keys) {
                int c = pdx::compare(a[k.first], b[k.first]);
                if (c) return k.second ? c > 0 : c < 0;
            }
            return false;
        });
        std::string to = im->sortTo, from = im->table;
        endSort();
        if (to == from) {
            t->rows = rows;
            saveTable(t);
        } else {
            pdx::Table nt;
            nt.fields = t->fields;
            nt.keyCount = 0;
            nt.rows = rows;
            forget(to);
            putTable(to, std::move(nt), true);
        }
        showResult(to);
        say(U8("Sorting " + titleCase(from) + " done"));
    }

    // ============================================================ Image TableSize / ColumnSize, Zoom
    void sizeKey(const Key& k) {
        Img* im = curImg();
        if (!im) {
            mode = mode0;
            return;
        }
        eatChar = true;
        if (k.vk == VK_RETURN || k.vk == VK_ESCAPE) {
            mode = mode0;
            return;
        }
        if (sizeWhat == 0) {
            int cur = im->size > 0 ? im->size : std::max(1, im->bodyH);
            if (k.vk == VK_UP) im->size = std::max(1, cur - 1);
            if (k.vk == VK_DOWN) im->size = std::min(H - 5, cur + 1);
        } else {
            int f = curField(*im);
            if (f < 0) {
                error("Move to a field first");
                return;
            }
            if (k.vk == VK_LEFT) im->width[f] = std::max(1, im->width[f] - 1);
            if (k.vk == VK_RIGHT) im->width[f] = std::min(W - 12, im->width[f] + 1);
        }
    }
    void zoomAsk() {
        Img* im = curImg();
        if (!im || im->kind != IM_TABLE || curField(*im) < 0) {
            error("Move to the field to search first");
            return;
        }
        if (!commitField()) return;
        askP("Value:", "Enter the value to search for (.. and @ are wildcards); Alt-Z finds the next.", zoomValue, [this](const std::string& v) {
            zoomValue = v;
            zoomFrom(-1);
        });
    }
    void zoomNext() {
        Img* im = curImg();
        if (zoomValue.empty() || !im) {
            zoomAsk();
            return;
        }
        if (!commitField()) return;
        zoomFrom(im->rec);
    }
    void zoomFrom(int after) {
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        int f = im ? curField(*im) : -1;
        if (!t || f < 0) return;
        std::string pat = pdx::upper(zoomValue);
        bool wild = pat.find("..") != std::string::npos || pat.find('@') != std::string::npos;
        std::function<bool(const std::string&, size_t, const std::string&, size_t)> m = [&](const std::string& p, size_t pi, const std::string& s, size_t si) -> bool {
            while (pi < p.size()) {
                if (p.compare(pi, 2, "..") == 0) {
                    for (size_t k = si; k <= s.size(); ++k)
                        if (m(p, pi + 2, s, k)) return true;
                    return false;
                }
                if (si >= s.size() || (p[pi] != '@' && p[pi] != s[si])) return false;
                ++pi, ++si;
            }
            return si == s.size();
        };
        for (int r = after + 1; r < (int)t->rows.size(); ++r) {
            std::string v = pdx::upper(pdx::show(t->rows[r][f], t->fields[f]));
            std::string e = pdx::upper(pdx::editText(t->rows[r][f], t->fields[f]));
            bool hit = wild ? (m(pat, 0, v, 0) || m(pat, 0, e, 0)) : (v == pat || e == pat);
            if (hit) {
                if (!postRecord()) return;
                im->rec = r;
                enterRecord();
                return;
            }
        }
        error("Match not found");
    }

    // ============================================================ Report, Graph
    std::vector<std::string> standardReport(pdx::Table* t) {
        std::vector<std::string> out;
        SYSTEMTIME st;
        GetLocalTime(&st);
        char d[32];
        std::snprintf(d, sizeof d, "%d/%02d/%02d", st.wMonth, st.wDay, st.wYear % 100);
        std::vector<int> w;
        int total = 0;
        for (auto& f : t->fields) {
            w.push_back(std::max(f.width(), ulen(f.name)));
            total += w.back() + 2;
        }
        std::string title = "Standard Report";
        std::string top = std::string(d) + std::string(std::max(2, total / 2 - (int)title.size() / 2 - 8), ' ') + title;
        top += std::string(std::max(2, total - (int)top.size() - 7), ' ') + "Page 1";
        out.push_back(top);
        out.push_back("");
        std::string head, rule;
        for (size_t f = 0; f < t->fields.size(); ++f) {
            head += padTo(t->fields[f].name, w[f]) + "  ";
            rule += std::string(w[f], '-') + "  ";
        }
        out.push_back(head);
        out.push_back(rule);
        for (auto& r : t->rows) {
            std::string line;
            for (size_t f = 0; f < t->fields.size(); ++f) line += padTo(pdx::show(r[f], t->fields[f]), w[f], t->fields[f].kind() == 'N') + "  ";
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out.push_back(line);
        }
        return out;
    }
    void reportTo(const std::string& n, int dest) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        auto lines = standardReport(t);
        if (dest == 1) {
            repLines = lines;
            repTop = 0;
            mode0 = mode;
            mode = M_REPORT;
            return;
        }
        std::string text;
        for (auto& l : lines) text += l + "\r\n";
        if (dest == 0) {
            Editor* e = A.newDoc();
            std::string nl;
            for (auto& l : lines) nl += l + "\n";
            e->insertText(U8(nl));
            e->docHome(false);
            e->doc->dirty = true;
            say(U("The report is in a new RetroWrite document (a word processor look prints it)"));
            return;
        }
        askP("File name:", "Enter the name of the text file for the report.", n + ".RPT", [this, text](const std::string& f) {
            std::wstring p = utf8ToW(f);
            if (p.find(L'\\') == std::wstring::npos && p.find(L':') == std::wstring::npos) p = S.dir + L"\\" + p;
            if (writeAllW(p, text)) say(U8("The report is in " + wToUtf8(p)));
            else error("Cannot write the report file");
        });
    }
    void reportKey(const Key& k) {
        int page = std::max(1, H - 4);
        switch (k.vk) {
            case VK_UP: repTop = std::max(0, repTop - 1); break;
            case VK_DOWN: repTop = std::min(std::max(0, (int)repLines.size() - 1), repTop + 1); break;
            case VK_PRIOR: repTop = std::max(0, repTop - page); break;
            case VK_NEXT: repTop = std::min(std::max(0, (int)repLines.size() - 1), repTop + page); break;
            case VK_HOME: repTop = 0; break;
            case VK_ESCAPE:
            case VK_RETURN:
            case VK_F1 + 9:
                eatChar = true;
                mode = mode0;
                break;
        }
    }
    std::vector<double> gVals;
    std::vector<std::string> gLabels;
    std::string gTitle;
    void startGraph() {
        Img* im = curImg();
        pdx::Table* t = im ? imgTable(*im) : nullptr;
        int f = im ? curField(*im) : -1;
        if (!t || f < 0 || t->fields[f].kind() != 'N') {
            error("Put the cursor in a number field to graph it");
            return;
        }
        int lab = -1;
        for (int k = 0; k < (int)t->fields.size(); ++k)
            if (t->fields[k].kind() == 'A') { lab = k; break; }
        gVals.clear();
        gLabels.clear();
        for (int r = 0; r < (int)t->rows.size() && r < 40; ++r) {
            gVals.push_back(t->rows[r][f].blank() ? 0 : t->rows[r][f].n);
            gLabels.push_back(lab >= 0 ? pdx::show(t->rows[r][lab], t->fields[lab]) : std::to_string(r + 1));
        }
        gTitle = titleCase(im->table) + ": " + t->fields[f].name;
        mode0 = mode;
        mode = M_GRAPH;
    }
    void drawGraph(Screen& s) {
        s.text(0, 0, U8(gTitle), cHead);
        s.text(0, 1, "Press any key to return to the workspace.", cDesc);
        if (gVals.empty()) return;
        double mx = 0, mn = 0;
        for (double v : gVals) mx = std::max(mx, v), mn = std::min(mn, v);
        if (mx - mn <= 0) mx = mn + 1;
        int top = 3, bottom = H - 4, left = 10, h = bottom - top;
        int n = (int)gVals.size(), bw = std::max(1, std::min(8, (W - left - 2) / n - 1));
        static const uint8_t cols[] = {YELLOW, LIGHTCYAN, LIGHTGREEN, LIGHTMAGENTA, LIGHTRED, WHITE};
        char b[32];
        std::snprintf(b, sizeof b, "%.10g", mx);
        s.text(0, top, b, cWs, left - 1);
        s.text(0, bottom, mn < 0 ? std::to_string((long long)mn).c_str() : "0", cWs, left - 1);
        for (int y = top; y <= bottom; ++y) s.put(left - 1, y, U'│', cFrame);
        int zero = bottom - (int)std::lround((0 - mn) / (mx - mn) * h);
        for (int i = 0; i < n; ++i) {
            int x = left + 1 + i * (bw + 1);
            if (x + bw >= W) break;
            int y = bottom - (int)std::lround((gVals[i] - mn) / (mx - mn) * h);
            int y1 = std::min(y, zero), y2 = std::max(y, zero);
            for (int yy = y1; yy <= y2; ++yy) s.fill(x, yy, bw, 1, U'█', AT(cols[i % 6], BLUE));
            s.text(x, bottom + 1, U8(gLabels[i]), cWs, bw);
        }
    }

    // ============================================================ Tools
    bool fileOp(const std::string& from, const std::string& to, bool move) {
        for (const wchar_t* ext : {L".DBF", L".PXS"}) {
            std::wstring a = S.dir + L"\\" + utf8ToW(from) + ext, b = S.dir + L"\\" + utf8ToW(to) + ext;
            if (!fileExists(a)) continue;
            BOOL ok = move ? MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING) : CopyFileW(a.c_str(), b.c_str(), FALSE);
            if (!ok) return false;
        }
        return true;
    }
    void doRename(const std::string& n, const std::string& to) {
        closeMenus();
        if (!validName(to) || isTemp(to)) {
            error("A table name has up to 8 letters and digits");
            return;
        }
        if (table(n)) saveTable(table(n));
        if (!fileOp(n, to, true)) {
            error("Cannot rename the table");
            return;
        }
        forget(n);
        forget(to);
        for (auto& im : S.ws)
            if (im.table == n) im.table = to, im.q.table = to;
        say(U8(titleCase(n) + " renamed to " + titleCase(to)));
    }
    void doCopy(const std::string& n, const std::string& to) {
        closeMenus();
        if (!validName(to)) {
            error("A table name has up to 8 letters and digits");
            return;
        }
        pdx::Table* t = table(n);
        if (!t) return;
        pdx::Table c = *t;
        forget(to);
        putTable(to, std::move(c), true);
        say(U8(titleCase(n) + " copied to " + titleCase(to)));
    }
    void doDelete(const std::string& n) {
        closeMenus();
        DeleteFileW(tablePath(n).c_str());
        DeleteFileW((S.dir + L"\\" + utf8ToW(n) + L".PXS").c_str());
        forget(n);
        for (int i; (i = findImg(n, IM_TABLE)) >= 0;) removeImg(i);
        for (int i; (i = findImg(n, IM_QUERY)) >= 0;) removeImg(i);
        say(U8(titleCase(n) + " deleted"));
    }
    void inventory(int what) {
        closeMenus();
        pdx::Table l;
        if (what == 2) l.fields = {{"Name", "A40"}, {"Date", "D"}};
        else l.fields = {{"Name", "A12"}};
        if (what == 0)
            for (auto& n : tableNames()) l.rows.push_back({pdx::V::A(n)});
        else {
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileW((S.dir + (what == 1 ? L"\\*.SC" : L"\\*.*")).c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    std::string n = pdx::upper(wToUtf8(fd.cFileName));
                    if (what == 1) {
                        l.rows.push_back({pdx::V::A(n.substr(0, n.size() - 3))});
                        continue;
                    }
                    FILETIME lt;
                    SYSTEMTIME st;
                    FileTimeToLocalFileTime(&fd.ftLastWriteTime, &lt);
                    FileTimeToSystemTime(&lt, &st);
                    l.rows.push_back({pdx::V::A(n.substr(0, 40)), pdx::V::D(xb::julian(st.wYear, st.wMonth, st.wDay))});
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
            std::sort(l.rows.begin(), l.rows.end(), [](const std::vector<pdx::V>& a, const std::vector<pdx::V>& b) { return a[0].s < b[0].s; });
        }
        putTable("LIST", std::move(l), false);
        showResult("LIST");
    }
    void doExport(const std::string& n, const std::string& f) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        std::wstring p = utf8ToW(f);
        if (p.find(L'\\') == std::wstring::npos && p.find(L':') == std::wstring::npos) p = S.dir + L"\\" + p;
        if (writeAllW(p, t->csv())) say(U8(std::to_string(t->rows.size()) + " records exported to " + wToUtf8(p)));
        else error("Cannot write the file");
    }
    void doImport(const std::string& f, const std::string& n) {
        closeMenus();
        if (!validName(n) || isTemp(n)) {
            error("A table name has up to 8 letters and digits");
            return;
        }
        std::wstring p = utf8ToW(f);
        if (p.find(L'\\') == std::wstring::npos && p.find(L':') == std::wstring::npos) p = S.dir + L"\\" + p;
        std::string text;
        if (!readAllW(p, text)) {
            error("File not found");
            return;
        }
        auto rows = pdx::parseCsv(text);
        if (rows.empty()) {
            error("The file is empty");
            return;
        }
        // field types from the values: numbers, dates, or text as wide as the longest
        pdx::Table t;
        std::set<std::string> names;
        for (size_t c = 0; c < rows[0].size(); ++c) {
            std::string nm = pdx::trim(rows[0][c]);
            if (nm.empty()) nm = "Field " + std::to_string(c + 1);
            nm = toUtf8(fromUtf8(nm).substr(0, 25));
            while (names.count(pdx::upper(nm))) nm += "2";
            names.insert(pdx::upper(nm));
            bool num = true, date = true, money = true;
            int len = 1, any = 0;
            for (size_t r = 1; r < rows.size(); ++r) {
                std::string v = c < rows[r].size() ? pdx::trim(rows[r][c]) : "";
                if (v.empty()) continue;
                ++any;
                len = std::max(len, ulen(v));
                pdx::V x;
                std::string e;
                if (!pdx::parse(v, pdx::Field{"", "N"}, x, e)) num = money = false;
                else {
                    size_t dot = v.find('.');
                    if (dot == std::string::npos || v.size() - dot - 1 != 2) money = false;
                }
                if (pdx::parseDate(v) <= 0) date = false;
            }
            std::string ty = !any ? "A10" : date ? "D" : money ? "$" : num ? "N" : "A" + std::to_string(std::min(255, len));
            t.fields.push_back({nm, ty});
        }
        std::string err;
        t.importCsv(text, true, err);
        forget(n);
        putTable(n, std::move(t), true);
        showResult(n);
        say(U8("Imported " + std::to_string(table(n) ? table(n)->rows.size() : 0) + " records into " + titleCase(n) + (err.empty() ? "" : " (" + err + ")")));
    }
    bool compatible(pdx::Table* a, pdx::Table* b) {
        if (a->fields.size() != b->fields.size()) return false;
        for (size_t f = 0; f < a->fields.size(); ++f)
            if (a->fields[f].kind() != b->fields[f].kind()) return false;
        return true;
    }
    void doAdd(const std::string& s, const std::string& t0) {
        closeMenus();
        pdx::Table *src = table(s), *dst = table(t0);
        if (!src || !dst) return;
        if (!compatible(src, dst)) {
            error("The tables must have the same kinds of fields in the same order");
            return;
        }
        pdx::Table kv;
        kv.fields = dst->fields;
        int added = 0;
        for (auto& r : src->rows) {
            std::vector<pdx::V> nr = dst->blankRow();
            for (size_t f = 0; f < r.size(); ++f) {
                std::string e;
                if (!pdx::parse(pdx::editText(r[f], src->fields[f]), dst->fields[f], nr[f], e) && dst->fields[f].kind() == 'A')
                    nr[f] = pdx::V::A(toUtf8(fromUtf8(r[f].s).substr(0, dst->fields[f].alen())));
            }
            if (dst->keyCount && (dst->keyBlank(nr) || dst->findKey(nr) >= 0)) {
                kv.rows.push_back(nr);
                continue;
            }
            dst->rows.push_back(nr);
            ++added;
        }
        dst->sortByKey();
        saveTable(dst);
        showResult(t0);
        if (!kv.rows.empty()) {
            putTable("KEYVIOL", std::move(kv), true);
            showResult("KEYVIOL");
        }
        say(U8(std::to_string(added) + " record(s) added to " + titleCase(t0)));
    }
    void doSubtract(const std::string& s, const std::string& t0) {
        closeMenus();
        pdx::Table *src = table(s), *dst = table(t0);
        if (!src || !dst) return;
        if (!compatible(src, dst)) {
            error("The tables must have the same kinds of fields in the same order");
            return;
        }
        int removed = 0;
        std::vector<std::vector<pdx::V>> keep;
        for (auto& r : dst->rows) {
            bool hit = false;
            for (auto& q : src->rows) {
                int n = dst->keyCount ? dst->keyCount : (int)r.size();
                bool same = true;
                for (int f = 0; f < n; ++f)
                    if (pdx::compare(r[f], q[f]) != 0) same = false;
                if (same) { hit = true; break; }
            }
            if (hit) ++removed;
            else keep.push_back(r);
        }
        dst->rows = keep;
        saveTable(dst);
        refreshImages(t0);
        showResult(t0);
        say(U8(std::to_string(removed) + " record(s) subtracted from " + titleCase(t0)));
    }
    void doEmpty(const std::string& n) {
        closeMenus();
        pdx::Table* t = table(n);
        if (!t) return;
        t->rows.clear();
        saveTable(t);
        refreshImages(n);
        say(U8(titleCase(n) + " is empty"));
    }
    void doDirectory(const std::string& d) {
        closeMenus();
        std::wstring p = utf8ToW(d);
        while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
        DWORD a = GetFileAttributesW(p.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
            error("Not a directory");
            return;
        }
        S.dir = p;
        S.tabs.clear();
        S.ws.clear();
        S.cur = -1;
        say(U8("Working directory is now " + wToUtf8(p)));
    }

    // ============================================================ Scripts
    void flushTyped() {
        if (recTyped.empty()) return;
        std::string q = "\"";
        for (char c : recTyped) {
            if (c == '"' || c == '\\') q += '\\';
            q += c;
        }
        recText += q + "\" ";
        recTyped.clear();
    }
    void rec(const std::string& tok) {
        if (!recording || playDepth > 0) return;
        flushTyped();
        size_t nl = recText.rfind('\n');
        size_t lineLen = nl == std::string::npos ? recText.size() : recText.size() - nl - 1;
        if (lineLen + tok.size() > 72) recText += "\r\n";
        recText += tok + " ";
        if (tok == "Do_It!") recText += "\r\n";
    }
    std::wstring scriptPath(const std::string& n) const { return S.dir + L"\\" + utf8ToW(n) + L".SC"; }
    void endRecord() {
        flushTyped();
        recording = false;
        std::string text = "; " + recName + ".SC - recorded by Paradox (RetroWrite)\r\n" + recText + "\r\n";
        if (writeAllW(scriptPath(recName), text)) say(U8("Ending recording of " + recName + (recName == "INSTANT" ? " (Alt-F4 plays it)" : "")));
        else error("Cannot write the script");
    }
    void querySave(const std::string& n) {
        closeMenus();
        if (!validName(n)) {
            error("A script name has up to 8 letters and digits");
            return;
        }
        if (writeAllW(scriptPath(n), pdx::queryText(workspaceQuery()))) say(U8("Query saved in " + n + ".SC: Scripts Play brings it back"));
        else error("Cannot write the script");
    }
    void editScript(const std::string& n) {
        closeMenus();
        std::wstring p = scriptPath(n);
        if (!fileExists(p)) writeAllW(p, "; " + n + ".SC\r\n");
        Editor* e = A.newDoc();
        std::wstring err;
        if (!A.openInto(*e, p, err)) {
            error(err);
            return;
        }
        say(U8(n + ".SC is open as a RetroWrite document: a word processor look edits it"));
    }
    std::vector<std::string> scriptTokens(const std::string& s) {
        std::vector<std::string> out;
        std::vector<std::string> lines;
        size_t i = 0;
        while (i <= s.size()) {
            size_t e = s.find('\n', i);
            std::string ln = s.substr(i, e == std::string::npos ? std::string::npos : e - i);
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            lines.push_back(ln);
            if (e == std::string::npos) break;
            i = e + 1;
        }
        for (size_t l = 0; l < lines.size(); ++l) {
            std::string t = pdx::trim(lines[l]);
            std::string lt = t;
            for (auto& c : lt) c = (char)std::tolower((unsigned char)c);
            if (lt == "query") {
                std::string q = "Query\r\n";
                for (++l; l < lines.size(); ++l) {
                    std::string e = pdx::trim(lines[l]);
                    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
                    if (e == "endquery") break;
                    q += lines[l] + "\r\n";
                }
                out.push_back("\x01" + q + "Endquery\r\n");
                continue;
            }
            const std::string& ln = lines[l];
            size_t k = 0;
            while (k < ln.size()) {
                char c = ln[k];
                if (c == ' ' || c == '\t') { ++k; continue; }
                if (c == ';') break;
                if (c == '{') {
                    size_t e = ln.find('}', k);
                    if (e == std::string::npos) e = ln.size();
                    out.push_back(ln.substr(k, e - k + 1));
                    k = e + 1;
                    continue;
                }
                if (c == '"') {
                    std::string v = "\"";
                    ++k;
                    while (k < ln.size() && ln[k] != '"') {
                        if (ln[k] == '\\' && k + 1 < ln.size()) ++k;
                        v += ln[k++];
                    }
                    ++k;
                    out.push_back(v);
                    continue;
                }
                size_t e = k;
                while (e < ln.size() && ln[e] != ' ' && ln[e] != '\t' && ln[e] != '{' && ln[e] != '"') ++e;
                out.push_back(ln.substr(k, e - k));
                k = e;
            }
        }
        return out;
    }
    bool runToken(const std::string& t, std::string& err) {
        if (t.empty()) return true;
        if (t[0] == '\x01') {
            std::vector<pdx::QImage> q;
            if (!pdx::parseQueryText(t.substr(1), q, [this](const std::string& n) { return table(n); }, err)) return false;
            for (int i = (int)S.ws.size() - 1; i >= 0; --i)
                if (S.ws[i].kind == IM_QUERY) removeImg(i);
            int first = -1;
            for (auto& qi : q) {
                pdx::Table* tb = table(qi.table);
                Img im;
                im.kind = IM_QUERY;
                im.table = qi.table;
                im.q = qi;
                initImg(im, tb);
                for (auto& r : im.q.rows)
                    for (int f = 0; f < (int)r.text.size(); ++f) im.width[f] = std::min(30, std::max(im.width[f], ulen(r.text[f]) + 3));
                S.ws.push_back(im);
                if (first < 0) first = (int)S.ws.size() - 1;
            }
            S.cur = first;
            closeMenus();
            return true;
        }
        if (t[0] == '{') {
            std::string v = t.substr(1, t.size() - (t.back() == '}' ? 2 : 1));
            if (pr.type == Prompt::TEXT) {
                pr.input = U8(v);
                pr.icur = (int)pr.input.size();
                promptKey(mk(VK_RETURN));
                return true;
            }
            if (!menus.empty()) {
                const auto& m = menus.back();
                std::string lv = pdx::upper(v);
                int hit = -1;
                for (int i = 0; i < (int)m.size(); ++i)
                    if (pdx::upper(m[i].name) == lv) hit = i;
                if (hit < 0)
                    for (int i = 0; i < (int)m.size(); ++i)
                        if (pdx::upper(m[i].name).compare(0, lv.size(), lv) == 0) { hit = i; break; }
                if (hit < 0) {
                    err = "No menu choice " + v;
                    return false;
                }
                msel.back() = hit;
                chooseItem(hit);
                return true;
            }
            err = "{" + v + "} with no menu or prompt showing";
            return false;
        }
        if (t[0] == '"') {
            for (char32_t c : U8(t.substr(1))) {
                eatChar = false;
                onChar(c);
            }
            return true;
        }
        std::string lt = pdx::upper(t);
        if (lt == "BEEP") {
            A.beep();
            return true;
        }
        for (auto& kn : keyNames())
            if (pdx::upper(kn.name) == lt) {
                onKey(kn.k);
                eatChar = false;
                return true;
            }
        err = "Unknown script word " + t;
        return false;
    }
    void playScript(const std::string& n, int times) {
        closeMenus();
        std::string text;
        if (!readAllW(scriptPath(n), text)) {
            errS("Script " + n + " not found");
            return;
        }
        if (playDepth > 8) {
            error("Scripts play each other too deeply");
            return;
        }
        auto toks = scriptTokens(text);
        ++playDepth;
        std::string err;
        for (int k = 0; k < times && err.empty(); ++k)
            for (auto& t : toks)
                if (!runToken(t, err)) break;
        --playDepth;
        if (!err.empty()) errS("Script error in " + n + ": " + err);
    }

    // ============================================================ a .DBF from Explorer / the command line
    const Document* lastDoc = nullptr;
    std::wstring lastPath;
    void adoptDocument() {
        if (A.eds.empty() || mode != M_MAIN) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastPath) return;
        lastDoc = e.doc.get();
        lastPath = e.doc->path;
        std::wstring ext = extOf(e.doc->path);
        for (auto& c : ext) c = (wchar_t)towlower(c);
        if (ext != L".dbf") return;
        std::wstring p = e.doc->path;
        size_t sl = p.find_last_of(L"\\/");
        if (sl == std::wstring::npos) return;
        std::wstring dir = p.substr(0, sl);
        std::string n = pdx::upper(wToUtf8(p.substr(sl + 1)));
        n.resize(n.size() - 4);
        if (dir != S.dir) {
            S.dir = dir;
            S.tabs.clear();
            S.ws.clear();
            S.cur = -1;
        }
        if (!table(n)) return;
        closeMenus();
        viewTable(n);
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }
};

}  // namespace

Theme* makeParadoxTheme(App& a) { return new ParadoxTheme(a); }
