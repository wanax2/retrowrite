// emailbox.cpp - Ctrl+Shift+E, the E-MAIL box over any look: signatures (RetroWrite's own in
// %APPDATA%\RetroWrite\Signatures and Outlook's text signatures), quick replies (Templates, with
// {first} {name} {subject} {date} {time} {me} {cursor}) and the drafts kept while writing mail.
// Enter puts the one chosen into the document; the files are plain text, edited with any editor
// (O opens the folder).
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <ctime>
#include "app.h"
#include "mailedit.h"
#include "util.h"

std::wstring rwDataDir(const wchar_t* sub);        // external.cpp
std::wstring outlookSignatureDir();
std::u32string readTextAny(const std::wstring& path);
std::wstring rwIniPath();  // main.cpp

namespace {

struct Item {
    std::u32string label;
    std::wstring path;
    unsigned long long mtime = 0;
};

bool gOpen = false;
int gTab = 0;  // 0 signatures, 1 quick replies, 2 drafts
int gSel = 0, gTop = 0;
std::vector<Item> gItems;
std::u32string gMsg;

const char32_t* kTabs[] = {U"Signatures", U"Quick replies", U"Drafts"};

std::wstring folderOf(int tab) { return rwDataDir(tab == 0 ? L"Signatures" : tab == 1 ? L"Templates" : L"Drafts"); }

std::u32string stem(const std::wstring& name) {
    std::wstring s = name;
    size_t d = s.find_last_of(L'.');
    if (d != std::wstring::npos) s.resize(d);
    return fromW(s);
}

void samples() {
    // the first time: a quick reply to show the fields, and a note in each folder
    std::wstring t = rwDataDir(L"Templates");
    if (listDir(t, L"*.txt").empty()) {
        writeFileBytes(t + L"\\Thanks.txt", "Hi {first},\r\n\r\nThank you - {cursor}\r\n\r\nBest regards,\r\n{me}\r\n");
        writeFileBytes(t + L"\\Will follow up.txt",
                       "Hi {first},\r\n\r\nThanks for your message about {subject}. I'll look into it and get back to you by {cursor}.\r\n");
    }
    std::wstring s = rwDataDir(L"Signatures");
    if (GetFileAttributesW((s + L"\\_README.TXT").c_str()) == INVALID_FILE_ATTRIBUTES)
        writeFileBytes(s + L"\\_README.TXT",
                       "Put each signature in a .txt file here (for example \"Work.txt\").\r\n"
                       "The first one alphabetically, or the one marked with D in the E-MAIL box\r\n"
                       "(Ctrl+Shift+E), goes into new messages written in RetroWrite.\r\n"
                       "Outlook's own text signatures are listed too.\r\n");
}

void reload() {
    gItems.clear();
    samples();
    std::wstring dir = folderOf(gTab);
    for (const DirEntry& e : listDir(dir, L"*.txt")) {
        if (e.dir || e.name[0] == L'_') continue;
        gItems.push_back({stem(e.name), dir + L"\\" + e.name, e.mtime});
    }
    if (gTab == 2) std::sort(gItems.begin(), gItems.end(), [](const Item& a, const Item& b) { return a.mtime > b.mtime; });
    else std::sort(gItems.begin(), gItems.end(), [](const Item& a, const Item& b) { return lowerW(toW(a.label)) < lowerW(toW(b.label)); });
    if (gTab == 0) {
        std::wstring od = outlookSignatureDir();
        if (!od.empty())
            for (const DirEntry& e : listDir(od, L"*.txt"))
                if (!e.dir) gItems.push_back({stem(e.name) + U"  (Outlook)", od + L"\\" + e.name, e.mtime});
    }
    gSel = std::clamp(gSel, 0, std::max(0, (int)gItems.size() - 1));
    gTop = 0;
}

std::u32string itemText(const Item& it) {
    std::u32string t = readTextAny(it.path);
    if (gTab == 2 && t.size() > 2 && t[0] == U';' && t[1] == U' ') {  // a draft's first line: what it was
        size_t nl = t.find(U'\n');
        t = nl == std::u32string::npos ? U"" : t.substr(nl + 1);
    }
    return t;
}

std::u32string defaultSigName() {
    wchar_t buf[512];
    GetPrivateProfileStringW(L"Email", L"Signature", L"", buf, 512, rwIniPath().c_str());
    return fromW(buf);
}

// a quick reply with its fields filled in for this message
std::u32string filled(const std::u32string& t0, int* cursor) {
    App& a = *gApp;
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    char d[32] = "", tm[16] = "";
    if (lt) {
        std::strftime(d, sizeof d, "%B %d, %Y", lt);
        std::strftime(tm, sizeof tm, "%H:%M", lt);
    }
    std::u32string name = a.ext.sender;
    size_t ltp = name.find(U'<');
    if (ltp != std::u32string::npos && ltp > 0) name = name.substr(0, ltp);
    while (!name.empty() && name.back() == U' ') name.pop_back();
    std::map<std::u32string, std::u32string> f = {{U"first", a.ext.sender.empty() ? U"there" : mail::firstName(a.ext.sender)},
                                                  {U"name", name},
                                                  {U"subject", a.ext.subject},
                                                  {U"date", fromUtf8(d)},
                                                  {U"time", fromUtf8(tm)},
                                                  {U"me", fromW(a.set.userName)}};
    return mail::fillTemplate(t0, f, cursor);
}

void insertChosen() {
    if (gItems.empty()) return;
    App& a = *gApp;
    Editor& e = a.ed();
    const Item& it = gItems[gSel];
    std::u32string text = itemText(it);
    int cursor = -1;
    if (gTab == 1) text = filled(text, &cursor);
    // never into a reply's quoted thread: just above it
    if (e.lockFrom >= 0 && e.cur.p >= e.lockFrom) e.moveTo(Pos{std::max(0, e.lockFrom - 1), 0}, false);
    e.selOn = false;
    if (gTab == 0) {
        // a signature: on lines of its own after the text of the paragraph
        e.lineEnd(false);
        if (!e.doc->paras[e.cur.p].t.empty()) text = U"\n\n" + text;
    }
    Pos start = e.cur;
    e.insertText(text);
    if (cursor >= 0) {
        // put the cursor where {cursor} was
        e.moveTo(start, false);
        for (int i = 0; i < cursor; ++i) e.right(false);
    }
    gOpen = false;
}

bool active() { return gOpen; }

void draw(Screen& s) {
    if (!gOpen) return;
    uint8_t cBox = AT(BLACK, LIGHTGRAY), cTitle = AT(WHITE, LIGHTGRAY), cSel = AT(WHITE, BLUE), cTab = AT(BLACK, CYAN),
            cTabOn = AT(WHITE, BLACK), cDim = AT(DARKGRAY, LIGHTGRAY), cPrev = AT(BLACK, WHITE);
    int w = std::min(s.w - 2, 78), h = std::min(s.h - 2, 22);
    int x = (s.w - w) / 2, y = (s.h - h) / 2;
    s.fill(x, y, w, h, U' ', cBox);
    s.box(x, y, w, h, cBox, true);
    s.text(x + (w - 10) / 2, y, " E-MAIL ", cTitle);
    s.shadow(x, y, w, h);
    // the tabs
    int tx = x + 2;
    for (int i = 0; i < 3; ++i) {
        std::u32string t = U" " + std::u32string(kTabs[i]) + U" ";
        s.text(tx, y + 1, t, i == gTab ? cTabOn : cTab);
        tx += (int)t.size() + 1;
    }
    App& a = *gApp;
    if (!a.ext.subject.empty() || !a.ext.sender.empty()) {
        std::u32string info = (a.ext.sender.empty() ? U"" : U"To " + mail::firstName(a.ext.sender)) +
                              (a.ext.subject.empty() ? U"" : U"  \x2502  " + a.ext.subject);
        s.text(tx + 2, y + 1, info, cDim, x + w - tx - 4);
    }
    // the list on the left, the text of the one chosen on the right
    int lw = std::min(28, w / 3), rows = h - 6;
    int ly = y + 3;
    if (gSel < gTop) gTop = gSel;
    if (gSel >= gTop + rows) gTop = gSel - rows + 1;
    std::u32string def = defaultSigName();
    if (gItems.empty()) {
        const char* none = gTab == 0 ? "No signatures yet." : gTab == 1 ? "No quick replies yet." : "No drafts.";
        s.text(x + 2, ly, none, cDim, lw);
        s.text(x + 2, ly + 2, gTab == 2 ? "Drafts are kept every" : "O opens the folder:", cDim, lw);
        s.text(x + 2, ly + 3, gTab == 2 ? "minute while you write." : "add .txt files there.", cDim, lw);
    }
    for (int r = 0; r < rows && gTop + r < (int)gItems.size(); ++r) {
        int i = gTop + r;
        std::u32string l = gItems[i].label;
        if (gTab == 0 && !def.empty() && fromW(fileNameOf(gItems[i].path)) == def) l = U"* " + l;
        bool on = i == gSel;
        if (on) s.fill(x + 1, ly + r, lw + 1, 1, U' ', cSel);
        s.text(x + 2, ly + r, l, on ? cSel : cBox, lw - 1);
    }
    int px = x + lw + 3, pw = w - lw - 5;
    s.fill(px, ly, pw, rows, U' ', cPrev);
    if (!gItems.empty()) {
        std::u32string t = itemText(gItems[gSel]);
        if (gTab == 1) t = filled(t, nullptr);
        int row = 0;
        size_t a0 = 0;
        while (a0 <= t.size() && row < rows) {
            size_t b = t.find(U'\n', a0);
            std::u32string line = t.substr(a0, b == std::u32string::npos ? std::u32string::npos : b - a0);
            // wrap long lines in the preview
            do {
                s.text(px + 1, ly + row, line.substr(0, pw - 2), cPrev, pw - 2);
                line = line.size() > (size_t)(pw - 2) ? line.substr(pw - 2) : U"";
                ++row;
            } while (!line.empty() && row < rows);
            if (b == std::u32string::npos) break;
            a0 = b + 1;
        }
    }
    std::u32string keys = gTab == 0 ? U"Enter insert   D default for new mail   O folder   Tab next list   Esc"
                                    : U"Enter insert   O open the folder   Tab next list   Esc close";
    s.text(x + 2, y + h - 2, gMsg.empty() ? keys : gMsg, gMsg.empty() ? cDim : cTitle, w - 4);
}

int key(const Key& k) {
    if (!gOpen) {
        if (k.ctrl && k.shift && !k.alt && k.vk == 'E') {
            gOpen = true;
            gMsg.clear();
            reload();
            return 1;
        }
        return 0;
    }
    gMsg.clear();
    int n = (int)gItems.size();
    switch (k.vk) {
        case VK_ESCAPE: gOpen = false; return 1;
        case 'E':
            if (k.ctrl && k.shift) gOpen = false;
            return 1;
        case VK_TAB:
        case VK_RIGHT:
        case VK_LEFT:
            gTab = (gTab + ((k.vk == VK_LEFT || (k.vk == VK_TAB && k.shift)) ? 2 : 1)) % 3;
            gSel = 0;
            reload();
            return 1;
        case VK_UP: if (gSel > 0) --gSel; return 1;
        case VK_DOWN: if (gSel + 1 < n) ++gSel; return 1;
        case VK_PRIOR: gSel = std::max(0, gSel - 10); return 1;
        case VK_NEXT: gSel = std::max(0, std::min(n - 1, gSel + 10)); return 1;
        case VK_HOME: gSel = 0; return 1;
        case VK_END: gSel = std::max(0, n - 1); return 1;
        case VK_RETURN: insertChosen(); return 1;
        case 'O': {
            std::wstring dir = folderOf(gTab);
            ShellExecuteW((HWND)gApp->hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            gMsg = U"The folder is open: add or change .txt files, then Tab here to see them.";
            return 1;
        }
        case 'D':
            if (gTab == 0 && n && gItems[gSel].label.find(U"(Outlook)") == std::u32string::npos) {
                WritePrivateProfileStringW(L"Email", L"Signature", fileNameOf(gItems[gSel].path).c_str(), rwIniPath().c_str());
                gMsg = U"New messages start with this signature.";
            } else if (gTab == 0)
                gMsg = U"Outlook adds its own signatures; choose one of RetroWrite's.";
            return 1;
        case VK_DELETE:
            if (gTab == 2 && n) {  // drafts can go
                DeleteFileW(gItems[gSel].path.c_str());
                reload();
            }
            return 1;
        default: return 1;  // everything else is swallowed while the box is open
    }
}

bool ch(char32_t) { return true; }

OverlayReg regEmail({active, key, ch, draw});

}  // namespace
