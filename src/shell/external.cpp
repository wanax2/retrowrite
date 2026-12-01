// external.cpp - RetroWrite as the editor of another program (Outlook, through the VBA macro or
// the AutoHotkey script in tools/outlook):
//
//   RetroWrite.exe /wait mail.txt   a window of its own just for this file, even with RetroWrite
//                                   already running; the process ends when it closes, with exit
//                                   code 0 if saved, 3 if saved to be sent, 1 if not saved
//   RetroWrite.exe /clip            the same for the text on the clipboard: it is edited in a
//                                   temporary file and put back on the clipboard when saved
//   /html                           with /clip: the clipboard also gets HTML (bold, italic,
//                                   underline, lists, links, *markdown* marks); with /wait:
//                                   NAME.html beside the file - only the part above a quoted
//                                   thread, whose first line goes to NAME.quote
//   /to "Bob Smith"  /subject "..." shown in the title, and the fields of the quick replies
//   /noquote                        don't protect the quoted thread of a reply
//
// In this mode a .txt saves as UTF-8 text in place, paragraphs as single lines (wrapped on the
// screen only), spelling is checked as you type and again before closing, the quoted thread below a
// reply is read-only and dimmed, the looks' exit keys (F7 in WordPerfect, Alt+X in Turbo C ...) and
// Ctrl+Shift+Enter save and close in one step, Ctrl+Shift+S saves, closes and asks for the message
// to be sent; the default signature goes into a new message, a draft is kept every minute, and the
// look and window are the ones last used for e-mail. Ctrl+Shift+E (any time) is the E-MAIL box:
// signatures, quick replies and drafts.
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <ctime>
#include "app.h"
#include "fileio.h"
#include "looks.h"
#include "mailedit.h"
#include "util.h"

std::wstring rwIniPath();  // main.cpp

// ------------------------------------------------------------------ files and settings
static std::wstring emailIni(const wchar_t* key, const wchar_t* def = L"") {
    wchar_t buf[1024];
    GetPrivateProfileStringW(L"Email", key, def, buf, 1024, rwIniPath().c_str());
    return buf;
}
static int emailIniInt(const wchar_t* key, int def) {
    std::wstring v = emailIni(key);
    return v.empty() ? def : _wtoi(v.c_str());
}
static void emailIniSet(const wchar_t* key, const std::wstring& v) { WritePrivateProfileStringW(L"Email", key, v.c_str(), rwIniPath().c_str()); }

std::wstring rwDataDir(const wchar_t* sub) {
    wchar_t buf[MAX_PATH];
    std::wstring d = L".";
    if (GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH)) d = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(d.c_str(), nullptr);
    if (sub && *sub) {
        d += L"\\";
        d += sub;
        CreateDirectoryW(d.c_str(), nullptr);
    }
    return d;
}
std::wstring outlookSignatureDir() {
    wchar_t buf[MAX_PATH];
    if (!GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH)) return L"";
    return std::wstring(buf) + L"\\Microsoft\\Signatures";
}

// a text file in whatever it is written in: UTF-16 (Outlook's signatures), UTF-8, or ANSI
std::u32string readTextAny(const std::wstring& path) {
    std::string b;
    if (!readFileBytes(path, b)) return U"";
    std::u32string out;
    if (b.size() >= 2 && (unsigned char)b[0] == 0xFF && (unsigned char)b[1] == 0xFE) {
        std::wstring w;
        for (size_t i = 2; i + 1 < b.size(); i += 2) w += (wchar_t)((unsigned char)b[i] | ((unsigned char)b[i + 1] << 8));
        out = fromW(w);
    } else {
        if (b.size() >= 3 && (unsigned char)b[0] == 0xEF && (unsigned char)b[1] == 0xBB && (unsigned char)b[2] == 0xBF) b.erase(0, 3);
        bool valid = false;
        out = fromUtf8(b, &valid);
        if (!valid) out = fromCodepage(b, 1252);
    }
    std::u32string t;
    for (char32_t c : out)
        if (c != U'\r') t += c;
    while (!t.empty() && (t.back() == U'\n' || t.back() == U' ')) t.pop_back();
    return t;
}

static std::u32string paraText(const Para& p) {
    std::u32string s;
    for (const Ch& c : p.t) s += (char32_t)c.c;
    return s;
}
static std::u32string firstLetteredLine(const std::u32string& t) {
    size_t a = 0;
    while (a <= t.size()) {
        size_t b = t.find(U'\n', a);
        std::u32string l = t.substr(a, b == std::u32string::npos ? std::u32string::npos : b - a);
        for (char32_t c : l)
            if ((c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') || c >= 0xC0) return l;
        if (b == std::u32string::npos) break;
        a = b + 1;
    }
    return U"";
}

// ------------------------------------------------------------------ the command line
bool extParseArg(const std::wstring& la, App::ExternalEdit& x) {
    if (la == L"/wait" || la == L"-wait" || la == L"--wait" || la == L"/external" || la == L"--external" || la == L"-external") {
        x.on = true;
        return true;
    }
    if (la == L"/clip" || la == L"--clip" || la == L"-clip") {
        x.on = x.clip = true;
        return true;
    }
    if (la == L"/html" || la == L"--html" || la == L"-html") {
        x.html = true;
        return true;
    }
    if (la == L"/noquote" || la == L"--noquote" || la == L"-noquote") {
        x.quote = false;
        return true;
    }
    return false;
}

// /clip: the clipboard's text into a temporary file to edit
std::wstring extClipFile() {
    std::wstring text;
    if (OpenClipboard(nullptr)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) {
                text = p;
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
    }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"RetroWrite-clip-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring path = dir + L"\\Clipboard.txt";
    writeFileBytes(path, wToUtf8(text));
    return path;
}

// a look mail can be written in: a word processor or an editor (not, say, the GEM Desktop)
bool isMailLook(int id) {
    const LookInfo* l = lookById(id);
    return l && l->family != LF_EXTERNAL &&
           (std::string(l->group).find("word processors") != std::string::npos || std::string(l->group).find("editors") != std::string::npos ||
            l->id == TH_OS2E || l->id == TH_EPM || l->id == TH_DESCRIBEN || l->id == TH_WPOS2 || l->id == TH_NOTEPAD || l->id == TH_WRITE31);
}

// a look was chosen (here or in the main RetroWrite): mail is written in it from now on
void extLookChosen(int id) {
    if (!isMailLook(id)) return;
    if (const LookInfo* l = lookById(id)) emailIniSet(L"Look", utf8ToW(l->key));
}

// before the window is made: the look last chosen for writing, and the window last used for mail
void extPrepare(App& a) {
    // the look chosen last (here, or in the main RetroWrite) wins over one on the command line, so
    // a script or macro that still says /wp follows Ctrl+Shift+T too; a look on the command line, or
    // else the main RetroWrite's, is used until one has been chosen
    if (const LookInfo* l = lookByKey(emailIni(L"Look")))
        if (isMailLook(l->id)) a.set.theme = l->id;
    if (!isMailLook(a.set.theme)) a.set.theme = TH_WP;
    int w = emailIniInt(L"WinW", 0), h = emailIniInt(L"WinH", 0);
    if (w > 200 && h > 150) {
        a.set.winX = emailIniInt(L"WinX", 0);
        a.set.winY = emailIniInt(L"WinY", 0);
        a.set.winW = w;
        a.set.winH = h;
        a.set.maximized = emailIniInt(L"Maximized", 0) != 0;
    }
}

// the RetroWrite signature used for new messages ([Email] Signature=, or the first one)
std::wstring defaultSignature() {
    std::wstring dir = rwDataDir(L"Signatures"), name = emailIni(L"Signature");
    if (!name.empty() && fileExists(dir + L"\\" + name)) return dir + L"\\" + name;
    std::vector<DirEntry> v = listDir(dir, L"*.txt");
    std::sort(v.begin(), v.end(), [](const DirEntry& x, const DirEntry& y) { return lowerW(x.name) < lowerW(y.name); });
    for (const DirEntry& e : v)
        if (!e.dir && e.name[0] != L'_') return dir + L"\\" + e.name;  // _README.TXT isn't one
    return L"";
}

static void pruneDrafts() {
    std::wstring dir = rwDataDir(L"Drafts");
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    unsigned long long n = ((unsigned long long)now.dwHighDateTime << 32) | now.dwLowDateTime;
    const unsigned long long fortnight = 14ull * 24 * 3600 * 10000000ull;
    for (const DirEntry& e : listDir(dir, L"*.txt"))
        if (!e.dir && e.mtime && e.mtime + fortnight < n) DeleteFileW((dir + L"\\" + e.name).c_str());
}

// after the file is open: the e-mail settings for it
void extSetup(App& a) {
    App::ExternalEdit& x = a.ext;
    Editor* e = nullptr;
    for (auto& ed : a.eds)
        if (lowerW(ed->doc->path) == lowerW(x.path)) e = ed.get();
    if (!e) return;
    x.doc = e->doc.get();
    e->forceWrap = true;
    // plain UTF-8 text, as it came (a UTF-8 BOM stays)
    if (e->doc->fmt == FMT_TXT && e->doc->textEnc != ENC_UTF8) {
        e->doc->textEnc = ENC_UTF8;
        e->doc->bom = false;
    }
    if (spellAvailable()) a.set.liveSpell = true;  // not saved: this instance writes no settings
    std::vector<std::u32string> lines;
    for (const Para& p : e->doc->paras) lines.push_back(paraText(p));
    int q = mail::quoteStart(lines);
    x.sender = x.to.empty() ? mail::senderOf(lines, q) : x.to;
    // the quoted thread of a reply
    if (x.quote && e->doc->fmt == FMT_TXT && q >= 0) {
        while (q < 2) {  // room to type above a quote that starts the text
            e->doc->paras.insert(e->doc->paras.begin(), Para());
            ++q;
            ++e->doc->version;
        }
        e->lockFrom = q;
        x.tail.clear();
        for (int i = q; i < (int)e->doc->paras.size(); ++i) x.tail.push_back(paraText(e->doc->paras[i]));
    } else q = -1;
    // the default signature in a message with nothing written yet (and not already signed)
    std::wstring sigPath = defaultSignature();
    if (emailIniInt(L"AutoSignature", 1) && !sigPath.empty()) {
        std::u32string sig = readTextAny(sigPath), mark = firstLetteredLine(sig);
        bool written = false, signedAlready = false;
        int end = q >= 0 ? q : (int)e->doc->paras.size();
        for (int i = 0; i < end; ++i) {
            std::u32string t = paraText(e->doc->paras[i]);
            if (t.find_first_not_of(U" \t") != std::u32string::npos) written = true;
        }
        auto trimmed = [](std::u32string t) {
            while (!t.empty() && (t.back() == U' ' || t.back() == U'\t')) t.pop_back();
            size_t b = t.find_first_not_of(U" \t");
            return b == std::u32string::npos ? std::u32string() : t.substr(b);
        };
        for (int i = 0; i < end && i < (int)lines.size(); ++i)  // Outlook's own signature, above the quote
            if (!mark.empty() && trimmed(lines[i]) == trimmed(mark)) signedAlready = true;
        if (!written && !signedAlready && !sig.empty()) {
            e->moveTo(Pos{0, 0}, false);
            e->insertText(U"\n\n" + sig + (q >= 0 ? U"\n" : U""));
            if (q >= 0) {
                int added = (int)std::count(sig.begin(), sig.end(), U'\n') + 3;
                e->lockFrom = q + added;
            }
            e->doc->dirty = false;
        }
    }
    e->cur = Pos{0, 0};
    e->top = 0;
    // the draft of this message
    pruneDrafts();
    std::time_t t = std::time(nullptr);
    std::tm* lt = std::localtime(&t);
    wchar_t stamp[32] = L"draft";
    if (lt) wcsftime(stamp, 32, L"%Y-%m-%d %H%M%S", lt);
    std::u32string what = !x.subject.empty() ? x.subject : !x.sender.empty() ? U"to " + x.sender : U"message";
    std::wstring name = stamp + std::wstring(L" ") + toW(what);
    for (auto& c : name)
        if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    if (name.size() > 80) name.resize(80);
    x.draft = rwDataDir(L"Drafts") + L"\\" + name + L".txt";
}

static void putOnClipboard(App& a);

Editor* App::extEditor() {
    if (!ext.on) return nullptr;
    for (auto& e : eds)
        if (e->doc.get() == ext.doc) return e.get();
    return nullptr;
}

// spelling before it goes: true = go on, false = back to fix it (the first word is selected)
static bool spellBeforeSend(App& a, Editor& e) {
    if (!emailIniInt(L"SpellCheck", 1) || !spellAvailable()) return true;
    int end = e.lockFrom >= 0 ? e.lockFrom : (int)e.doc->paras.size();
    std::vector<std::u32string> words;
    Pos first{-1, 0};
    int firstLen = 0;
    for (int p = 0; p < end; ++p) {
        std::u32string t = paraText(e.doc->paras[p]);
        if (t.empty()) continue;
        for (const SpellErr& er : spellCheck(t)) {
            if (first.p < 0) {
                first = Pos{p, er.start};
                firstLen = er.len;
            }
            std::u32string w = t.substr(er.start, er.len);
            if (std::find(words.begin(), words.end(), w) == words.end()) words.push_back(w);
        }
    }
    if (words.empty()) return true;
    std::u32string list;
    for (size_t i = 0; i < words.size() && i < 8; ++i) list += (i ? U", " : U"") + words[i];
    if (words.size() > 8) list += U", ...";
    std::wstring msg = std::to_wstring(words.size()) + (words.size() == 1 ? L" word may be misspelled:\n\n    " : L" words may be misspelled:\n\n    ") +
                       toW(list) + L"\n\nSend it back as it is?\n\nYes: save and close.   No: go back and fix it.";
    int r = MessageBoxW((HWND)a.hwnd, msg.c_str(), L"RetroWrite - spelling", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    if (r == IDYES) return true;
    e.moveTo(first, false);
    e.moveTo(Pos{first.p, first.o + firstLen}, true);
    a.notice = U("Misspelled: ") + list;
    return false;
}

bool App::extFinish(bool sendIt) {
    if (!ext.on || ext.closing) return false;
    Editor* e = extEditor();
    if (!e) return false;
    if (!spellBeforeSend(*this, *e)) return true;
    std::wstring err;
    if (!save(*e, ext.path, err)) {
        notice = U("Can't save: ") + fromW(err);
        return true;
    }
    ext.send = sendIt;
    quit();
    return true;
}

void App::extAfterSave(Editor& e) {
    if (!ext.on || e.doc.get() != ext.doc || lowerW(e.doc->path) != lowerW(ext.path)) return;
    ext.saved = true;
    std::wstring base = ext.path;
    size_t dot = base.find_last_of(L'.'), sl = base.find_last_of(L"\\/");
    if (dot != std::wstring::npos && (sl == std::wstring::npos || dot > sl)) base.resize(dot);
    if (ext.html) {
        // /wait with a protected quote: the part above it (the macro puts it above the formatted thread)
        bool part = !ext.clip && e.lockFrom >= 0;
        std::vector<Para> ps = e.doc->paras;
        if (part) {
            ps.resize(std::min((size_t)e.lockFrom, ps.size()));
            while (!ps.empty() && ps.back().t.empty()) ps.pop_back();  // the blank lines before the quote
        }
        ext.htmlOut = mail::toHtml(ps, emailIniInt(L"Markdown", 1) != 0);
        if (!ext.clip) {
            std::string page = "<!DOCTYPE html>\r\n<html><head><meta charset=\"utf-8\"></head><body>\r\n" + ext.htmlOut + "</body></html>\r\n";
            writeFileBytes(base + L".html", page);
            if (part && !ext.tail.empty()) {
                std::u32string q;
                for (const auto& l : ext.tail) q += l + U"\n";
                writeFileBytes(base + L".quote", toUtf8(firstLetteredLine(q)));
            } else DeleteFileW((base + L".quote").c_str());
        }
    }
    if (ext.clip) putOnClipboard(*this);
}

void App::extGuard() {
    if (!ext.on || ext.tail.empty()) return;
    Editor* e = extEditor();
    if (!e) return;
    auto intact = [&]() {
        int n = (int)e->doc->paras.size(), from = n - (int)ext.tail.size();
        if (from < 0) return false;
        for (int i = 0; i < (int)ext.tail.size(); ++i)
            if (paraText(e->doc->paras[from + i]) != ext.tail[i]) return false;
        e->lockFrom = from;
        return true;
    };
    if (intact()) return;
    for (int k = 0; k < 4; ++k) {
        e->undo();
        if (intact()) {
            beep();
            notice = U("The quoted reply is read-only: type above it.");
            if (e->cur.p >= e->lockFrom) e->moveTo(Pos{std::max(0, e->lockFrom - 1), 0}, false);
            return;
        }
    }
    ext.tail.clear();  // it can't be put back: stop guarding it
    e->lockFrom = -1;
    notice = U("The quoted reply was changed; it is no longer protected.");
}

// once a second: a draft every minute while there are changes
void extTick(App& a) {
    App::ExternalEdit& x = a.ext;
    static int secs = 0;
    if (!x.on || x.draft.empty() || ++secs < 60) return;
    secs = 0;
    Editor* e = a.extEditor();
    if (!e || e->doc->version == x.draftVersion || !e->doc->dirty) return;
    x.draftVersion = e->doc->version;
    int end = e->lockFrom >= 0 ? e->lockFrom : (int)e->doc->paras.size();
    std::string out;
    if (!x.subject.empty() || !x.sender.empty()) out += "; " + toUtf8(x.subject) + (x.sender.empty() ? "" : "  (to " + toUtf8(x.sender) + ")") + "\r\n";
    for (int i = 0; i < end; ++i) out += toUtf8(paraText(e->doc->paras[i])) + "\r\n";
    writeFileBytes(x.draft, out);
}

// /clip: the saved text (and its HTML) onto the clipboard - at every save
static void putOnClipboard(App& a) {
    App::ExternalEdit& x = a.ext;
    std::string bytes;
    readFileBytes(x.path, bytes);
    if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF)
        bytes.erase(0, 3);
    std::wstring w = utf8ToW(bytes);
    std::wstring t;  // CR LF line ends for Windows programs
    for (size_t i = 0; i < w.size(); ++i) {
        if (w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r')) t += L'\r';
        t += w[i];
    }
    if (!OpenClipboard((HWND)a.hwnd)) return;
    EmptyClipboard();
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t))) {
        memcpy(GlobalLock(h), t.c_str(), (t.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        SetClipboardData(CF_UNICODETEXT, h);
    }
    if (x.html && !x.htmlOut.empty()) {
        std::string cf = mail::cfHtml(x.htmlOut);
        UINT fmt = RegisterClipboardFormatW(L"HTML Format");
        if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, cf.size() + 1)) {
            memcpy(GlobalLock(h), cf.c_str(), cf.size() + 1);
            GlobalUnlock(h);
            SetClipboardData(fmt, h);
        }
    }
    CloseClipboard();
}

// at the end: the e-mail look and window remembered; the temporary file goes
void extShutdown(App& a) {
    App::ExternalEdit& x = a.ext;
    if (!x.on) return;
    WINDOWPLACEMENT wp = {sizeof wp};
    if (a.hwnd && GetWindowPlacement((HWND)a.hwnd, &wp)) {
        RECT r = wp.rcNormalPosition;
        emailIniSet(L"WinX", std::to_wstring(r.left));
        emailIniSet(L"WinY", std::to_wstring(r.top));
        emailIniSet(L"WinW", std::to_wstring(r.right - r.left));
        emailIniSet(L"WinH", std::to_wstring(r.bottom - r.top));
        emailIniSet(L"Maximized", wp.showCmd == SW_SHOWMAXIMIZED ? L"1" : L"0");
    }
    if (!x.clip) return;
    DeleteFileW(x.path.c_str());
    std::wstring dir = x.path.substr(0, x.path.find_last_of(L'\\'));
    DeleteFileW((dir + L"\\Clipboard.bak").c_str());
    RemoveDirectoryW(dir.c_str());
}

int extExitCode(App& a) { return a.ext.saved ? (a.ext.send ? 3 : 0) : 1; }
