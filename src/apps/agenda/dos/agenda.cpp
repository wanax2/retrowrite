// agenda.cpp - Lotus Agenda 2.0 (1988-89), the DOS personal information manager: free-form items
// filed into categories by what they say, shown in views of sections and columns.
//
// The screen: the file and view on the top two lines (the 1-2-3 style menu takes them over when F10
// is pressed), the view - section heads with their column heads, items with the column entries to
// the right - and the function-key map on the bottom line. F2 edits, F3 shows choices (a category
// list or the pop-up calendar), F4 marks an item done, F5 opens its note, F6 its properties, F7
// marks it, F8 the view manager, F9 the category manager, F10 the menu; Alt-F4 discards, Alt-F10
// moves an item to another section, Alt-U/Alt-D add a section above/below, Alt-L/Alt-R a column
// left/right, Alt-I adds an item, Alt-K hides the key map.
//
// The file (apps/agenda/core) is saved after every change, as Agenda did.
#include <windows.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include "agenda.h"
#include "look.h"

using namespace look;

namespace {

ag::File& agFile() {
    static ag::File f;
    return f;
}
bool& agLoaded() {
    static bool b = false;
    return b;
}

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }

std::wstring appDir() {
    wchar_t buf[MAX_PATH];
    std::wstring dir;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
std::wstring lastFileRecord() { return appDir() + L"\\agenda.last"; }
std::string readSmall(const std::wstring& p) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return "";
    char buf[4096];
    size_t n = std::fread(buf, 1, sizeof buf, f);
    std::fclose(f);
    return std::string(buf, n);
}
bool writeAll(const std::wstring& p, const std::string& data) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}
bool readAll(const std::wstring& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

// word wrap on UTF-32 text: (start, length) of each line
std::vector<std::pair<int, int>> wrap32(const std::u32string& s, int width) {
    std::vector<std::pair<int, int>> out;
    if (width < 1) width = 1;
    int n = (int)s.size(), i = 0;
    if (n == 0) {
        out.push_back({0, 0});
        return out;
    }
    while (i < n) {
        if (n - i <= width) {
            out.push_back({i, n - i});
            break;
        }
        int j = i + width;
        if (s[j] == U' ') {
            out.push_back({i, j - i});
            i = j + 1;
            if (i == n) out.push_back({n, 0});
            continue;
        }
        int sp = -1;
        for (int k = j - 1; k > i; --k)
            if (s[k] == U' ') {
                sp = k;
                break;
            }
        if (sp > i) {
            out.push_back({i, sp - i});
            i = sp + 1;
        } else {
            out.push_back({i, width});
            i += width;
        }
    }
    return out;
}

// ---------------------------------------------------------------- 1-2-3 style menus
struct MItem {
    std::string name, desc;
    std::function<void()> act;
};
struct Menu {
    std::vector<MItem> items;
    int sel = 0;
};

// ---------------------------------------------------------------- properties boxes
struct BoxField {
    enum Kind { TEXT, CHOICE, INFO } kind = TEXT;
    std::string label;
    std::u32string val;
    std::vector<std::string> choices;
    int ci = 0;
};
struct Box {
    std::string title;
    std::vector<BoxField> f;
    int sel = 0;
    bool editing = false;
    std::u32string buf;
    int bc = 0;
    std::function<bool(Box&)> ok;   // false: keep the box open (an error was shown)
    std::string help;
};

const char* kTypes[] = {"Standard", "Unindexed", "Date", "Numeric"};

// ---------------------------------------------------------------- help
const char* kHelp =
    "LOTUS AGENDA - HELP\n"
    "\n"
    "Agenda keeps ITEMS - a line or two of text each - and files them into\n"
    "CATEGORIES. A VIEW shows items in SECTIONS (one category each) with\n"
    "COLUMNS of more categories to the right.\n"
    "\n"
    "Type an item and press Enter: Agenda reads it. The category names it\n"
    "mentions (and their short names and Also-match words) file it there;\n"
    "dates and times (tomorrow, next Fri, 5/30, May 30 at 2pm, in 2 weeks,\n"
    "noon) become its When date.\n"
    "\n"
    " Typing       a new item; on a column entry: a category or a date\n"
    " Enter/Alt-I  new item below           Ins     new item above\n"
    " F2  EDIT     edit the item, entry, section head or column head\n"
    " F3  CHOICES  categories for a column entry, or the pop-up calendar\n"
    " F4  DONE     mark the item done (again: not done)\n"
    " F5  NOTE     the item's note (F5 again returns)\n"
    " F6  PROPS    properties of the item, section, column or view\n"
    " F7  MARK     mark items: Done, Discard and Move act on all of them\n"
    " F8  VW MGR   the view manager: switch, add, rename, discard views\n"
    " F9  CAT MGR  the category manager: the category hierarchy\n"
    " F10 MENU     View Item Category Print File Utilities Quit\n"
    " Del          break the assignment: an item leaves this section, an\n"
    "              entry is cleared, a section or column leaves the view\n"
    " Alt-F4       discard the item        Alt-F10  move it to a section\n"
    " Alt-U/Alt-D  add a section above / below\n"
    " Alt-L/Alt-R  add a column left / right\n"
    " Alt-K        key map on / off        Ctrl-F   find text\n"
    " Ctrl-PgUp/Ctrl-PgDn  previous / next section\n"
    "\n"
    "Category manager (F9): Ins adds a category below the cursor, Alt-R\n"
    "makes it a child of the one above, Alt-L moves it out a level,\n"
    "Alt-Up/Alt-Down reorder, F2 renames, F6 properties, Alt-F4 discards.\n"
    "Exclusive children: an item can be filed under only one of them.\n"
    "Date and Numeric categories hold a value per item (columns show it).\n"
    "\n"
    "The file is saved after every change (.AGX). File Transfer exports\n"
    "text or CSV and imports a text file, one item per line.\n"
    "\n"
    "Press Esc or F1 to return.";

// ================================================================ the look
class AgendaTheme : public LookBase {
public:
    explicit AgendaTheme(App& a) : LookBase(a), F(agFile()) { startup(); }
    const wchar_t* name() const override { return L"Lotus Agenda"; }
    bool idle() const override { return mode == M_VIEW && pr.type == Prompt::NONE && menus.empty(); }
    void onActivate() override { adoptCurrentDocument(); }
    bool requestClose() override {
        menus.clear();
        pr = Prompt{};
        quitAgenda();
        return false;
    }

private:
    ag::File& F;
    enum Mode { M_VIEW, M_EDIT, M_NOTE, M_CATMGR, M_VIEWMGR, M_BOX, M_CHOICES, M_CAL, M_HELP, M_FILES };
    Mode mode = M_VIEW;
    std::vector<Menu> menus;

    // colours
    uint8_t cText = AT(LIGHTGRAY, BLACK), cBright = AT(WHITE, BLACK), cSect = AT(YELLOW, BLACK), cColHead = AT(LIGHTCYAN, BLACK),
            cBar = AT(BLACK, CYAN), cDim = AT(DARKGRAY, BLACK), cTop = AT(WHITE, BLACK), cKeyN = AT(WHITE, BLACK),
            cKeyL = AT(BLACK, CYAN), cBox = AT(WHITE, BLUE), cBoxSel = AT(BLACK, CYAN), cMark = AT(LIGHTGREEN, BLACK), cMsg = AT(WHITE, BLACK);
    int scheme() const { return A.opt("agenda.screen", 0); }  // 0 colour, 1 monochrome
    bool keyMap() const { return A.opt("agenda.keymap", 1) != 0; }
    void colors() {
        if (scheme() == 1) {
            cText = AT(LIGHTGRAY, BLACK);
            cBright = AT(WHITE, BLACK);
            cSect = AT(WHITE, BLACK);
            cColHead = AT(WHITE, BLACK);
            cBar = AT(BLACK, LIGHTGRAY);
            cDim = AT(DARKGRAY, BLACK);
            cTop = AT(WHITE, BLACK);
            cKeyN = AT(WHITE, BLACK);
            cKeyL = AT(BLACK, LIGHTGRAY);
            cBox = AT(LIGHTGRAY, BLACK);
            cBoxSel = AT(BLACK, LIGHTGRAY);
            cMark = AT(WHITE, BLACK);
            cMsg = AT(WHITE, BLACK);
        } else {
            cText = AT(LIGHTGRAY, BLACK);
            cBright = AT(WHITE, BLACK);
            cSect = AT(YELLOW, BLACK);
            cColHead = AT(LIGHTCYAN, BLACK);
            cBar = AT(BLACK, CYAN);
            cDim = AT(DARKGRAY, BLACK);
            cTop = AT(WHITE, BLACK);
            cKeyN = AT(WHITE, BLACK);
            cKeyL = AT(BLACK, CYAN);
            cBox = AT(WHITE, BLUE);
            cBoxSel = AT(BLACK, CYAN);
            cMark = AT(LIGHTGREEN, BLACK);
            cMsg = AT(WHITE, BLACK);
        }
    }

    // ============================================================ files
    void startup() {
        if (agLoaded()) return;
        agLoaded() = true;
        std::string last = ag::trimS(readSmall(lastFileRecord()));
        std::string err;
        if (!last.empty() && F.load(last, err)) return;
        std::wstring dir = appDir() + L"\\Agenda";
        CreateDirectoryW(dir.c_str(), nullptr);
        std::wstring p = dir + L"\\PERSONAL.AGX";
        if (F.load(wToUtf8(p), err)) {
            remember();
            return;
        }
        F.sample();
        F.path = wToUtf8(p);
        F.save(err);
        remember();
        say(U("Welcome to Agenda. Type an item and press Enter; F1 shows the keys."));
    }
    void remember() { writeAll(lastFileRecord(), F.path); }
    void autosave() {
        if (!F.dirty || F.path.empty()) return;
        std::string err;
        if (!F.save(err)) error(err.c_str());
    }
    bool openFile(const std::wstring& p) {
        autosave();
        std::string err;
        ag::File nf;
        if (!nf.load(wToUtf8(p), err)) {
            error(err.c_str());
            return false;
        }
        F = nf;
        remember();
        resetCursor();
        say(U("Retrieved ") + fromW(fileNameOf(p)));
        return true;
    }
    const void* lastDoc = nullptr;
    std::wstring lastDocPath;
    void adoptCurrentDocument() {
        if (A.eds.empty()) return;
        Editor& e = A.ed();
        if (e.doc.get() == lastDoc && e.doc->path == lastDocPath) return;
        lastDoc = e.doc.get();
        lastDocPath = e.doc->path;
        if (extOf(e.doc->path) != L".agx") return;
        if (wToUtf8(e.doc->path) != F.path) openFile(e.doc->path);
        if (!e.doc->dirty) {
            A.closeDoc(A.curEd);
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            lastDocPath = A.eds.empty() ? L"" : A.ed().doc->path;
        }
    }
    std::wstring fileDir() const {
        std::wstring p = utf8ToW(F.path);
        std::wstring d = dirOf(p);
        return d.empty() ? A.cwd() : d;
    }
    static std::wstring withExt(std::wstring p, const wchar_t* ext) {
        if (extOf(p).empty()) p += ext;
        return p;
    }

    // ============================================================ the view: rows and cursor
    struct VRow {
        int kind = 0;   // 0 section head, 1 item line, 2 blank
        int sec = 0, item = -1, line = 0;
    };
    struct Ent {
        int sec, item;  // item -1 = the section head
    };
    std::vector<VRow> rows;
    std::vector<Ent> ents;
    int curSec = 0, curItem = -1, curCol = 0, topRow = 0, lastIdx = 0;
    int itemW = 40;
    std::vector<int> colX;
    // editing
    enum EditTarget { ET_ITEM, ET_HEAD, ET_CELL, ET_COLHEAD };
    EditTarget et = ET_ITEM;
    std::u32string eb;
    int ec = 0;
    bool newItem = false;
    bool addMode = false;       // Ins on a column entry: add another category instead of replacing
    bool insertMode = true;

    ag::View& V() { return F.view(); }
    const ag::Column* curColumn() {
        if (curCol <= 0 || curCol > (int)V().cols.size()) return nullptr;
        return &V().cols[curCol - 1];
    }
    void resetCursor() {
        curSec = 0;
        curItem = -1;
        curCol = 0;
        topRow = 0;
        lastIdx = 0;
        mode = M_VIEW;
        menus.clear();
    }
    void layout() {
        const ag::View& v = V();
        int total = 0;
        for (const ag::Column& c : v.cols) total += c.width + 1;
        itemW = std::max(12, W - 2 - total - 1);
        colX.clear();
        int x = 2 + itemW + 1;
        for (const ag::Column& c : v.cols) {
            colX.push_back(x);
            x += c.width + 1;
        }
    }
    std::u32string itemText(int id) {
        if (mode == M_EDIT && et == ET_ITEM && id == curItem) return eb;
        return U8(F.items[id].text);
    }
    void build() {
        layout();
        rows.clear();
        ents.clear();
        const ag::View& v = V();
        if (curSec >= (int)v.sections.size()) curSec = (int)v.sections.size() - 1;
        if (curSec < 0) curSec = 0;
        bool first = true;
        for (int s = 0; s < (int)v.sections.size(); ++s) {
            std::vector<int> its = F.sectionItems(v, s);
            if (mode == M_EDIT && et == ET_ITEM && s == curSec && curItem >= 0 &&
                std::find(its.begin(), its.end(), curItem) == its.end())
                its.push_back(curItem);  // a new item not filed here yet
            if (v.hideEmpty && its.empty() && s != curSec) continue;
            if (!first) rows.push_back({2, s, -1, 0});
            first = false;
            rows.push_back({0, s, -1, 0});
            ents.push_back({s, -1});
            for (int id : its) {
                int prefix = v.numberItems ? 4 : 0;
                auto wr = wrap32(itemText(id), itemW - prefix);
                for (int l = 0; l < (int)wr.size(); ++l) rows.push_back({1, s, id, l});
                ents.push_back({s, id});
            }
        }
        // the cursor's entity still there?
        int idx = entIndex();
        if (idx < 0) {
            idx = std::clamp(lastIdx, 0, std::max(0, (int)ents.size() - 1));
            if (!ents.empty()) {
                curSec = ents[idx].sec;
                curItem = ents[idx].item;
            }
        }
        lastIdx = std::max(0, idx);
        if (curCol > (int)v.cols.size()) curCol = (int)v.cols.size();
    }
    int entIndex() const {
        for (int i = 0; i < (int)ents.size(); ++i)
            if (ents[i].sec == curSec && ents[i].item == curItem) return i;
        return -1;
    }
    void goEnt(int i) {
        if (ents.empty()) return;
        i = std::clamp(i, 0, (int)ents.size() - 1);
        curSec = ents[i].sec;
        curItem = ents[i].item;
        lastIdx = i;
    }
    int viewTop() const { return 3; }
    int viewRows() const { return std::max(1, H - viewTop() - (keyMap() ? 2 : 1)); }
    void scrollToCursor() {
        int first = -1, last = -1;
        for (int r = 0; r < (int)rows.size(); ++r)
            if (rows[r].sec == curSec && rows[r].item == curItem && rows[r].kind != 2) {
                if (first < 0) first = r;
                last = r;
            }
        if (first < 0) return;
        int h = viewRows();
        if (first < topRow) topRow = first;
        if (last >= topRow + h) topRow = last - h + 1;
        if (first < topRow) topRow = first;
        // show the section head with its first item when possible
        if (curItem >= 0 && first > 0 && rows[first - 1].kind == 0 && first - 1 >= topRow - 1 && first - 1 < topRow) topRow = first - 1;
        topRow = std::max(0, std::min(topRow, std::max(0, (int)rows.size() - 1)));
    }

    // ============================================================ drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        adoptCurrentDocument();
        colors();
        s.clear(cText);
        s.curOn = false;
        Mode base = mode == M_BOX ? boxReturn : mode;
        switch (base) {
            case M_NOTE: drawNote(s); return;
            case M_CATMGR: drawCatMgr(s); break;
            case M_HELP: drawHelp(s); return;
            default:
                build();
                scrollToCursor();
                drawView(s);
                break;
        }
        if (mode == M_VIEWMGR) drawViewMgr(s);
        if (mode == M_BOX) drawBox(s);
        if (mode == M_CHOICES) drawChoices(s);
        if (mode == M_CAL) drawCalendar(s);
        if (mode == M_FILES) drawFiles(s);
        drawTop(s);
        drawKeys(s);
    }

    std::u32string indicator() const {
        if (!menus.empty()) return U("MENU");
        switch (mode) {
            case M_EDIT: return U("EDIT");
            case M_CHOICES: return U("CHOICES");
            case M_CAL: return U("CALENDAR");
            case M_CATMGR: return U("CAT MGR");
            case M_VIEWMGR: return U("VW MGR");
            case M_BOX: return U("PROPS");
            case M_FILES: return U("FILES");
            default: return pr.type != Prompt::NONE ? U("PROMPT") : U("");
        }
    }
    std::u32string nowText() {
        ag::When w{F.today(), F.nowMin()};
        return U8(ag::fmtWhen({w.jd, -1}, 1) + "  " + ag::fmtTime(w.min));
    }
    void drawTop(Screen& s) {
        s.fill(0, 0, W, 2, U' ', cTop);
        std::u32string ind = indicator();
        if (!ind.empty()) s.text(W - (int)ind.size() - 1, 0, ind, cBar);
        int room = W - (int)ind.size() - 3;
        if (!menus.empty()) {
            drawMenu(s);
            return;
        }
        if (pr.type != Prompt::NONE) {
            drawPrompt(s, 0, 0, cTop, cBright, room);
            s.text(0, 1, mode == M_CATMGR ? U("Category Manager") : U("View: ") + U8(V().name), cText, W - 30);
            return;
        }
        std::u32string file = U8(F.path.empty() ? std::string("(untitled)") : F.path);
        s.text(0, 0, U("File: ") + file, cTop, room);
        if (mode == M_CATMGR) s.text(0, 1, U("Category Manager"), cTop, W - 30);
        else s.text(0, 1, U("View: ") + U8(V().name), cTop, W - 30);
        std::u32string t = nowText();
        s.text(W - (int)t.size() - 1, 1, t, cText);
    }

    void drawKeys(Screen& s) {
        int y = H - 1;
        int my = keyMap() ? H - 2 : H - 1;
        if (!msg.empty()) s.text(0, my, fitMsg(msg, W), cMsg, W);
        if (!keyMap()) return;
        s.fill(0, y, W, 1, U' ', cText);
        struct KD {
            const char* k;
            const char* l;
        };
        static const std::vector<KD> kEdit = {{"Enter", "Accept"}, {"Esc", "Cancel"}, {"F3", "Choices"}, {"Ins", "Ins/Ovr"}, {"Tab", "Complete"}};
        static const std::vector<KD> kCat = {{"1", "Help"}, {"2", "Edit"}, {"6", "Props"}, {"9", "Return"}, {"Ins", "Add"}, {"Alt-R", "Demote"}, {"Alt-L", "Promote"}, {"Alt-F4", "Discard"}};
        static const std::vector<KD> kVm = {{"Enter", "Select"}, {"Ins", "Add"}, {"2", "Rename"}, {"6", "Props"}, {"Alt-F4", "Discard"}, {"Esc", "Return"}};
        static const std::vector<KD> kBox = {{"Enter", "OK"}, {"Esc", "Cancel"}, {"Space", "Next choice"}, {"F2", "Edit"}, {"Up/Down", "Field"}};
        static const std::vector<KD> kCh = {{"Space", "Select"}, {"Enter", "OK"}, {"Esc", "Cancel"}};
        static const std::vector<KD> kCal = {{"Arrows", "Day/week"}, {"PgUp/PgDn", "Month"}, {"Enter", "OK"}, {"Del", "Clear"}, {"Esc", "Cancel"}};
        static const std::vector<KD> kView = {{"1", "Help"}, {"2", "Edit"}, {"3", "Choices"}, {"4", "Done"}, {"5", "Note"}, {"6", "Props"}, {"7", "Mark"}, {"8", "Vw Mgr"}, {"9", "Cat Mgr"}, {"10", "Menu"}};
        const std::vector<KD>& keys = mode == M_EDIT ? kEdit : mode == M_CATMGR ? kCat : mode == M_VIEWMGR ? kVm : mode == M_BOX ? kBox
                                    : mode == M_CHOICES ? kCh : mode == M_CAL ? kCal : kView;
        int x = 0;
        for (const KD& k : keys) {
            int need = (int)std::strlen(k.k) + (int)std::strlen(k.l) + 1;
            if (x + need > W) break;
            x += s.text(x, y, k.k, cKeyN);
            x += s.text(x, y, k.l, cKeyL);
            x += 1;
        }
    }

    void drawView(Screen& s) {
        const ag::View& v = V();
        int y0 = viewTop(), h = viewRows();
        bool editing = mode == M_EDIT;
        for (int r = 0; r < h; ++r) {
            int ri = topRow + r;
            if (ri >= (int)rows.size()) break;
            const VRow& row = rows[ri];
            int y = y0 + r;
            if (row.kind == 2) continue;
            bool curEnt = row.sec == curSec && row.item == curItem;
            if (row.kind == 0) {
                int head = v.sections[row.sec];
                std::u32string name = U8(F.cats[head].name);
                bool editHead = editing && curEnt && et == ET_HEAD;
                if (editHead) name = eb;
                int nw = std::min((int)name.size(), itemW + 1);
                s.text(0, y, name, cSect, itemW + 1);
                if (curEnt && curCol == 0 && !editing) s.fill(0, y, std::max(1, nw), 1, U' ', cBar), s.text(0, y, name, cBar, itemW + 1);
                if (editHead) placeCursor(s, 0, y, ec);
                if (v.showHeads || curEnt)
                    for (int c = 0; c < (int)v.cols.size(); ++c) {
                        if (colX[c] >= W) break;
                        int cw = std::min(v.cols[c].width, W - colX[c]);
                        std::u32string ch = U8(F.cats[v.cols[c].head].name);
                        bool editCH = editing && curEnt && et == ET_COLHEAD && curCol == c + 1;
                        if (editCH) ch = eb;
                        uint8_t at = (curEnt && curCol == c + 1 && !editing) ? cBar : cColHead;
                        if (at == cBar) s.fill(colX[c], y, cw, 1, U' ', cBar);
                        s.text(colX[c], y, ch, at, cw);
                        if (editCH) placeCursor(s, colX[c], y, ec);
                    }
                continue;
            }
            // an item line
            int id = row.item;
            const ag::Item& it = F.items[id];
            bool done = F.done(id);
            uint8_t at = done ? cDim : cText;
            if (row.line == 0) {
                if (it.marked) s.put(0, y, U'*', cMark);
                else if (done) s.put(0, y, 0x221A, cDim);
                if (!it.note.empty()) s.put(1, y, 0x266A, cBright);
            }
            int prefix = 0;
            if (v.numberItems) {
                prefix = 4;
                if (row.line == 0) {
                    int n = 0;
                    for (int k = 0; k < (int)ents.size(); ++k) {
                        if (ents[k].sec != row.sec || ents[k].item < 0) continue;
                        ++n;
                        if (ents[k].item == id) break;
                    }
                    std::u32string num = itou(n) + U(".");
                    while (num.size() < 4) num = U(" ") + num;
                    s.text(2, y, num, at, 4);
                }
            }
            std::u32string txt = itemText(id);
            auto wr = wrap32(txt, itemW - prefix);
            int l = std::min(row.line, (int)wr.size() - 1);
            std::u32string part = txt.substr(wr[l].first, wr[l].second);
            bool hi = curEnt && curCol == 0 && !editing;
            if (hi) s.fill(2 + prefix, y, itemW - prefix, 1, U' ', cBar);
            s.text(2 + prefix, y, part, hi ? cBar : at, itemW - prefix);
            if (editing && curEnt && et == ET_ITEM) {
                // the cursor on its line
                int cl = 0;
                for (int k = 0; k < (int)wr.size(); ++k)
                    if (ec >= wr[k].first && ec <= wr[k].first + wr[k].second) cl = k;
                if (cl == row.line) placeCursor(s, 2 + prefix, y, ec - wr[cl].first);
            }
            if (row.line != 0) continue;
            for (int c = 0; c < (int)v.cols.size(); ++c) {
                if (colX[c] >= W) break;
                int cw = std::min(v.cols[c].width, W - colX[c]);
                bool here = curEnt && curCol == c + 1;
                if (editing && here && et == ET_CELL) {
                    s.fill(colX[c], y, cw, 1, U' ', cText);
                    int sc = std::max(0, ec - cw + 1);
                    s.text(colX[c], y, eb.substr(std::min((size_t)sc, eb.size())), cBright, cw);
                    // the completion, dimmed
                    std::u32string comp = completionFor(v.cols[c].head);
                    if (!comp.empty() && (int)eb.size() - sc < cw) s.text(colX[c] + (int)eb.size() - sc, y, comp, cDim, cw - ((int)eb.size() - sc));
                    placeCursor(s, colX[c], y, ec - sc);
                    continue;
                }
                std::u32string ct = U8(F.cellText(id, v.cols[c]));
                if (here && !editing) s.fill(colX[c], y, cw, 1, U' ', cBar);
                s.text(colX[c], y, ct, here && !editing ? cBar : at, cw);
            }
        }
        if (rows.empty()) s.text(0, y0, "(no sections - Alt-D adds one)", cDim);
    }
    void placeCursor(Screen& s, int x, int y, int off) {
        s.curX = x + off;
        s.curY = y;
        s.curOn = true;
        s.curBlock = !insertMode;
    }

    // ============================================================ the menu (1-2-3 style)
    void drawMenu(Screen& s) {
        Menu& m = menus.back();
        int x = 0;
        for (int i = 0; i < (int)m.items.size(); ++i) {
            std::u32string n = U8(m.items[i].name);
            if (x + (int)n.size() >= W - 9) break;
            s.text(x, 0, n, i == m.sel ? cBar : cTop);
            x += (int)n.size() + 2;
        }
        if (!m.items.empty()) s.text(0, 1, U8(m.items[m.sel].desc), cText, W);
    }
    void openMenu(Menu m) {
        menus.push_back(std::move(m));
    }
    bool menuKey(const Key& k) {
        if (menus.empty()) return false;
        Menu& m = menus.back();
        int n = (int)m.items.size();
        eatChar = true;
        switch (k.vk) {
            case VK_ESCAPE: menus.pop_back(); return true;
            case VK_LEFT: m.sel = (m.sel + n - 1) % n; return true;
            case VK_RIGHT:
            case VK_SPACE: m.sel = (m.sel + 1) % n; return true;
            case VK_HOME: m.sel = 0; return true;
            case VK_END: m.sel = n - 1; return true;
            case VK_RETURN: pick(m.sel); return true;
            case FK(1): mode = M_HELP; helpTop = 0; menus.clear(); return true;
            default: eatChar = false; return true;
        }
    }
    bool menuChar(char32_t c) {
        if (menus.empty()) return false;
        Menu& m = menus.back();
        for (int i = 0; i < (int)m.items.size(); ++i)
            if (!m.items[i].name.empty() && upc((char32_t)(unsigned char)m.items[i].name[0]) == upc(c)) {
                m.sel = i;
                pick(i);
                return true;
            }
        A.beep();
        return true;
    }
    void pick(int i) {
        auto act = menus.back().items[i].act;
        size_t depth = menus.size();
        if (act) act();
        // an action that opened no deeper menu ends the menu
        if (menus.size() == depth) menus.clear();
    }
    void menuClick(int x, int y) {
        if (menus.empty() || y != 0) return;
        Menu& m = menus.back();
        int cx = 0;
        for (int i = 0; i < (int)m.items.size(); ++i) {
            int w = (int)U8(m.items[i].name).size();
            if (x >= cx && x < cx + w) {
                m.sel = i;
                pick(i);
                return;
            }
            cx += w + 2;
        }
    }
    // the menus
    Menu mainMenu() {
        Menu m;
        m.items = {
            {"View", "Add  Properties  Remove  Section  Column  Manager", [this] { openMenu(viewMenu()); }},
            {"Item", "Properties  Done  Mark  Discard  Undisc  Move  Note", [this] { openMenu(itemMenu()); }},
            {"Category", "Add  Properties  Discard  Manager", [this] { openMenu(categoryMenu()); }},
            {"Print", "Print the current view", [this] { openMenu(printMenu()); }},
            {"File", "Retrieve  Save  New  Transfer", [this] { openMenu(fileMenu()); }},
            {"Utilities", "Find  Customize", [this] { openMenu(utilMenu()); }},
            {"Quit", "End the Agenda session (the file is saved)", [this] { quitAgenda(); }},
        };
        return m;
    }
    Menu viewMenu() {
        Menu m;
        m.items = {
            {"Add", "Create a new view", [this] { addViewPrompt(); }},
            {"Properties", "Change the settings of the current view", [this] { viewProps(F.curView); }},
            {"Remove", "Discard the current view", [this] { discardView(F.curView); }},
            {"Section", "Add  Remove  Properties", [this] { openMenu(sectionMenu()); }},
            {"Column", "Add  Remove  Width  Properties", [this] { openMenu(columnMenu()); }},
            {"Manager", "Show the list of views", [this] { openViewMgr(); }},
        };
        return m;
    }
    Menu sectionMenu() {
        Menu m;
        m.items = {
            {"Add", "Add a section below the current one", [this] { addSection(true); }},
            {"Remove", "Remove the current section from the view", [this] { removeSection(); }},
            {"Properties", "Properties of the section's category", [this] { catProps(V().sections[curSec]); }},
        };
        return m;
    }
    Menu columnMenu() {
        Menu m;
        m.items = {
            {"Add", "Add a column to the right of the current one", [this] { addColumn(true); }},
            {"Remove", "Remove the current column", [this] {
                 if (!curColumn()) { error("Move the cursor to a column first"); return; }
                 removeColumn();
             }},
            {"Width", "Set the width of the current column", [this] {
                 if (!curColumn()) { error("Move the cursor to a column first"); return; }
                 int c = curCol - 1;
                 ask(U("Column width (3-60): "), itou(V().cols[c].width), [this, c](const std::u32string& t) {
                     int w = std::atoi(S8(t).c_str());
                     if (w < 3 || w > 60) { error("Width must be 3 to 60"); return; }
                     V().cols[c].width = w;
                     F.dirty = true;
                     autosave();
                 });
             }},
            {"Properties", "Properties of the current column", [this] {
                 if (!curColumn()) { error("Move the cursor to a column first"); return; }
                 columnProps(curCol - 1);
             }},
        };
        return m;
    }
    Menu itemMenu() {
        Menu m;
        m.items = {
            {"Properties", "Text, dates, note and assignments of the current item", [this] { if (curItem >= 0) itemProps(curItem); }},
            {"Done", "Mark the item (or the marked items) done", [this] { doDone(); }},
            {"Mark", "Current  All  Clear", [this] {
                 Menu k;
                 k.items = {{"Current", "Mark or unmark the current item", [this] { toggleMark(); }},
                            {"All", "Mark every item in the view", [this] { markAll(true); }},
                            {"Clear", "Unmark every item", [this] { markAll(false); }}};
                 openMenu(k);
             }},
            {"Discard", "Discard the item (or the marked items) from the file", [this] { discardItems(); }},
            {"Undisc", "Bring back the item discarded last", [this] {
                 int id = F.undiscard();
                 if (id < 0) error("Nothing to undiscard");
                 else say(U("Undiscarded: ") + U8(F.items[id].text));
                 autosave();
             }},
            {"Move", "Move the item to another section", [this] { moveItems(); }},
            {"Note", "Write or read the item's note", [this] { if (curItem >= 0) openNote(curItem); }},
        };
        return m;
    }
    Menu categoryMenu() {
        Menu m;
        m.items = {
            {"Add", "Create a category under MAIN (the category manager places it anywhere)", [this] {
                 ask(U("New category: "), U(""), [this](const std::u32string& t) {
                     std::string n = ag::trimS(S8(t));
                     if (n.empty()) return;
                     if (F.find(n) >= 0) { error("There is already a category with that name"); return; }
                     F.addCategory(n, F.MAIN);
                     autosave();
                     say(U("Category ") + t + U(" created"));
                 });
             }},
            {"Properties", "Properties of the category at the cursor", [this] {
                 int c = curCategory();
                 if (c >= 0) catProps(c);
             }},
            {"Discard", "Discard the category at the cursor (and its children)", [this] {
                 int c = curCategory();
                 if (c >= 0) discardCat(c);
             }},
            {"Manager", "The category hierarchy", [this] { openCatMgr(); }},
        };
        return m;
    }
    Menu printMenu() {
        Menu m;
        auto go = [this](int dest) {
            return [this, dest] {
                askKey(U("Include notes? (Y/N) "), [this, dest](char32_t c) {
                    if (c != U'Y' && c != U'N') return;
                    printView(dest, c == U'Y');
                });
            };
        };
        m.items = {
            {"Printer", "Print the current view on the Windows printer", go(0)},
            {"Document", "Put the view into a new RetroWrite document (for the word processors)", go(1)},
            {"File", "Write the view to a text file", go(2)},
        };
        return m;
    }
    Menu fileMenu() {
        Menu m;
        m.items = {
            {"Retrieve", "Open another Agenda file", [this] { retrievePrompt(); }},
            {"Save", "Save the file now (Agenda also saves after every change)", [this] {
                 F.dirty = true;
                 autosave();
                 say(U("Saved ") + U8(F.path));
             }},
            {"As", "Save the file under another name", [this] {
                 ask(U("Save file as: "), fromW(utf8ToW(F.path)), [this](const std::u32string& t) {
                     std::wstring p = withExt(A.fullPath(toW(t)), L".agx");
                     std::string err;
                     if (!F.saveAs(wToUtf8(p), err)) { error(err.c_str()); return; }
                     remember();
                     say(U("Saved as ") + fromW(p));
                 });
             }},
            {"New", "Start a new, empty file", [this] {
                 ask(U("New file name: "), fromW(fileDir() + L"\\"), [this](const std::u32string& t) {
                     std::wstring p = withExt(A.fullPath(toW(t)), L".agx");
                     if (fileExists(p)) { error("That file exists: use File Retrieve"); return; }
                     autosave();
                     F.clear();
                     F.path = wToUtf8(p);
                     std::string err;
                     if (!F.save(err)) error(err.c_str());
                     remember();
                     resetCursor();
                 });
             }},
            {"Transfer", "Export  Import", [this] { openMenu(transferMenu()); }},
        };
        return m;
    }
    Menu transferMenu() {
        Menu m;
        std::wstring base = fileDir() + L"\\" + fileNameOf(utf8ToW(F.path));
        size_t dot = base.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > base.find_last_of(L'\\')) base.resize(dot);
        m.items = {
            {"Export", "Text (the current view)  CSV (every item, for spreadsheets)", [this, base] {
                 Menu e;
                 e.items = {
                     {"Text", "The current view as a text file", [this, base] {
                          ask(U("Export to: "), fromW(base + L".TXT"), [this](const std::u32string& t) {
                              std::wstring p = A.fullPath(toW(t));
                              std::string o = F.exportText(true), crlf;
                              for (char c : o) {
                                  if (c == '\n') crlf += '\r';
                                  crlf += c;
                              }
                              if (writeAll(p, crlf)) say(U("Exported to ") + fromW(p));
                              else error("Cannot write the file");
                          });
                      }},
                     {"CSV", "Every item with its dates and categories, for 1-2-3 or Excel", [this, base] {
                          ask(U("Export to: "), fromW(base + L".CSV"), [this](const std::u32string& t) {
                              std::wstring p = A.fullPath(toW(t));
                              if (writeAll(p, F.exportCSV())) say(U("Exported to ") + fromW(p));
                              else error("Cannot write the file");
                          });
                      }},
                 };
                 openMenu(e);
             }},
            {"Import", "Read a text file: each line becomes an item in the current section", [this] {
                 ask(U("Import from: "), fromW(fileDir() + L"\\"), [this](const std::u32string& t) {
                     std::wstring p = A.fullPath(toW(t));
                     std::string data;
                     if (!readAll(p, data)) { error("Cannot read the file"); return; }
                     if (data.size() >= 3 && (unsigned char)data[0] == 0xEF) data = data.substr(3);
                     int head = V().sections.empty() ? F.MAIN : V().sections[curSec];
                     int n = F.importText(data, head);
                     autosave();
                     say(itou(n) + U(" items imported"));
                 });
             }},
        };
        return m;
    }
    Menu utilMenu() {
        Menu m;
        m.items = {
            {"Find", "Find items containing text", [this] { findPrompt(); }},
            {"Customize", "Screen colours and the key map", [this] {
                 Menu c;
                 c.items = {
                     {"Colour", "Colour screen", [this] { A.setOpt("agenda.screen", 0); }},
                     {"Monochrome", "Black and white screen", [this] { A.setOpt("agenda.screen", 1); }},
                     {"Keymap", "Show or hide the function-key map (Alt-K)", [this] { A.setOpt("agenda.keymap", keyMap() ? 0 : 1); }},
                 };
                 openMenu(c);
             }},
        };
        return m;
    }

    // ============================================================ keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (promptKey(k)) return;
        msg.clear();
        if (menuKey(k)) return;
        switch (mode) {
            case M_VIEW: viewKey(k); break;
            case M_EDIT: editKey(k); break;
            case M_NOTE: noteKey(k); break;
            case M_CATMGR: catMgrKey(k); break;
            case M_VIEWMGR: viewMgrKey(k); break;
            case M_BOX: boxKey(k); break;
            case M_CHOICES: choicesKey(k); break;
            case M_CAL: calKey(k); break;
            case M_HELP: helpKey(k); break;
            case M_FILES: filesKey(k); break;
        }
        autosave();
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (menuChar(c)) return;
        switch (mode) {
            case M_VIEW: viewChar(c); break;
            case M_EDIT: editChar(c); break;
            case M_NOTE: noteChar(c); break;
            case M_BOX: boxChar(c); break;
            case M_CATMGR: catMgrChar(c); break;
            case M_FILES: filesChar(c); break;
            default: break;
        }
        autosave();
    }
    void onWheel(int lines) override {
        if (mode == M_VIEW && menus.empty()) {
            build();
            goEnt(entIndex() + (lines > 0 ? -3 : 3));
        } else if (mode == M_CATMGR) {
            cmSel = std::clamp(cmSel + (lines > 0 ? -3 : 3), 0, (int)cmList.size() - 1);
        } else if (mode == M_HELP) {
            helpTop = std::max(0, helpTop + (lines > 0 ? -3 : 3));
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (!menus.empty()) {
            menuClick(x, y);
            return;
        }
        if (pr.type != Prompt::NONE) return;
        if (mode == M_CATMGR) {
            int i = cmTop + (y - 3);
            if (y >= 3 && i >= 0 && i < (int)cmList.size()) {
                cmSel = i;
                if (ev == ME_DBL) catProps(cmList[cmSel]);
            }
            return;
        }
        if (mode == M_VIEWMGR) {
            int i = y - vmY;
            if (i >= 0 && i < (int)F.views.size()) {
                vmSel = i;
                if (ev == ME_DBL) selectView(i);
            }
            return;
        }
        if (mode != M_VIEW) return;
        if (y == 0 && ev == ME_DOWN) {
            openMenu(mainMenu());
            return;
        }
        int ri = topRow + (y - viewTop());
        if (y < viewTop() || ri < 0 || ri >= (int)rows.size() || rows[ri].kind == 2) return;
        curSec = rows[ri].sec;
        curItem = rows[ri].item;
        curCol = 0;
        for (int c = 0; c < (int)colX.size(); ++c)
            if (x >= colX[c] && x < colX[c] + V().cols[c].width) curCol = c + 1;
        if (ev == ME_DBL) startEdit();
    }

    // ---------------------------------------------------------------- the view
    void viewKey(const Key& k) {
        build();
        int idx = entIndex();
        int ncols = (int)V().cols.size();
        if (k.alt) {
            eatChar = true;
            switch (k.vk) {
                case FK(4): discardItems(); return;
                case FK(10): moveItems(); return;
                case 'U': addSection(false); return;
                case 'D': addSection(true); return;
                case 'L': addColumn(false); return;
                case 'R': addColumn(true); return;
                case 'I': newItemAt(true); return;
                case 'K': A.setOpt("agenda.keymap", keyMap() ? 0 : 1); return;
                case FK(7): markAll(false); return;
                default: eatChar = false; return;
            }
        }
        if (k.ctrl) {
            switch (k.vk) {
                case 'F': eatChar = true; findPrompt(); return;
                case VK_PRIOR:
                case VK_NEXT: {
                    int s = curSec + (k.vk == VK_NEXT ? 1 : -1);
                    for (int i = 0; i < (int)ents.size(); ++i)
                        if (ents[i].sec == s && ents[i].item < 0) goEnt(i);
                    return;
                }
                case VK_HOME: goEnt(0); return;
                case VK_END: goEnt((int)ents.size() - 1); return;
                default: break;
            }
        }
        switch (k.vk) {
            case VK_UP: goEnt(idx - 1); break;
            case VK_DOWN: goEnt(idx + 1); break;
            case VK_LEFT: if (curCol > 0) --curCol; break;
            case VK_RIGHT: if (curCol < ncols) ++curCol; break;
            case VK_TAB: curCol = k.shift ? std::max(0, curCol - 1) : std::min(ncols, curCol + 1); eatChar = true; break;
            case VK_HOME: if (curCol > 0) curCol = 0; else goEnt(0); break;
            case VK_END: if (curCol < ncols && ncols) curCol = ncols; else goEnt((int)ents.size() - 1); break;
            case VK_PRIOR: goEnt(idx - std::max(1, viewRows() - 2)); break;
            case VK_NEXT: goEnt(idx + std::max(1, viewRows() - 2)); break;
            case VK_RETURN:
                eatChar = true;
                if (curCol > 0 && curItem >= 0) startEdit();
                else newItemAt(true);
                break;
            case VK_INSERT:
                if (curCol > 0 && curItem >= 0 && curColumn() && F.cats[curColumn()->head].type <= ag::CT_UNINDEXED) {
                    addMode = true;
                    beginCellEdit(U(""));
                } else {
                    newItemAt(false);
                }
                break;
            case VK_DELETE: deleteKey(); break;
            case VK_ESCAPE: eatChar = true; break;
            case FK(1): mode = M_HELP; helpTop = 0; break;
            case FK(2): startEdit(); break;
            case FK(3): choices(); break;
            case FK(4): doDone(); break;
            case FK(5): if (curItem >= 0) openNote(curItem); break;
            case FK(6): props(); break;
            case FK(7): toggleMark(); break;
            case FK(8): openViewMgr(); break;
            case FK(9): openCatMgr(); break;
            case FK(10): eatChar = true; openMenu(mainMenu()); break;
            default: break;
        }
    }
    void viewChar(char32_t c) {
        if (c < 32) return;
        build();
        if (curCol > 0) {
            if (curItem < 0) {  // typing on a column head renames the head category of the column
                beginColHeadEdit(std::u32string(1, c));
                return;
            }
            addMode = false;
            beginCellEdit(std::u32string(1, c));
            return;
        }
        newItemAt(true);
        eb = std::u32string(1, c);
        ec = 1;
    }

    int curCategory() {
        if (mode == M_CATMGR) return cmList.empty() ? -1 : cmList[cmSel];
        if (const ag::Column* c = curColumn()) return c->head;
        if (V().sections.empty()) return -1;
        return V().sections[curSec];
    }
    std::vector<int> targets() {
        std::vector<int> r;
        for (const ag::Item& it : F.items)
            if (!it.discarded && it.marked) r.push_back(it.id);
        if (r.empty() && curItem >= 0) r.push_back(curItem);
        return r;
    }

    // ---------------------------------------------------------------- items
    void newItemAt(bool below) {
        if (V().sections.empty()) {
            error("The view has no sections");
            return;
        }
        int head = V().sections[curSec];
        int after = curItem;
        std::vector<int> its = F.sectionItems(V(), curSec);
        int id = F.addItem("", -1);
        F.items[id].dates.erase(F.WHEN);
        if (head != F.MAIN) {
            if (F.cats[head].type == ag::CT_DATE) F.items[id].dates[head] = {F.today(), -1};
            else if (F.cats[head].type != ag::CT_NUMERIC) F.assign(id, head);
        }
        // place it in entry order next to the cursor's item
        int newOrder = -1;
        if (after >= 0 && below) newOrder = F.items[after].order + 1;
        else if (after >= 0) newOrder = F.items[after].order;
        else if (!its.empty()) newOrder = F.items[its.front()].order;
        if (newOrder >= 0) {
            for (ag::Item& it : F.items)
                if (it.id != id && it.order >= newOrder) ++it.order;
            F.items[id].order = newOrder;
        }
        curItem = id;
        curCol = 0;
        newItem = true;
        et = ET_ITEM;
        eb.clear();
        ec = 0;
        mode = M_EDIT;
    }
    void startEdit() {
        build();
        if (curItem < 0) {
            if (curCol > 0) beginColHeadEdit(U8(F.cats[V().cols[curCol - 1].head].name));
            else if (!V().sections.empty()) {
                int head = V().sections[curSec];
                if (F.builtIn(head)) {
                    error("MAIN, Entry, When and Done cannot be renamed");
                    return;
                }
                et = ET_HEAD;
                eb = U8(F.cats[head].name);
                ec = (int)eb.size();
                mode = M_EDIT;
            }
            return;
        }
        if (curCol > 0) {
            addMode = false;
            const ag::Column& c = V().cols[curCol - 1];
            std::string cur = F.cellText(curItem, c);
            if (F.cats[c.head].type <= ag::CT_UNINDEXED && cur.find(',') != std::string::npos) cur.clear();
            beginCellEdit(U8(cur));
            return;
        }
        et = ET_ITEM;
        newItem = false;
        eb = U8(F.items[curItem].text);
        ec = (int)eb.size();
        mode = M_EDIT;
    }
    void beginCellEdit(const std::u32string& start) {
        et = ET_CELL;
        eb = start;
        ec = (int)eb.size();
        mode = M_EDIT;
    }
    void beginColHeadEdit(const std::u32string& start) {
        et = ET_COLHEAD;
        eb = start;
        ec = (int)eb.size();
        mode = M_EDIT;
    }
    std::u32string completionFor(int head) {
        if (F.cats[head].type > ag::CT_UNINDEXED || eb.empty()) return U("");
        std::vector<int> c = F.completions(S8(eb), head);
        if (c.empty()) return U("");
        std::u32string n = U8(F.cats[c[0]].name);
        std::u32string lower = U8(ag::lowerS(S8(n))), typed = U8(ag::lowerS(S8(eb)));
        if (lower.compare(0, typed.size(), typed) != 0) return U("");
        return n.substr(eb.size());
    }
    void editKey(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; cancelEdit(); return;
            case VK_RETURN: eatChar = true; commitEdit(); return;
            case VK_LEFT: if (ec > 0) --ec; return;
            case VK_RIGHT: if (ec < (int)eb.size()) ++ec; return;
            case VK_HOME: ec = 0; return;
            case VK_END: ec = (int)eb.size(); return;
            case VK_BACK: eatChar = true; if (ec > 0) eb.erase(--ec, 1); return;
            case VK_DELETE: if (ec < (int)eb.size()) eb.erase(ec, 1); return;
            case VK_INSERT: insertMode = !insertMode; return;
            case VK_UP:
            case VK_DOWN:
                if (et == ET_ITEM) {  // a line up / down inside the item
                    auto wr = wrap32(eb, itemW - (V().numberItems ? 4 : 0));
                    int cl = 0;
                    for (int i = 0; i < (int)wr.size(); ++i)
                        if (ec >= wr[i].first && ec <= wr[i].first + wr[i].second) cl = i;
                    int nl = cl + (k.vk == VK_UP ? -1 : 1);
                    if (nl >= 0 && nl < (int)wr.size()) ec = std::min(wr[nl].first + (ec - wr[cl].first), wr[nl].first + wr[nl].second);
                    else {
                        commitEdit();
                        if (mode == M_VIEW) {
                            build();
                            goEnt(entIndex() + (k.vk == VK_UP ? -1 : 1));
                        }
                    }
                }
                return;
            case VK_TAB:
                eatChar = true;
                if (et == ET_CELL) {
                    std::u32string comp = completionFor(V().cols[curCol - 1].head);
                    eb += comp;
                    ec = (int)eb.size();
                }
                return;
            case FK(3):
                if (et == ET_CELL) choices();
                return;
            default:
                if (k.ctrl && k.vk == VK_LEFT) {
                    while (ec > 0 && eb[ec - 1] == U' ') --ec;
                    while (ec > 0 && eb[ec - 1] != U' ') --ec;
                } else if (k.ctrl && k.vk == VK_RIGHT) {
                    while (ec < (int)eb.size() && eb[ec] != U' ') ++ec;
                    while (ec < (int)eb.size() && eb[ec] == U' ') ++ec;
                } else if ((k.ctrl && k.vk == 'V') || (k.shift && k.vk == VK_INSERT)) {
                    std::u32string t = A.clipboardText();
                    for (auto& ch : t)
                        if (ch == U'\r' || ch == U'\n' || ch == U'\t') ch = U' ';
                    eb.insert(ec, t);
                    ec += (int)t.size();
                    eatChar = true;
                }
                return;
        }
    }
    void editChar(char32_t c) {
        if (c < 32) return;
        int limit = et == ET_ITEM ? 350 : 80;
        if (!insertMode && ec < (int)eb.size()) eb[ec++] = c;
        else if ((int)eb.size() < limit) eb.insert(eb.begin() + ec++, c);
        else A.beep();
    }
    void cancelEdit() {
        if (et == ET_ITEM && newItem) {
            F.items[curItem].discarded = true;  // never there
            F.dirty = true;
            curItem = -1;
            build();
            goEnt(lastIdx);
        }
        newItem = false;
        mode = M_VIEW;
    }
    void commitEdit() {
        std::string t = ag::trimS(S8(eb));
        switch (et) {
            case ET_ITEM: {
                if (t.empty()) {
                    if (newItem) cancelEdit();
                    else {
                        mode = M_VIEW;
                        error("An item needs text (Alt-F4 discards it)");
                    }
                    return;
                }
                int id = curItem;
                std::set<int> before = F.items[id].cats;
                ag::When wBefore = F.items[id].dates.count(F.WHEN) ? F.items[id].dates[F.WHEN] : ag::When{};
                if (newItem) {
                    F.items[id].text = t;
                    F.autoAssign(id);
                    F.textDate(id, "");
                } else {
                    F.setText(id, t);
                }
                // tell what Agenda filed it under
                std::u32string got;
                for (int c : F.items[id].cats)
                    if (!before.count(c) && c != V().sections[curSec]) got += (got.empty() ? U("") : U(", ")) + U8(F.cats[c].name);
                ag::When wNow = F.items[id].dates.count(F.WHEN) ? F.items[id].dates[F.WHEN] : ag::When{};
                if (!wNow.empty() && !(wNow == wBefore)) got += (got.empty() ? U("") : U(", ")) + U("When ") + U8(ag::fmtWhen(wNow));
                if (!got.empty()) msg = U("Assigned: ") + got;
                bool wasNew = newItem;
                newItem = false;
                mode = M_VIEW;
                build();
                if (entIndex() < 0) {  // filed somewhere this section does not show
                    say(U("The item is not in this section any more") + (got.empty() ? U("") : U(" (") + got + U(")")));
                }
                (void)wasNew;
                return;
            }
            case ET_HEAD: {
                int head = V().sections[curSec];
                mode = M_VIEW;
                if (t.empty()) return;
                int other = F.find(t);
                if (other >= 0 && other != head) {
                    // typing another category's name makes it the section head
                    V().sections[curSec] = other;
                    F.dirty = true;
                    return;
                }
                F.cats[head].name = t;
                F.dirty = true;
                return;
            }
            case ET_COLHEAD: {
                mode = M_VIEW;
                if (t.empty() || curCol <= 0) return;
                int c = F.find(t);
                if (c < 0) {
                    std::string name = t;
                    askYN(U("Create category ") + U8(name) + U("? (Y/N) "), [this, name](bool y) {
                        if (!y || curCol <= 0) return;
                        V().cols[curCol - 1].head = F.addCategory(name, F.MAIN);
                        F.dirty = true;
                        autosave();
                    });
                    return;
                }
                V().cols[curCol - 1].head = c;
                F.dirty = true;
                return;
            }
            case ET_CELL: {
                mode = M_VIEW;
                const ag::Column col = V().cols[curCol - 1];
                int id = curItem;
                const ag::Category& h = F.cats[col.head];
                if (h.type == ag::CT_DATE || h.type == ag::CT_NUMERIC) {
                    std::string err;
                    if (!F.setCell(id, col, t, err)) error(err.c_str());
                    return;
                }
                if (t.empty()) {
                    if (!addMode)
                        for (int c : F.assignedUnder(id, col.head)) F.unassign(id, c);
                    return;
                }
                int c = F.findUnder(t, col.head);
                if (c < 0) {
                    std::vector<int> comp = F.completions(t, col.head);
                    if (comp.size() == 1) c = comp[0];
                }
                if (c < 0) {
                    std::string name = t;
                    bool add = addMode;
                    askYN(U("Create new category ") + U8(name) + U(" under ") + U8(h.name) + U("? (Y/N) "), [this, name, col, id, add](bool y) {
                        if (!y) return;
                        int nc = F.addCategory(name, col.head);
                        if (!add)
                            for (int o : F.assignedUnder(id, col.head)) F.unassign(id, o);
                        F.assign(id, nc);
                        autosave();
                    });
                    return;
                }
                if (!addMode)
                    for (int o : F.assignedUnder(id, col.head))
                        if (o != c) F.unassign(id, o);
                F.assign(id, c);
                return;
            }
        }
    }

    void deleteKey() {
        build();
        const ag::View& v = V();
        if (v.sections.empty()) return;
        int head = v.sections[curSec];
        if (curItem < 0) {
            if (curCol > 0) {
                removeColumn();
                return;
            }
            removeSection();
            return;
        }
        if (const ag::Column* c = curColumn()) {
            ag::Column col = *c;
            int id = curItem;
            if (F.cats[col.head].type == ag::CT_DATE || F.cats[col.head].type == ag::CT_NUMERIC) F.unassign(id, col.head);
            else
                for (int x : F.assignedUnder(id, col.head)) F.unassign(id, x);
            return;
        }
        if (head == F.MAIN) {
            error("Every item is in MAIN: Alt-F4 discards the item");
            return;
        }
        std::vector<int> ts = targets();
        askYN(U("Remove ") + (ts.size() > 1 ? itou((long long)ts.size()) + U(" items") : U("the item")) + U(" from ") + U8(F.cats[head].name) +
                  U("? (Y/N) "),
              [this, ts, head](bool y) {
                  if (!y) return;
                  for (int id : ts) {
                      F.unassign(id, head);
                      F.items[id].marked = false;
                  }
                  autosave();
              });
    }
    void doDone() {
        std::vector<int> ts = targets();
        if (ts.empty()) return;
        bool allDone = true;
        for (int id : ts)
            if (!F.done(id)) allDone = false;
        for (int id : ts) {
            F.setDone(id, !allDone);
            F.items[id].marked = false;
        }
        say(allDone ? U("Not done") : U("Done ") + U8(ag::fmtWhen({F.today(), F.nowMin()})));
    }
    void toggleMark() {
        if (curItem < 0) return;
        F.items[curItem].marked = !F.items[curItem].marked;
        build();
        goEnt(entIndex() + 1);
    }
    void markAll(bool on) {
        if (on) {
            for (int s = 0; s < (int)V().sections.size(); ++s)
                for (int id : F.sectionItems(V(), s)) F.items[id].marked = true;
        } else {
            for (ag::Item& it : F.items) it.marked = false;
        }
    }
    void discardItems() {
        std::vector<int> ts = targets();
        if (ts.empty()) return;
        askYN(U("Discard ") + (ts.size() > 1 ? itou((long long)ts.size()) + U(" items") : U("item")) + U("? (Y/N) "), [this, ts](bool y) {
            if (!y) return;
            for (int id : ts) F.discardItem(id);
            autosave();
            say(U("Discarded (Item Undisc brings it back)"));
        });
    }
    void moveItems() {
        std::vector<int> ts = targets();
        if (ts.empty() || V().sections.size() < 2) {
            error(ts.empty() ? "No item to move" : "The view has only one section");
            return;
        }
        int from = V().sections[curSec];
        std::vector<int> opts;
        for (int s : V().sections)
            if (s != from) opts.push_back(s);
        openChoices(U("Move to section"), opts, {}, false, [this, ts, from](const std::set<int>& sel, int cursor) {
            int to = cursor;
            if (!sel.empty()) to = *sel.begin();
            if (to < 0) return;
            for (int id : ts) {
                if (from != F.MAIN) F.unassign(id, from);
                if (F.cats[to].type == ag::CT_DATE) F.items[id].dates[to] = {F.today(), -1};
                else F.assign(id, to);
                F.items[id].marked = false;
            }
            for (int s = 0; s < (int)V().sections.size(); ++s)
                if (V().sections[s] == to) curSec = s;
            autosave();
        });
    }

    // ---------------------------------------------------------------- sections and columns
    void addSection(bool below) {
        ask(U("Section head: "), U(""), [this, below](const std::u32string& t) {
            std::string n = ag::trimS(S8(t));
            if (n.empty()) return;
            auto put = [this, below](int c) {
                auto& s = V().sections;
                int at = s.empty() ? 0 : curSec + (below ? 1 : 0);
                s.insert(s.begin() + std::min(at, (int)s.size()), c);
                curSec = std::min(at, (int)s.size() - 1);
                curItem = -1;
                curCol = 0;
                F.dirty = true;
                autosave();
            };
            int c = F.find(n);
            if (c >= 0) {
                put(c);
                return;
            }
            askYN(U("Create category ") + t + U("? (Y/N) "), [this, n, put](bool y) {
                if (y) put(F.addCategory(n, F.MAIN));
            });
        });
    }
    void removeSection() {
        if (V().sections.size() <= 1) {
            error("A view needs at least one section");
            return;
        }
        askYN(U("Remove section ") + U8(F.cats[V().sections[curSec]].name) + U(" from the view? (Y/N) "), [this](bool y) {
            if (!y) return;
            V().sections.erase(V().sections.begin() + curSec);
            curSec = std::max(0, curSec - 1);
            curItem = -1;
            F.dirty = true;
            autosave();
        });
    }
    void addColumn(bool right) {
        ask(U("Column head: "), U(""), [this, right](const std::u32string& t) {
            std::string n = ag::trimS(S8(t));
            if (n.empty()) return;
            auto put = [this, right](int c) {
                auto& cols = V().cols;
                int at = curCol == 0 ? (right ? 0 : 0) : curCol - 1 + (right ? 1 : 0);
                at = std::clamp(at, 0, (int)cols.size());
                int w = F.cats[c].type == ag::CT_DATE ? 16 : F.cats[c].type == ag::CT_NUMERIC ? 9 : 12;
                cols.insert(cols.begin() + at, ag::Column{c, w});
                curCol = at + 1;
                F.dirty = true;
                autosave();
            };
            int c = F.find(n);
            if (c >= 0) {
                put(c);
                return;
            }
            askKey(U("Create category ") + t + U(": S Standard, D Date, N Numeric? "), [this, n, put](char32_t k) {
                int type = k == U'D' ? ag::CT_DATE : k == U'N' ? ag::CT_NUMERIC : k == U'S' ? ag::CT_STANDARD : -1;
                if (type < 0) return;
                put(F.addCategory(n, F.MAIN, type));
            });
        });
    }
    void removeColumn() {
        if (!curColumn()) return;
        askYN(U("Remove column ") + U8(F.cats[curColumn()->head].name) + U(" from the view? (Y/N) "), [this](bool y) {
            if (!y || !curColumn()) return;
            V().cols.erase(V().cols.begin() + (curCol - 1));
            curCol = std::min(curCol, (int)V().cols.size());
            F.dirty = true;
            autosave();
        });
    }

    // ---------------------------------------------------------------- find
    std::u32string lastFind;
    void findPrompt() {
        ask(U("Find: "), lastFind, [this](const std::u32string& t) {
            if (t.empty()) return;
            lastFind = t;
            build();
            std::string needle = ag::lowerS(S8(t));
            int n = (int)ents.size(), start = entIndex();
            for (int k = 1; k <= n; ++k) {
                int i = (start + k) % n;
                if (ents[i].item < 0) continue;
                const ag::Item& it = F.items[ents[i].item];
                if (ag::lowerS(it.text).find(needle) != std::string::npos || ag::lowerS(it.note).find(needle) != std::string::npos) {
                    goEnt(i);
                    curCol = 0;
                    return;
                }
            }
            error("Not found in this view");
        });
    }

    // ---------------------------------------------------------------- printing
    void printView(int dest, bool notes) {
        std::string t = F.exportText(notes);
        if (dest == 2) {
            std::wstring base = fileDir() + L"\\" + fileNameOf(utf8ToW(F.path));
            size_t dot = base.find_last_of(L'.');
            if (dot != std::wstring::npos) base.resize(dot);
            ask(U("Print to file: "), fromW(base + L".PRN"), [this, t](const std::u32string& f) {
                std::string crlf;
                for (char c : t) {
                    if (c == '\n') crlf += '\r';
                    crlf += c;
                }
                if (writeAll(A.fullPath(toW(f)), crlf)) say(U("Printed to ") + f);
                else error("Cannot write the file");
            });
            return;
        }
        int keep = A.curEd;
        Editor* e = A.newDoc();
        e->insertText(U8(t));
        e->docHome(false);
        if (dest == 0) {
            e->doc->dirty = false;
            std::wstring err;
            if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
            A.closeDoc(A.curEd);
            A.selectDoc(std::min(keep, (int)A.eds.size() - 1));
            lastDoc = A.eds.empty() ? nullptr : A.ed().doc.get();
            return;
        }
        e->doc->dirty = true;
        lastDoc = e->doc.get();
        lastDocPath = e->doc->path;
        say(U("The view is in a new document: Ctrl-Shift-L and a word processor show it"));
    }

    // ---------------------------------------------------------------- retrieve
    std::vector<std::wstring> fileList;
    std::wstring fileListDir;
    int fileSel = 0;
    Mode filesReturn = M_VIEW;
    void retrievePrompt() {
        ask(U("File to retrieve: "), fromW(fileDir() + L"\\"), [this](const std::u32string& t) {
            std::wstring p = A.fullPath(toW(t));
            if (p.empty()) return;
            if (isDir(p) || p.back() == L'\\') {
                openFiles(p);
                return;
            }
            p = withExt(p, L".agx");
            openFile(p);
        });
    }
    void openFiles(std::wstring dir) {
        while (dir.size() > 3 && dir.back() == L'\\') dir.pop_back();
        fileListDir = dir;
        fileList.clear();
        for (const DirEntry& d : listDir(dir, L"*"))
            if (d.dir && d.name != L".") fileList.push_back(d.name + L"\\");
        for (const DirEntry& d : listDir(dir, L"*.agx"))
            if (!d.dir) fileList.push_back(d.name);
        fileSel = 0;
        for (int i = 0; i < (int)fileList.size(); ++i)
            if (fileList[i].back() != L'\\') {
                fileSel = i;
                break;
            }
        filesReturn = mode == M_FILES ? filesReturn : mode;
        mode = M_FILES;
    }
    void drawFiles(Screen& s) {
        int w = 50, h = std::min((int)fileList.size(), H - 8) + 2;
        h = std::max(h, 3);
        int x = (W - w) / 2, y = 3;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, false);
        s.text(x + 2, y, U(" ") + fromW(fileListDir) + U(" "), cBox, w - 4);
        int vis = h - 2, top = std::max(0, fileSel - vis + 1);
        for (int i = 0; i < vis && top + i < (int)fileList.size(); ++i) {
            bool sel = top + i == fileSel;
            if (sel) s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', cBoxSel);
            s.text(x + 2, y + 1 + i, fromW(fileList[top + i]), sel ? cBoxSel : cBox, w - 4);
        }
        if (fileList.empty()) s.text(x + 2, y + 1, "(no .AGX files here)", cBox);
    }
    void filesKey(const Key& k) {
        int n = (int)fileList.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; mode = filesReturn; return;
            case VK_UP: if (fileSel > 0) --fileSel; return;
            case VK_DOWN: if (fileSel < n - 1) ++fileSel; return;
            case VK_HOME: fileSel = 0; return;
            case VK_END: fileSel = std::max(0, n - 1); return;
            case VK_BACK: eatChar = true; openFiles(fileListDir + L"\\..\\"); return;
            case VK_RETURN: {
                eatChar = true;
                if (fileSel >= n) return;
                std::wstring nm = fileList[fileSel];
                if (nm.back() == L'\\') {
                    std::wstring d = nm == L"..\\" ? dirOf(fileListDir) : fileListDir + L"\\" + nm;
                    openFiles(d.empty() ? fileListDir : d);
                    return;
                }
                mode = filesReturn;
                openFile(fileListDir + L"\\" + nm);
                return;
            }
            default: return;
        }
    }
    void filesChar(char32_t c) {
        for (int k = 1; k <= (int)fileList.size(); ++k) {
            int i = (fileSel + k) % (int)fileList.size();
            if (!fileList[i].empty() && upc(fileList[i][0]) == upc(c)) {
                fileSel = i;
                return;
            }
        }
    }

    // ---------------------------------------------------------------- quit
    void quitAgenda() {
        Menu m;
        m.items = {
            {"No", "Do not end the Agenda session", nullptr},
            {"Yes", "End the Agenda session (the file is saved)", [this] {
                 autosave();
                 exitCheck();
             }},
        };
        openMenu(m);
    }

    // ============================================================ notes
    std::unique_ptr<Editor> note;
    int noteItem = -1;
    void openNote(int id) {
        noteItem = id;
        note = std::make_unique<Editor>(std::make_shared<Document>());
        setLayout(*note, true, std::max(20, W - 2), 8, 0, false);
        if (!F.items[id].note.empty()) note->insertText(U8(F.items[id].note));
        note->docHome(false);
        note->doc->dirty = false;
        mode = M_NOTE;
    }
    void closeNote(bool save) {
        if (save && note && note->doc->dirty) {
            std::string t = S8(note->doc->text(Pos{}, note->doc->end()));
            while (!t.empty() && (t.back() == '\n' || t.back() == ' ')) t.pop_back();
            if (t.size() > 10000) t.resize(10000);
            F.items[noteItem].note = t;
            F.dirty = true;
        }
        note.reset();
        mode = M_VIEW;
    }
    void drawNote(Screen& s) {
        s.fill(0, 0, W, 2, U' ', cTop);
        s.text(0, 0, U("Note: ") + U8(F.items[noteItem].text), cTop, W - 8);
        s.text(W - 5, 0, U("NOTE"), cBar);
        s.text(0, 1, std::string(std::min(W, 200), '-').c_str(), cDim, W);
        TextStyle st;
        st.text = cText;
        st.bold = cBright;
        st.under = cText;
        st.ital = cText;
        st.boldUnder = cBright;
        st.sel = cBar;
        st.realUnder = false;
        setLayout(*note, true, std::max(20, W - 2), 8, 0, false);
        int h = H - 2 - (keyMap() ? 2 : 1);
        drawText(s, *note, 1, 2, W - 2, h, st, true);
        s.curBlock = !insertMode;
        if (!msg.empty()) s.text(0, H - 2, fitMsg(msg, W), cMsg, W);
        if (keyMap()) {
            int x = 0, y = H - 1;
            const char* kk[][2] = {{"5", "Return"}, {"Esc", "Return"}, {"Ctrl-Y", "Delete line"}, {"Ins", insertMode ? "Overtype" : "Insert"}};
            for (auto& p : kk) {
                x += s.text(x, y, p[0], cKeyN);
                x += s.text(x, y, p[1], cKeyL) + 1;
            }
            std::u32string info = itou(u8countOf()) + U(" of 10000 characters");
            s.text(W - (int)info.size() - 1, y, info, cDim);
        }
    }
    int u8countOf() { return note ? (int)note->doc->text(Pos{}, note->doc->end()).size() : 0; }
    void noteKey(const Key& k) {
        Editor& e = *note;
        if (k.vk == FK(5) || k.vk == VK_ESCAPE || k.vk == FK(9)) {
            eatChar = true;
            closeNote(true);
            return;
        }
        int rows = std::max(1, H - 4);
        if (k.ctrl) {
            switch (k.vk) {
                case 'Y': e.delLine(); return;
                case VK_LEFT: e.wordLeft(false); return;
                case VK_RIGHT: e.wordRight(false); return;
                case VK_HOME: e.docHome(false); return;
                case VK_END: e.docEnd(false); return;
                case 'V': A.paste(e); eatChar = true; return;
                case 'C': A.copy(e); eatChar = true; return;
                case 'X': A.cut(e); eatChar = true; return;
                default: break;
            }
        }
        bool sh = k.shift;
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
            case VK_BACK: eatChar = true; e.backspace(); break;
            case VK_DELETE: e.del(); break;
            case VK_INSERT: insertMode = !insertMode; break;
            case VK_TAB: eatChar = true; e.typeChar(U'\t'); break;
            default: break;
        }
    }
    void noteChar(char32_t c) {
        if (c < 32) return;
        if (u8countOf() >= 10000) {
            A.beep();
            return;
        }
        note->overwrite = !insertMode;
        note->typeChar(c);
    }

    // ============================================================ help
    int helpTop = 0;
    void drawHelp(Screen& s) {
        std::vector<std::u32string> lines;
        std::u32string all = U(kHelp), cur;
        for (char32_t c : all) {
            if (c == U'\n') {
                lines.push_back(cur);
                cur.clear();
            } else {
                cur += c;
            }
        }
        lines.push_back(cur);
        int h = H - 2;
        helpTop = std::clamp(helpTop, 0, std::max(0, (int)lines.size() - h));
        s.fill(0, 0, W, 1, U' ', cBar);
        s.text(1, 0, "Agenda Help", cBar);
        s.text(W - 22, 0, "Esc or F1 to return", cBar);
        for (int i = 0; i < h && helpTop + i < (int)lines.size(); ++i)
            s.text(1, 1 + i, lines[helpTop + i], i + helpTop == 0 ? cBright : cText, W - 2);
        s.fill(0, H - 1, W, 1, U' ', cText);
        s.text(0, H - 1, "Up/Down/PgUp/PgDn scroll", cDim);
    }
    void helpKey(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(1):
            case FK(9): eatChar = true; mode = M_VIEW; return;
            case VK_UP: --helpTop; return;
            case VK_DOWN: ++helpTop; return;
            case VK_PRIOR: helpTop -= H - 4; return;
            case VK_NEXT: helpTop += H - 4; return;
            case VK_HOME: helpTop = 0; return;
            default: return;
        }
    }

    // ============================================================ choices (F3)
    struct Choices {
        std::u32string title;
        std::vector<int> cats;
        std::vector<int> depth;
        std::set<int> sel;
        bool multi = true;
        int cur = 0, top = 0;
        std::function<void(const std::set<int>&, int)> done;
    } ch;
    void openChoices(const std::u32string& title, const std::vector<int>& cats, const std::set<int>& sel, bool multi,
                     std::function<void(const std::set<int>&, int)> done) {
        ch = Choices{};
        ch.title = title;
        ch.cats = cats;
        int base = cats.empty() ? 0 : F.depth(cats[0]);
        for (int c : cats) ch.depth.push_back(std::max(0, F.depth(c) - base));
        ch.sel = sel;
        ch.multi = multi;
        ch.done = std::move(done);
        mode = M_CHOICES;
    }
    void choices() {
        build();
        if (curItem < 0 || curCol == 0) {
            if (curItem >= 0) {
                // F3 on the item: its sections' siblings - the section categories of this view
                error("F3 shows choices on a column entry (move right)");
            }
            return;
        }
        const ag::Column col = V().cols[curCol - 1];
        int id = curItem;
        const ag::Category& h = F.cats[col.head];
        if (h.type == ag::CT_DATE) {
            openCalendar(id, col.head);
            return;
        }
        if (h.type == ag::CT_NUMERIC) {
            error("Type a number");
            return;
        }
        std::vector<int> cats = F.descendants(col.head);
        if (cats.empty()) {
            error("The column's category has no children yet: type a name to create one");
            mode = M_VIEW;
            return;
        }
        std::set<int> sel;
        for (int c : cats)
            if (F.items[id].cats.count(c)) sel.insert(c);
        if (mode == M_EDIT) mode = M_VIEW;
        openChoices(U8(h.name), cats, sel, !h.exclusive, [this, id, col](const std::set<int>& s, int) {
            for (int c : F.descendants(col.head))
                if (F.items[id].cats.count(c) && !s.count(c)) F.unassign(id, c);
            for (int c : s) F.assign(id, c);
            autosave();
        });
    }
    void drawChoices(Screen& s) {
        int n = (int)ch.cats.size();
        int w = 34;
        for (int i = 0; i < n; ++i) w = std::max(w, ch.depth[i] * 2 + u8countS(F.cats[ch.cats[i]].name) + 8);
        w = std::min(w, W - 4);
        int vis = std::min(n, H - 8), h = vis + 2;
        int x = std::max(0, W - w - 2), y = 3;
        if (ch.top > ch.cur) ch.top = ch.cur;
        if (ch.cur >= ch.top + vis) ch.top = ch.cur - vis + 1;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, U(" ") + ch.title + U(" "), cBox, w - 4);
        for (int i = 0; i < vis; ++i) {
            int k = ch.top + i;
            if (k >= n) break;
            bool cur = k == ch.cur;
            uint8_t at = cur ? cBoxSel : cBox;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', at);
            int c = ch.cats[k];
            s.put(x + 2, y + 1 + i, ch.sel.count(c) ? 0x221A : U' ', at);
            s.text(x + 4 + ch.depth[k] * 2, y + 1 + i, U8(F.cats[c].name), at, w - 6 - ch.depth[k] * 2);
        }
    }
    static int u8countS(const std::string& s) { return ag::u8count(s); }
    void choicesKey(const Key& k) {
        int n = (int)ch.cats.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; mode = M_VIEW; return;
            case VK_UP: if (ch.cur > 0) --ch.cur; return;
            case VK_DOWN: if (ch.cur < n - 1) ++ch.cur; return;
            case VK_HOME: ch.cur = 0; return;
            case VK_END: ch.cur = n - 1; return;
            case VK_PRIOR: ch.cur = std::max(0, ch.cur - 10); return;
            case VK_NEXT: ch.cur = std::min(n - 1, ch.cur + 10); return;
            case VK_SPACE: {
                eatChar = true;
                if (n == 0) return;
                int c = ch.cats[ch.cur];
                if (ch.sel.count(c)) ch.sel.erase(c);
                else {
                    if (!ch.multi) ch.sel.clear();
                    ch.sel.insert(c);
                }
                return;
            }
            case VK_RETURN: {
                eatChar = true;
                mode = M_VIEW;
                auto f = ch.done;
                int cur = n ? ch.cats[ch.cur] : -1;
                if (!ch.multi && ch.sel.empty() && cur >= 0) ch.sel.insert(cur);
                if (f) f(ch.sel, cur);
                return;
            }
            default: return;
        }
    }

    // ============================================================ the pop-up calendar
    int calJd = 0, calItem = -1, calCat = -1;
    void openCalendar(int id, int cat) {
        calItem = id;
        calCat = cat;
        auto f = F.items[id].dates.find(cat);
        calJd = (f != F.items[id].dates.end() && !f->second.empty()) ? f->second.jd : F.today();
        mode = M_CAL;
    }
    void drawCalendar(Screen& s) {
        int y0, m0, d0;
        ag::fromJulian(calJd, y0, m0, d0);
        static const char* mn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
        int w = 30, h = 11, x = std::max(0, W - w - 4), y = 4;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        std::string title = std::string(mn[m0 - 1]) + " " + std::to_string(y0);
        s.text(x + (w - (int)title.size()) / 2, y + 1, title.c_str(), cBox);
        s.text(x + 2, y + 2, "Su  Mo  Tu  We  Th  Fr  Sa", cBox);
        int first = ag::julian(y0, m0, 1);
        int wd = ag::weekday(first), days = ag::daysInMonth(y0, m0);
        int today = F.today();
        for (int d = 1; d <= days; ++d) {
            int cell = wd + d - 1;
            int cx = x + 2 + (cell % 7) * 4, cy = y + 3 + cell / 7;
            char b[4];
            std::snprintf(b, sizeof b, "%2d", d);
            uint8_t at = (first + d - 1 == calJd) ? cBoxSel : (first + d - 1 == today ? AT(YELLOW, scheme() == 1 ? BLACK : BLUE) : cBox);
            s.text(cx, cy, b, at);
        }
        s.text(x + 2, y + h - 1, " PgUp/PgDn month ", cBox);
    }
    void calKey(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; mode = M_VIEW; return;
            case VK_LEFT: calJd += k.ctrl ? 0 : -1; if (k.ctrl) calJd = ag::addMonths(calJd, -12); return;
            case VK_RIGHT: calJd += k.ctrl ? 0 : 1; if (k.ctrl) calJd = ag::addMonths(calJd, 12); return;
            case VK_UP: calJd -= 7; return;
            case VK_DOWN: calJd += 7; return;
            case VK_PRIOR: calJd = ag::addMonths(calJd, -1); return;
            case VK_NEXT: calJd = ag::addMonths(calJd, 1); return;
            case VK_HOME: calJd = F.today(); return;
            case VK_DELETE:
                F.items[calItem].dates.erase(calCat);
                F.dirty = true;
                mode = M_VIEW;
                return;
            case VK_RETURN: {
                eatChar = true;
                auto& d = F.items[calItem].dates[calCat];
                int keepMin = d.jd ? d.min : -1;
                d = {calJd, keepMin};
                F.dirty = true;
                mode = M_VIEW;
                return;
            }
            default: return;
        }
    }

    // ============================================================ properties boxes
    Box box;
    Mode boxReturn = M_VIEW;
    void openBox(Box b) {
        box = std::move(b);
        boxReturn = mode == M_BOX ? boxReturn : mode;
        mode = M_BOX;
    }
    static BoxField text(const char* l, const std::string& v) {
        BoxField f;
        f.label = l;
        f.val = U8(v);
        return f;
    }
    static BoxField info(const char* l, const std::string& v) {
        BoxField f = text(l, v);
        f.kind = BoxField::INFO;
        return f;
    }
    static BoxField choice(const char* l, std::vector<std::string> ch, int ci) {
        BoxField f;
        f.label = l;
        f.kind = BoxField::CHOICE;
        f.choices = std::move(ch);
        f.ci = ci;
        return f;
    }
    static BoxField yesno(const char* l, bool v) { return choice(l, {"No", "Yes"}, v ? 1 : 0); }
    static std::string fstr(const Box& b, int i) { return ag::trimS(S8(b.f[i].val)); }

    void drawBox(Screen& s) {
        int lw = 0;
        for (auto& f : box.f) lw = std::max(lw, (int)f.label.size());
        int w = std::min(W - 4, 74), h = (int)box.f.size() + 4;
        int x = (W - w) / 2, y = std::max(2, (H - h) / 2 - 2);
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, U(" ") + U8(box.title) + U(" "), cBox, w - 4);
        int vx = x + 3 + lw + 2, vw = w - (vx - x) - 2;
        for (int i = 0; i < (int)box.f.size(); ++i) {
            const BoxField& f = box.f[i];
            int yy = y + 2 + i;
            s.text(x + 3, yy, f.label.c_str(), cBox);
            s.text(x + 3 + (int)f.label.size(), yy, ":", cBox);
            std::u32string v = f.kind == BoxField::CHOICE ? U8(f.choices[f.ci]) : f.val;
            bool sel = i == box.sel;
            if (sel && box.editing) {
                int sc = std::max(0, box.bc - vw + 1);
                s.fill(vx, yy, vw, 1, U' ', cText);
                s.text(vx, yy, box.buf.substr(std::min((size_t)sc, box.buf.size())), cBright, vw);
                s.curX = vx + box.bc - sc;
                s.curY = yy;
                s.curOn = true;
                s.curBlock = false;
                continue;
            }
            uint8_t at = sel ? cBoxSel : (f.kind == BoxField::INFO ? AT(scheme() == 1 ? DARKGRAY : LIGHTGRAY, scheme() == 1 ? BLACK : BLUE) : cBox);
            if (sel) s.fill(vx, yy, std::min(vw, std::max(1, (int)v.size())), 1, U' ', at);
            s.text(vx, yy, v, at, vw);
            if (sel && f.kind == BoxField::CHOICE) s.text(vx + std::min(vw - 2, (int)v.size() + 1), yy, std::u32string(U"◄►"), cBox);
        }
        if (!box.help.empty()) s.text(x + 2, y + h - 1, U(" ") + U8(box.help) + U(" "), cBox, w - 4);
    }
    void boxKey(const Key& k) {
        int n = (int)box.f.size();
        BoxField& f = box.f[box.sel];
        if (box.editing) {
            switch (k.vk) {
                case VK_ESCAPE: eatChar = true; box.editing = false; return;
                case VK_RETURN:
                case VK_TAB:
                    eatChar = true;
                    f.val = box.buf;
                    box.editing = false;
                    if (k.vk == VK_TAB || k.vk == VK_RETURN) box.sel = std::min(n - 1, box.sel + (k.vk == VK_TAB ? 1 : 0));
                    return;
                case VK_UP:
                case VK_DOWN:
                    f.val = box.buf;
                    box.editing = false;
                    box.sel = std::clamp(box.sel + (k.vk == VK_UP ? -1 : 1), 0, n - 1);
                    return;
                case VK_LEFT: if (box.bc > 0) --box.bc; return;
                case VK_RIGHT: if (box.bc < (int)box.buf.size()) ++box.bc; return;
                case VK_HOME: box.bc = 0; return;
                case VK_END: box.bc = (int)box.buf.size(); return;
                case VK_BACK: eatChar = true; if (box.bc > 0) box.buf.erase(--box.bc, 1); return;
                case VK_DELETE: if (box.bc < (int)box.buf.size()) box.buf.erase(box.bc, 1); return;
                default: return;
            }
        }
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; mode = boxReturn; return;
            case VK_UP: box.sel = (box.sel + n - 1) % n; return;
            case VK_DOWN:
            case VK_TAB: eatChar = true; box.sel = (box.sel + 1) % n; return;
            case VK_SPACE:
            case VK_RIGHT:
            case FK(3):
                if (f.kind == BoxField::CHOICE) {
                    f.ci = (f.ci + 1) % (int)f.choices.size();
                    eatChar = true;
                }
                return;
            case VK_LEFT:
                if (f.kind == BoxField::CHOICE) f.ci = (f.ci + (int)f.choices.size() - 1) % (int)f.choices.size();
                return;
            case FK(2):
                if (f.kind == BoxField::TEXT) {
                    box.editing = true;
                    box.buf = f.val;
                    box.bc = (int)box.buf.size();
                }
                return;
            case VK_DELETE:
                if (f.kind == BoxField::TEXT) f.val.clear();
                return;
            case VK_RETURN: {
                eatChar = true;
                Mode back = boxReturn;
                mode = back;
                auto ok = box.ok;
                Box keep = box;
                if (ok && !ok(keep)) {  // stay
                    box = keep;
                    mode = M_BOX;
                    return;
                }
                autosave();
                return;
            }
            default: return;
        }
    }
    void boxChar(char32_t c) {
        if (c < 32) return;
        BoxField& f = box.f[box.sel];
        if (box.editing) {
            box.buf.insert(box.buf.begin() + box.bc++, c);
            return;
        }
        if (f.kind == BoxField::TEXT) {  // typing starts editing at the end
            box.editing = true;
            box.buf = f.val + c;
            box.bc = (int)box.buf.size();
            return;
        }
        if (f.kind == BoxField::CHOICE) {  // the first letter of a choice
            for (int i = 0; i < (int)f.choices.size(); ++i)
                if (upc((char32_t)(unsigned char)f.choices[i][0]) == upc(c)) f.ci = i;
        }
    }

    void props() {
        build();
        if (curItem >= 0 && curCol == 0) itemProps(curItem);
        else if (curItem >= 0 && curColumn()) catProps(curColumn()->head);
        else if (curItem < 0 && curCol > 0) columnProps(curCol - 1);
        else if (!V().sections.empty()) catProps(V().sections[curSec]);
    }
    std::string assignmentList(int id) {
        std::string s;
        for (int c : F.items[id].cats) s += (s.empty() ? "" : ", ") + F.cats[c].name;
        return s;
    }
    // "Sarah, Budget" -> category ids; false + error on an unknown name
    bool parseNames(const std::string& list, std::vector<int>& out) {
        out.clear();
        size_t s = 0;
        while (s <= list.size()) {
            size_t e = list.find(',', s);
            if (e == std::string::npos) e = list.size();
            std::string n = ag::trimS(list.substr(s, e - s));
            if (!n.empty()) {
                int c = F.find(n);
                if (c < 0) {
                    error((std::string("No category named ") + n).c_str());
                    return false;
                }
                out.push_back(c);
            }
            s = e + 1;
        }
        return true;
    }
    void itemProps(int id) {
        Box b;
        b.title = "Item Properties";
        const ag::Item& it = F.items[id];
        auto d = [&](int c) {
            auto f = it.dates.find(c);
            return f == it.dates.end() ? std::string() : ag::fmtWhen(f->second);
        };
        b.f = {text("Item text", it.text),
               info("Note", it.note.empty() ? "None (F5 writes one)" : std::to_string(it.note.size()) + " characters"),
               info("Entry date", d(F.ENTRY)),
               text("When date", d(F.WHEN)),
               text("Done date", d(F.DONE)),
               text("Assigned to", assignmentList(id))};
        b.help = "F2 or type to edit, Enter OK";
        b.ok = [this, id](Box& b) {
            std::string t = fstr(b, 0);
            if (t.empty()) {
                error("An item needs text");
                return false;
            }
            int today = F.today();
            ag::When w, dn;
            std::string ws = fstr(b, 3), ds = fstr(b, 4);
            if (!ws.empty() && !ag::parseDate(ws, today, w)) {
                error("Invalid When date");
                return false;
            }
            if (!ds.empty() && !ag::parseDate(ds, today, dn)) {
                error("Invalid Done date");
                return false;
            }
            std::vector<int> cats;
            if (!parseNames(fstr(b, 5), cats)) return false;
            std::set<int> want;
            for (int c : cats)
                if (F.cats[c].type <= ag::CT_UNINDEXED && c != F.MAIN) want.insert(c);
            if (t != F.items[id].text) F.setText(id, t);
            for (int c : std::set<int>(F.items[id].cats))
                if (!want.count(c)) F.unassign(id, c);
            for (int c : want)
                if (!F.items[id].cats.count(c)) F.assign(id, c);
            if (ws.empty()) F.items[id].dates.erase(F.WHEN);
            else F.items[id].dates[F.WHEN] = w;
            if (ds.empty()) F.items[id].dates.erase(F.DONE);
            else F.items[id].dates[F.DONE] = dn;
            F.dirty = true;
            return true;
        };
        openBox(b);
    }
    void catProps(int c) {
        Box b;
        const ag::Category& k = F.cats[c];
        b.title = "Category Properties";
        bool bi = F.builtIn(c);
        b.f = {bi ? info("Category name", k.name) : text("Category name", k.name),
               text("Short name", k.shortName),
               text("Also match", k.alsoMatch),
               bi ? info("Type", kTypes[k.type]) : choice("Type", {"Standard", "Unindexed", "Date", "Numeric"}, k.type),
               yesno("Match category name", k.matchName),
               yesno("Exclusive children", k.exclusive),
               info("Parent", k.parent >= 0 ? F.pathOf(k.parent) : std::string("(none)")),
               text("Note", k.note)};
        b.help = "Also match: words separated by ;";
        b.ok = [this, c, bi](Box& b) {
            ag::Category& k = F.cats[c];
            std::string nm = fstr(b, 0);
            if (!bi) {
                if (nm.empty()) {
                    error("A category needs a name");
                    return false;
                }
                int o = F.find(nm);
                if (o >= 0 && o != c) {
                    error("There is already a category with that name");
                    return false;
                }
                k.name = nm;
                k.type = b.f[3].ci;
            }
            k.shortName = fstr(b, 1);
            k.alsoMatch = fstr(b, 2);
            bool wasMatch = k.matchName;
            k.matchName = b.f[4].ci == 1 && k.type == ag::CT_STANDARD;
            k.exclusive = b.f[5].ci == 1;
            k.note = fstr(b, 7);
            F.dirty = true;
            if (k.matchName || wasMatch)
                for (int id : F.liveItems()) F.autoAssign(id);
            return true;
        };
        openBox(b);
    }
    std::string sectionList(const ag::View& v) {
        std::string s;
        for (int c : v.sections) s += (s.empty() ? "" : ", ") + F.cats[c].name;
        return s;
    }
    std::string columnList(const ag::View& v) {
        std::string s;
        for (const ag::Column& c : v.cols) s += (s.empty() ? "" : ", ") + F.cats[c.head].name;
        return s;
    }
    void viewProps(int vi) {
        Box b;
        const ag::View& v = F.views[vi];
        b.title = "View Properties";
        b.f = {text("View name", v.name),
               text("Sections", sectionList(v)),
               text("Columns", columnList(v)),
               choice("Item sorting", {"None", "Alphabetic", "When date", "Entry date", "First column"}, v.sort),
               choice("Sort order", {"Ascending", "Descending"}, v.descending ? 1 : 0),
               yesno("Hide empty sections", v.hideEmpty),
               yesno("Hide done items", v.hideDone),
               yesno("Show column heads", v.showHeads),
               yesno("Number items", v.numberItems)};
        b.help = "Sections, Columns: category names separated by commas";
        b.ok = [this, vi](Box& b) {
            ag::View& v = F.views[vi];
            std::string nm = fstr(b, 0);
            if (nm.empty()) {
                error("A view needs a name");
                return false;
            }
            std::vector<int> secs, cols;
            if (!parseNames(fstr(b, 1), secs) || !parseNames(fstr(b, 2), cols)) return false;
            if (secs.empty()) {
                error("A view needs at least one section");
                return false;
            }
            v.name = nm;
            v.sections = secs;
            std::vector<ag::Column> nc;
            for (int c : cols) {
                int w = F.cats[c].type == ag::CT_DATE ? 16 : F.cats[c].type == ag::CT_NUMERIC ? 9 : 12;
                for (const ag::Column& o : v.cols)
                    if (o.head == c) w = o.width;
                nc.push_back({c, w});
            }
            v.cols = nc;
            v.sort = b.f[3].ci;
            v.descending = b.f[4].ci == 1;
            v.hideEmpty = b.f[5].ci == 1;
            v.hideDone = b.f[6].ci == 1;
            v.showHeads = b.f[7].ci == 1;
            v.numberItems = b.f[8].ci == 1;
            F.dirty = true;
            curSec = std::min(curSec, (int)v.sections.size() - 1);
            curCol = std::min(curCol, (int)v.cols.size());
            return true;
        };
        openBox(b);
    }
    void columnProps(int ci) {
        Box b;
        const ag::Column& c = V().cols[ci];
        b.title = "Column Properties";
        b.f = {text("Column head", F.cats[c.head].name), text("Width", std::to_string(c.width)), info("Type", kTypes[F.cats[c.head].type])};
        b.ok = [this, ci](Box& b) {
            int c = F.find(fstr(b, 0));
            if (c < 0) {
                error("No category with that name");
                return false;
            }
            int w = std::atoi(fstr(b, 1).c_str());
            if (w < 3 || w > 60) {
                error("Width must be 3 to 60");
                return false;
            }
            V().cols[ci] = {c, w};
            F.dirty = true;
            return true;
        };
        openBox(b);
    }

    // ============================================================ the view manager (F8)
    int vmSel = 0, vmY = 0;
    void openViewMgr() {
        vmSel = F.curView;
        mode = M_VIEWMGR;
    }
    void selectView(int i) {
        F.curView = i;
        F.dirty = true;
        int keepMode = 0;
        (void)keepMode;
        curSec = 0;
        curItem = -1;
        curCol = 0;
        topRow = 0;
        mode = M_VIEW;
    }
    void drawViewMgr(Screen& s) {
        int n = (int)F.views.size();
        int w = 56, h = std::min(n, H - 10) + 4;
        int x = (W - w) / 2, y = 4;
        s.fill(x, y, w, h, U' ', cBox);
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, " View Manager ", cBox);
        s.text(x + 3, y + 1, "View", cBox);
        s.text(x + w - 22, y + 1, "Sections  Columns", cBox);
        vmY = y + 2;
        int vis = h - 4, top = std::max(0, vmSel - vis + 1);
        for (int i = 0; i < vis && top + i < n; ++i) {
            int k = top + i;
            bool sel = k == vmSel;
            uint8_t at = sel ? cBoxSel : cBox;
            s.fill(x + 1, y + 2 + i, w - 2, 1, U' ', at);
            s.put(x + 2, y + 2 + i, k == F.curView ? U'►' : U' ', at);
            s.text(x + 3, y + 2 + i, U8(F.views[k].name), at, w - 26);
            s.text(x + w - 19, y + 2 + i, itou((long long)F.views[k].sections.size()), at);
            s.text(x + w - 10, y + 2 + i, itou((long long)F.views[k].cols.size()), at);
        }
    }
    void addViewPrompt() {
        ask(U("New view name: "), U(""), [this](const std::u32string& t) {
            std::string nm = ag::trimS(S8(t));
            if (nm.empty()) return;
            ask(U("Sections (category names, separated by commas): "), U(""), [this, nm](const std::u32string& s) {
                std::vector<int> secs;
                if (!parseNames(S8(s), secs)) return;
                int v = F.addView(nm, secs);
                selectView(v);
                autosave();
            });
        });
    }
    void discardView(int vi) {
        if (F.views.size() <= 1) {
            error("The file needs at least one view");
            return;
        }
        Mode back = mode;
        askYN(U("Discard view ") + U8(F.views[vi].name) + U("? (Y/N) "), [this, vi, back](bool y) {
            if (!y) return;
            F.views.erase(F.views.begin() + vi);
            F.curView = std::min(F.curView, (int)F.views.size() - 1);
            if (vi < F.curView) --F.curView;
            vmSel = std::min(vmSel, (int)F.views.size() - 1);
            F.dirty = true;
            curSec = 0;
            curItem = -1;
            mode = back;
            autosave();
        });
    }
    void viewMgrKey(const Key& k) {
        int n = (int)F.views.size();
        if (k.alt && k.vk == FK(4)) {
            eatChar = true;
            discardView(vmSel);
            return;
        }
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(8): eatChar = true; mode = M_VIEW; return;
            case VK_UP: if (vmSel > 0) --vmSel; return;
            case VK_DOWN: if (vmSel < n - 1) ++vmSel; return;
            case VK_HOME: vmSel = 0; return;
            case VK_END: vmSel = n - 1; return;
            case VK_RETURN: eatChar = true; selectView(vmSel); return;
            case VK_INSERT: mode = M_VIEW; addViewPrompt(); return;
            case FK(2): {
                int vi = vmSel;
                ask(U("View name: "), U8(F.views[vi].name), [this, vi](const std::u32string& t) {
                    std::string nm = ag::trimS(S8(t));
                    if (nm.empty()) return;
                    F.views[vi].name = nm;
                    F.dirty = true;
                    autosave();
                });
                return;
            }
            case FK(6): viewProps(vmSel); return;
            case FK(1): mode = M_HELP; return;
            default: return;
        }
    }

    // ============================================================ the category manager (F9)
    std::vector<int> cmList;
    int cmSel = 0, cmTop = 0;
    void openCatMgr() {
        int focus = curCategory();
        mode = M_CATMGR;
        cmRefresh();
        for (int i = 0; i < (int)cmList.size(); ++i)
            if (cmList[i] == focus) cmSel = i;
    }
    void cmRefresh() {
        cmList = F.outline();
        cmSel = std::clamp(cmSel, 0, std::max(0, (int)cmList.size() - 1));
    }
    void cmFocus(int c) {
        cmRefresh();
        for (int i = 0; i < (int)cmList.size(); ++i)
            if (cmList[i] == c) cmSel = i;
    }
    void drawCatMgr(Screen& s) {
        cmRefresh();
        int y0 = 3, h = H - y0 - (keyMap() ? 2 : 1);
        if (cmSel < cmTop) cmTop = cmSel;
        if (cmSel >= cmTop + h) cmTop = cmSel - h + 1;
        s.text(0, 2, "Category", cColHead);
        s.text(W - 30, 2, "Type", cColHead);
        s.text(W - 18, 2, "Items", cColHead);
        s.text(W - 10, 2, "Match", cColHead);
        for (int i = 0; i < h && cmTop + i < (int)cmList.size(); ++i) {
            int c = cmList[cmTop + i];
            const ag::Category& k = F.cats[c];
            int y = y0 + i;
            bool sel = cmTop + i == cmSel;
            int d = F.depth(c);
            uint8_t at = sel ? cBar : (d == 0 ? cSect : k.kids.empty() ? cText : cBright);
            if (sel) s.fill(0, y, W, 1, U' ', cBar);
            std::u32string name = U8(k.name);
            if (!k.shortName.empty()) name += U(" (") + U8(k.shortName) + U(")");
            if (k.exclusive) name += U" ·excl";
            s.text(d * 3, y, name, at, std::max(1, W - 32 - d * 3));
            s.text(W - 30, y, kTypes[k.type], at);
            int cnt = 0;
            if (c != F.MAIN)
                for (int id : F.liveItems())
                    if (F.assigned(id, c)) ++cnt;
            if (c != F.MAIN) s.text(W - 18, y, itou(cnt), at);
            if (k.matchName) s.text(W - 10, y, "Yes", at);
        }
    }
    void catMgrKey(const Key& k) {
        int n = (int)cmList.size();
        int c = n ? cmList[cmSel] : -1;
        if (k.alt) {
            eatChar = true;
            switch (k.vk) {
                case FK(4): discardCat(c); return;
                case 'R':
                case VK_RIGHT: {  // demote: last child of the previous sibling
                    if (c < 0 || F.builtIn(c)) return;
                    auto& sib = F.cats[F.cats[c].parent].kids;
                    auto pos = std::find(sib.begin(), sib.end(), c);
                    if (pos == sib.begin()) {
                        error("No category above at this level to move under");
                        return;
                    }
                    int prev = *(pos - 1);
                    if (F.cats[prev].type == ag::CT_DATE || F.cats[prev].type == ag::CT_NUMERIC) {
                        error("Date and numeric categories have no children");
                        return;
                    }
                    F.moveCategory(c, prev, -1);
                    cmFocus(c);
                    return;
                }
                case 'L':
                case VK_LEFT: {  // promote: after its parent
                    if (c < 0 || F.builtIn(c)) return;
                    int p = F.cats[c].parent;
                    if (p == F.MAIN || p < 0) return;
                    int gp = F.cats[p].parent;
                    auto& k2 = F.cats[gp].kids;
                    int idx = (int)(std::find(k2.begin(), k2.end(), p) - k2.begin()) + 1;
                    F.moveCategory(c, gp, idx);
                    cmFocus(c);
                    return;
                }
                case VK_UP:
                case VK_DOWN: {
                    if (c < 0 || c == F.MAIN) return;
                    auto& sib = F.cats[F.cats[c].parent].kids;
                    int i = (int)(std::find(sib.begin(), sib.end(), c) - sib.begin());
                    int j = i + (k.vk == VK_UP ? -1 : 1);
                    if (j < 0 || j >= (int)sib.size()) return;
                    std::swap(sib[i], sib[j]);
                    F.dirty = true;
                    cmFocus(c);
                    return;
                }
                default: eatChar = false; return;
            }
        }
        switch (k.vk) {
            case VK_ESCAPE:
            case FK(9): eatChar = true; mode = M_VIEW; return;
            case VK_UP: if (cmSel > 0) --cmSel; return;
            case VK_DOWN: if (cmSel < n - 1) ++cmSel; return;
            case VK_PRIOR: cmSel = std::max(0, cmSel - (H - 6)); return;
            case VK_NEXT: cmSel = std::min(n - 1, cmSel + (H - 6)); return;
            case VK_HOME: cmSel = 0; return;
            case VK_END: cmSel = n - 1; return;
            case FK(1): mode = M_HELP; return;
            case FK(2): {
                if (c < 0 || F.builtIn(c)) {
                    error("MAIN, Entry, When and Done cannot be renamed");
                    return;
                }
                ask(U("Category name: "), U8(F.cats[c].name), [this, c](const std::u32string& t) {
                    std::string nm = ag::trimS(S8(t));
                    if (nm.empty()) return;
                    int o = F.find(nm);
                    if (o >= 0 && o != c) {
                        error("There is already a category with that name");
                        return;
                    }
                    F.cats[c].name = nm;
                    F.dirty = true;
                    for (int id : F.liveItems()) F.autoAssign(id);
                    autosave();
                });
                return;
            }
            case FK(6): if (c >= 0) catProps(c); return;
            case VK_INSERT:
            case VK_RETURN: {
                eatChar = true;
                if (c < 0) return;
                int parent = c == F.MAIN ? F.MAIN : F.cats[c].parent;
                int after = c == F.MAIN ? -1 : c;
                ask(U("New category: "), U(""), [this, parent, after](const std::u32string& t) {
                    std::string nm = ag::trimS(S8(t));
                    if (nm.empty()) return;
                    if (F.find(nm) >= 0) {
                        error("There is already a category with that name");
                        return;
                    }
                    int nc = F.addCategory(nm, parent, ag::CT_STANDARD, after);
                    cmFocus(nc);
                    autosave();
                });
                return;
            }
            case VK_DELETE: discardCat(c); return;
            default: return;
        }
    }
    void catMgrChar(char32_t ch) {  // the next category starting with the letter
        if (ch < 32 || cmList.empty()) return;
        int n = (int)cmList.size();
        for (int k = 1; k <= n; ++k) {
            int i = (cmSel + k) % n;
            const std::string& nm = F.cats[cmList[i]].name;
            if (!nm.empty() && upc((char32_t)(unsigned char)nm[0]) == upc(ch)) {
                cmSel = i;
                return;
            }
        }
    }
    void discardCat(int c) {
        if (c < 0) return;
        if (F.builtIn(c)) {
            error("MAIN, Entry, When and Done cannot be discarded");
            return;
        }
        int kids = (int)F.descendants(c).size();
        askYN(U("Discard category ") + U8(F.cats[c].name) + (kids ? U(" and its ") + itou(kids) + U(" children") : U("")) + U("? (Y/N) "),
              [this, c](bool y) {
                  if (!y) return;
                  F.discardCategory(c);
                  curSec = std::min(curSec, (int)V().sections.size() - 1);
                  curCol = std::min(curCol, (int)V().cols.size());
                  cmRefresh();
                  autosave();
              });
    }
};

}  // namespace

Theme* makeAgendaTheme(App& a) { return new AgendaTheme(a); }
