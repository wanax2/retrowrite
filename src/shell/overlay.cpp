// overlay.cpp - screens that work the same in every look, drawn on top of it:
//   Ctrl-Shift-L  look picker
//   Ctrl-Shift-O  RetroWrite settings (text size, font, syntax colours, Windows integration ...)
//   Ctrl-Shift-F  find in files
//   (Ctrl-Shift-R/P macros, G glossary, W word count: extras.cpp)
#include <algorithm>
#include <functional>
#include <regex>
#include "app.h"
#include "install.h"
#include "syntax.h"
#include "util.h"

#ifndef VK_F1
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_DELETE 0x2E
#define VK_F1 0x70
#endif

namespace {

const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE);
const uint8_t cInput = AT(BLACK, CYAN), cHot = AT(YELLOW, BLUE);

enum Which { O_NONE, O_PICKER, O_SETTINGS, O_FIND, O_RESULTS } gWhich = O_NONE;
int gSel = 0, gTop = 0;

// ---------------------------------------------------------------- box helper
void frame(Screen& s, int x, int y, int w, int h, const char* title) {
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    std::u32string t = U(" ") + U(title) + U(" ");
    s.text(x + (w - (int)t.size()) / 2, y, t, cFrame);
    // shadow
    for (int j = y + 1; j <= y + h && j < s.h; ++j)
        for (int i = x + w; i < x + w + 2 && i < s.w; ++i) s.attr(i, j, AT(DARKGRAY, BLACK));
    for (int i = x + 2; i < x + w && i < s.w; ++i)
        if (y + h < s.h) s.attr(i, y + h, AT(DARKGRAY, BLACK));
}

// ---------------------------------------------------------------- settings
struct Field {
    std::u32string v;
    int cur = 0;
};
bool nameEdit = false;  // editing "Your name"
Field nameField;
bool findTyping = false;
bool editField(Field& f, const Key& k);

struct Item {
    std::string label;
    std::function<std::u32string()> value;
    std::function<void(int)> change;  // +1 / -1 (Enter/Space = +1)
};

std::vector<Item> settingsItems() {
    App& A = *gApp;
    auto onoff = [](bool b) { return b ? U("On") : U("Off"); };
    std::vector<Item> v;
    v.push_back({"Look", [&A]() { return U(themeName(A.set.theme)); },
                 [&A](int d) { A.switchTheme(nextLookId(A.set.theme, d)); }});
    v.push_back({"Text size", [&A]() { return A.set.scale ? U("x") + itou(A.set.scale) : U("Automatic (x") + itou(A.zoom()) + U(")"); },
                 [&A](int d) {
                     int z = A.set.scale ? A.set.scale : A.zoom();
                     z += d;
                     A.setZoom(z < 1 ? 0 : std::min(z, 8));
                 }});
    v.push_back({"Screen", [&A]() { return A.set.fixed80 ? U("80 x 25, stretched to the window") : U("Grows with the window"); },
                 [&A](int) { A.setFixed80(!A.set.fixed80); }});
    v.push_back({"Font", [&A]() { return A.set.nineDot ? U("VGA 9-dot") : U("VGA 8-dot"); }, [&A](int) { A.setFont9(!A.set.nineDot); }});
    v.push_back({"Full screen", [&A, onoff]() { return onoff(A.set.fullscreen); }, [&A](int) { A.toggleFullscreen(); }});
    v.push_back({"Blinking cursor", [&A, onoff]() { return onoff(A.set.blink); }, [&A](int) {
                     A.set.blink = !A.set.blink;
                     A.saveSettings();
                 }});
    v.push_back({"Syntax colouring of code", [&A, onoff]() { return onoff(A.set.syntax); }, [&A](int) {
                     A.set.syntax = !A.set.syntax;
                     A.saveSettings();
                 }});
    v.push_back({"Line numbers (code looks)", [&A, onoff]() { return onoff(A.set.lineNumbers); }, [&A](int) {
                     A.set.lineNumbers = !A.set.lineNumbers;
                     A.saveSettings();
                 }});
    v.push_back({"Bracket matching", [&A, onoff]() { return onoff(A.set.bracketMatch); }, [&A](int) {
                     A.set.bracketMatch = !A.set.bracketMatch;
                     A.saveSettings();
                 }});
    v.push_back({"Regular expressions in search", [&A, onoff]() { return onoff(A.set.regexSearch); }, [&A](int) {
                     A.set.regexSearch = !A.set.regexSearch;
                     Editor::globalRegex = A.set.regexSearch;
                     for (auto& e : A.eds) e->find.regex = A.set.regexSearch;
                     for (auto& e : A.views) e->find.regex = A.set.regexSearch;
                     A.saveSettings();
                 }});
    v.push_back({"\"Edit with RetroWrite\" in Explorer", [&A, onoff]() { return onoff(A.shellRegistered()); },
                 [&A](int) {
                     if (!A.shellRegister(!A.shellRegistered())) A.beep();
                 }});
    v.push_back({"Installed (Start menu, Settings > Apps)", [onoff]() { return onoff(rwInstalled()); },
                 [&A](int) {
                     std::wstring msg;
                     bool ok = rwInstalled() ? (A.shellRegistered() && A.shellRegister(false), rwUninstall(msg)) : rwInstall(msg);
                     A.notice = fromW(msg);
                     if (!ok) A.beep();
                 }});
    v.push_back({"Replace Notepad (asks for admin)", [&A, onoff]() { return onoff(A.notepadReplaced()); },
                 [&A](int) {
                     if (!A.notepadReplace(!A.notepadReplaced())) A.beep();
                 }});
    v.push_back({"One window for all files", [&A, onoff]() { return onoff(A.set.singleInstance); }, [&A](int) {
                     A.set.singleInstance = !A.set.singleInstance;
                     A.saveSettings();
                 }});
    v.push_back({"Reopen last files at start", [&A, onoff]() { return onoff(A.set.restoreSession); }, [&A](int) {
                     A.set.restoreSession = !A.set.restoreSession;
                     A.saveSettings();
                 }});
    v.push_back({"Watch files for changes on disk", [&A, onoff]() { return onoff(A.set.watchFiles); }, [&A](int) {
                     A.set.watchFiles = !A.set.watchFiles;
                     A.saveSettings();
                 }});
    v.push_back({"Timed backup",
                 [&A]() { return A.set.backupMinutes > 0 ? U("Every ") + itou(A.set.backupMinutes) + U(" min") : U("Off"); },
                 [&A](int d) {
                     static const int steps[] = {0, 5, 10, 15, 30};
                     int i = 0, m = A.set.backupMinutes;
                     while (i < 4 && steps[i] < m) ++i;
                     if (steps[i] == m) i = (i + d + 5) % 5;
                     else if (d < 0 || m > 30) i = std::max(0, i - (m > 30 ? 0 : 1));  // between steps (INI value)
                     A.set.backupMinutes = steps[i];
                     A.saveSettings();
                 }});
    v.push_back({"Keep .BAK of the previous version", [&A, onoff]() { return onoff(A.set.keepBak); }, [&A](int) {
                     A.set.keepBak = !A.set.keepBak;
                     A.saveSettings();
                 }});
    v.push_back({"Spell check as you type", [&A, onoff]() { return onoff(A.set.liveSpell); }, [&A](int) {
                     A.set.liveSpell = !A.set.liveSpell;
                     A.saveSettings();
                 }});
    v.push_back({"Your name (revisions and comments)", [&A]() { return fromW(A.set.userName); }, [](int) {
                     nameEdit = true;
                     nameField.v = fromW(gApp->set.userName);
                     nameField.cur = (int)nameField.v.size();
                 }});
    return v;
}

void drawSettings(Screen& s) {
    auto items = settingsItems();
    int n = (int)items.size();
    int rows = std::max(3, std::min(n, s.h - 6));  // scrolls on a 25-line screen
    int w = std::min(s.w - 2, 76), h = rows + 6;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    if (gSel < gTop) gTop = gSel;
    if (gSel >= gTop + rows) gTop = gSel - rows + 1;
    gTop = std::max(0, std::min(gTop, n - rows));
    frame(s, x, y, w, h, "RetroWrite Settings");
    s.curOn = false;
    for (int r = 0; r < rows && gTop + r < n; ++r) {
        int i = gTop + r;
        bool sel = i == gSel;
        std::u32string l = U(" ") + U(items[i].label.c_str());
        while (l.size() < 38) l += U' ';
        int vx = (int)l.size();
        l += items[i].value();
        while ((int)l.size() < w - 4) l += U' ';
        s.text(x + 2, y + 2 + r, l, sel ? cHi : cText, w - 4);
        if (sel && nameEdit && items[i].label.rfind("Your name", 0) == 0) {  // being edited
            int fw = w - 4 - vx - 1;
            s.fill(x + 2 + vx, y + 2 + r, fw, 1, U' ', cInput);
            int scroll = std::max(0, nameField.cur - fw + 1);
            s.text(x + 2 + vx, y + 2 + r, nameField.v.substr(std::min((size_t)scroll, nameField.v.size())), cInput, fw);
            s.curX = x + 2 + vx + nameField.cur - scroll;
            s.curY = y + 2 + r;
            s.curOn = true;
            s.curBlock = false;
        }
    }
    if (gTop > 0) s.put(x + w - 2, y + 2, 0x25B2, cDim);
    if (gTop + rows < n) s.put(x + w - 2, y + 1 + rows, 0x25BC, cDim);
    s.text(x + 2, y + h - 2,
           nameEdit ? "Type your name   Enter keeps it   Esc cancels"
                    : "Up/Down choose   Enter/Space/Left/Right change   Esc close",
           cDim, w - 4);
}

bool settingsKey(const Key& k) {
    auto items = settingsItems();
    int n = (int)items.size();
    if (nameEdit) {
        if (k.vk == VK_ESCAPE) nameEdit = false;
        else if (k.vk == VK_RETURN) {
            std::u32string v = nameField.v;
            while (!v.empty() && v.back() == U' ') v.pop_back();
            while (!v.empty() && v[0] == U' ') v.erase(0, 1);
            if (!v.empty()) {
                gApp->set.userName = toW(v);
                gApp->saveSettings();
            }
            nameEdit = false;
        } else if (!editField(nameField, k) && !k.ctrl && !k.alt) findTyping = true;  // its character follows
        return true;
    }
    switch (k.vk) {
        case VK_UP: gSel = (gSel + n - 1) % n; break;
        case VK_DOWN: gSel = (gSel + 1) % n; break;
        case VK_HOME: gSel = 0; break;
        case VK_END: gSel = n - 1; break;
        case VK_ESCAPE: gWhich = O_NONE; break;
        case VK_RETURN: case VK_SPACE: case VK_RIGHT: items[gSel].change(1); break;
        case VK_LEFT: items[gSel].change(-1); break;
        default: break;
    }
    return true;
}

// ---------------------------------------------------------------- look picker
// looks grouped under headings - by kind (looks.cpp order) or, with Tab, by year: a timeline.
// gSel is an index into looks(); order() is the order the looks are shown in
bool gByYear = false;
std::vector<int> pickOrder() {
    const auto& v = looks();
    std::vector<int> o(v.size());
    for (int i = 0; i < (int)v.size(); ++i) o[i] = i;
    if (gByYear)
        std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return std::string(v[a].year) < std::string(v[b].year); });
    return o;
}
char32_t pickKey(int pos) { return (char32_t)(pos < 9 ? U'1' + pos : pos < 35 ? U'A' + pos - 9 : U' '); }

void drawPicker(Screen& s) {
    const auto& v = looks();
    std::vector<int> ord = pickOrder();
    int n = (int)ord.size();
    auto groupOf = [&](int i) { return gByYear ? std::string(v[i].year) : std::string(v[i].group); };
    // the rows: a blank line and a heading before each group (no blank lines when the screen is
    // short), then the looks; -1 blank, -2 - pos heading of the group at pos, pos >= 0 a look
    auto build = [&](bool spaced) {
        std::vector<int> r;
        for (int k = 0; k < n; ++k) {
            if (k == 0 || groupOf(ord[k]) != groupOf(ord[k - 1])) {
                if (spaced) r.push_back(-1);
                r.push_back(-2 - k);
            }
            r.push_back(k);
        }
        return r;
    };
    std::vector<int> rows = build(!gByYear);
    if ((int)rows.size() + 4 > s.h) rows = build(false);
    int w = gByYear ? 66 : 56, vis = std::min((int)rows.size(), std::max(3, s.h - 5)), h = vis + 5;
    int x = std::max(0, (s.w - w) / 2), y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, gByYear ? "Choose a look - by year" : "Choose a look");
    int selPos = 0;
    for (int k = 0; k < n; ++k)
        if (ord[k] == gSel) selPos = k;
    // by year: a timeline across the top, the selected look's year marked
    if (gByYear) {
        int y0 = 1976, y1 = 1997, tw = w - 8;
        std::u32string bar(tw, 0x2500);
        s.text(x + 4, y + 1, bar, cDim);
        for (int yr = y0; yr <= y1; yr += 3) {
            int px = (yr - y0) * (tw - 4) / (y1 - y0);
            std::u32string t = U(std::to_string(yr).c_str());
            s.text(x + 4 + px, y + 1, t, cDim);
        }
        int yr = std::atoi(v[gSel].year);
        int px = std::clamp((yr - y0) * (tw - 4) / (y1 - y0), 0, tw - 1);
        s.put(x + 4 + px, y + 1, 0x25BC, cHot);
    }
    static int top = 0;
    int selRow = 0;
    for (int k = 0; k < (int)rows.size(); ++k)
        if (rows[k] == selPos) selRow = k;
    if (selRow - 1 < top) top = std::max(0, selRow - 2);
    if (selRow >= top + vis) top = selRow - vis + 1;
    top = std::max(0, std::min(top, (int)rows.size() - vis));
    for (int k = 0; k < vis; ++k) {
        int r = rows[top + k], row = y + 2 + k;
        if (r == -1) continue;
        if (r <= -2) {
            s.text(x + 3, row, U(groupOf(ord[-2 - r]).c_str()), cHot, w - 6);
            continue;
        }
        int i = ord[r];
        std::u32string line = U(" ") + std::u32string(1, pickKey(r)) + U("  ") + U(v[i].name);
        while (line.size() < 38) line += U' ';
        line += gByYear ? U(v[i].group) : U(v[i].year);
        while ((int)line.size() < w - 4) line += U' ';
        s.text(x + 2, row, line, i == gSel ? cHi : cText, w - 4);
        if (v[i].id == gApp->set.theme) s.put(x + 2, row, 0x25BA, i == gSel ? cHi : cDim);
    }
    if (top > 0) s.put(x + w - 2, y + 2, 0x25B2, cDim);
    if (top + vis < (int)rows.size()) s.put(x + w - 2, y + 1 + vis, 0x25BC, cDim);
    s.text(x + 2, y + h - 2,
           gByYear ? std::u32string(U"Enter choose  Tab by kind  \x2190\x2192 year  Esc cancel")
                   : std::u32string(U"Enter choose  Tab by year  \x2190\x2192 kind  Esc cancel  Ctrl-Shift-T next"),
           cDim, w - 4);
    s.curOn = false;
}

bool pickerKey(const Key& k) {
    const auto& v = looks();
    std::vector<int> ord = pickOrder();
    int n = (int)ord.size(), pick = -1, pos = 0;
    for (int i = 0; i < n; ++i)
        if (ord[i] == gSel) pos = i;
    switch (k.vk) {
        case VK_UP: gSel = ord[(pos + n - 1) % n]; break;
        case VK_DOWN: gSel = ord[(pos + 1) % n]; break;
        case VK_HOME: gSel = ord[0]; break;
        case VK_END: gSel = ord[n - 1]; break;
        case VK_TAB:
            gByYear = !gByYear;
            gApp->setOpt("picker.byYear", gByYear);
            break;
        case VK_LEFT:
        case VK_RIGHT: {  // the first look of the previous / next group
            auto g = [&](int p) { return gByYear ? std::string(v[ord[p]].year) : std::string(v[ord[p]].group); };
            int p = pos;
            if (k.vk == VK_RIGHT) {
                while (p < n - 1 && g(p) == g(pos)) ++p;
            } else {
                while (p > 0 && g(p) == g(pos)) --p;
                std::string gg = g(p);
                while (p > 0 && g(p - 1) == gg) --p;
            }
            gSel = ord[p];
            break;
        }
        case VK_ESCAPE: gWhich = O_NONE; break;
        case VK_RETURN: pick = gSel; break;
        default:
            if (k.vk >= '1' && k.vk <= '9' && k.vk - '1' < n) pick = ord[k.vk - '1'];
            else if (k.vk >= 'A' && k.vk <= 'Z' && 9 + (k.vk - 'A') < n) pick = ord[9 + (k.vk - 'A')];
            break;
    }
    if (pick >= 0) {
        gWhich = O_NONE;
        gApp->switchTheme(v[pick].id);
    }
    return true;
}

// ---------------------------------------------------------------- find in files
Field fText, fDir, fMask{U"*.*", 3};
bool optCase = false, optWord = false, optRegex = false, optSub = true;
int fFocus = 0;  // 0 text, 1 folder, 2 mask, 3..6 options, 7 search
struct Hit {
    std::wstring path;
    int line, col, len;
    std::u32string text;
};
std::vector<Hit> hits;
std::u32string resultMsg;

bool skipName(const std::wstring& n) { return n == L"." || n == L".."; }

bool maskMatch(const std::wstring& name, const std::wstring& masks) {
    // "*.c;*.h" style, case-insensitive, * and ?
    std::wstring ln = lowerW(name);
    size_t s = 0;
    while (s <= masks.size()) {
        size_t e = masks.find_first_of(L";, ", s);
        std::wstring m = lowerW(masks.substr(s, e == std::wstring::npos ? std::wstring::npos : e - s));
        s = e == std::wstring::npos ? masks.size() + 1 : e + 1;
        if (m.empty()) continue;
        // glob
        std::function<bool(size_t, size_t)> g = [&](size_t i, size_t j) -> bool {
            if (j == m.size()) return i == ln.size();
            if (m[j] == L'*') return g(i, j + 1) || (i < ln.size() && g(i + 1, j));
            if (i < ln.size() && (m[j] == L'?' || m[j] == ln[i])) return g(i + 1, j + 1);
            return false;
        };
        if (g(0, 0)) return true;
    }
    return false;
}

void searchFile(const std::wstring& path, std::wstring& err) {
    static const wchar_t* binary[] = {L".exe", L".dll", L".obj", L".o", L".zip", L".png", L".jpg", L".gif", L".pdf",
                                      L".bmp", L".ico", L".lib", L".pdb", L".7z", L".gz", L".mp3", L".mp4", nullptr};
    std::wstring ext = extOf(path);
    for (int i = 0; binary[i]; ++i)
        if (ext == binary[i]) return;
    Document d;
    if (!loadDocument(path, d, err)) return;
    Editor e(std::make_shared<Document>(std::move(d)));
    e.find.text = fText.v;
    e.find.matchCase = optCase;
    e.find.wholeWord = optWord;
    e.find.regex = optRegex;
    e.find.backward = false;
    int perFile = 0;
    while (e.findNext()) {
        Pos a, b;
        e.selRange(a, b);
        Hit h;
        h.path = path;
        h.line = a.p;
        h.col = a.o;
        h.len = b.o - a.o;
        for (const Ch& c : e.doc->paras[a.p].t) h.text += c.c == U'\t' ? U' ' : (char32_t)c.c;
        hits.push_back(h);
        e.moveTo(Pos{a.p + 1, 0}, false);  // one hit per line
        e.endSel();
        if (a.p + 1 >= (int)e.doc->paras.size() || ++perFile > 2000 || hits.size() > 20000) break;
    }
    if (!e.find.error.empty()) resultMsg = e.find.error;
}

void runSearch() {
    hits.clear();
    resultMsg.clear();
    std::wstring dir = gApp->fullPath(toW(fDir.v.empty() ? fromW(gApp->cwd()) : fDir.v));
    std::wstring masks = toW(fMask.v.empty() ? U"*.*" : fMask.v);
    int files = 0;
    std::function<void(const std::wstring&, int)> walk = [&](const std::wstring& d, int depth) {
        if (files > 5000 || hits.size() > 20000) return;
        for (const DirEntry& de : listDir(d, L"*")) {
            if (skipName(de.name)) continue;
            std::wstring p = d + (d.empty() || d.back() == L'\\' ? L"" : L"\\") + de.name;
            if (de.dir) {
                if (optSub && depth < 12 && de.name[0] != L'.') walk(p, depth + 1);
                continue;
            }
            if (!maskMatch(de.name, masks) || de.size > 64ull * 1024 * 1024) continue;
            ++files;
            std::wstring err;
            searchFile(p, err);
        }
    };
    walk(dir, 0);
    if (resultMsg.empty())
        resultMsg = itou((long long)hits.size()) + U(" line(s) in ") + itou(files) + U(" file(s) searched");
    gWhich = O_RESULTS;
    gSel = gTop = 0;
}

void drawFind(Screen& s) {
    int w = std::min(s.w - 2, 72), h = 14;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Find in Files");
    auto field = [&](int row, const char* label, Field& f, int idx) {
        s.text(x + 2, y + row, label, fFocus == idx ? cHot : cText);
        int fx = x + 14, fw = w - 16;
        s.fill(fx, y + row, fw, 1, U' ', cInput);
        int scroll = std::max(0, f.cur - fw + 1);
        s.text(fx, y + row, f.v.substr(std::min((size_t)scroll, f.v.size())), cInput, fw);
        if (fFocus == idx) {
            s.curX = fx + f.cur - scroll;
            s.curY = y + row;
            s.curOn = true;
            s.curBlock = false;
        }
    };
    s.curOn = false;
    field(2, "Find what", fText, 0);
    field(4, "In folder", fDir, 1);
    field(6, "Files", fMask, 2);
    auto check = [&](int row, int col, const char* label, bool on, int idx) {
        std::u32string t = U(on ? "[X] " : "[ ] ") + U(label);
        s.text(x + col, y + row, t, fFocus == idx ? cHi : cText);
    };
    check(8, 2, "Match case", optCase, 3);
    check(8, 20, "Whole words", optWord, 4);
    check(9, 2, "Regular expression", optRegex, 5);
    check(9, 25, "Subfolders", optSub, 6);
    std::u32string b = U("[ Search ]");
    s.text(x + (w - (int)b.size()) / 2, y + 11, b, fFocus == 7 ? cHi : cText);
    s.text(x + 2, y + h - 1, " Tab next  Space toggles  Enter searches  Esc closes ", cFrame);
}

bool editField(Field& f, const Key& k) {
    switch (k.vk) {
        case VK_LEFT: if (f.cur > 0) --f.cur; return true;
        case VK_RIGHT: if (f.cur < (int)f.v.size()) ++f.cur; return true;
        case VK_HOME: f.cur = 0; return true;
        case VK_END: f.cur = (int)f.v.size(); return true;
        case VK_BACK: if (f.cur > 0) f.v.erase(--f.cur, 1); return true;
        case VK_DELETE: if (f.cur < (int)f.v.size()) f.v.erase(f.cur, 1); return true;
        default: break;
    }
    if ((k.ctrl && k.vk == 'V') || (k.shift && k.vk == 0x2D)) {
        std::u32string t = gApp->clipboardText();
        size_t nl = t.find_first_of(U"\r\n");
        if (nl != std::u32string::npos) t.resize(nl);
        f.v.insert(f.cur, t);
        f.cur += (int)t.size();
        return true;
    }
    return false;
}

bool findKey(const Key& k) {
    if (k.vk == VK_ESCAPE) {
        gWhich = O_NONE;
        return true;
    }
    if (k.vk == VK_TAB || k.vk == VK_DOWN || k.vk == VK_UP) {
        int d = (k.vk == VK_UP || (k.vk == VK_TAB && k.shift)) ? -1 : 1;
        fFocus = (fFocus + d + 8) % 8;
        return true;
    }
    if (k.vk == VK_RETURN) {
        if (!fText.v.empty()) runSearch();
        return true;
    }
    Field* f = fFocus == 0 ? &fText : fFocus == 1 ? &fDir : fFocus == 2 ? &fMask : nullptr;
    if (f) {
        if (editField(*f, k)) return true;
        findTyping = true;  // a printable key: its character arrives through overlayChar
        return true;
    }
    if (k.vk == VK_SPACE) {
        if (fFocus == 3) optCase = !optCase;
        if (fFocus == 4) optWord = !optWord;
        if (fFocus == 5) optRegex = !optRegex;
        if (fFocus == 6) optSub = !optSub;
        if (fFocus == 7 && !fText.v.empty()) runSearch();
    }
    return true;
}

void findChar(char32_t c) {
    Field* f = fFocus == 0 ? &fText : fFocus == 1 ? &fDir : fFocus == 2 ? &fMask : nullptr;
    if (!f || c < 32) return;
    f->v.insert(f->v.begin() + f->cur, c);
    ++f->cur;
}

void drawResults(Screen& s) {
    int w = s.w - 4, h = s.h - 4;
    int x = 2, y = 2;
    frame(s, x, y, w, h, "Find in Files - Results");
    int rows = h - 4;
    if (gSel < gTop) gTop = gSel;
    if (gSel >= gTop + rows) gTop = gSel - rows + 1;
    std::wstring base = lowerW(gApp->fullPath(toW(fDir.v.empty() ? fromW(gApp->cwd()) : fDir.v)));
    for (int r = 0; r < rows && gTop + r < (int)hits.size(); ++r) {
        const Hit& h2 = hits[gTop + r];
        std::wstring p = h2.path;
        if (lowerW(p).rfind(base, 0) == 0) p = p.substr(std::min(p.size(), base.size() + (base.back() == L'\\' ? 0 : 1)));
        std::u32string l = fromW(p) + U("(") + itou(h2.line + 1) + U("): ");
        int pre = (int)l.size();
        std::u32string t = h2.text;
        int lead = 0;
        while (lead < (int)t.size() && t[lead] == U' ') ++lead;
        l += t.substr(lead);
        bool sel = gTop + r == gSel;
        s.fill(x + 1, y + 1 + r, w - 2, 1, U' ', sel ? cHi : cText);
        s.text(x + 2, y + 1 + r, l, sel ? cHi : cText, w - 4);
        int hx = pre + h2.col - lead;
        if (!sel)
            for (int k = 0; k < h2.len && hx + k < w - 4; ++k) s.attr(x + 2 + hx + k, y + 1 + r, cHot);
    }
    s.text(x + 2, y + h - 2, resultMsg, cDim, w - 4);
    s.text(x + 2, y + h - 1, " Enter open  F new search  Esc close ", cFrame);
    s.curOn = false;
}

bool resultsKey(const Key& k) {
    int n = (int)hits.size();
    switch (k.vk) {
        case VK_ESCAPE: gWhich = O_NONE; return true;
        case VK_UP: gSel = std::max(0, gSel - 1); return true;
        case VK_DOWN: gSel = std::min(std::max(0, n - 1), gSel + 1); return true;
        case VK_PRIOR: gSel = std::max(0, gSel - 15); return true;
        case VK_NEXT: gSel = std::min(std::max(0, n - 1), gSel + 15); return true;
        case VK_HOME: gSel = 0; return true;
        case VK_END: gSel = std::max(0, n - 1); return true;
        case 'F': gWhich = O_FIND; return true;
        case VK_RETURN: {
            if (gSel < 0 || gSel >= n) return true;
            const Hit& h = hits[gSel];
            std::wstring err;
            Editor* e = gApp->open(h.path, 0, err);
            if (e) {
                e->endSel();
                e->moveTo(e->doc->clamp(Pos{h.line, h.col}), false);
                e->anchor = e->cur;
                e->selOn = true;
                e->moveTo(e->doc->clamp(Pos{h.line, h.col + h.len}), true);
                e->find.text = fText.v;
                e->find.matchCase = optCase;
                e->find.wholeWord = optWord;
                e->find.regex = optRegex;
                gWhich = O_NONE;
                gApp->theme->onActivate();
            } else gApp->beep();
            return true;
        }
        default: return true;
    }
}

}  // namespace

// ---------------------------------------------------------------- entry points used by main.cpp
bool overlayActive() { return gWhich != O_NONE; }

void App::openSettings() {
    gWhich = O_SETTINGS;
    gSel = gTop = 0;
    nameEdit = false;
}
void App::openLookPicker() {
    gWhich = O_PICKER;
    gByYear = gApp->opt("picker.byYear", 0) != 0;
    gSel = 0;
    for (int i = 0; i < (int)looks().size(); ++i)
        if (looks()[i].id == gApp->set.theme) gSel = i;
}
void App::openFindInFiles() {
    gWhich = O_FIND;
    fFocus = 0;
    if (fDir.v.empty()) {
        fDir.v = fromW(gApp->cwd());
        fDir.cur = (int)fDir.v.size();
    }
    Editor& e = gApp->ed();
    Pos a, b;
    if (e.hasSel()) {
        e.selRange(a, b);
        if (a.p == b.p && b.o - a.o < 80) {
            fText.v = e.doc->text(a, b);
            fText.cur = (int)fText.v.size();
        }
    }
}

// 0 = not for an overlay, 1 = used (swallow its character), 2 = used, but its character is wanted
int overlayKey(const Key& k) {
    findTyping = false;
    if (k.ctrl && k.shift && !k.alt) {
        if (k.vk == 'L') {
            if (gWhich == O_PICKER) gWhich = O_NONE;
            else gApp->openLookPicker();
            return true;
        }
        if (k.vk == 'O') {
            if (gWhich == O_SETTINGS) gWhich = O_NONE;
            else gApp->openSettings();
            return true;
        }
        if (k.vk == 'F') {
            if (gWhich == O_FIND || gWhich == O_RESULTS) gWhich = O_NONE;
            else gApp->openFindInFiles();
            return true;
        }
    }
    bool used = false;
    switch (gWhich) {
        case O_PICKER: used = pickerKey(k); break;
        case O_SETTINGS: used = settingsKey(k); break;
        case O_FIND: used = findKey(k); break;
        case O_RESULTS: used = resultsKey(k); break;
        default: return 0;
    }
    if (!used) return 0;
    return findTyping ? 2 : 1;
}

bool overlayChar(char32_t c) {
    if (gWhich == O_FIND) findChar(c);
    if (gWhich == O_SETTINGS && nameEdit && c >= 32 && c != 127 && nameField.v.size() < 80) {
        nameField.v.insert(nameField.v.begin() + nameField.cur, c);
        ++nameField.cur;
    }
    return gWhich != O_NONE;
}

void overlayDraw(Screen& s) {
    switch (gWhich) {
        case O_PICKER: drawPicker(s); break;
        case O_SETTINGS: drawSettings(s); break;
        case O_FIND: drawFind(s); break;
        case O_RESULTS: drawResults(s); break;
        default: break;
    }
}
