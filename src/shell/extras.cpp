// extras.cpp - keystroke macros, glossary, timed backup, word count, live spelling (1.7)
//
// Global keys (every look):
//   Ctrl-Shift-R  start recording a keystroke macro (asks for a name) / stop and save it
//   Ctrl-Shift-P  play a macro (list: Enter plays, digits = repeat count, Del deletes)
//   Ctrl-Shift-G  glossary: expands the word before the cursor when it is an entry's name,
//                 otherwise opens the list (Enter inserts, Ins defines from the block, Del deletes)
//   Ctrl-Shift-W  word count of the document or the marked block, and the document's word goal
// Files (all under %APPDATA%\RetroWrite):
//   macros\NAME.rwm     one event per line, UTF-8 text (see writeMacro)
//   glossary\NAME.rtf   one RTF file per entry (bold / underline / italic kept)
//   backup\...          timed backups (+ .info sidecar with the original path); left-overs from
//                       a crash are offered for recovery at the next start
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include "app.h"
#include "syntax.h"
#include "util.h"

// hooks used by main.cpp (declared there)
void extrasDrawAlways(Screen& s);
void extrasBeforeSave(const std::wstring& path);
void extrasSaved(const Document& d);
void extrasShutdown();
void extrasStartup();
// tests point this at a scratch folder
std::wstring gExtrasDirOverride;

namespace {

// ================================================================== small helpers
std::wstring baseDir() {
    if (!gExtrasDirOverride.empty()) {
        CreateDirectoryW(gExtrasDirOverride.c_str(), nullptr);
        return gExtrasDirOverride;
    }
    static std::wstring dir;
    if (dir.empty()) {
        wchar_t buf[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) dir = std::wstring(buf) + L"\\RetroWrite";
        else dir = L"RetroWrite";
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}
std::wstring subDir(const wchar_t* name) {
    std::wstring d = baseDir() + L"\\" + name;
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

char32_t lowerC(char32_t c) {
    if (c < 0x80) return (c >= U'A' && c <= U'Z') ? c + 32 : c;
    if (c < 0x10000) return (char32_t)towlower((wint_t)c);
    return c;
}
std::u32string lower32(std::u32string s) {
    for (char32_t& c : s) c = lowerC(c);
    return s;
}
bool sameName(const std::u32string& a, const std::u32string& b) { return lower32(a) == lower32(b); }

// names -> file names: characters Windows doesn't allow (and %) become %XX; device names are escaped too
std::wstring fileSafe(const std::u32string& name) {
    static const char32_t* bad = U"\\/:*?\"<>|%";
    std::u32string up;
    for (char32_t c : name) up += (c < 0x80 && c >= U'a' && c <= U'z') ? c - 32 : c;
    static const char* dev[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
                                "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    bool isDev = false;
    for (const char* d : dev)
        if (up == U(d)) isDev = true;
    std::u32string out;
    for (size_t i = 0; i < name.size(); ++i) {
        char32_t c = name[i];
        bool esc = c < 32 || std::char_traits<char32_t>::find(bad, 10, c) || (isDev && i == 0) ||
                   (i + 1 == name.size() && (c == U'.' || c == U' '));
        if (esc && c < 256) {
            char b[8];
            snprintf(b, sizeof b, "%%%02X", (unsigned)c);
            out += U(b);
        } else out += c;
    }
    return toW(out);
}
std::u32string fromFileSafe(const std::wstring& f) {
    std::u32string s = fromW(f), out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == U'%' && i + 2 < s.size() + 0 && isxdigit((int)s[i + 1]) && isxdigit((int)s[i + 2])) {
            char b[3] = {(char)s[i + 1], (char)s[i + 2], 0};
            out += (char32_t)strtol(b, nullptr, 16);
            i += 2;
        } else out += s[i];
    }
    return out;
}

// files in dir matching *ext (name without the extension)
std::vector<std::wstring> filesIn(const std::wstring& dir, const std::wstring& ext) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*" + ext).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring n = fd.cFileName;
        if (n.size() > ext.size() && lowerW(n.substr(n.size() - ext.size())) == lowerW(ext))
            out.push_back(n.substr(0, n.size() - ext.size()));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

bool exists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

void sortNames(std::vector<std::u32string>& v) {
    std::sort(v.begin(), v.end(), [](const std::u32string& a, const std::u32string& b) { return lower32(a) < lower32(b); });
}

std::u32string withCommas(long long v) {
    std::u32string s = itou(v < 0 ? -v : v), out;
    int n = 0;
    for (size_t i = s.size(); i-- > 0;) {
        out.insert(out.begin(), s[i]);
        if (++n % 3 == 0 && i > 0) out.insert(out.begin(), U',');
    }
    return v < 0 ? U"-" + out : out;
}

void invalidate() {
    if (gApp && gApp->hwnd) InvalidateRect((HWND)gApp->hwnd, nullptr, FALSE);
}

// ================================================================== macros
enum EvKind : uint8_t { EV_KEY, EV_CHAR, EV_TYPE, EV_PLAY };
struct MEv {
    EvKind kind = EV_KEY;
    Key k;
    char32_t c = 0;
    std::u32string name;  // EV_PLAY
    int times = 1;
};

struct MacroState {
    bool rec = false;
    std::u32string recName;
    std::vector<MEv> buf;
    unsigned session = 0;
    bool inKey = false;     // a live key / character is being given to the look
    int depth = 0;          // playback nesting
    std::vector<std::u32string> stack;
    long budget = 0;
    bool overflow = false;
} M;
const size_t kMaxRecord = 200000;
const long kMaxPlay = 1000000;
const int kMaxDepth = 8;

#ifndef VK_F24
#define VK_F24 0x87
#endif
struct KeyName {
    int vk;
    const char* name;
};
const KeyName kKeyNames[] = {
    {VK_RETURN, "Enter"}, {VK_ESCAPE, "Esc"}, {VK_TAB, "Tab"}, {VK_BACK, "Backspace"}, {VK_SPACE, "Space"},
    {VK_LEFT, "Left"}, {VK_RIGHT, "Right"}, {VK_UP, "Up"}, {VK_DOWN, "Down"}, {VK_HOME, "Home"}, {VK_END, "End"},
    {VK_PRIOR, "PgUp"}, {VK_NEXT, "PgDn"}, {VK_INSERT, "Ins"}, {VK_DELETE, "Del"}, {VK_MULTIPLY, "Num*"},
    {VK_ADD, "Num+"}, {VK_SUBTRACT, "Num-"}, {VK_DECIMAL, "Num."}, {VK_DIVIDE, "Num/"}, {VK_PAUSE, "Pause"},
    {VK_CLEAR, "Clear"}, {VK_CANCEL, "Break"}, {VK_SNAPSHOT, "PrtSc"},
};

std::string keyName(const Key& k) {
    std::string s;
    if (k.ctrl) s += "Ctrl+";
    if (k.alt) s += "Alt+";
    if (k.shift) s += "Shift+";
    int vk = k.vk;
    for (const KeyName& n : kKeyNames)
        if (n.vk == vk) return s + n.name;
    char b[16];
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) b[0] = (char)vk, b[1] = 0;
    else if (vk >= VK_F1 && vk <= VK_F24) snprintf(b, sizeof b, "F%d", vk - VK_F1 + 1);
    else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) snprintf(b, sizeof b, "Num%d", vk - VK_NUMPAD0);
    else snprintf(b, sizeof b, "#%02X", vk & 0xFF);
    return s + b;
}

bool parseKey(std::string s, Key& k) {
    k = Key{};
    for (bool more = true; more;) {
        more = false;
        const char* mods[] = {"Ctrl+", "Alt+", "Shift+"};
        for (int i = 0; i < 3; ++i) {
            size_t n = strlen(mods[i]);
            if (s.size() > n && _strnicmp(s.c_str(), mods[i], n) == 0) {
                (i == 0 ? k.ctrl : i == 1 ? k.alt : k.shift) = true;
                s = s.substr(n);
                more = true;
            }
        }
    }
    for (const KeyName& n : kKeyNames)
        if (_stricmp(s.c_str(), n.name) == 0) {
            k.vk = n.vk;
            return true;
        }
    if (s.size() == 1 && isalnum((unsigned char)s[0])) {
        k.vk = toupper((unsigned char)s[0]);
        return true;
    }
    if (s.size() >= 2 && (s[0] == 'F' || s[0] == 'f') && isdigit((unsigned char)s[1])) {
        int n = atoi(s.c_str() + 1);
        if (n < 1 || n > 24) return false;
        k.vk = VK_F1 + n - 1;
        return true;
    }
    if (s.size() == 4 && _strnicmp(s.c_str(), "Num", 3) == 0 && isdigit((unsigned char)s[3])) {
        k.vk = VK_NUMPAD0 + (s[3] - '0');
        return true;
    }
    if (s.size() >= 2 && s[0] == '#') {
        k.vk = (int)strtol(s.c_str() + 1, nullptr, 16);
        return k.vk > 0 && k.vk < 256;
    }
    return false;
}

// the key that types c on this keyboard without Ctrl/Alt (false: none)
bool typedKeyFor(char32_t c, Key& k) {
    if (c >= 0x10000 || c < 32) return false;
    SHORT r = VkKeyScanW((WCHAR)c);
    if (r == -1) return false;
    int mods = HIBYTE(r);
    if (mods & 6) return false;
    k = Key{};
    k.vk = LOBYTE(r);
    k.shift = (mods & 1) != 0;
    return true;
}

std::wstring macroPath(const std::u32string& name) { return subDir(L"macros") + L"\\" + fileSafe(name) + L".rwm"; }

std::string macroText(const std::u32string& name, const std::vector<MEv>& ev) {
    std::string out = "; RetroWrite keystroke macro \"" + toUtf8(name) + "\"\r\n";
    out += "; KEY Ctrl+Alt+Shift+name   a key (Enter Esc Tab Backspace Space Left ... F1..F24 A..Z 0..9 #hex)\r\n";
    out += "; TYPE text   typed text (each character with its key); CHAR U+hex   a character alone\r\n";
    out += "; PLAY name [times]   another macro\r\n";
    std::u32string run;
    auto flush = [&]() {
        if (!run.empty()) out += "TYPE " + toUtf8(run) + "\r\n";
        run.clear();
    };
    for (const MEv& e : ev) {
        if (e.kind == EV_TYPE) {
            run += e.c;
            continue;
        }
        flush();
        char b[32];
        switch (e.kind) {
            case EV_KEY: out += "KEY " + keyName(e.k) + "\r\n"; break;
            case EV_CHAR:
                snprintf(b, sizeof b, "CHAR U+%04X\r\n", (unsigned)e.c);
                out += b;
                break;
            case EV_PLAY:
                out += "PLAY " + toUtf8(e.name) + (e.times > 1 ? " " + std::to_string(e.times) : std::string()) + "\r\n";
                break;
            default: break;
        }
    }
    flush();
    return out;
}

std::vector<MEv> parseMacro(const std::string& text) {
    std::vector<MEv> ev;
    size_t s = 0;
    while (s < text.size()) {
        size_t e = text.find('\n', s);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(s, e - s);
        s = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 3 && (unsigned char)line[0] == 0xEF) line = line.substr(3);  // BOM
        if (line.empty() || line[0] == ';') continue;
        size_t sp = line.find(' ');
        std::string cmd = line.substr(0, sp), arg = sp == std::string::npos ? std::string() : line.substr(sp + 1);
        MEv m;
        if (_stricmp(cmd.c_str(), "TYPE") == 0) {
            for (char32_t c : fromUtf8(arg)) {
                m.kind = EV_TYPE;
                m.c = c;
                m.k = Key{};
                if (!typedKeyFor(c, m.k)) m.k.vk = 0;
                ev.push_back(m);
            }
        } else if (_stricmp(cmd.c_str(), "KEY") == 0) {
            while (!arg.empty() && arg.back() == ' ') arg.pop_back();
            m.kind = EV_KEY;
            if (parseKey(arg, m.k)) ev.push_back(m);
        } else if (_stricmp(cmd.c_str(), "CHAR") == 0) {
            const char* p = arg.c_str();
            if (_strnicmp(p, "U+", 2) == 0) p += 2;
            m.kind = EV_CHAR;
            m.c = (char32_t)strtoul(p, nullptr, 16);
            if (m.c) ev.push_back(m);
        } else if (_stricmp(cmd.c_str(), "PLAY") == 0) {
            while (!arg.empty() && arg.back() == ' ') arg.pop_back();
            size_t ls = arg.rfind(' ');
            m.kind = EV_PLAY;
            m.times = 1;
            if (ls != std::string::npos && arg.find_first_not_of("0123456789", ls + 1) == std::string::npos) {
                m.times = std::max(1, atoi(arg.c_str() + ls + 1));
                arg.resize(ls);
            }
            m.name = fromUtf8(arg);
            if (!m.name.empty()) ev.push_back(m);
        }
    }
    return ev;
}

void recordKey(const Key& k) {
    if (M.buf.size() >= kMaxRecord) return;
    MEv e;
    e.kind = EV_KEY;
    e.k = k;
    M.buf.push_back(e);
}
void recordChar(char32_t c) {
    if (M.buf.size() >= kMaxRecord) return;
    // a plain key followed by the character it types: one "typed" event
    if (!M.buf.empty() && M.buf.back().kind == EV_KEY) {
        MEv& b = M.buf.back();
        Key t;
        if (!b.k.ctrl && !b.k.alt && typedKeyFor(c, t) && t.vk == b.k.vk && t.shift == b.k.shift) {
            b.kind = EV_TYPE;
            b.c = c;
            return;
        }
    }
    MEv e;
    e.kind = EV_CHAR;
    e.c = c;
    M.buf.push_back(e);
}

Screen& scratchScreen() {
    static Screen s;
    if (s.w != gApp->cols || s.h != gApp->rows) s.resize(std::max(1, gApp->cols), std::max(1, gApp->rows));
    return s;
}

// ================================================================== glossary
struct GEntry {
    std::u32string name;
    Frag text;
};
std::map<std::u32string, GEntry> G;  // by lower-case name
bool gLoaded = false;

std::wstring glossPath(const std::u32string& name) { return subDir(L"glossary") + L"\\" + fileSafe(name) + L".rtf"; }

void loadGlossary() {
    if (gLoaded) return;
    gLoaded = true;
    G.clear();
    std::wstring dir = subDir(L"glossary");
    for (const std::wstring& f : filesIn(dir, L".rtf")) {
        std::string raw;
        std::vector<Para> ps;
        if (!readFileBytes(dir + L"\\" + f + L".rtf", raw) || !parseRtf(raw, ps)) continue;
        if (ps.empty()) ps.resize(1);
        GEntry g;
        g.name = fromFileSafe(f);
        g.text = ps;
        G[lower32(g.name)] = g;
    }
}

// keep text and character formatting only (no tables, tab sets, notes, comments or deletions)
Frag cleanFrag(const Frag& f) {
    Frag out;
    for (const Para& P : f) {
        Para q;
        q.align = P.align;
        q.indL = P.indL;
        q.indR = P.indR;
        q.style = P.style < STY_BUILTIN ? P.style : 0;
        for (const Ch& c : P.t) {
            if (isSpecialChar(c.c) || (c.a & A_DEL)) continue;
            q.t.push_back(Ch(c.c, (uint8_t)(c.a & A_FORMAT)));
        }
        out.push_back(q);
    }
    if (out.empty()) out.resize(1);
    return out;
}

const GEntry* glossFind(const std::u32string& name) {
    loadGlossary();
    auto it = G.find(lower32(name));
    return it == G.end() ? nullptr : &it->second;
}

// the word right before the cursor: [s, cur.o)
std::u32string wordBefore(const Editor& e, int& s) {
    const auto& t = e.doc->paras[e.cur.p].t;
    int o = std::min(e.cur.o, (int)t.size());
    s = o;
    while (s > 0 && Editor::isWordChar(t[s - 1].c) && !(t[s - 1].a & A_DEL)) --s;
    std::u32string w;
    for (int i = s; i < o; ++i) w += (char32_t)t[i].c;
    return w;
}

// ================================================================== word count
bool isSpaceC(char32_t c) {
    return c == U' ' || c == U'\t' || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200B) || c == 0x202F;
}
inline bool wordCharFast(char32_t c) {
    if (c < 0x80) return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == U'_';
    return Editor::isWordChar(c);
}

void countRange(const Document& d, Pos a, Pos b, App::WordStats& st) {
    for (int p = a.p; p <= b.p && p < (int)d.paras.size(); ++p) {
        const auto& t = d.paras[p].t;
        int s = p == a.p ? a.o : 0, e = p == b.p ? std::min(b.o, (int)t.size()) : (int)t.size();
        bool inWord = false, alnum = false, any = false;
        for (int i = s; i < e; ++i) {
            const Ch& ch = t[i];
            if (ch.a & A_DEL) continue;
            char32_t c = ch.c;
            if (c >= NOTE_BASE && c < 0x120000) continue;  // isSpecialChar
            ++st.chars;
            if (isSpaceC(c)) {
                if (inWord && alnum) ++st.words;
                inWord = alnum = false;
                continue;
            }
            ++st.charsNoSpace;
            any = true;
            inWord = true;
            if (!alnum && wordCharFast(c)) alnum = true;
        }
        if (inWord && alnum) ++st.words;
        if (any) ++st.paras;
    }
}

struct WCCache {
    const Document* d = nullptr;
    int ver = -1;
    Pos a, b;
    bool block = false;
    size_t nlines = 0;
    int width = -1;
    App::WordStats st;
} wcDoc, wcBlock;

App::WordStats statsFor(Editor& e, bool block, Pos a, Pos b, WCCache& c) {
    e.ensureLayout();
    const Document& d = *e.doc;
    if (c.d == &d && c.ver == d.version && c.block == block && c.a == a && c.b == b && c.nlines == e.lay.lines.size() &&
        c.width == e.lp.width)
        return c.st;
    App::WordStats st;
    countRange(d, a, b, st);
    const auto& L = e.lay.lines;
    if (!L.empty()) {
        int l0 = 0, l1 = (int)L.size() - 1;
        if (block) {
            l0 = std::max(0, e.lay.lineOf(a));
            Pos bb = b;
            if (bb.o == 0 && bb.p > a.p) bb = Pos{bb.p - 1, (int)d.paras[bb.p - 1].t.size()};
            l1 = std::max(l0, e.lay.lineOf(bb));
        }
        for (int i = l0; i <= l1 && i < (int)L.size(); ++i)
            if (L[i].kind == LK_TEXT) ++st.lines;
        st.pages = block ? L[std::min(l1, (int)L.size() - 1)].page - L[l0].page + 1 : e.lay.pages();
    } else st.pages = 1;
    c.d = &d;
    c.ver = d.version;
    c.block = block;
    c.a = a;
    c.b = b;
    c.nlines = L.size();
    c.width = e.lp.width;
    c.st = st;
    return st;
}

// ================================================================== live spelling
struct SpellCache {
    std::unordered_map<unsigned long long, std::vector<SpellErr>> map;
    unsigned long long windowStart = 0;
    int doneInWindow = 0;
    bool pending = false, timer = false;
    std::vector<SpellErr> filtered;  // cursor paragraph without the word being typed
} SC;
const UINT_PTR kSpellTimer = 0x5E11;

unsigned long long paraHash(const Para& P) {
    unsigned long long h = 1469598103934665603ull;
    for (const Ch& c : P.t) {
        unsigned v = (unsigned)c.c | ((c.a & A_DEL) ? 0x80000000u : 0);
        h = (h ^ v) * 1099511628211ull;
    }
    return h ^ (P.t.size() * 0x9E3779B97F4A7C15ull);
}

void CALLBACK spellTimerProc(HWND h, UINT, UINT_PTR id, DWORD) {
    KillTimer(h, id);
    SC.timer = false;
    invalidate();
}

// ================================================================== timed backup
struct BRec {
    std::weak_ptr<Document> doc;
    const Document* raw = nullptr;
    std::wstring file;   // the backup (its .info sidecar is file + ".info")
    int version = -1;
};
std::vector<BRec> gBk;
int gSecs = 0;

void removeBackupFiles(const std::wstring& file) {
    DeleteFileW(file.c_str());
    DeleteFileW((file + L".info").c_str());
}

unsigned hash32(const std::wstring& s) {
    unsigned h = 2166136261u;
    for (wchar_t c : lowerW(s)) h = (h ^ (unsigned)c) * 16777619u;
    return h;
}

std::wstring nowStamp() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t b[64];
    swprintf(b, 64, L"%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return b;
}

bool backupDoc(const std::shared_ptr<Document>& dp, BRec* rec) {
    Document& d = *dp;
    std::wstring title = d.path.empty() ? L"Untitled-" + std::to_wstring(d.number) : fileNameOf(d.path);
    FileFmt fmt = d.fmt != FMT_NONE ? d.fmt : d.path.empty() ? FMT_DOCX : fmtFromExt(extOf(d.path));
    std::wstring stem = title, ext;
    size_t dot = title.rfind(L'.');
    if (dot != std::wstring::npos && dot > 0) {
        stem = title.substr(0, dot);
        ext = title.substr(dot);
    }
    if (fmt != FMT_TXT) {
        fmt = FMT_DOCX;
        ext = L".docx";
    }
    wchar_t tag[40];
    swprintf(tag, 40, L"~%lx-%08x", (unsigned long)GetCurrentProcessId(),
             hash32(d.path.empty() ? std::to_wstring(d.number) + L"*" : d.path));
    std::wstring file = subDir(L"backup") + L"\\" + stem + tag + ext;
    std::wstring tmp = file + L".tmp", err;
    if (!saveDocument(tmp, fmt, d, err)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    std::string info = "RetroWrite backup\r\npath=" + wToUtf8(d.path) + "\r\ntitle=" + wToUtf8(title) +
                       "\r\npid=" + std::to_string(GetCurrentProcessId()) + "\r\nsaved=" + wToUtf8(nowStamp()) +
                       "\r\nfmt=" + std::to_string((int)d.fmt) + "\r\nenc=" + std::to_string((int)d.textEnc) +
                       "\r\nbom=" + std::to_string((int)d.bom) + "\r\neol=" + std::to_string((int)d.eol) +
                       "\r\nfinal=" + std::to_string((int)d.finalNewline) + "\r\n";
    writeFileBytes(file + L".info", info);
    if (rec) {
        if (!rec->file.empty() && lowerW(rec->file) != lowerW(file)) removeBackupFiles(rec->file);
        rec->file = file;
        rec->version = d.version;
    } else {
        BRec r;
        r.doc = dp;
        r.raw = &d;
        r.file = file;
        r.version = d.version;
        gBk.push_back(r);
    }
    return true;
}

void doBackups() {
    std::vector<const Document*> seen;
    for (auto& e : gApp->eds) {
        std::shared_ptr<Document> dp = e->doc;
        if (!dp || std::find(seen.begin(), seen.end(), dp.get()) != seen.end()) continue;
        seen.push_back(dp.get());
        if (!dp->dirty) continue;
        BRec* rec = nullptr;
        for (BRec& r : gBk)
            if (r.raw == dp.get() && !r.doc.expired()) rec = &r;
        if (rec && rec->version == dp->version && exists(rec->file)) continue;
        backupDoc(dp, rec);
    }
}

// leftover backups (crash) found at start
struct Leftover {
    std::wstring file, path, title, saved;
    int fmt = 0, enc = 0, bom = 0, eol = 0, fin = 1;
    unsigned long pid = 0;
};
std::vector<Leftover> gLeft;

std::string infoValue(const std::string& info, const char* key) {
    std::string k = std::string(key) + "=";
    size_t s = 0;
    while (s < info.size()) {
        size_t e = info.find('\n', s);
        if (e == std::string::npos) e = info.size();
        std::string line = info.substr(s, e - s);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, k.size(), k) == 0) return line.substr(k.size());
        s = e + 1;
    }
    return std::string();
}

bool otherInstanceAlive(unsigned long pid) {
    if (!pid || pid == GetCurrentProcessId()) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD code = 0;
    bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    wchar_t buf[MAX_PATH * 2];
    DWORD n = MAX_PATH * 2;
    bool ours = false;
    if (alive && QueryFullProcessImageNameW(h, 0, buf, &n)) {
        wchar_t me[MAX_PATH * 2];
        GetModuleFileNameW(nullptr, me, MAX_PATH * 2);
        ours = lowerW(fileNameOf(buf)) == lowerW(fileNameOf(me));
    }
    CloseHandle(h);
    return alive && ours;
}

void scanLeftovers() {
    gLeft.clear();
    std::wstring dir = subDir(L"backup");
    for (const std::wstring& f : filesIn(dir, L".info")) {
        std::wstring file = dir + L"\\" + f;
        std::string info;
        if (!readFileBytes(file + L".info", info) || info.compare(0, 17, "RetroWrite backup") != 0) continue;
        Leftover l;
        l.file = file;
        l.pid = strtoul(infoValue(info, "pid").c_str(), nullptr, 10);
        if (otherInstanceAlive(l.pid)) continue;
        bool mine = false;
        for (const BRec& r : gBk)
            if (lowerW(r.file) == lowerW(file)) mine = true;
        if (mine) continue;
        if (!exists(file)) {
            DeleteFileW((file + L".info").c_str());
            continue;
        }
        l.path = utf8ToW(infoValue(info, "path"));
        l.title = utf8ToW(infoValue(info, "title"));
        l.saved = utf8ToW(infoValue(info, "saved"));
        l.fmt = atoi(infoValue(info, "fmt").c_str());
        l.enc = atoi(infoValue(info, "enc").c_str());
        l.bom = atoi(infoValue(info, "bom").c_str());
        l.eol = atoi(infoValue(info, "eol").c_str());
        std::string fin = infoValue(info, "final");
        l.fin = fin.empty() ? 1 : atoi(fin.c_str());
        if (l.title.empty()) l.title = f;
        gLeft.push_back(l);
    }
    std::sort(gLeft.begin(), gLeft.end(), [](const Leftover& a, const Leftover& b) { return a.saved > b.saved; });
}

bool recover(const Leftover& l) {
    App& A = *gApp;
    Document tmp;
    std::wstring err;
    FileFmt bf = fmtFromExt(extOf(l.file));
    TextEnc enc = bf == FMT_TXT && l.enc > 0 && l.enc <= ENC_UTF16BE ? (TextEnc)l.enc : ENC_AUTO;
    if (!loadDocument(l.file, tmp, err, enc)) {
        A.notice = U("Could not read the backup: ") + fromW(err);
        return false;
    }
    Editor* target = nullptr;
    if (!l.path.empty())
        for (auto& e : A.eds)
            if (lowerW(e->doc->path) == lowerW(l.path) && !e->doc->dirty) target = e.get();
    Editor& cur = A.ed();
    if (!target) target = (cur.doc->empty() && !cur.doc->dirty && cur.doc->path.empty()) ? &cur : A.newDoc();
    Document& d = *target->doc;
    d.takeContent(std::move(tmp));
    bool asOriginal = !l.path.empty() && (target->doc->path.empty() || lowerW(target->doc->path) == lowerW(l.path));
    if (asOriginal) {
        d.path = l.path;
        d.fmt = (FileFmt)l.fmt;
        if (d.fmt == FMT_TXT) {
            d.textEnc = (TextEnc)(l.enc > 0 && l.enc <= ENC_UTF16BE ? l.enc : tmp.textEnc);
            d.bom = l.bom != 0;
            d.eol = (Eol)std::clamp(l.eol, 0, 2);
            d.finalNewline = l.fin != 0;
        } else d.textEnc = ENC_UTF8;
        unsigned long long mt = 0;
        long long sz = -1;
        if (fileStamp(l.path, mt, sz)) {
            d.diskMtime = mt;
            d.diskSize = sz;
        } else {
            d.diskMtime = 0;
            d.diskSize = -1;
        }
    } else {
        d.path.clear();
        d.fmt = bf == FMT_TXT ? FMT_TXT : FMT_NONE;
        d.textEnc = tmp.textEnc;
        d.bom = tmp.bom;
        d.eol = tmp.eol;
        d.diskMtime = 0;
        d.diskSize = -1;
    }
    d.follow = false;
    d.mixedEol = false;
    d.undoStack.clear();
    d.redoStack.clear();
    d.touch();
    d.dirty = true;
    Editor& e = *target;
    e.cur = e.anchor = Pos{};
    e.selOn = e.selSticky = false;
    e.bbSet = e.bkSet = false;
    for (bool& m : e.markSet) m = false;
    e.top = e.leftCol = 0;
    e.goalCol = -1;
    for (int i = 0; i < (int)A.eds.size(); ++i)
        if (A.eds[i].get() == target) A.selectDoc(i);
    // the left-over backup now belongs to this document: it goes when the document is saved or closed
    std::shared_ptr<Document> dp = target->doc;
    BRec r;
    r.doc = dp;
    r.raw = dp.get();
    r.file = l.file;
    r.version = -1;
    gBk.push_back(r);
    A.notice = U("Recovered ") + fromW(l.title) + U(" (backup of ") + fromW(l.saved) + U(")") +
               (asOriginal ? U(" - the file on disk is unchanged until you save") : U(" - save it to keep it"));
    if (A.theme) A.theme->onActivate();
    return true;
}

// ================================================================== overlays
const uint8_t cFrame = AT(WHITE, BLUE), cText = AT(LIGHTGRAY, BLUE), cHi = AT(BLUE, LIGHTGRAY), cDim = AT(LIGHTCYAN, BLUE);
const uint8_t cInput = AT(BLACK, CYAN), cHot = AT(YELLOW, BLUE);

enum XWhich { X_NONE, X_RECNAME, X_PLAY, X_GLOSS, X_GLOSSNAME, X_COUNT, X_RECOVER } X = X_NONE;
int xSel = 0, xTop = 0;
std::u32string xField;  // name prompt / goal / repeat count
int xCur = 0;
bool xConfirm = false;  // "delete ...? Y/N"
std::u32string xMsg;
std::vector<std::u32string> xNames;
Frag xPendingFrag;      // glossary text waiting for its name
bool xTyping = false;   // the key is a printable one for the field: deliver its WM_CHAR

void frame(Screen& s, int x, int y, int w, int h, const char* title) {
    s.fill(x, y, w, h, U' ', cText);
    s.box(x, y, w, h, cFrame, true);
    std::u32string t = U(" ") + U(title) + U(" ");
    s.text(x + (w - (int)t.size()) / 2, y, t, cFrame);
    for (int j = y + 1; j <= y + h && j < s.h; ++j)
        for (int i = x + w; i < x + w + 2 && i < s.w; ++i) s.attr(i, j, AT(DARKGRAY, BLACK));
    for (int i = x + 2; i < x + w && i < s.w; ++i)
        if (y + h < s.h) s.attr(i, y + h, AT(DARKGRAY, BLACK));
}

void setField(const std::u32string& v) {
    xField = v;
    xCur = (int)v.size();
}

bool fieldKey(const Key& k) {
    switch (k.vk) {
        case VK_LEFT: if (xCur > 0) --xCur; return true;
        case VK_RIGHT: if (xCur < (int)xField.size()) ++xCur; return true;
        case VK_HOME: xCur = 0; return true;
        case VK_END: xCur = (int)xField.size(); return true;
        case VK_BACK: if (xCur > 0) xField.erase(--xCur, 1); return true;
        case VK_DELETE: if (xCur < (int)xField.size()) xField.erase(xCur, 1); return true;
        default: break;
    }
    if (!k.ctrl && !k.alt) xTyping = true;
    return true;
}

void drawField(Screen& s, int x, int y, int w) {
    s.fill(x, y, w, 1, U' ', cInput);
    int scroll = std::max(0, xCur - w + 1);
    s.text(x, y, xField.substr(std::min((size_t)scroll, xField.size())), cInput, w);
    s.curX = x + xCur - scroll;
    s.curY = y;
    s.curOn = true;
    s.curBlock = false;
}

std::u32string cleanName(std::u32string n) {
    while (!n.empty() && n.back() == U' ') n.pop_back();
    while (!n.empty() && n[0] == U' ') n.erase(0, 1);
    return n;
}

// ---- list helper
void drawList(Screen& s, int x, int y, int w, int rows, const std::vector<std::u32string>& items) {
    int n = (int)items.size();
    if (xSel >= n) xSel = std::max(0, n - 1);
    if (xSel < xTop) xTop = xSel;
    if (xSel >= xTop + rows) xTop = xSel - rows + 1;
    for (int r = 0; r < rows; ++r) {
        int i = xTop + r;
        if (i >= n) break;
        std::u32string l = U(" ") + items[i];
        while ((int)l.size() < w) l += U' ';
        s.text(x, y + r, l, i == xSel ? cHi : cText, w);
    }
}
bool listKey(const Key& k, int n, int rows) {
    switch (k.vk) {
        case VK_UP: xSel = std::max(0, xSel - 1); return true;
        case VK_DOWN: xSel = std::min(std::max(0, n - 1), xSel + 1); return true;
        case VK_PRIOR: xSel = std::max(0, xSel - rows); return true;
        case VK_NEXT: xSel = std::min(std::max(0, n - 1), xSel + rows); return true;
        case VK_HOME: xSel = 0; return true;
        case VK_END: xSel = std::max(0, n - 1); return true;
        default: return false;
    }
}

int listRows(const Screen* s) { return std::max(3, std::min(14, (s ? s->h : gApp->rows) - 10)); }

// ---- macros
void openRecName() {
    X = X_RECNAME;
    setField(U"A");
    xMsg.clear();
}
void openPlay() {
    xNames = gApp->macroNames();
    X = X_PLAY;
    xSel = xTop = 0;
    xConfirm = false;
    setField(U"1");
    xMsg = xNames.empty() ? U("No macros yet - Ctrl-Shift-R records one") : std::u32string();
}

void drawRecName(Screen& s) {
    int w = std::min(s.w - 2, 56), h = 7;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Record Keystroke Macro");
    s.text(x + 2, y + 2, "Macro name:", cText);
    drawField(s, x + 14, y + 2, w - 16);
    s.text(x + 2, y + 4, "Enter starts recording; Ctrl-Shift-R again stops", cDim, w - 4);
    s.text(x + 2, y + 5, "Esc cancels", cDim, w - 4);
}

std::u32string macroPreview(const std::u32string& name) {
    std::string raw;
    if (!readFileBytes(macroPath(name), raw)) return std::u32string();
    std::u32string out;
    size_t s = 0;
    while (s < raw.size() && out.size() < 60) {
        size_t e = raw.find('\n', s);
        if (e == std::string::npos) e = raw.size();
        std::string line = raw.substr(s, e - s);
        s = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == ';') continue;
        if (!out.empty()) out += U"  ";
        if (line.compare(0, 5, "TYPE ") == 0) out += U"\"" + fromUtf8(line.substr(5)) + U"\"";
        else if (line.compare(0, 4, "KEY ") == 0) out += U"<" + fromUtf8(line.substr(4)) + U">";
        else out += fromUtf8(line);
    }
    return out;
}

void drawPlay(Screen& s) {
    int rows = listRows(&s);
    int w = std::min(s.w - 2, 72), h = rows + 8;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Play Keystroke Macro");
    std::vector<std::u32string> items;
    for (const auto& n : xNames) {
        std::u32string l = n;
        while (l.size() < 14) l += U' ';
        items.push_back(l + U" " + macroPreview(n));
    }
    drawList(s, x + 1, y + 2, w - 2, rows, items);
    s.curOn = false;
    s.text(x + 2, y + rows + 3, "Times:", cText);
    s.fill(x + 9, y + rows + 3, 6, 1, U' ', cInput);
    s.text(x + 9, y + rows + 3, xField, cInput, 6);
    if (xConfirm && xSel < (int)xNames.size())
        s.text(x + 18, y + rows + 3, U("Delete ") + xNames[xSel] + U("? (Y/N)"), cHot, w - 20);
    else if (!xMsg.empty()) s.text(x + 18, y + rows + 3, xMsg, cHot, w - 20);
    s.text(x + 2, y + h - 2, "Enter play  digits = times  Del delete  Esc close", cDim, w - 4);
}

// ---- glossary
void openGloss() {
    xNames = gApp->glossaryNames();
    X = X_GLOSS;
    xSel = xTop = 0;
    xConfirm = false;
    xMsg = xNames.empty() ? U("Empty - mark a block and press Ins to add it") : std::u32string();
}
std::u32string glossPreview(const Frag& f) {
    std::u32string out;
    for (size_t i = 0; i < f.size() && out.size() < 70; ++i) {
        if (i) out += 0x14;  // pilcrow
        for (const Ch& c : f[i].t) out += c.c == U'\t' ? U' ' : (char32_t)c.c;
    }
    return out;
}
void startDefine(Editor& e) {
    Pos a, b;
    if (!e.getBlock(a, b)) {
        xMsg = U("Mark a block first - its text becomes the entry");
        gApp->beep();
        return;
    }
    xPendingFrag = cleanFrag(e.doc->extract(a, b));
    X = X_GLOSSNAME;
    std::u32string first;
    for (const Ch& c : xPendingFrag[0].t) {
        if (!Editor::isWordChar(c.c)) {
            if (first.empty()) continue;
            break;
        }
        first += (char32_t)c.c;
        if (first.size() >= 12) break;
    }
    setField(first);
    xMsg.clear();
}
void drawGloss(Screen& s) {
    int rows = listRows(&s);
    int w = std::min(s.w - 2, 72), h = rows + 7;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Glossary");
    std::vector<std::u32string> items;
    for (const auto& n : xNames) {
        std::u32string l = n;
        while (l.size() < 14) l += U' ';
        const GEntry* g = glossFind(n);
        items.push_back(l + U" " + (g ? glossPreview(g->text) : std::u32string()));
    }
    drawList(s, x + 1, y + 2, w - 2, rows, items);
    s.curOn = false;
    if (xConfirm && xSel < (int)xNames.size())
        s.text(x + 2, y + rows + 3, U("Delete ") + xNames[xSel] + U("? (Y/N)"), cHot, w - 4);
    else if (!xMsg.empty()) s.text(x + 2, y + rows + 3, xMsg, cHot, w - 4);
    s.text(x + 2, y + h - 2, "Enter insert  Ins define from block  Del delete  Esc close", cDim, w - 4);
}
void drawGlossName(Screen& s) {
    int w = std::min(s.w - 2, 64), h = 8;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Define Glossary Entry");
    s.text(x + 2, y + 2, U("Text: ") + glossPreview(xPendingFrag), cDim, w - 4);
    s.text(x + 2, y + 4, "Name:", cText);
    drawField(s, x + 8, y + 4, w - 10);
    s.text(x + 2, y + 6, "Enter saves (type the name, then Ctrl-Shift-G expands it)", cDim, w - 4);
}

// ---- word count
void drawCount(Screen& s) {
    App& A = *gApp;
    Editor& e = A.ed();
    Pos a, b;
    bool block = e.getBlock(a, b) && !e.colSel;
    App::WordStats st = A.wordStats(e);
    App::WordStats all = block ? statsFor(e, false, Pos{0, 0}, e.doc->end(), wcDoc) : st;
    int w = std::min(s.w - 2, 50), h = 17;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Word Count");
    std::u32string what = block ? U("Marked block") : e.doc->path.empty() ? U("Doc ") + itou(e.doc->number)
                                                                        : fromW(fileNameOf(e.doc->path));
    s.text(x + 2, y + 1, what, cHot, w - 4);
    const char* labels[] = {"Words", "Characters (with spaces)", "Characters (no spaces)", "Paragraphs", "Lines", "Pages"};
    long long vals[] = {st.words, st.chars, st.charsNoSpace, st.paras, st.lines, st.pages};
    for (int i = 0; i < 6; ++i) {
        s.text(x + 3, y + 3 + i, labels[i], cText);
        std::u32string v = withCommas(vals[i]);
        s.text(x + w - 4 - (int)v.size(), y + 3 + i, v, cFrame);
    }
    s.text(x + 3, y + 10, "Word goal:", cText);
    drawField(s, x + 15, y + 10, 10);
    int goal = e.doc->wordGoal;
    if (goal > 0) {
        int bw = w - 14;
        double f = std::min(1.0, (double)all.words / goal);
        int fill = (int)(f * bw + 0.5);
        for (int i = 0; i < bw; ++i) s.put(x + 3 + i, y + 12, i < fill ? 0x2588 : 0x2591, i < fill ? AT(LIGHTGREEN, BLUE) : cText);
        std::u32string pct = itou((long long)(100.0 * all.words / goal)) + U("%");
        s.text(x + w - 4 - (int)pct.size(), y + 12, pct, cFrame);
        std::u32string m = all.words >= goal ? U("Goal reached!") : withCommas(goal - all.words) + U(" words to go");
        if (block) m = withCommas(all.words) + U(" in the document - ") + m;
        s.text(x + 3, y + 13, m, all.words >= goal ? cHot : cDim, w - 6);
    } else s.text(x + 3, y + 12, "No goal set (0 = none)", cDim, w - 6);
    s.text(x + 2, y + h - 2, "Type the goal  Enter/Esc close", cDim, w - 4);
}

// ---- recovery
void drawRecover(Screen& s) {
    int rows = std::max(3, std::min((int)gLeft.size(), s.h - 12));
    int w = std::min(s.w - 2, 76), h = rows + 9;
    int x = (s.w - w) / 2, y = std::max(0, (s.h - h) / 2);
    frame(s, x, y, w, h, "Recover Timed Backups");
    s.text(x + 2, y + 1, "RetroWrite did not close normally. These backups were left over:", cText, w - 4);
    std::vector<std::u32string> items;
    for (const Leftover& l : gLeft) {
        std::u32string t = fromW(l.title);
        while (t.size() < 24) t += U' ';
        t += U(" ") + fromW(l.saved) + U("  ") + (l.path.empty() ? U("(untitled)") : fromW(l.path));
        items.push_back(t);
    }
    drawList(s, x + 1, y + 3, w - 2, rows, items);
    s.curOn = false;
    if (!xMsg.empty()) s.text(x + 2, y + rows + 4, xMsg, cHot, w - 4);
    s.text(x + 2, y + h - 3, "Enter opens it (the original file stays as it is until you save)", cDim, w - 4);
    s.text(x + 2, y + h - 2, "D discards it   Esc keeps the rest for the next start", cDim, w - 4);
}

// ---- overlay hooks
bool xActive() { return X != X_NONE; }

int xHotkey(const Key& k) {
    if (!(k.ctrl && k.shift && !k.alt)) return 0;
    App& A = *gApp;
    switch (k.vk) {
        case 'R':
            if (A.macroRecording()) {
                std::u32string n = M.recName;
                size_t cnt = M.buf.size();
                A.macroStop();
                A.notice = U("Macro ") + n + U(" saved (") + itou((long long)cnt) + U(" events)");
                X = X_NONE;
            } else if (X == X_RECNAME) X = X_NONE;
            else openRecName();
            return 1;
        case 'P':
            if (X == X_PLAY) X = X_NONE;
            else openPlay();
            return 1;
        case 'G': {
            if (X == X_GLOSS || X == X_GLOSSNAME) {
                X = X_NONE;
                return 1;
            }
            Editor& e = A.ed();
            Pos a, b;
            if (X == X_NONE && !e.getBlock(a, b) && A.glossaryExpand(e)) return 1;
            openGloss();
            if (e.getBlock(a, b)) startDefine(e);
            return 1;
        }
        case 'W':
            if (X == X_COUNT) X = X_NONE;
            else A.openWordCount();
            return 1;
        default: return 0;
    }
}

int xKey(const Key& k) {
    xTyping = false;
    if (int r = xHotkey(k)) return r;
    if (X == X_NONE) return 0;
    App& A = *gApp;
    int rows = listRows(nullptr);
    switch (X) {
        case X_RECNAME:
            if (k.vk == VK_ESCAPE) X = X_NONE;
            else if (k.vk == VK_RETURN) {
                std::u32string n = cleanName(xField);
                if (n.empty()) n = U"A";
                X = X_NONE;
                A.macroRecord(n);
            } else fieldKey(k);
            break;
        case X_PLAY: {
            int n = (int)xNames.size();
            if (xConfirm) {
                if (k.vk == 'Y' && xSel < n) {
                    A.macroDelete(xNames[xSel]);
                    xNames = A.macroNames();
                }
                xConfirm = false;
                break;
            }
            xMsg.clear();
            if (k.vk == VK_ESCAPE) X = X_NONE;
            else if (listKey(k, n, rows)) {
            } else if (k.vk == VK_DELETE) xConfirm = n > 0;
            else if (k.vk == VK_BACK) {
                if (!xField.empty()) xField.pop_back();
            } else if ((k.vk >= '0' && k.vk <= '9') || (k.vk >= VK_NUMPAD0 && k.vk <= VK_NUMPAD9)) {
                char32_t d = (char32_t)(k.vk >= VK_NUMPAD0 ? U'0' + k.vk - VK_NUMPAD0 : (char32_t)k.vk);
                if (xField == U"1" || xField == U"0") xField.clear();
                if (xField.size() < 4) xField += d;
            } else if (k.vk == VK_RETURN && xSel < n) {
                int times = std::max(1, (int)strtol(toUtf8(xField).c_str(), nullptr, 10));
                std::u32string name = xNames[xSel];
                X = X_NONE;
                if (!A.macroPlay(name, times)) A.beep();
            } else if (k.vk >= 'A' && k.vk <= 'Z') {  // jump to a name
                for (int i = 0; i < n; ++i)
                    if (!xNames[i].empty() && lowerC(xNames[i][0]) == (char32_t)(k.vk + 32)) {
                        xSel = i;
                        break;
                    }
            }
            break;
        }
        case X_GLOSS: {
            int n = (int)xNames.size();
            if (xConfirm) {
                if (k.vk == 'Y' && xSel < n) {
                    A.glossaryDelete(xNames[xSel]);
                    xNames = A.glossaryNames();
                }
                xConfirm = false;
                break;
            }
            xMsg.clear();
            if (k.vk == VK_ESCAPE) X = X_NONE;
            else if (listKey(k, n, rows)) {
            } else if (k.vk == VK_DELETE) xConfirm = n > 0;
            else if (k.vk == VK_INSERT) startDefine(A.ed());
            else if (k.vk == VK_RETURN && xSel < n) {
                std::u32string name = xNames[xSel];
                X = X_NONE;
                A.glossaryInsert(A.ed(), name);
            } else if (k.vk >= 'A' && k.vk <= 'Z') {
                for (int i = 0; i < n; ++i)
                    if (!xNames[i].empty() && lowerC(xNames[i][0]) == (char32_t)(k.vk + 32)) {
                        xSel = i;
                        break;
                    }
            }
            break;
        }
        case X_GLOSSNAME:
            if (k.vk == VK_ESCAPE) openGloss();
            else if (k.vk == VK_RETURN) {
                std::u32string n = cleanName(xField);
                bool ok = !n.empty();
                for (char32_t c : n)
                    if (!Editor::isWordChar(c)) ok = false;
                if (!ok) {
                    A.beep();
                    break;
                }
                A.glossaryDefine(n, xPendingFrag);
                openGloss();
                for (int i = 0; i < (int)xNames.size(); ++i)
                    if (sameName(xNames[i], n)) xSel = i;
                xMsg = U("Saved ") + n + U(" - type it and press Ctrl-Shift-G to expand");
            } else fieldKey(k);
            break;
        case X_COUNT:
            if (k.vk == VK_ESCAPE || k.vk == VK_RETURN) X = X_NONE;
            else {
                fieldKey(k);
                long long v = strtoll(toUtf8(xField).c_str(), nullptr, 10);
                A.ed().doc->wordGoal = (int)std::clamp(v, 0LL, 100000000LL);
            }
            break;
        case X_RECOVER: {
            int n = (int)gLeft.size();
            xMsg.clear();
            if (k.vk == VK_ESCAPE) X = X_NONE;
            else if (listKey(k, n, rows)) {
            } else if (k.vk == VK_RETURN && xSel < n) {
                if (recover(gLeft[xSel])) gLeft.erase(gLeft.begin() + xSel);
            } else if ((k.vk == 'D' || k.vk == VK_DELETE) && xSel < n) {
                removeBackupFiles(gLeft[xSel].file);
                gLeft.erase(gLeft.begin() + xSel);
            }
            if (gLeft.empty()) X = X_NONE;
            break;
        }
        default: break;
    }
    return xTyping ? 2 : 1;
}

bool xChar(char32_t c) {
    if (c < 32 || c == 127) return true;
    if (X == X_RECNAME || X == X_GLOSSNAME) {
        if (xField.size() < 40) xField.insert(xField.begin() + xCur++, c);
    } else if (X == X_COUNT) {
        if (c >= U'0' && c <= U'9' && xField.size() < 9) {
            if (xField == U"0") {
                xField.clear();
                xCur = 0;
            }
            xField.insert(xField.begin() + xCur++, c);
            long long v = strtoll(toUtf8(xField).c_str(), nullptr, 10);
            gApp->ed().doc->wordGoal = (int)std::clamp(v, 0LL, 100000000LL);
        }
    }
    return true;
}

void xDraw(Screen& s) {
    switch (X) {
        case X_RECNAME: drawRecName(s); break;
        case X_PLAY: drawPlay(s); break;
        case X_GLOSS: drawGloss(s); break;
        case X_GLOSSNAME: drawGlossName(s); break;
        case X_COUNT: drawCount(s); break;
        case X_RECOVER: drawRecover(s); break;
        default: break;
    }
}

OverlayReg gReg({xActive, xKey, xChar, xDraw});

}  // namespace

// ================================================================== App: macros
void App::keyIn(const Key& k) {
    bool rec = M.rec && M.depth == 0 && !M.inKey;
    unsigned session = M.session;
    bool outer = !M.inKey;
    M.inKey = true;
    theme->onKey(k);
    if (outer) M.inKey = false;
    if (rec && M.rec && M.session == session) recordKey(k);
}

void App::charIn(char32_t c) {
    bool rec = M.rec && M.depth == 0 && !M.inKey;
    unsigned session = M.session;
    bool outer = !M.inKey;
    M.inKey = true;
    theme->onChar(c);
    if (outer) M.inKey = false;
    if (rec && M.rec && M.session == session) recordChar(c);
}

bool App::macroRecording() const { return M.rec; }
bool App::macroPlaying() const { return M.depth > 0; }

void App::macroRecord(const std::u32string& name0) {
    if (M.rec) macroStop();
    std::u32string name = cleanName(name0);
    if (name.empty()) name = U"A";
    M.rec = true;
    M.recName = name;
    M.buf.clear();
    ++M.session;
    invalidate();
}

bool App::macroStop() {
    if (!M.rec) return false;
    M.rec = false;
    ++M.session;
    writeFileBytes(macroPath(M.recName), macroText(M.recName, M.buf));
    M.buf.clear();
    invalidate();
    return true;
}

bool App::macroPlay(const std::u32string& name, int times) {
    std::string raw;
    if (name.empty() || !readFileBytes(macroPath(name), raw)) return false;
    if (M.rec && sameName(name, M.recName)) {
        notice = U("Macro ") + name + U(" is being recorded");
        return false;
    }
    for (const auto& s : M.stack)
        if (sameName(s, name)) {
            notice = U("Macro ") + name + U(" calls itself");
            return false;
        }
    if (M.depth >= kMaxDepth) {
        notice = U("Macros nested too deep");
        return false;
    }
    times = std::clamp(times, 1, 9999);
    // played from outside the look (Ctrl-Shift-P) while recording: the recording plays it too
    if (M.rec && M.depth == 0 && !M.inKey && M.buf.size() < kMaxRecord) {
        MEv e;
        e.kind = EV_PLAY;
        e.name = name;
        e.times = times;
        M.buf.push_back(e);
    }
    std::vector<MEv> ev = parseMacro(raw);
    bool top = M.depth == 0;
    if (top) {
        M.budget = kMaxPlay;
        M.overflow = false;
    }
    ++M.depth;
    M.stack.push_back(name);
    bool saveIn = M.inKey;
    M.inKey = true;
    for (int t = 0; t < times && !M.overflow; ++t)
        for (const MEv& e : ev) {
            if (--M.budget < 0) {
                M.overflow = true;
                break;
            }
            switch (e.kind) {
                case EV_KEY:
                    theme->onKey(e.k);
                    theme->draw(scratchScreen());  // some looks settle scrolling / prompts while drawing
                    break;
                case EV_CHAR: theme->onChar(e.c); break;
                case EV_TYPE:
                    if (e.k.vk) theme->onKey(e.k);
                    theme->onChar(e.c);
                    break;
                case EV_PLAY: macroPlay(e.name, e.times); break;
            }
        }
    M.inKey = saveIn;
    M.stack.pop_back();
    --M.depth;
    if (top && M.overflow) notice = U("Macro stopped after ") + withCommas(kMaxPlay) + U(" keys");
    if (top) invalidate();
    return true;
}

std::vector<std::u32string> App::macroNames() {
    std::vector<std::u32string> out;
    for (const std::wstring& f : filesIn(subDir(L"macros"), L".rwm")) out.push_back(fromFileSafe(f));
    sortNames(out);
    return out;
}

bool App::macroDelete(const std::u32string& name) { return !name.empty() && DeleteFileW(macroPath(name).c_str()) != 0; }

// ================================================================== App: glossary
bool App::glossaryExpand(Editor& e) {
    int s = 0;
    std::u32string w = wordBefore(e, s);
    if (w.empty()) return false;
    const GEntry* g = glossFind(w);
    if (!g) return false;
    Frag f = g->text;
    e.selOn = false;
    e.selSticky = false;
    e.anchor = Pos{e.cur.p, s};
    e.cur.o = std::min(e.cur.o, (int)e.doc->paras[e.cur.p].t.size());
    e.selOn = true;
    e.insertFrag(f, true);
    e.selOn = false;
    return true;
}

bool App::glossaryInsert(Editor& e, const std::u32string& name) {
    const GEntry* g = glossFind(name);
    if (!g) return false;
    Frag f = g->text;
    e.insertFrag(f, true);
    return true;
}

void App::glossaryDefine(const std::u32string& name0, const Frag& text) {
    std::u32string name = cleanName(name0);
    if (name.empty()) return;
    loadGlossary();
    GEntry g;
    g.name = name;
    g.text = cleanFrag(text);
    // replacing an entry spelled differently: drop the old file
    auto it = G.find(lower32(name));
    if (it != G.end() && it->second.name != name) DeleteFileW(glossPath(it->second.name).c_str());
    G[lower32(name)] = g;
    Document d;
    d.paras = g.text;
    writeFileBytes(glossPath(name), buildRtf(d));
}

bool App::glossaryDelete(const std::u32string& name) {
    loadGlossary();
    auto it = G.find(lower32(name));
    if (it == G.end()) return false;
    DeleteFileW(glossPath(it->second.name).c_str());
    G.erase(it);
    return true;
}

std::vector<std::u32string> App::glossaryNames() {
    loadGlossary();
    std::vector<std::u32string> out;
    for (auto& kv : G) out.push_back(kv.second.name);
    sortNames(out);
    return out;
}

// ================================================================== App: timed backup
void App::tick() {
    // documents saved, reverted or closed: their backups go
    for (size_t i = 0; i < gBk.size();) {
        std::shared_ptr<Document> d = gBk[i].doc.lock();
        if (!d || !d->dirty) {
            removeBackupFiles(gBk[i].file);
            gBk.erase(gBk.begin() + i);
        } else ++i;
    }
    if (set.backupMinutes <= 0) {
        gSecs = 0;
        return;
    }
    if (++gSecs >= set.backupMinutes * 60) {
        gSecs = 0;
        doBackups();
    }
}

void extrasBeforeSave(const std::wstring& path) {
    if (!gApp || !gApp->set.keepBak || !exists(path)) return;
    std::wstring name = fileNameOf(path), dir = path.substr(0, path.size() - name.size());
    size_t dot = name.rfind(L'.');
    std::wstring stem = (dot == std::wstring::npos || dot == 0) ? name : name.substr(0, dot);
    std::wstring bak = dir + stem + L".BAK";
    if (lowerW(bak) == lowerW(path)) return;
    CopyFileW(path.c_str(), bak.c_str(), FALSE);
}

void extrasSaved(const Document& d) {
    for (size_t i = 0; i < gBk.size();)
        if (gBk[i].raw == &d) {
            removeBackupFiles(gBk[i].file);
            gBk.erase(gBk.begin() + i);
        } else ++i;
}

void extrasShutdown() {
    if (M.rec) gApp->macroStop();
    for (const BRec& r : gBk) removeBackupFiles(r.file);
    gBk.clear();
}

void extrasStartup() {
    scanLeftovers();
    if (!gLeft.empty()) {
        X = X_RECOVER;
        xSel = xTop = 0;
        xMsg.clear();
    }
}

// a small marker while a macro is being recorded (drawn even when no overlay is open)
void extrasDrawAlways(Screen& s) {
    if (!M.rec) return;
    std::u32string t = U(" REC ") + M.recName.substr(0, 12) + U(" ");
    int x = s.w - (int)t.size();
    s.text(std::max(0, x), 0, t, AT(WHITE, RED));
}

// ================================================================== App: word count
App::WordStats App::wordStats(Editor& e) {
    Pos a, b;
    if (e.getBlock(a, b) && !e.colSel) return statsFor(e, true, a, b, wcBlock);
    return statsFor(e, false, Pos{0, 0}, e.doc->end(), wcDoc);
}

void App::openWordCount() {
    X = X_COUNT;
    int g = ed().doc->wordGoal;
    setField(g > 0 ? itou(g) : U"0");
    xMsg.clear();
}

// ================================================================== App: spell as you type
const std::vector<SpellErr>* App::spellLive(const Document& d, int p) {
    if (!set.liveSpell || p < 0 || p >= (int)d.paras.size()) return nullptr;
    if (synLangFor(d.path) != SL_NONE) return nullptr;
    static int avail = -1;
    if (avail < 0) avail = spellAvailable() ? 1 : 0;
    if (!avail) return nullptr;
    const Para& P = d.paras[p];
    unsigned long long h = paraHash(P);
    auto it = SC.map.find(h);
    if (it == SC.map.end()) {
        unsigned long long now = GetTickCount64();
        if (now - SC.windowStart > 60) {
            SC.windowStart = now;
            SC.doneInWindow = 0;
        }
        if (SC.doneInWindow >= 12) {  // enough for now: the rest on the next redraw
            SC.pending = true;
            if (!SC.timer && hwnd) SC.timer = SetTimer((HWND)hwnd, kSpellTimer, 80, spellTimerProc) != 0;
            return nullptr;
        }
        unsigned long long t0 = GetTickCount64();
        // visible text only (no deleted revisions, references or fields); offsets back into P.t
        std::u32string s;
        std::vector<int> idx;
        s.reserve(P.t.size());
        for (int i = 0; i < (int)P.t.size(); ++i) {
            const Ch& c = P.t[i];
            if ((c.a & A_DEL) || isSpecialChar(c.c)) continue;
            s += (char32_t)c.c;
            idx.push_back(i);
        }
        std::vector<SpellErr> errs;
        for (const SpellErr& e : spellCheck(s)) {
            if (e.start < 0 || e.len <= 0 || e.start + e.len > (int)idx.size()) continue;
            int a = idx[e.start], b = idx[e.start + e.len - 1] + 1;
            errs.push_back(SpellErr{a, b - a});
        }
        if (SC.map.size() > 50000) SC.map.clear();
        it = SC.map.emplace(h, std::move(errs)).first;
        // long paragraphs count for more
        SC.doneInWindow += 1 + (int)(P.t.size() / 2000) + (int)(GetTickCount64() - t0) / 5;
    }
    // the word being typed at the cursor isn't flagged yet
    if (!eds.empty() && ed().doc.get() == &d && ed().cur.p == p && !it->second.empty()) {
        int o = ed().cur.o;
        bool hit = false;
        for (const SpellErr& e : it->second)
            if (e.start + e.len == o) hit = true;
        if (hit) {
            SC.filtered.clear();
            for (const SpellErr& e : it->second)
                if (e.start + e.len != o) SC.filtered.push_back(e);
            return &SC.filtered;
        }
    }
    return &it->second;
}
