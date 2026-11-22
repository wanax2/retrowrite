// merge_ui.cpp - the Ctrl-Shift-M mail merge overlay (1.7)
#include "merge.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <windows.h>
#include "fileio.h"
#include "util.h"
#include "third_party/miniz.h"
// ============================================================ the Ctrl-Shift-M overlay
#include "app.h"

// small helpers (the engine's copies live in its own unnamed namespace)
namespace {
bool isSp(char32_t c) { return c == U' ' || c == U'\t' || c == 0xA0; }
std::u32string trim(const std::u32string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (isSp(s[a]) || s[a] == U'\r' || s[a] == U'\n' || s[a] == 0xFEFF)) ++a;
    while (b > a && (isSp(s[b - 1]) || s[b - 1] == U'\r' || s[b - 1] == U'\n')) --b;
    return s.substr(a, b - a);
}
std::u32string unquote(const std::u32string& s0) {
    std::u32string s = trim(s0);
    if (s.size() >= 2 && ((s.front() == U'"' && s.back() == U'"') || (s.front() == U'\'' && s.back() == U'\'') ||
                          (s.front() == 0x201C && s.back() == 0x201D)))
        return s.substr(1, s.size() - 2);
    return s;
}
bool fileThere(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool isAbsPath(const std::wstring& p) {
    return (p.size() >= 2 && p[1] == L':') || (!p.empty() && (p[0] == L'\\' || p[0] == L'/'));
}
}  // namespace
namespace {

const uint8_t mFrame = AT(WHITE, BLUE), mText = AT(LIGHTGRAY, BLUE), mHi = AT(BLUE, LIGHTGRAY), mDim = AT(LIGHTCYAN, BLUE);
const uint8_t mInput = AT(BLACK, CYAN), mHot = AT(YELLOW, BLUE), mErr = AT(LIGHTRED, BLUE), mOk = AT(LIGHTGREEN, BLUE);

struct MField {
    std::u32string v;
    int cur = 0;
    void set(const std::u32string& s) {
        v = s;
        cur = (int)v.size();
    }
};

enum { F_DATA = 0, F_LOAD, F_LIST, F_FROM, F_TO, F_PAGES, F_NEW, F_PRINT, F_PDFNAME, F_PDF, F_COUNT };

bool gOn = false;
int gFocus = F_DATA;
MField gData, gFrom, gTo, gPdf;
bool gPageBreaks = true;
MergeData gMD;
bool gLoaded = false;
std::wstring gLoadedPath;
std::u32string gMsg;
bool gMsgErr = false;
int gSel = 0, gTop = 0;
std::vector<std::wstring> gRecent;
int gRecentIdx = -1;
bool gTyping = false;
const Document* gMainDoc = nullptr;  // the document the overlay was opened on

void say(const std::u32string& m, bool err) {
    gMsg = m;
    gMsgErr = err;
}

const char* kindName(MergeSource k) {
    switch (k) {
        case MS_CSV: return "Text (delimited)";
        case MS_XLSX: return "Excel workbook";
        case MS_WP: return "WordPerfect secondary file";
        case MS_DOC: return "Document table";
        default: return "Data";
    }
}

std::wstring dataPath() {
    std::u32string v = trim(gData.v);
    if (v.empty()) return L"";
    std::wstring p = toW(unquote(v));
    Editor& e = gApp->ed();
    if (!isAbsPath(p) && !e.doc->path.empty()) {
        std::wstring d = dirOf(e.doc->path);
        if (!d.empty() && fileThere(d + L"\\" + p)) return d + L"\\" + p;
    }
    return gApp->fullPath(p);
}

bool loadData() {
    std::wstring p = dataPath();
    gLoaded = false;
    gMD = MergeData();
    gSel = gTop = 0;
    if (p.empty()) {
        say(U"Type the name of the data file (CSV, TXT, XLSX, WordPerfect secondary file)", true);
        return false;
    }
    std::wstring err;
    if (!loadMergeDataFor(*gApp->ed().doc, p, gMD, err)) {
        say(fromW(err), true);
        return false;
    }
    gLoaded = true;
    gLoadedPath = p;
    gRecent.erase(std::remove(gRecent.begin(), gRecent.end(), p), gRecent.end());
    gRecent.insert(gRecent.begin(), p);
    if (gRecent.size() > 8) gRecent.resize(8);
    gRecentIdx = -1;
    say(U"Loaded " + fromW(fileNameOf(p)) + U" - Enter inserts a field, Tab goes on to the merge", false);
    gTo.set(U"");
    gFrom.set(U"");
    return true;
}

// names shown in the list: the data file's, else the fields the main document uses
std::vector<std::u32string> listNames() {
    if (gLoaded) return gMD.names;
    return mergeFieldsUsed(*gApp->ed().doc);
}

MergeSyntax syntaxForLook() {
    switch (gApp->set.theme) {
        case TH_WS: return MSYN_WORDSTAR;
        case TH_WP: return MSYN_WP;
        case TH_WP51: case TH_WP60: return MSYN_WP51;
        default: return MSYN_WORD;
    }
}

void insertField() {
    auto names = listNames();
    if (gSel < 0 || gSel >= (int)names.size()) return;
    Editor& e = gApp->ed();
    std::u32string n = names[gSel];
    MergeSyntax syn = syntaxForLook();
    int number = gLoaded && (syn == MSYN_WP || syn == MSYN_WP51) ? gSel + 1 : 0;
    if (n.empty()) {
        n = itou(gSel + 1);
        if (syn == MSYN_WORDSTAR) syn = MSYN_WORD;
    }
    Frag f = mergeFieldFrag(n, syn, number, e.typingAttr);
    e.insertFrag(f, true);
    say(U"Inserted " + Document::fragText(f) + U" at the cursor", false);
}

int numField(const MField& f) {
    std::u32string v = trim(f.v);
    if (v.empty()) return 0;
    return atoi(toUtf8(v).c_str());
}

bool runMerge(Document& out, MergeResult& res) {
    Editor& e = gApp->ed();
    std::wstring p = dataPath();
    if (!gLoaded || p != gLoadedPath) {
        if (!loadData()) return false;
    }
    MergeOpts o;
    o.pageBreaks = gPageBreaks;
    int from = numField(gFrom), to = numField(gTo);
    o.first = from > 0 ? from - 1 : 0;
    o.last = to > 0 ? to - 1 : -1;
    std::wstring err;
    if (!mergeDocuments(*e.doc, gMD, out, err, o, &res)) {
        say(fromW(err), true);
        return false;
    }
    return true;
}

std::u32string resultText(const MergeResult& r) {
    std::u32string s = itou(r.copies) + U(r.copies == 1 ? " copy" : " copies") + U" from " + itou(r.records) +
                       U(r.records == 1 ? " record" : " records");
    if (!r.unknown.empty()) {
        s += U"; unknown field(s): ";
        for (size_t i = 0; i < r.unknown.size() && i < 4; ++i) s += (i ? U", " : U"") + r.unknown[i];
    }
    return s;
}

void mergeToNew() {
    Document out;
    MergeResult res;
    if (!runMerge(out, res)) return;
    Editor* ne = gApp->newDoc();
    ne->doc->takeContent(std::move(out));
    ne->doc->path.clear();
    ne->doc->fmt = FMT_NONE;
    ne->doc->dirty = true;
    ne->cur = Pos{0, 0};
    ne->anchor = ne->cur;
    ne->top = 0;
    gOn = false;
    gApp->notice = U"Mail merge: " + resultText(res);
    if (gApp->theme) gApp->theme->onActivate();
}

void mergeToPrinter() {
    auto out = std::make_shared<Document>();
    MergeResult res;
    if (!runMerge(*out, res)) return;
    Editor tmp(out);
    std::wstring err;
    if (!gApp->print(tmp, 0, 0, true, err)) {
        say(err.empty() ? U"Printing cancelled" : fromW(err), !err.empty());
        return;
    }
    say(U"Printed: " + resultText(res), false);
}

void mergeToPdf() {
    std::u32string name = trim(gPdf.v);
    if (name.empty()) {
        say(U"Type the name of the PDF file", true);
        gFocus = F_PDFNAME;
        return;
    }
    std::wstring path = toW(unquote(name));
    if (extOf(path).empty()) path += L".pdf";
    path = gApp->fullPath(path);
    auto out = std::make_shared<Document>();
    MergeResult res;
    if (!runMerge(*out, res)) return;
    Editor tmp(out);
    std::wstring err;
    if (!gApp->pdf(tmp, path, err)) {
        say(fromW(err.empty() ? L"Could not write the PDF" : err), true);
        return;
    }
    say(U"Saved " + fromW(fileNameOf(path)) + U": " + resultText(res), false);
}

void frameBox(Screen& s, int x, int y, int w, int h, const char* title) {
    s.fill(x, y, w, h, U' ', mText);
    s.box(x, y, w, h, mFrame, true);
    std::u32string t = U(" ") + U(title) + U(" ");
    s.text(x + (w - (int)t.size()) / 2, y, t, mFrame);
    for (int j = y + 1; j <= y + h && j < s.h; ++j)
        for (int i = x + w; i < x + w + 2 && i < s.w; ++i) s.attr(i, j, AT(DARKGRAY, BLACK));
    for (int i = x + 2; i < x + w && i < s.w; ++i)
        if (y + h < s.h) s.attr(i, y + h, AT(DARKGRAY, BLACK));
}

const int LIST_ROWS = 6;

void mDraw(Screen& s) {
    int w = std::min(s.w - 2, 72), h = 21;
    int x = std::max(0, (s.w - w) / 2), y = std::max(0, (s.h - h) / 2);
    frameBox(s, x, y, w, h, "Mail Merge");
    s.curOn = false;
    auto field = [&](int fx, int row, int fw, MField& f, int idx) {
        s.fill(fx, row, fw, 1, U' ', mInput);
        int scroll = std::max(0, f.cur - fw + 1);
        s.text(fx, row, f.v.substr(std::min((size_t)scroll, f.v.size())), mInput, fw);
        if (gFocus == idx) {
            s.curX = fx + f.cur - scroll;
            s.curY = row;
            s.curOn = true;
            s.curBlock = false;
        }
    };
    auto label = [&](int lx, int row, const char* t, int idx) { s.text(lx, row, t, gFocus == idx ? mHot : mText); };
    auto button = [&](int bx, int row, const char* t, int idx) {
        std::u32string b = U("[ ") + U(t) + U(" ]");
        s.text(bx, row, b, gFocus == idx ? mHi : mText);
        return (int)b.size();
    };
    int lx = x + 2, fx = x + 13, fw = w - 15;
    // data file
    label(lx, y + 2, "Data file", F_DATA);
    field(fx, y + 2, fw, gData, F_DATA);
    int bw = button(fx, y + 3, "Load", F_LOAD);
    if (gLoaded) {
        std::u32string info = U(kindName(gMD.kind)) + U(", ") + itou((long long)gMD.names.size()) + U(" fields, ") +
                              itou((long long)gMD.rows.size()) + U(" records");
        s.text(fx + bw + 2, y + 3, info, mDim, fw - bw - 2);
    } else
        s.text(fx + bw + 2, y + 3, gData.v.empty() ? "CSV, TXT, XLSX or WP secondary file" : "not loaded", mDim, fw - bw - 2);
    // field list
    auto names = listNames();
    label(lx, y + 5, gLoaded ? "Fields" : "Used", F_LIST);
    int lw = std::min(30, fw - 2);
    s.box(fx, y + 5, lw + 2, LIST_ROWS + 2, mText, false);
    if (gSel >= (int)names.size()) gSel = std::max(0, (int)names.size() - 1);
    if (gSel < gTop) gTop = gSel;
    if (gSel >= gTop + LIST_ROWS) gTop = gSel - LIST_ROWS + 1;
    for (int r = 0; r < LIST_ROWS; ++r) {
        int i = gTop + r;
        if (i >= (int)names.size()) break;
        std::u32string l = itou(i + 1);
        while (l.size() < 3) l = U" " + l;
        l += U" " + (names[i].empty() ? U"(column " + itou(i + 1) + U")" : names[i]);
        while ((int)l.size() < lw) l += U' ';
        bool sel = i == gSel;
        s.text(fx + 1, y + 6 + r, l, sel ? (gFocus == F_LIST ? mHi : AT(WHITE, CYAN)) : mText, lw);
    }
    if (names.empty()) s.text(fx + 2, y + 6, gLoaded ? "(no fields)" : "(load a data file)", mDim, lw - 2);
    if (gTop > 0) s.put(fx + lw + 1, y + 6, 0x25B2, mText);
    if (gTop + LIST_ROWS < (int)names.size()) s.put(fx + lw + 1, y + 5 + LIST_ROWS, 0x25BC, mText);
    {  // hint beside the list
        int hx = fx + lw + 4, hw = x + w - 2 - hx;
        Frag sample = mergeFieldFrag(names.empty() || gSel >= (int)names.size() || names[gSel].empty() ? U"Name" : names[gSel],
                                     syntaxForLook(), gLoaded && (syntaxForLook() == MSYN_WP || syntaxForLook() == MSYN_WP51) ? gSel + 1 : 0);
        if (hw > 8) {
            s.text(hx, y + 6, "Enter inserts the field", mDim, hw);
            s.text(hx, y + 7, "at the cursor as", mDim, hw);
            s.text(hx + 1, y + 8, Document::fragText(sample), mHot, hw - 1);
            s.text(hx, y + 10, "Statements: IF / ELSE /", mDim, hw);
            s.text(hx, y + 11, "ENDIF, NEXT, SET, DATA", mDim, hw);
        }
    }
    // range and options
    int ry = y + 6 + LIST_ROWS + 1;
    label(lx, ry, "Records", F_FROM);
    s.text(fx, ry, "from", gFocus == F_FROM ? mHot : mText);
    field(fx + 5, ry, 6, gFrom, F_FROM);
    s.text(fx + 12, ry, "to", gFocus == F_TO ? mHot : mText);
    field(fx + 15, ry, 6, gTo, F_TO);
    if (gLoaded) s.text(fx + 22, ry, U"(1-" + itou((long long)gMD.rows.size()) + U")", mDim);
    s.text(fx, ry + 1, U(gPageBreaks ? "[X]" : "[ ]") + U(" Page break between copies"), gFocus == F_PAGES ? mHi : mText);
    // outputs
    int oy = ry + 3;
    s.text(lx, oy, "Merge to", (gFocus >= F_NEW && gFocus <= F_PDF) ? mHot : mText);
    int bx = fx;
    bx += button(bx, oy, "New document", F_NEW) + 2;
    bx += button(bx, oy, "Printer", F_PRINT) + 2;
    button(bx, oy, "PDF", F_PDF);
    label(lx, oy + 1, "PDF file", F_PDFNAME);
    field(fx, oy + 1, fw, gPdf, F_PDFNAME);
    // message
    if (!gMsg.empty()) s.text(lx, y + h - 2, gMsg, gMsgErr ? mErr : mOk, w - 4);
    s.text(x + 2, y + h - 1, " Tab next field  Enter acts  Space toggles  Esc closes ", mFrame, w - 4);
}

bool editField(MField& f, const Key& k) {
    switch (k.vk) {
        case VK_LEFT: if (f.cur > 0) --f.cur; return true;
        case VK_RIGHT: if (f.cur < (int)f.v.size()) ++f.cur; return true;
        case VK_HOME: f.cur = 0; return true;
        case VK_END: f.cur = (int)f.v.size(); return true;
        case VK_BACK: if (f.cur > 0) f.v.erase(--f.cur, 1); return true;
        case VK_DELETE: if (f.cur < (int)f.v.size()) f.v.erase(f.cur, 1); return true;
        default: break;
    }
    if ((k.ctrl && k.vk == 'V') || (k.shift && k.vk == VK_INSERT)) {
        std::u32string t = gApp->clipboardText();
        size_t nl = t.find_first_of(U"\r\n");
        if (nl != std::u32string::npos) t.resize(nl);
        f.v.insert(f.cur, t);
        f.cur += (int)t.size();
        return true;
    }
    if (k.ctrl && k.vk == 'Y') {
        f.set(U"");
        return true;
    }
    return false;
}

MField* textField() {
    switch (gFocus) {
        case F_DATA: return &gData;
        case F_FROM: return &gFrom;
        case F_TO: return &gTo;
        case F_PDFNAME: return &gPdf;
        default: return nullptr;
    }
}

void act() {
    switch (gFocus) {
        case F_DATA: case F_LOAD: if (loadData()) gFocus = F_LIST; break;
        case F_LIST: insertField(); break;
        case F_PAGES: gPageBreaks = !gPageBreaks; break;
        case F_PRINT: mergeToPrinter(); break;
        case F_PDF: case F_PDFNAME: mergeToPdf(); break;
        default: mergeToNew(); break;  // range fields, New document
    }
}

bool mActive() { return gOn; }

int mKey(const Key& k) {
    gTyping = false;
    if (k.ctrl && k.shift && !k.alt && k.vk == 'M') {
        if (gOn) gOn = false;
        else gApp->openMerge(gApp->ed());
        return 1;
    }
    if (!gOn) return 0;
    if (k.vk == VK_ESCAPE) {
        gOn = false;
        return 1;
    }
    if (k.vk == VK_TAB) {
        gFocus = (gFocus + (k.shift ? -1 : 1) + F_COUNT) % F_COUNT;
        return 1;
    }
    if (k.vk == VK_RETURN) {
        act();
        return 1;
    }
    int nNames = (int)listNames().size();
    if (gFocus == F_LIST) {
        switch (k.vk) {
            case VK_UP: if (gSel > 0) --gSel; else gFocus = F_LOAD; return 1;
            case VK_DOWN: if (gSel + 1 < nNames) ++gSel; else gFocus = F_FROM; return 1;
            case VK_PRIOR: gSel = std::max(0, gSel - LIST_ROWS); return 1;
            case VK_NEXT: gSel = std::max(0, std::min(nNames - 1, gSel + LIST_ROWS)); return 1;
            case VK_HOME: gSel = 0; return 1;
            case VK_END: gSel = std::max(0, nNames - 1); return 1;
            case VK_SPACE: insertField(); return 1;
            default: return 1;
        }
    }
    if (gFocus == F_DATA && (k.vk == VK_UP || k.vk == VK_DOWN) && !k.ctrl && !gRecent.empty()) {
        int n = (int)gRecent.size();
        gRecentIdx = k.vk == VK_UP ? (gRecentIdx + 1) % n : (gRecentIdx <= 0 ? n - 1 : gRecentIdx - 1);
        gData.set(fromW(gRecent[gRecentIdx]));
        return 1;
    }
    if (k.vk == VK_UP || k.vk == VK_DOWN) {
        gFocus = (gFocus + (k.vk == VK_UP ? -1 : 1) + F_COUNT) % F_COUNT;
        return 1;
    }
    if (MField* f = textField()) {
        if (editField(*f, k)) return 1;
        if (k.ctrl || k.alt) return 1;
        gTyping = true;  // a printable key: its character arrives through mChar
        return 2;
    }
    if (k.vk == VK_SPACE) act();
    else if (k.vk == VK_LEFT && gFocus > F_LOAD) gFocus--;
    else if (k.vk == VK_RIGHT && gFocus + 1 < F_COUNT) gFocus++;
    return 1;
}

bool mChar(char32_t c) {
    if (!gOn) return false;
    MField* f = textField();
    if (!f || c < 32 || c == 127) return true;
    if ((gFocus == F_FROM || gFocus == F_TO) && (c < U'0' || c > U'9')) return true;
    f->v.insert(f->v.begin() + f->cur, c);
    ++f->cur;
    return true;
}

OverlayReg reg({mActive, mKey, mChar, mDraw});

}  // namespace

void App::openMerge(Editor& e) {
    gOn = true;
    gMsg.clear();
    const Document& d = *e.doc;
    std::wstring df = mergeDataFileOf(d);
    bool newMain = gMainDoc != &d;
    gMainDoc = &d;
    if (!df.empty() && (newMain || gData.v.empty())) {
        gData.set(fromW(df));
        gLoaded = false;
    }
    if (newMain || gPdf.v.empty()) {
        std::wstring base = d.path.empty() ? L"merge" : d.path;
        std::wstring ext = extOf(base);
        if (!ext.empty()) base.resize(base.size() - ext.size());
        gPdf.set(fromW(base + (d.path.empty() ? L".pdf" : L"-merge.pdf")));
    }
    gFocus = F_DATA;
    if (!gData.v.empty() && (!gLoaded || dataPath() != gLoadedPath)) {
        loadData();
    }
    if (gLoaded) gFocus = F_LIST;
}
