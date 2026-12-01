// pcfile.cpp - PC-File (Jim Button / ButtonWare, 1983-91), the shareware database: "user-supported
// software" that anyone could copy and pay for if they kept using it. A menu of function keys
// (Add, Find, Browse, Sort, Report ...), each record as a fill-in form of its fields, the table
// view, and searches typed into a blank form. This look works on dBASE .DBF files (the database
// app's tables, apps/db/core) - the format PC-File 5 used - in %APPDATA%\RetroWrite\PC-File, where
// an ADDRESS.DBF is waiting. Every change is saved at once, as PC-File did. Built from memory of
// the program, "after" PC-File.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include "look.h"
#include "xbase.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::string upS(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

std::wstring pfDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\PC-File";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

enum Screen_ { SC_MAIN, SC_FORM, SC_BROWSE };
enum FormMode { FM_ADD, FM_EDIT, FM_FIND };

struct State {
    bool init = false;
    xb::Table t;
    bool open = false;
    std::wstring path;
};
State& ST() {
    static State s;
    return s;
}

const uint8_t cBack = AT(WHITE, BLUE), cTitle = AT(YELLOW, BLUE), cKey = AT(LIGHTCYAN, BLUE), cBox = AT(WHITE, BLUE),
              cInput = AT(BLACK, CYAN), cCur = AT(BLACK, LIGHTGRAY), cBar = AT(BLACK, CYAN), cDim = AT(LIGHTGRAY, BLUE),
              cHead = AT(BLACK, LIGHTGRAY), cDel = AT(LIGHTRED, BLUE);

class PCFileTheme : public LookBase {
public:
    explicit PCFileTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.init) {
            S.init = true;
            std::wstring p = pfDir() + L"\\ADDRESS.DBF";
            if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) makeSample(p);
            openDb(p);
        }
    }
    const wchar_t* name() const override { return L"PC-File"; }

    // ================================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBack);
        s.curOn = false;
        // the top line: the program and the database
        s.fill(0, 0, W, 1, U' ', cBar);
        s.text(1, 0, U"PC-File", cBar);
        std::u32string db = S.open ? U8(upS(wToUtf8(fileNameOf(S.path)))) + U"   " + itou(S.t.count()) + U" records" : U"no database open";
        s.text(W - (int)db.size() - 2, 0, db, cBar);
        if (scr == SC_MAIN) drawMain(s);
        else if (scr == SC_FORM) drawForm(s);
        else drawBrowse(s);
        // the message / prompt line
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cBar);
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 1, y, cBar, cInput, W - 2);
            s.curY = y;
            s.curOn = true;
        } else
            s.text(1, y, !msg.empty() ? msg : keyHelp(), cBar, W - 2);
    }
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) {
            eatChar = true;
            return;
        }
        msg.clear();
        if (scr == SC_MAIN) mainKey(k);
        else if (scr == SC_FORM) formKey(k);
        else browseKey(k);
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        if (scr == SC_MAIN) {
            char32_t u = upc(c);
            static const char32_t letters[] = {U'H', U'A', U'F', U'B', U'S', U'R', U'O', U'D', 0, U'Q'};
            for (int i = 0; i < 10; ++i)
                if (letters[i] && letters[i] == u) mainChoice(i + 1);
            return;
        }
        if (scr == SC_FORM) formChar(c);
    }
    void onWheel(int lines) override {
        if (scr == SC_BROWSE) {
            bsel = std::clamp(bsel + lines, 0, std::max(0, S.t.count() - 1));
        }
    }

private:
    State& S;
    int scr = SC_MAIN;
    int fmode = FM_EDIT;
    int rec = 1;                       // the record on the form (1-based)
    std::vector<std::u32string> vals;  // the form's fields as typed
    int ff = 0, fcur = 0;              // the field and the caret in it
    bool changed = false;
    std::vector<int> matches;          // FIND: the records that matched (empty: every record)
    int mi = 0;
    int bsel = 0, btop = 0, bleft = 0; // browse

    // ================================================================ the database
    void makeSample(const std::wstring& p) {
        std::vector<xb::Field> f = {{"NAME", 'C', 20}, {"COMPANY", 'C', 20}, {"ADDRESS", 'C', 24}, {"CITY", 'C', 14}, {"STATE", 'C', 2},
                                    {"ZIP", 'C', 10}, {"PHONE", 'C', 14}, {"BIRTHDAY", 'D', 8}, {"DUES", 'N', 7, 2}, {"MEMBER", 'L', 1}};
        std::string err;
        if (!xb::Table::create(wToUtf8(p), f, err)) return;
        xb::Table t;
        if (!t.load(wToUtf8(p), err)) return;
        struct R {
            const char *n, *c, *a, *ci, *st, *z, *ph;
            int y, m, d;
            double dues;
            bool mem;
        } rows[] = {  // made-up members of a made-up user group
            {"Alice Brandt", "Brandt Printing", "114 Elm St", "Bellevue", "WA", "98004", "(206) 555-0142", 1951, 6, 14, 25, true},
            {"Carl Dominguez", "", "88 Harbor Rd", "Tacoma", "WA", "98402", "(206) 555-0177", 1960, 3, 2, 25, true},
            {"Edna Fairweather", "Fairweather Farms", "RR 2 Box 40", "Walla Walla", "WA", "99362", "", 1938, 12, 9, 0, false},
            {"George Hollis", "Hollis Hardware", "3021 Main St", "Boise", "ID", "83702", "(208) 555-0110", 1955, 7, 16, 50, true},
            {"Irene Jankowski", "County Library", "500 Library Ln", "Portland", "OR", "97205", "(503) 555-0198", 1947, 1, 30, 25, true},
            {"Ken Lowery", "", "17 Cedar Ct", "Spokane", "WA", "99201", "(509) 555-0130", 1963, 9, 5, 0, false},
            {"Maria Nakamura", "Nakamura Dental", "240 Pine Ave", "Eugene", "OR", "97401", "(503) 555-0161", 1958, 4, 22, 50, true},
        };
        for (auto& r : rows) {
            int n = t.appendBlank();
            t.put(n, 0, xb::Val::C(r.n));
            t.put(n, 1, xb::Val::C(r.c));
            t.put(n, 2, xb::Val::C(r.a));
            t.put(n, 3, xb::Val::C(r.ci));
            t.put(n, 4, xb::Val::C(r.st));
            t.put(n, 5, xb::Val::C(r.z));
            t.put(n, 6, xb::Val::C(r.ph));
            t.put(n, 7, xb::Val::D(xb::julian(r.y, r.m, r.d)));
            t.put(n, 8, xb::Val::N(r.dues, 2));
            t.put(n, 9, xb::Val::L(r.mem));
        }
        t.save(err);
    }
    bool openDb(const std::wstring& p) {
        xb::Table t;
        std::string err;
        if (!t.load(wToUtf8(p), err)) {
            error(("Cannot open the database: " + err).c_str());
            return false;
        }
        S.t = std::move(t);
        S.path = p;
        S.open = true;
        rec = 1;
        bsel = btop = bleft = 0;
        return true;
    }
    void saveDb() {
        std::string err;
        if (!S.t.save(err)) error(("Cannot save: " + err).c_str());
    }
    std::wstring dbPath(const std::u32string& name) {
        std::wstring p = toW(name);
        if (p.find_first_of(L"\\/:") == std::wstring::npos) p = pfDir() + L"\\" + p;
        if (extOf(p).empty()) p += L".DBF";
        return p;
    }
    // a field's text for the form: dates as MM/DD/YYYY, logicals Y/N
    std::u32string fieldText(int r, int f) {
        const xb::Field& fd = S.t.fields[f];
        if (fd.type == 'D') {
            xb::Val v = S.t.get(r, f);
            if (v.n <= 0) return U"";
            int y, m, d;
            xb::fromJulian(v.n, y, m, d);
            char b[16];
            std::snprintf(b, sizeof b, "%02d/%02d/%04d", m, d, y);
            return U8(b);
        }
        if (fd.type == 'L') {
            xb::Val v = S.t.get(r, f);
            return v.b ? U"Y" : U"N";
        }
        std::string t = xb::trimR(S.t.raw(r, f));
        if (fd.type == 'N') t = xb::trimL(t);
        return U8(t);
    }
    int fieldWidth(int f) const {
        const xb::Field& fd = S.t.fields[f];
        return fd.type == 'D' ? 10 : fd.type == 'M' ? 40 : std::max(1, fd.len);
    }
    bool putField(int r, int f, const std::u32string& v8, std::string& err) {
        const xb::Field& fd = S.t.fields[f];
        std::string v = xb::trimR(xb::trimL(S8(v8)));
        switch (fd.type) {
            case 'N': {
                if (!v.empty() && v.find_first_not_of("0123456789.-+") != std::string::npos) {
                    err = fd.name + " must be a number";
                    return false;
                }
                S.t.put(r, f, xb::Val::N(std::atof(v.c_str()), fd.dec));
                return true;
            }
            case 'D': {
                if (v.empty()) {
                    S.t.put(r, f, xb::Val::D(0));
                    return true;
                }
                int m = 0, d = 0, y = 0;
                if (std::sscanf(v.c_str(), "%d/%d/%d", &m, &d, &y) != 3) {
                    err = fd.name + " must be a date: MM/DD/YYYY";
                    return false;
                }
                if (y < 100) y += 1900;
                double jd = xb::julian(y, m, d);
                if (jd <= 0) {
                    err = fd.name + " is not a date";
                    return false;
                }
                S.t.put(r, f, xb::Val::D(jd));
                return true;
            }
            case 'L': S.t.put(r, f, xb::Val::L(!v.empty() && (toupper((unsigned char)v[0]) == 'Y' || toupper((unsigned char)v[0]) == 'T'))); return true;
            default: S.t.put(r, f, xb::Val::C(v)); return true;
        }
    }

    // ================================================================ the main menu
    std::u32string keyHelp() const {
        if (scr == SC_MAIN) return U"Press a function key or the highlighted letter";
        if (scr == SC_BROWSE) return U"Arrows move   Enter edit   Del mark / unmark deleted   Esc main menu";
        if (fmode == FM_FIND) return U"Type what to look for in any fields   F10 search   Esc main menu";
        if (fmode == FM_ADD) return U"F10 save and add another   Esc main menu (saves)   Up/Down fields";
        return U"F10 save   PgDn / PgUp next / previous   F4 delete / undelete   Esc main menu";
    }
    void drawMain(Screen& s) {
        int bw = 54, bh = 16, x = (W - bw) / 2, y = 3;
        s.box(x, y, bw, bh, cBox, true);
        s.text(x + (bw - 23) / 2, y + 1, U"P C - F I L E    M E N U", cTitle);
        s.text(x + (bw - 34) / 2, y + 2, U"user-supported software, ButtonWare", cDim);
        static const char* items[][2] = {{"F1", "Help"},
                                         {"F2", "Add new records"},
                                         {"F3", "Find and edit records"},
                                         {"F4", "Browse the database"},
                                         {"F5", "Sort the database"},
                                         {"F6", "Report: a list to the word processor"},
                                         {"F7", "Open another database"},
                                         {"F8", "Define a new database"},
                                         {nullptr, nullptr},
                                         {"F10", "Quit PC-File"}};
        int yy = y + 4;
        for (int i = 0; i < 10; ++i) {
            if (!items[i][0]) continue;
            s.text(x + 4, yy, U8(items[i][0]), cKey);
            std::u32string label = U8(items[i][1]);
            s.text(x + 10, yy, label, cBack);
            // the letter that chooses it too
            static const char32_t letters[] = {U'H', U'A', U'F', U'B', U'S', U'R', U'O', U'D', 0, U'Q'};
            size_t at = label.find(letters[i]);
            if (at == std::u32string::npos) at = upper(label).find(letters[i]);
            if (at != std::u32string::npos) s.put(x + 10 + (int)at, yy, label[at], cTitle);
            ++yy;
        }
        if (S.open) {
            std::u32string info = U"Database " + U8(upS(wToUtf8(fileNameOf(S.path)))) + U": " + itou((long long)S.t.fields.size()) +
                                  U" fields, " + itou(S.t.count()) + U" records";
            s.text(x + (bw - (int)info.size()) / 2, y + bh - 2, info, cDim, bw - 2);
        }
    }
    void mainKey(const Key& k) {
        if (k.vk >= VK_F1 && k.vk <= VK_F10 && !k.ctrl && !k.alt) {
            eatChar = true;
            mainChoice(k.vk - VK_F1 + 1);
        }
    }
    void mainChoice(int n) {
        if (n >= 2 && n <= 6 && !S.open) {
            error("Open a database first (F7)");
            return;
        }
        switch (n) {
            case 1:
                say(U"F2 add  F3 find  F4 browse  F5 sort  F6 report  F7 open  F8 define  F10 quit - or the letter in the choice");
                return;
            case 2: startForm(FM_ADD); return;
            case 3: startForm(FM_FIND); return;
            case 4:
                scr = SC_BROWSE;
                bsel = std::clamp(bsel, 0, std::max(0, S.t.count() - 1));
                return;
            case 5: sortAsk(); return;
            case 6: report(); return;
            case 7:
                ask(U"Database to open (in " + fromW(pfDir()) + U"): ", U"", [this](const std::u32string& t) {
                    if (!t.empty()) openDb(dbPath(t));
                });
                return;
            case 8: defineAsk(); return;
            case 10: exitCheck(); return;
        }
    }

    // ================================================================ the form
    void startForm(int mode) {
        fmode = mode;
        scr = SC_FORM;
        ff = fcur = 0;
        changed = false;
        if (mode == FM_EDIT) {
            loadForm();
            return;
        }
        matches.clear();
        vals.assign(S.t.fields.size(), U"");
        rec = 0;
    }
    void loadForm() {
        vals.clear();
        for (int f = 0; f < (int)S.t.fields.size(); ++f) vals.push_back(rec >= 1 && rec <= S.t.count() ? fieldText(rec, f) : U"");
        ff = std::clamp(ff, 0, std::max(0, (int)vals.size() - 1));
        fcur = vals.empty() ? 0 : (int)vals[ff].size();
        changed = false;
    }
    bool storeForm() {
        if (!changed || fmode == FM_FIND) return true;
        if (fmode == FM_ADD) {
            bool any = false;
            for (auto& v : vals) any = any || !v.empty();
            if (!any) return true;
            rec = S.t.appendBlank();
        }
        std::string err;
        for (int f = 0; f < (int)vals.size(); ++f)
            if (!putField(rec, f, vals[f], err)) {
                ff = f;
                fcur = (int)vals[f].size();
                error(err.c_str());
                return false;
            }
        saveDb();
        changed = false;
        return true;
    }
    void drawForm(Screen& s) {
        std::u32string title = fmode == FM_ADD ? U"ADD A RECORD" : fmode == FM_FIND ? U"FIND: fill in what to look for"
                                                                                 : U"RECORD " + itou(rec) + U" of " + itou(S.t.count());
        if (fmode == FM_EDIT && !matches.empty()) title += U"   (match " + itou(mi + 1) + U" of " + itou((long long)matches.size()) + U")";
        s.text(2, 2, title, cTitle);
        if (fmode == FM_EDIT && S.t.deleted(rec)) s.text(W - 12, 2, U"*DELETED*", cDel);
        int labelW = 12;
        int rows = H - 6;
        int top = std::max(0, ff - rows + 1);
        for (int i = 0; i + top < (int)vals.size() && i < rows; ++i) {
            int f = i + top, y = 4 + i;
            const xb::Field& fd = S.t.fields[f];
            std::u32string label = U8(fd.name);
            for (size_t k = 1; k < label.size(); ++k)
                if (label[k] >= U'A' && label[k] <= U'Z') label[k] += 32;
            s.text(2, y, label, cBack);
            for (int d = (int)label.size() + 2; d < labelW + 2; ++d) s.put(d, y, U'.', cDim);
            s.put(labelW + 2, y, U':', cBack);
            int fw = std::min(fieldWidth(f), W - labelW - 6);
            s.fill(labelW + 4, y, fw, 1, U' ', f == ff ? cCur : cInput);
            s.text(labelW + 4, y, vals[f], f == ff ? cCur : cInput, fw);
            if (fd.type == 'D' || fd.type == 'N' || fd.type == 'L')
                s.text(labelW + 5 + fw, y, fd.type == 'D' ? U"MM/DD/YYYY" : fd.type == 'N' ? U"number" : U"Y/N", cDim);
            if (f == ff && pr.type == Prompt::NONE) {
                s.curX = labelW + 4 + std::min(fcur, fw - 1);
                s.curY = y;
                s.curOn = true;
            }
        }
    }
    void formKey(const Key& k) {
        auto& v = vals;
        if (v.empty()) {
            scr = SC_MAIN;
            return;
        }
        std::u32string& cur = v[ff];
        switch (k.vk) {
            case VK_ESCAPE:
                eatChar = true;
                if (storeForm()) {
                    scr = SC_MAIN;
                    matches.clear();
                }
                return;
            case VK_UP: if (ff > 0) { --ff; fcur = (int)v[ff].size(); } return;
            case VK_DOWN: case VK_TAB: case VK_RETURN:
                eatChar = true;
                if (ff + 1 < (int)v.size()) {
                    ++ff;
                    fcur = (int)v[ff].size();
                } else if (k.vk == VK_RETURN)
                    formSave();
                return;
            case VK_LEFT: fcur = std::max(0, fcur - 1); return;
            case VK_RIGHT: fcur = std::min((int)cur.size(), fcur + 1); return;
            case VK_HOME: fcur = 0; return;
            case VK_END: fcur = (int)cur.size(); return;
            case VK_BACK:
                eatChar = true;
                if (fcur > 0) {
                    cur.erase(fcur - 1, 1);
                    --fcur;
                    changed = true;
                }
                return;
            case VK_DELETE:
                if (fcur < (int)cur.size()) {
                    cur.erase(fcur, 1);
                    changed = true;
                }
                return;
            case VK_F10: eatChar = true; formSave(); return;
            case VK_NEXT: case VK_PRIOR:
                if (fmode != FM_EDIT) return;
                if (!storeForm()) return;
                if (!matches.empty()) {
                    mi = std::clamp(mi + (k.vk == VK_NEXT ? 1 : -1), 0, (int)matches.size() - 1);
                    rec = matches[mi];
                } else
                    rec = std::clamp(rec + (k.vk == VK_NEXT ? 1 : -1), 1, std::max(1, S.t.count()));
                loadForm();
                return;
            case VK_F4:
                if (fmode == FM_EDIT && rec >= 1 && rec <= S.t.count()) {
                    S.t.setDeleted(rec, !S.t.deleted(rec));
                    saveDb();
                    say(S.t.deleted(rec) ? U"Marked deleted (F4 again to undelete)" : U"Undeleted");
                }
                return;
        }
        if (k.ctrl && k.vk == 'Y') {  // clear the field
            cur.clear();
            fcur = 0;
            changed = true;
        }
    }
    void formChar(char32_t c) {
        if (vals.empty()) return;
        std::u32string& cur = vals[ff];
        if ((int)cur.size() >= fieldWidth(ff)) {
            A.beep();
            return;
        }
        cur.insert(cur.begin() + fcur, c);
        ++fcur;
        changed = true;
    }
    void formSave() {
        if (fmode == FM_FIND) {
            find();
            return;
        }
        if (!storeForm()) return;
        if (fmode == FM_ADD) {
            say(U"Record " + itou(S.t.count()) + U" added");
            vals.assign(S.t.fields.size(), U"");
            ff = fcur = 0;
        } else
            say(U"Record " + itou(rec) + U" saved");
    }
    // FIND: the record matches when every field typed into the form is found in it (any case)
    void find() {
        matches.clear();
        for (int r = 1; r <= S.t.count(); ++r) {
            bool ok = true;
            for (int f = 0; f < (int)vals.size() && ok; ++f) {
                if (vals[f].empty()) continue;
                std::u32string want = upper(vals[f]), have = upper(fieldText(r, f));
                ok = have.find(want) != std::u32string::npos;
            }
            if (ok) matches.push_back(r);
        }
        if (matches.empty()) {
            error("No records match");
            return;
        }
        fmode = FM_EDIT;
        mi = 0;
        rec = matches[0];
        ff = 0;
        loadForm();
        say(itou((long long)matches.size()) + U" record(s) found   PgDn / PgUp through them");
    }

    // ================================================================ browse
    void drawBrowse(Screen& s) {
        int n = S.t.count(), rows = H - 4;
        if (bsel < btop) btop = bsel;
        if (bsel >= btop + rows) btop = bsel - rows + 1;
        // the columns that fit from bleft
        std::vector<std::pair<int, int>> cols;  // field, width
        int x = 6;
        for (int f = bleft; f < (int)S.t.fields.size(); ++f) {
            int w = std::min(20, std::max((int)S.t.fields[f].name.size(), fieldWidth(f)));
            if (x + w > W && !cols.empty()) break;
            cols.push_back({f, w});
            x += w + 1;
        }
        s.fill(0, 2, W, 1, U' ', cHead);
        s.text(0, 2, U" Rec", cHead);
        x = 6;
        for (auto& c : cols) {
            s.text(x, 2, U8(S.t.fields[c.first].name), cHead, c.second);
            x += c.second + 1;
        }
        for (int i = 0; i < rows && btop + i < n; ++i) {
            int r = btop + i + 1, y = 3 + i;
            bool sel = btop + i == bsel;
            uint8_t a = sel ? cCur : S.t.deleted(r) ? cDel : cBack;
            if (sel) s.fill(0, y, W, 1, U' ', a);
            s.text(0, y, U8(std::string(4 - std::min<size_t>(4, std::to_string(r).size()), ' ') + std::to_string(r)), a);
            if (S.t.deleted(r)) s.put(5, y, U'*', a);
            x = 6;
            for (auto& c : cols) {
                s.text(x, y, fieldText(r, c.first), a, c.second);
                x += c.second + 1;
            }
        }
        if (n == 0) s.text(2, 4, U"The database is empty: F2 on the main menu adds records.", cDim);
    }
    void browseKey(const Key& k) {
        int n = S.t.count();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; scr = SC_MAIN; return;
            case VK_UP: bsel = std::max(0, bsel - 1); return;
            case VK_DOWN: bsel = std::min(std::max(0, n - 1), bsel + 1); return;
            case VK_PRIOR: bsel = std::max(0, bsel - (H - 5)); return;
            case VK_NEXT: bsel = std::min(std::max(0, n - 1), bsel + (H - 5)); return;
            case VK_HOME: bsel = 0; return;
            case VK_END: bsel = std::max(0, n - 1); return;
            case VK_LEFT: bleft = std::max(0, bleft - 1); return;
            case VK_RIGHT: bleft = std::min(std::max(0, (int)S.t.fields.size() - 1), bleft + 1); return;
            case VK_RETURN:
                eatChar = true;
                if (n == 0) return;
                rec = bsel + 1;
                matches.clear();
                startForm(FM_EDIT);
                return;
            case VK_DELETE:
                if (n == 0) return;
                S.t.setDeleted(bsel + 1, !S.t.deleted(bsel + 1));
                saveDb();
                return;
        }
    }

    // ================================================================ sort, report, define
    void sortAsk() {
        std::u32string names;
        for (auto& f : S.t.fields) names += (names.empty() ? U"" : U" ") + U8(f.name);
        ask(U"Sort on which field (" + names + U")? ", U8(S.t.fields.empty() ? "" : S.t.fields[0].name), [this](const std::u32string& t) {
            int f = S.t.fieldIndex(upS(S8(t)));
            if (f < 0) {
                error("No such field");
                return;
            }
            std::vector<int> order;
            for (int r = 1; r <= S.t.count(); ++r) order.push_back(r);
            char ty = S.t.fields[f].type;
            std::stable_sort(order.begin(), order.end(), [this, f, ty](int a, int b) {
                if (ty == 'N' || ty == 'D') return S.t.get(a, f).n < S.t.get(b, f).n;
                return upS(S.t.raw(a, f)) < upS(S.t.raw(b, f));
            });
            std::vector<std::string> recs;
            for (int r : order) recs.push_back(S.t.recs[r - 1]);
            S.t.recs = recs;
            S.t.dirty = true;
            saveDb();
            say(U"Sorted on " + U8(S.t.fields[f].name));
        });
    }
    void report() {
        std::string out = "PC-File report: " + upS(wToUtf8(fileNameOf(S.path))) + "\n\n";
        std::vector<int> ws;
        int total = 0;
        for (int f = 0; f < (int)S.t.fields.size(); ++f) {
            int w = std::min(20, std::max((int)S.t.fields[f].name.size(), fieldWidth(f)));
            if (total + w > 120) break;
            ws.push_back(w);
            total += w + 1;
        }
        auto pad = [](std::string s, int w) {
            if (xb::u8len(s) > w) s = xb::u8sub(s, 0, w);
            return xb::padR(s, w);
        };
        for (int f = 0; f < (int)ws.size(); ++f) out += pad(S.t.fields[f].name, ws[f]) + " ";
        out += "\n";
        for (int f = 0; f < (int)ws.size(); ++f) out += std::string(ws[f], '-') + " ";
        out += "\n";
        int n = 0;
        for (int r = 1; r <= S.t.count(); ++r) {
            if (S.t.deleted(r)) continue;
            for (int f = 0; f < (int)ws.size(); ++f) out += pad(S8(fieldText(r, f)), ws[f]) + " ";
            out += "\n";
            ++n;
        }
        out += "\n" + std::to_string(n) + " records\n";
        Editor* e = A.newDoc();
        e->insertText(U8(out));
        e->doc->dirty = true;
        say(U"The report is document " + itou(A.curEd + 1) + U": Ctrl+Shift+L picks a word processor to edit or print it");
    }
    void defineAsk() {
        ask(U"New database name: ", U"", [this](const std::u32string& name) {
            if (name.empty()) return;
            std::wstring p = dbPath(name);
            if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
                error("That database already exists");
                return;
            }
            ask(U"Fields (NAME C 20, AMOUNT N 8 2, WHEN D, PAID L): ", U"", [this, p](const std::u32string& spec) {
                std::vector<xb::Field> fs;
                std::string sp = S8(spec);
                size_t a = 0;
                while (a < sp.size()) {
                    size_t b = sp.find(',', a);
                    std::string one = sp.substr(a, b == std::string::npos ? std::string::npos : b - a);
                    char nm[32] = {0}, ty = 'C';
                    int len = 10, dec = 0;
                    int got = std::sscanf(one.c_str(), " %31s %c %d %d", nm, &ty, &len, &dec);
                    if (got >= 1 && nm[0]) {
                        xb::Field f;
                        f.name = upS(nm).substr(0, 10);
                        f.type = (char)toupper((unsigned char)(got >= 2 ? ty : 'C'));
                        if (f.type == 'D') len = 8;
                        if (f.type == 'L') len = 1;
                        f.len = std::clamp(len, 1, 254);
                        f.dec = f.type == 'N' ? std::clamp(dec, 0, 15) : 0;
                        if (std::string("CNDL").find(f.type) == std::string::npos) f.type = 'C';
                        fs.push_back(f);
                    }
                    if (b == std::string::npos) break;
                    a = b + 1;
                }
                if (fs.empty()) {
                    error("No fields given");
                    return;
                }
                std::string err;
                if (!xb::Table::create(wToUtf8(p), fs, err)) {
                    error(("Cannot create: " + err).c_str());
                    return;
                }
                if (openDb(p)) say(U"Database created: F2 adds records");
            });
        });
    }
};

}  // namespace

Theme* makePCFileTheme(App& a) { return new PCFileTheme(a); }
